#include "strip_control.h"
#include "strip_hardware.h"
#include "status_display.h"

#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/logging/log.h>
#include <zephyr/net/net_if.h>
#include <zephyr/net/dhcpv4.h>
#include <zephyr/net/mqtt.h>
#include <zephyr/net/net_event.h>
#include <zephyr/net/sntp.h>
#include <zephyr/net/socket.h>
#include <zephyr/net/wifi_mgmt.h>
#include <zephyr/sys/atomic.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

LOG_MODULE_REGISTER(cct_led_strip, LOG_LEVEL_INF);

#define STRIP_MQTT_BUFFER_SIZE 1024 /* MQTT encode/decode storage including topic and packet overhead. */
#define STRIP_TOPIC_CAPACITY 128 /* Maximum supported incoming topic bytes including NUL. */
#define STRIP_STATE_CAPACITY 384 /* JSON state publication capacity. */
#define STRIP_TIME_CAPACITY 32 /* Quoted ISO-8601 UTC timestamp capacity. */
#define STRIP_TIME_STACK_SIZE 4096 /* Independent SNTP worker stack bytes. */
#define STRIP_TIME_THREAD_PRIORITY 8 /* Lower priority than command processing. */
#define STRIP_SUBSCRIPTION_ID 1 /* Packet identifier for the command subscription request. */
#define STRIP_STATUS_LED_NO_IP_TOGGLE_MS 250 /* Half-cycle interval for 2 Hz status flashing. */
#define STRIP_STATUS_LED_HAS_IP_TOGGLE_MS 500 /* Half-cycle interval for 1 Hz status flashing. */
#define STRIP_STRINGIFY_INNER(value) #value /* Expand a numeric configuration into protocol text. */
#define STRIP_STRINGIFY(value) STRIP_STRINGIFY_INNER(value) /* Expand the macro before stringifying. */

static const int retryMs = 5000; /**< Wi-Fi and MQTT reconnect backoff in milliseconds. */
static const int pollMs = 50; /**< Maximum healthy-session delay before servicing manual flags. */
static const int handshakeMs = 10000; /**< CONNACK, SUBACK and PINGRESP timeout in milliseconds. */
static const int payloadTimeoutMs = 1000; /**< Maximum wait for a complete fragmented command. */
static const int wifiTimeoutSeconds = 10; /**< Wi-Fi association request timeout. */
static const int ssidMaxBytes = 32; /**< Maximum supported Wi-Fi SSID length. */
static const int passwordMinBytes = 8; /**< Minimum WPA2 passphrase length. */
static const int passwordMaxBytes = 63; /**< Maximum WPA2 passphrase length. */
static const int sntpTimeoutMs = 1000; /**< Time query timeout, isolated from MQTT processing. */
static const int sntpRetryMs = 10000; /**< Retry interval after a failed time query. */
static const int sntpRefreshMs = 3600000; /**< Refresh synchronized UTC once per hour. */
static const int millisecondsPerSecond = 1000; /**< Uptime-to-UTC conversion scale. */
static const size_t isoTimeBytes = 20; /**< Expected length of YYYY-MM-DDTHH:MM:SSZ. */

static struct net_if *wifiInterface; /**< ESP32 station interface, assigned before installing callbacks. */
static struct net_mgmt_event_callback wifiCallback; /**< Wi-Fi link-event callback registration. */
static atomic_t wifiConnected; /**< Link association status shared with callback and time worker. */
static const struct gpio_dt_spec statusLed = GPIO_DT_SPEC_GET(DT_NODELABEL(status_led), gpios); /**< Onboard D4. */
static bool statusLedOn; /**< Current active-high status LED output. */
static bool statusLedHasIp; /**< Last IP state used to select the blink rate. */
static int64_t nextStatusLedToggleMs; /**< Monotonic deadline for the next LED transition. */
static struct mqtt_client mqttClient; /**< MQTT session owned exclusively by the main thread. */
static struct sockaddr_in brokerAddress; /**< Resolved IPv4 address and TCP port. */
static uint8_t mqttRx[STRIP_MQTT_BUFFER_SIZE]; /**< MQTT packet receive storage. */
static uint8_t mqttTx[STRIP_MQTT_BUFFER_SIZE]; /**< MQTT packet transmit storage. */
static bool mqttConnected; /**< Broker has accepted the current MQTT session. */
static bool mqttSubscribed; /**< Broker has accepted all requested command topics. */
static bool mqttReady; /**< MQTT connection and application setup are fully operational. */
static bool statusDisplayReady; /**< OLED initialization succeeded and remains usable. */
static int sessionError; /**< Callback error propagated to the main network loop. */
static int64_t pingDeadlineMs; /**< Deadline for an outstanding keepalive response, or zero. */
static Strip_state_t lightState = /**< Last settings actually applied to the PWM hardware. */
    {
        .power = false,
        .brightness = STRIP_BRIGHTNESS_DEFAULT,
        .colorTemp = STRIP_COLOR_TEMP_MAX,
    };
static int64_t manualDeadlines[Strip_fieldCount]; /**< Per-field manual flag expiration, zero when inactive. */
static const char *const manualTopics[Strip_fieldCount] = /**< Retained manual flag destinations. */
    {
        STRIP_STATE_PREFIX "manuallyTriggeredPower",
        STRIP_STATE_PREFIX "manuallyTriggeredBrightness",
        STRIP_STATE_PREFIX "manuallyTriggeredColorTemp",
    };
static const char *const commandTopics[] = /**< Exact command topics requested from the broker. */
    {
        STRIP_COMMAND_PREFIX "POWER",
        STRIP_COMMAND_PREFIX "SET",
        STRIP_COMMAND_PREFIX "brightness",
        STRIP_COMMAND_PREFIX "brightnessWithOnOff",
        STRIP_COMMAND_PREFIX "colorTemp",
        STRIP_COMMAND_PREFIX "colorTempWithOnOff",
        STRIP_HA_COMMAND,
    };
// clang-format off
static const char discoveryPayload[] = /**< Retained Home Assistant discovery with sample-compatible topics. */
    "{\"name\":\"" STRIP_DEVICE_NAME "\","
    "\"unique_id\":\"esp32_" STRIP_DEVICE_NAME "_01\","
    "\"schema\":\"json\","
    "\"command_topic\":\"" STRIP_HA_COMMAND "\","
    "\"state_topic\":\"" STRIP_HA_STATE "\","
    "\"brightness\":true,\"brightness_scale\":" STRIP_STRINGIFY(STRIP_BRIGHTNESS_MAX) ","
    "\"color_temp\":true,\"min_mireds\":" STRIP_STRINGIFY(STRIP_COLOR_TEMP_MIN) ","
    "\"max_mireds\":" STRIP_STRINGIFY(STRIP_COLOR_TEMP_MAX) ","
    "\"supported_color_modes\":[\"color_temp\"],"
    "\"device\":{\"identifiers\":[\"" STRIP_DEVICE_NAME "_id\"],"
    "\"name\":\"" STRIP_DEVICE_NAME "\",\"model\":\"ESP32 MOS X4 CCT\","
    "\"manufacturer\":\"Custom\"}}";
// clang-format on

K_MUTEX_DEFINE(clockMutex); /**< Protects the coherent UTC/uptime anchor shared with the time worker. */
static uint64_t utcAnchorSeconds; /**< SNTP UTC seconds at the most recent successful query. */
static int64_t utcAnchorUptimeMs; /**< Local monotonic time corresponding to the UTC anchor. */
static bool utcSynchronized; /**< A valid wall clock has been obtained; never fabricate epoch timestamps. */

static bool networkReady(void)
{
    const struct in_addr *address = NULL; /**< Preferred leased IPv4 address. */

    if ((wifiInterface == NULL) || (atomic_get(&wifiConnected) == 0))
    {
        return false;
    }
    address = net_if_ipv4_get_global_addr(wifiInterface, NET_ADDR_PREFERRED);
    return (address != NULL) && !net_ipv4_is_addr_unspecified(address);
}

static void updateStatusDisplay(void)
{
    const struct in_addr *address = NULL; /**< Preferred leased IPv4 address. */
    Strip_display_state_t state = { 0 }; /**< Snapshot rendered only when its values change or the refresh expires. */
    int result = 0; /**< OLED framebuffer update status. */
    bool hasIp = false; /**< A preferred, non-unspecified IPv4 address is available. */

    if (!statusDisplayReady)
    {
        return;
    }
    if ((wifiInterface != NULL) && (atomic_get(&wifiConnected) != 0))
    {
        address = net_if_ipv4_get_global_addr(wifiInterface, NET_ADDR_PREFERRED);
    }
    if ((address != NULL) && !net_ipv4_is_addr_unspecified(address))
    {
        if (net_addr_ntop(AF_INET, address, state.ipAddress, sizeof(state.ipAddress)) != NULL)
        {
            hasIp = true;
        }
        else
        {
            LOG_WRN("Unable to format the acquired IPv4 address for the OLED");
        }
    }
    if (!hasIp)
    {
        memcpy(state.ipAddress, "down", sizeof("down"));
    }
    state.mqttUp = hasIp && mqttReady && mqttConnected && mqttSubscribed && (sessionError == 0);
    state.power = lightState.power;
    state.brightness = lightState.brightness;
    state.mireds = lightState.colorTemp;
    result = Strip_statusDisplayUpdate(&state);
    if (result < 0)
    {
        LOG_ERR("OLED status update failed: %d; disabling the display", result);
        statusDisplayReady = false;
    }
}

static int statusLedInit(void)
{
    int result = 0; /**< GPIO initialization status. */

    if (!gpio_is_ready_dt(&statusLed))
    {
        LOG_ERR("Onboard status LED GPIO is not ready");
        return -ENODEV;
    }
    result = gpio_pin_configure_dt(&statusLed, GPIO_OUTPUT_INACTIVE);
    if (result < 0)
    {
        LOG_ERR("Onboard status LED initialization failed: %d", result);
    }
    return result;
}

static int statusLedUpdate(int64_t nowMs)
{
    const bool hasIp = networkReady(); /**< True only after a preferred, non-unspecified IPv4 address exists. */
    const int toggleMs = hasIp ? STRIP_STATUS_LED_HAS_IP_TOGGLE_MS : STRIP_STATUS_LED_NO_IP_TOGGLE_MS;
    int result = 0; /**< GPIO update status. */

    if (hasIp != statusLedHasIp)
    {
        statusLedHasIp = hasIp;
        nextStatusLedToggleMs = 0;
    }
    if (nowMs < nextStatusLedToggleMs)
    {
        return 0;
    }
    result = gpio_pin_set_dt(&statusLed, !statusLedOn);
    if (result < 0)
    {
        LOG_ERR("Onboard status LED update failed: %d", result);
        return result;
    }
    statusLedOn = !statusLedOn;
    nextStatusLedToggleMs = nowMs + toggleMs;
    return 0;
}

/* Association is not IP readiness: start DHCP only after success and discard stale leases on link loss. */
static void wifiEvent(struct net_mgmt_event_callback *callback, /**< Callback carrying the association result. */
                      uint64_t event, /**< Wi-Fi event identifier. */
                      struct net_if *iface) /**< Event source interface. */
{
    if (iface != wifiInterface)
    {
        return;
    }
    if (event == NET_EVENT_WIFI_CONNECT_RESULT)
    {
        const struct wifi_status *status = callback->info; /**< Association status supplied by the driver. */
        if ((status == NULL) || (status->status != 0))
        {
            atomic_clear(&wifiConnected);
            LOG_WRN("Wi-Fi association failed: %d", (status == NULL) ? -EIO : status->status);
            return;
        }
        atomic_set(&wifiConnected, 1);
        net_dhcpv4_start(iface);
        LOG_INF("Wi-Fi associated; waiting for DHCP");
    }
    else if (event == NET_EVENT_WIFI_DISCONNECT_RESULT)
    {
        atomic_clear(&wifiConnected);
        net_dhcpv4_stop(iface);
        LOG_WRN("Wi-Fi disconnected");
    }
}

/* SNTP runs independently so a failed time server cannot stall PWM commands or five-second flags. */
static void timeWorker(void *unused1, /**< Unused Zephyr thread argument. */
                       void *unused2, /**< Unused Zephyr thread argument. */
                       void *unused3) /**< Unused Zephyr thread argument. */
{
    (void)unused1;
    (void)unused2;
    (void)unused3;
    for (;;)
    {
        int delayMs = sntpRetryMs; /**< Next time-query delay. */
        if (networkReady())
        {
            struct sntp_time sample = { 0 }; /**< SNTP UTC response. */
            int result = sntp_simple(CONFIG_STRIP_SNTP_HOST, sntpTimeoutMs, &sample); /**< Time query status. */
            if ((result == 0) && (sample.seconds > 0))
            {
                k_mutex_lock(&clockMutex, K_FOREVER);
                utcAnchorSeconds = sample.seconds;
                utcAnchorUptimeMs = k_uptime_get();
                utcSynchronized = true;
                k_mutex_unlock(&clockMutex);
                delayMs = sntpRefreshMs;
                LOG_INF("UTC synchronized");
            }
            else
            {
                LOG_WRN("SNTP failed: %d; time_utc remains null until first synchronization",
                        (result == 0) ? -EINVAL : result);
            }
        }
        k_sleep(K_MSEC(delayMs));
    }
}

K_THREAD_DEFINE(timeThread, STRIP_TIME_STACK_SIZE, timeWorker, NULL, NULL, NULL, STRIP_TIME_THREAD_PRIORITY, 0,
                SYS_FOREVER_MS); /**< Started after network setup. */

/* Return a JSON timestamp literal, including quotes, or explicit null before time is available. */
static int timestampJson(char *destination, /**< JSON timestamp destination. */
                         size_t capacity) /**< Destination bytes including terminator. */
{
    time_t seconds = 0; /**< Current synchronized UTC seconds. */
    bool synchronized = false; /**< Snapshot of clock validity. */
    struct tm utc = { 0 }; /**< UTC calendar representation. */
    char iso[STRIP_TIME_CAPACITY]; /**< Unquoted ISO-8601 time string. */
    int length = 0; /**< Formatted JSON literal length. */

    k_mutex_lock(&clockMutex, K_FOREVER);
    synchronized = utcSynchronized;
    seconds = (time_t)(utcAnchorSeconds + (uint64_t)((k_uptime_get() - utcAnchorUptimeMs) / millisecondsPerSecond));
    k_mutex_unlock(&clockMutex);
    if (!synchronized)
    {
        length = snprintf(destination, capacity, "null");
    }
    else
    {
        if ((gmtime_r(&seconds, &utc) == NULL) ||
            (strftime(iso, sizeof(iso), "%Y-%m-%dT%H:%M:%SZ", &utc) != isoTimeBytes))
        {
            return -EINVAL;
        }
        length = snprintf(destination, capacity, "\"%s\"", iso);
    }
    return ((length < 0) || ((size_t)length >= capacity)) ? -ENOSPC : 0;
}

static struct mqtt_utf8 mqttText(const char *text) /**< NUL-terminated text whose lifetime spans the MQTT call. */
{
    struct mqtt_utf8 view = /**< Length-delimited MQTT UTF-8 view. */
        {
            .utf8 = (const uint8_t *)text,
            .size = (uint32_t)strlen(text),
        };
    return view;
}

static int publishText(const char *topic, /**< Retained publication topic. */
                       const char *payload) /**< NUL-terminated text or JSON payload. */
{
    struct mqtt_publish_param publication = { 0 }; /**< QoS 0 retained publication parameters. */

    publication.message.topic.topic = mqttText(topic);
    publication.message.topic.qos = MQTT_QOS_0_AT_MOST_ONCE;
    publication.message.payload.data = (uint8_t *)payload;
    publication.message.payload.len = strlen(payload);
    publication.retain_flag = 1;
    return mqtt_publish(&mqttClient, &publication);
}

/* Publish all four sample state representations after every accepted command, including repeated values. */
static int publishState(void)
{
    char number[STRIP_TIME_CAPACITY]; /**< Decimal brightness or mired text. */
    char timestamp[STRIP_TIME_CAPACITY]; /**< UTC JSON literal or explicit null. */
    char json[STRIP_STATE_CAPACITY]; /**< Complete retained sample state object. */
    const char *power = lightState.power ? "ON" : "OFF"; /**< Sample-compatible power spelling. */
    int result = timestampJson(timestamp, sizeof(timestamp)); /**< Publication preparation/status. */
    int length = 0; /**< Checked formatted output length. */

    if (result == 0)
    {
        result = publishText(STRIP_STATE_PREFIX "POWER", power);
    }
    length = snprintf(number, sizeof(number), "%u", lightState.brightness);
    if ((length < 0) || ((size_t)length >= sizeof(number)))
    {
        return -ENOSPC;
    }
    if (result == 0)
    {
        result = publishText(STRIP_STATE_PREFIX "brightness", number);
    }
    length = snprintf(number, sizeof(number), "%u", lightState.colorTemp);
    if ((length < 0) || ((size_t)length >= sizeof(number)))
    {
        return -ENOSPC;
    }
    if (result == 0)
    {
        result = publishText(STRIP_STATE_PREFIX "colorTemp", number);
    }
    length = snprintf(json, sizeof(json),
                      "{\"device\":\"" STRIP_DEVICE_NAME "\",\"state\":\"%s\",\"brightness\":%u,"
                      "\"color_temp\":%u,\"color_mode\":\"ct\",\"time_utc\":%s}",
                      power, lightState.brightness, lightState.colorTemp, timestamp);
    if ((length < 0) || ((size_t)length >= sizeof(json)))
    {
        return -ENOSPC;
    }
    if (result == 0)
    {
        result = publishText(STRIP_HA_STATE, json);
    }
    return result;
}

static int clearExpiredFlags(void)
{
    const int64_t nowMs = k_uptime_get(); /**< Monotonic manual flag time base. */

    for (size_t i = 0; i < Strip_fieldCount; ++i) /**< Manual field index. */
    {
        if ((manualDeadlines[i] != 0) && (nowMs >= manualDeadlines[i]))
        {
            int result = publishText(manualTopics[i], "OFF"); /**< Retained flag clear result. */
            if (result < 0)
            {
                return result;
            }
            manualDeadlines[i] = 0;
        }
    }
    return 0;
}

/* Consume a complete fragmented payload before reading the next MQTT packet or acknowledging QoS 1. */
static int readPayload(char *payload, /**< Receive storage sized for the announced payload. */
                       size_t length) /**< Exact bytes to consume from the MQTT stream. */
{
    size_t received = 0; /**< Bytes consumed so far. */
    const int64_t deadlineMs = k_uptime_get() + payloadTimeoutMs; /**< Bounded receive deadline. */

    while (received < length)
    {
        int result = mqtt_read_publish_payload(&mqttClient, payload + received, length - received); /**< Read status. */
        if (result > 0)
        {
            received += (size_t)result;
        }
        else if (result == 0)
        {
            return -ECONNRESET;
        }
        else if (result != -EAGAIN)
        {
            return result;
        }
        else
        {
            struct zsock_pollfd socket = /**< MQTT socket waiting for the remainder of the command. */
                {
                    .fd = mqttClient.transport.tcp.sock,
                    .events = ZSOCK_POLLIN,
                };
            if (k_uptime_get() >= deadlineMs)
            {
                return -ETIMEDOUT;
            }
            result = zsock_poll(&socket, 1, pollMs);
            if (result < 0)
            {
                return -errno;
            }
            if (socket.revents & (ZSOCK_POLLERR | ZSOCK_POLLHUP | ZSOCK_POLLNVAL))
            {
                return -ECONNRESET;
            }
        }
    }
    payload[length] = '\0';
    return 0;
}

static void receiveCommand(const struct mqtt_publish_param *publication) /**< Incoming topic, QoS and payload length. */
{
    char topic[STRIP_TOPIC_CAPACITY]; /**< Copied topic, protected from MQTT RX buffer reuse. */
    char payload[STRIP_COMMAND_CAPACITY + 1]; /**< Complete bounded command and NUL terminator. */
    Strip_command_t command = { 0 }; /**< Fully validated candidate state and manual fields. */
    int result = 0; /**< Command validation/hardware/publication status. */

    if ((publication->message.topic.topic.size >= sizeof(topic)) ||
        (publication->message.payload.len > STRIP_COMMAND_CAPACITY) ||
        (publication->message.topic.qos > MQTT_QOS_1_AT_LEAST_ONCE))
    {
        LOG_WRN("Oversized topic/payload or unsupported QoS; closing session without applying command");
        sessionError = -EMSGSIZE;
        return;
    }
    memcpy(topic, publication->message.topic.topic.utf8, publication->message.topic.topic.size);
    topic[publication->message.topic.topic.size] = '\0';
    sessionError = readPayload(payload, publication->message.payload.len);
    if (sessionError < 0)
    {
        return;
    }
    if (publication->retain_flag)
    {
        LOG_WRN("Retained command replay on %s; do not retain command topics", topic);
    }
    result = Strip_parseCommand(topic, payload, publication->message.payload.len, &lightState, &command);
    if (result < 0)
    {
        LOG_WRN("Rejected invalid/unsupported command on %s: %d", topic, result);
    }
    else
    {
        result = Strip_hardwareApply(&command.state);
        if (result < 0)
        {
            lightState.power = false;
            sessionError = result;
            return;
        }
        lightState = command.state;
        for (size_t i = 0; i < Strip_fieldCount; ++i) /**< Independent manual field timer index. */
        {
            if (command.touched[i])
            {
                manualDeadlines[i] = k_uptime_get() + STRIP_MANUAL_CLEAR_MS;
                result = publishText(manualTopics[i], "ON");
                if (result < 0)
                {
                    sessionError = result;
                    return;
                }
            }
        }
        sessionError = publishState();
        if (sessionError < 0)
        {
            return;
        }
    }
    if (publication->message.topic.qos == MQTT_QOS_1_AT_LEAST_ONCE)
    {
        struct mqtt_puback_param ack = /**< Acknowledge valid or rejected input after complete consumption. */
            {
                .message_id = publication->message_id,
            };
        sessionError = mqtt_publish_qos1_ack(&mqttClient, &ack);
    }
}

static void mqttEvent(struct mqtt_client *client, /**< MQTT callback source. */
                      const struct mqtt_evt *event) /**< Decoded broker event. */
{
    (void)client;
    if (event->result != 0)
    {
        sessionError = (event->result < 0) ? event->result : -ECONNREFUSED;
        mqttReady = false;
        return;
    }
    switch (event->type)
    {
    case MQTT_EVT_CONNACK:
        if (event->param.connack.return_code == MQTT_CONNECTION_ACCEPTED)
        {
            mqttConnected = true;
        }
        else
        {
            sessionError = -ECONNREFUSED;
        }
        break;
    case MQTT_EVT_SUBACK:
        if ((event->param.suback.message_id != STRIP_SUBSCRIPTION_ID) ||
            (event->param.suback.return_codes.len != ARRAY_SIZE(commandTopics)))
        {
            sessionError = -EACCES;
            break;
        }
        for (size_t i = 0; i < ARRAY_SIZE(commandTopics); ++i) /**< Subscription return-code index. */
        {
            if (event->param.suback.return_codes.data[i] > MQTT_SUBACK_SUCCESS_QoS_1)
            {
                sessionError = -EACCES;
                break;
            }
        }
        mqttSubscribed = sessionError == 0;
        break;
    case MQTT_EVT_PUBLISH:
        receiveCommand(&event->param.publish);
        break;
    case MQTT_EVT_DISCONNECT:
        mqttConnected = false;
        mqttReady = false;
        sessionError = -ECONNRESET;
        break;
    default:
        break;
    }
}

static int serviceMqttCore(void)
{
    struct zsock_pollfd socket = /**< MQTT socket readiness and error flags. */
        {
            .fd = mqttClient.transport.tcp.sock,
            .events = ZSOCK_POLLIN,
        };
    int result = 0; /**< Poll, packet processing or keepalive result. */

    if (!networkReady())
    {
        return -ENETDOWN;
    }
    result = zsock_poll(&socket, 1, pollMs);
    if (result < 0)
    {
        return -errno;
    }
    if (socket.revents & (ZSOCK_POLLERR | ZSOCK_POLLHUP | ZSOCK_POLLNVAL))
    {
        return -ECONNRESET;
    }
    if (socket.revents & ZSOCK_POLLIN)
    {
        result = mqtt_input(&mqttClient);
        if ((result < 0) && (result != -EAGAIN))
        {
            return result;
        }
    }
    if (sessionError < 0)
    {
        return sessionError;
    }
    if (mqttConnected)
    {
        if (mqttClient.unacked_ping == 0)
        {
            pingDeadlineMs = 0;
        }
        if ((pingDeadlineMs != 0) && (k_uptime_get() >= pingDeadlineMs))
        {
            return -ETIMEDOUT;
        }
        result = mqtt_live(&mqttClient);
        if ((result < 0) && (result != -EAGAIN))
        {
            return result;
        }
        if ((mqttClient.unacked_ping > 0) && (pingDeadlineMs == 0))
        {
            pingDeadlineMs = k_uptime_get() + handshakeMs;
        }
    }
    return clearExpiredFlags();
}

static int serviceMqtt(void)
{
    int result = serviceMqttCore(); /**< MQTT progress or failure status. */

    if (result < 0)
    {
        mqttReady = false;
        mqttConnected = false;
        mqttSubscribed = false;
    }
    updateStatusDisplay();
    return result;
}

static int waitFor(const bool *ready) /**< Connection or subscription flag set by MQTT callbacks. */
{
    const int64_t deadlineMs = k_uptime_get() + handshakeMs; /**< Handshake timeout. */

    while (!*ready)
    {
        int result = serviceMqtt(); /**< Network progress or error. */
        if (result < 0)
        {
            return result;
        }
        if (k_uptime_get() >= deadlineMs)
        {
            return -ETIMEDOUT;
        }
    }
    return 0;
}

static int resolveBroker(void)
{
    struct zsock_addrinfo hints = /**< Request an IPv4 TCP broker address. */
        {
            .ai_family = AF_INET,
            .ai_socktype = SOCK_STREAM,
        };
    struct zsock_addrinfo *addresses = NULL; /**< Resolver-owned address list. */
    int result = zsock_getaddrinfo(CONFIG_STRIP_MQTT_HOST, NULL, &hints, &addresses); /**< DNS status. */

    if (result != 0)
    {
        LOG_WRN("MQTT DNS lookup failed: %d", result);
        return -EHOSTUNREACH;
    }
    if ((addresses == NULL) || (addresses->ai_addrlen != sizeof(brokerAddress)))
    {
        if (addresses != NULL)
        {
            zsock_freeaddrinfo(addresses);
        }
        return -EADDRNOTAVAIL;
    }
    memcpy(&brokerAddress, addresses->ai_addr, sizeof(brokerAddress));
    brokerAddress.sin_port = htons(CONFIG_STRIP_MQTT_PORT);
    zsock_freeaddrinfo(addresses);
    return 0;
}

/* A reconnect starts OFF, preserving brightness and temperature like the virtual device. */
static int mqttSession(void)
{
    struct mqtt_utf8 username = mqttText(CONFIG_STRIP_MQTT_USERNAME); /**< Optional broker username. */
    struct mqtt_utf8 password = mqttText(CONFIG_STRIP_MQTT_PASSWORD); /**< Optional broker password. */
    struct mqtt_topic topics[ARRAY_SIZE(commandTopics)] = { 0 }; /**< Root-exact wildcard subscriptions at QoS 1. */
    struct mqtt_subscription_list subscriptions = { 0 }; /**< Single acknowledged subscription request. */
    int result = 0; /**< Session initialization/progress status. */

    mqttReady = false;
    mqttConnected = false;
    mqttSubscribed = false;
    sessionError = 0;
    pingDeadlineMs = 0;
    result = resolveBroker();
    if (result < 0)
    {
        return result;
    }
    mqtt_client_init(&mqttClient);
    mqttClient.broker = &brokerAddress;
    mqttClient.evt_cb = mqttEvent;
    mqttClient.client_id = mqttText(STRIP_DEVICE_NAME);
    mqttClient.protocol_version = MQTT_VERSION_3_1_1;
    mqttClient.transport.type = MQTT_TRANSPORT_NON_SECURE;
    mqttClient.rx_buf = mqttRx;
    mqttClient.rx_buf_size = sizeof(mqttRx);
    mqttClient.tx_buf = mqttTx;
    mqttClient.tx_buf_size = sizeof(mqttTx);
    mqttClient.keepalive = CONFIG_MQTT_KEEPALIVE;
    mqttClient.clean_session = 1;
    if (username.size > 0)
    {
        mqttClient.user_name = &username;
        mqttClient.password = &password;
    }
    result = mqtt_connect(&mqttClient);
    if (result < 0)
    {
        return result;
    }
    result = waitFor(&mqttConnected);
    for (size_t i = 0; i < ARRAY_SIZE(commandTopics); ++i) /**< Subscription initialization index. */
    {
        topics[i].topic = mqttText(commandTopics[i]);
        topics[i].qos = MQTT_QOS_1_AT_LEAST_ONCE;
    }
    subscriptions.list = topics;
    subscriptions.list_count = ARRAY_SIZE(topics);
    subscriptions.message_id = STRIP_SUBSCRIPTION_ID;
    if (result == 0)
    {
        result = mqtt_subscribe(&mqttClient, &subscriptions);
    }
    if (result == 0)
    {
        result = waitFor(&mqttSubscribed);
    }
    if (result == 0)
    {
        /* Retained commands may arrive during subscribe; enforce the sample's OFF reconnect baseline. */
        lightState.power = false;
        result = Strip_hardwareApply(&lightState);
    }
    if (result == 0)
    {
        result = publishText(STRIP_HA_DISCOVERY, discoveryPayload);
    }
    if (result == 0)
    {
        result = publishState();
    }
    for (size_t i = 0; (result == 0) && (i < Strip_fieldCount); ++i) /**< Reconnect manual flag reset index. */
    {
        result = publishText(manualTopics[i], "OFF");
        manualDeadlines[i] = 0;
    }
    if (result == 0)
    {
        mqttReady = true;
        LOG_INF("MQTT ready for " STRIP_DEVICE_NAME);
    }
    while (result == 0)
    {
        result = serviceMqtt();
    }
    mqttReady = false;
    mqttConnected = false;
    mqttSubscribed = false;
    int aborted = mqtt_abort(&mqttClient); /**< Release socket after any handshake or session failure. */
    if ((aborted < 0) && (aborted != -ENOTCONN))
    {
        LOG_WRN("MQTT cleanup failed: %d", aborted);
    }
    return result;
}

static bool validConfiguration(void)
{
    const size_t ssidLength = strlen(CONFIG_STRIP_WIFI_SSID); /**< Configured SSID bytes. */
    const size_t passwordLength = strlen(CONFIG_STRIP_WIFI_PASSWORD); /**< Configured Wi-Fi passphrase bytes. */

    if ((ssidLength == 0) || (ssidLength > (size_t)ssidMaxBytes) ||
        ((passwordLength != 0) &&
         ((passwordLength < (size_t)passwordMinBytes) || (passwordLength > (size_t)passwordMaxBytes))) ||
        (strlen(CONFIG_STRIP_MQTT_HOST) == 0) || (strlen(CONFIG_STRIP_SNTP_HOST) == 0) ||
        ((strlen(CONFIG_STRIP_MQTT_USERNAME) == 0) && (strlen(CONFIG_STRIP_MQTT_PASSWORD) != 0)))
    {
        LOG_ERR("Missing/invalid configuration; copy local.conf.example to local.conf and configure it");
        return false;
    }
    return true;
}

static void requestWifi(void)
{
    struct wifi_connect_req_params request = { 0 }; /**< Station association configuration. */
    int result = 0; /**< Driver request status. */

    request.ssid = (const uint8_t *)CONFIG_STRIP_WIFI_SSID;
    request.ssid_length = strlen(CONFIG_STRIP_WIFI_SSID);
    request.psk = (const uint8_t *)CONFIG_STRIP_WIFI_PASSWORD;
    request.psk_length = strlen(CONFIG_STRIP_WIFI_PASSWORD);
    request.channel = WIFI_CHANNEL_ANY;
    request.band = WIFI_FREQ_BAND_2_4_GHZ;
    request.security = (request.psk_length == 0) ? WIFI_SECURITY_TYPE_NONE : WIFI_SECURITY_TYPE_PSK;
    request.mfp = WIFI_MFP_OPTIONAL;
    request.timeout = wifiTimeoutSeconds;
    result = net_mgmt(NET_REQUEST_WIFI_CONNECT, wifiInterface, &request, sizeof(request));
    if ((result < 0) && (result != -EALREADY))
    {
        LOG_WRN("Wi-Fi request failed: %d", result);
    }
}

int main(void)
{
    int result = Strip_hardwareInit(); /**< Hardware initialization and later network-session result. */
    int64_t nextWifiMs = 0; /**< Next association attempt time. */
    int64_t nextMqttMs = 0; /**< Next broker connection attempt time. */

    if (result < 0)
    {
        LOG_ERR("Cannot initialize safe MOSFET outputs: %d", result);
        return result;
    }
    result = statusLedInit();
    if (result < 0)
    {
        return result;
    }
    if (!validConfiguration())
    {
        return -EINVAL;
    }
    wifiInterface = net_if_get_wifi_sta();
    if (wifiInterface == NULL)
    {
        LOG_ERR("No Wi-Fi station interface");
        return -ENODEV;
    }
    net_mgmt_init_event_callback(&wifiCallback, wifiEvent,
                                 NET_EVENT_WIFI_CONNECT_RESULT | NET_EVENT_WIFI_DISCONNECT_RESULT);
    net_mgmt_add_event_callback(&wifiCallback);
    result = Strip_statusDisplayInit();
    if (result < 0)
    {
        LOG_WRN("OLED status display unavailable: %d; continuing without it", result);
    }
    else
    {
        statusDisplayReady = true;
    }
    k_thread_start(timeThread);
    for (;;)
    {
        const int64_t nowMs = k_uptime_get(); /**< Current reconnect time base. */
        updateStatusDisplay();
        result = statusLedUpdate(nowMs);
        if (result < 0)
        {
            return result;
        }
        if ((atomic_get(&wifiConnected) == 0) && (nowMs >= nextWifiMs))
        {
            requestWifi();
            nextWifiMs = k_uptime_get() + retryMs;
        }
        if (networkReady() && (nowMs >= nextMqttMs))
        {
            result = mqttSession();
            LOG_WRN("MQTT session ended: %d; turning strip off and retrying", result);
            lightState.power = false;
            result = Strip_hardwareApply(&lightState);
            if (result < 0)
            {
                LOG_ERR("PWM fault latched; networking stopped until restart");
                return result;
            }
            memset(manualDeadlines, 0, sizeof(manualDeadlines));
            nextMqttMs = k_uptime_get() + retryMs;
        }
        k_sleep(K_MSEC(pollMs));
    }
}
