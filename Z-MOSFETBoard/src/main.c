#include "strip_control.h"
#include "strip_hardware.h"
#include "status_display.h"
#include "status_led.h"
#include "strip_web.h"
#include "topic_storage.h"

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/net/net_if.h>
#include <zephyr/net/dhcpv4.h>
#include <zephyr/net/mqtt.h>
#include <zephyr/net/net_event.h>
#include <zephyr/net/sntp.h>
#include <zephyr/net/socket.h>
#include <zephyr/net/wifi_mgmt.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/reboot.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

LOG_MODULE_REGISTER(cct_led_strip, LOG_LEVEL_INF);

#define STRIP_MQTT_BUFFER_SIZE 1024 /* MQTT packet buffer capacity, including protocol overhead. */
#define STRIP_STATE_CAPACITY 384 /* Maximum retained state JSON size. */
#define STRIP_TIME_CAPACITY 32 /* Quoted ISO-8601 timestamp capacity. */
#define STRIP_TIME_STACK_SIZE 4096 /* Stack size for the SNTP worker. */
#define STRIP_TIME_THREAD_PRIORITY 8 /* SNTP worker priority. */
#define STRIP_SUBSCRIPTION_ID 1 /* MQTT command subscription packet ID. */
#define STRIP_REBOOT_DELAY_SECONDS 1 /* Delay before rebooting after startup errors. */

static const int wifiRetryMs = 1000; /**< Wi-Fi state check and association retry interval. */
static const int mqttRetryMs = 1000; /**< Delay before retrying a failed MQTT session. */
static const int retryMs = 5000; /**< Retry interval for MQTT topics and OLED initialization. */
static const int pollMs = 50; /**< Maximum wait between healthy MQTT service iterations. */
static const int handshakeMs = 10000; /**< MQTT connection, subscription, and ping timeout. */
static const int payloadTimeoutMs = 1000; /**< Maximum wait for a complete command payload. */
static const int wifiTimeoutSeconds = 10; /**< Wi-Fi association request timeout. */
static const int wifiRecoveryMs = 15000; /**< Wi-Fi association/DHCP recovery deadline. */
static const int ssidMaxBytes = 32; /**< Maximum supported Wi-Fi SSID length. */
static const int passwordMinBytes = 8; /**< Minimum WPA2 passphrase length. */
static const int passwordMaxBytes = 63; /**< Maximum WPA2 passphrase length. */
static const int sntpTimeoutMs = 1000; /**< Timeout for an individual SNTP query. */
static const int sntpRetryMs = 10000; /**< Delay after a failed SNTP query. */
static const int sntpRefreshMs = 3600000; /**< Delay between successful SNTP refreshes. */
static const int millisecondsPerSecond = 1000; /**< Seconds-to-milliseconds conversion factor. */
static const size_t isoTimeBytes = 20; /**< Length of YYYY-MM-DDTHH:MM:SSZ. */

static struct net_if *wifiInterface; /**< Wi-Fi station interface used for DHCP and address queries. */
static struct net_mgmt_event_callback wifiCallback; /**< Registered Wi-Fi link-event callback. */
static atomic_t wifiConnected; /**< Wi-Fi association state shared with callbacks and SNTP. */
static int64_t wifiRecoveryDeadlineMs; /**< Main-loop deadline for recovering stalled Wi-Fi/DHCP. */
static struct mqtt_client mqttClient; /**< MQTT client state owned by the main thread. */
static struct sockaddr_in brokerAddress; /**< Resolved MQTT broker IPv4 address and port. */
static bool brokerResolved; /**< True when brokerAddress contains a successful DNS result. */
static Strip_topics_t stripTopics; /**< MQTT topics built from the loaded topic root. */
static bool topicInitFailed; /**< True when topic loading/building needs another attempt. */
static char configuredTopicRoot[STRIP_TOPIC_ROOT_CAPACITY]; /**< Persisted topic root for web status. */
static bool configuredTopicRootAvailable; /**< True when configuredTopicRoot holds a loaded value. */
static char discoveryPayload[1024]; /**< Cached Home Assistant discovery payload. */
static uint8_t mqttRx[STRIP_MQTT_BUFFER_SIZE]; /**< MQTT packet receive storage. */
static uint8_t mqttTx[STRIP_MQTT_BUFFER_SIZE]; /**< MQTT packet transmit storage. */
static bool mqttConnected; /**< True when the broker accepts the current connection. */
static bool mqttSubscribed; /**< True when all command subscriptions are accepted. */
static bool mqttReady; /**< True when MQTT setup is complete and application traffic can proceed. */
static bool statusDisplayReady; /**< True when the OLED is initialized and usable. */
static int64_t nextStatusDisplayInitMs; /**< Main-loop time for the next OLED initialization retry. */
static int sessionError; /**< Latest MQTT callback/session error consumed by the main loop. */
static int64_t pingDeadlineMs; /**< Outstanding MQTT ping deadline, or zero when none. */
static Strip_state_t lightState; /**< Accepted light target; PWM may still be fading to it. */
static int64_t manualDeadlines[Strip_fieldCount]; /**< Expiration time per manual MQTT flag; zero if inactive. */

K_MUTEX_DEFINE(clockMutex); /**< Protects the synchronized UTC anchor shared with the SNTP worker. */
static uint64_t utcAnchorSeconds; /**< UTC seconds from the most recent successful SNTP query. */
static int64_t utcAnchorUptimeMs; /**< Monotonic uptime corresponding to utcAnchorSeconds. */
static bool utcSynchronized; /**< True after a real synchronized UTC value is available. */
static int ntpResult; /**< Latest SNTP status shown in web status. */
static int timestampJson(char *destination, size_t capacity); /**< Formats synchronized UTC as JSON. */

/** Returns whether Wi-Fi is associated and has a usable preferred IPv4 address. */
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

/** Initializes the OLED and schedules another attempt if it is unavailable. */
static void initStatusDisplay(void)
{
    int result = Strip_statusDisplayInit();

    if (result < 0)
    {
        statusDisplayReady = false;
        nextStatusDisplayInitMs = k_uptime_get() + retryMs;
        LOG_WRN("OLED status display initialization failed: %d; retrying", result);
    }
    else
    {
        statusDisplayReady = true;
        LOG_INF("OLED status display initialized");
    }
}

/** Refreshes OLED network and light status, retrying initialization when needed. */
static void updateStatusDisplay(void)
{
    const struct in_addr *address = NULL; /**< Preferred leased IPv4 address. */
    Strip_display_state_t state = { 0 }; /**< Snapshot rendered only when its values change or the refresh expires. */
    int result = 0; /**< OLED framebuffer update status. */
    bool hasIp = false; /**< A preferred, non-unspecified IPv4 address is available. */

    if (!statusDisplayReady)
    {
        if (k_uptime_get() < nextStatusDisplayInitMs)
        {
            return;
        }
        initStatusDisplay();
        if (!statusDisplayReady)
        {
            return;
        }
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
        LOG_ERR("OLED status update failed: %d; retrying initialization", result);
        statusDisplayReady = false;
        nextStatusDisplayInitMs = k_uptime_get() + retryMs;
    }
}

/** Tracks Wi-Fi link events and starts or stops DHCP to match association state. */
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
            /* A rejected duplicate request does not mean an existing link was lost. */
            LOG_WRN("Wi-Fi association failed: %d (%s)", (status == NULL) ? -EIO : status->status,
                    (status == NULL) ? "missing status" : wifi_conn_status_txt(status->conn_status));
            return;
        }
        atomic_set(&wifiConnected, 1);
        net_dhcpv4_start(iface);
        LOG_INF("Wi-Fi associated; waiting for DHCP");
    }
    else if (event == NET_EVENT_WIFI_DISCONNECT_RESULT)
    {
        const struct wifi_status *status = callback->info;
        atomic_clear(&wifiConnected);
        net_dhcpv4_stop(iface);
        LOG_WRN("Wi-Fi disconnected: %d", (status == NULL) ? -EIO : status->status);
    }
}

/** Synchronizes wall time independently so SNTP delays cannot block control work. */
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
                ntpResult = 1;
                k_mutex_unlock(&clockMutex);
                delayMs = sntpRefreshMs;
                LOG_INF("UTC synchronized");
            }
            else
            {
                k_mutex_lock(&clockMutex, K_FOREVER);
                ntpResult = 2;
                k_mutex_unlock(&clockMutex);
                LOG_WRN("SNTP failed: %d; time_utc remains null until first synchronization",
                        (result == 0) ? -EINVAL : result);
            }
        }
        k_sleep(K_MSEC(delayMs));
    }
}

/** Loads the persisted topic root and prepares MQTT topics and discovery JSON. */
static int initTopics(void)
{
    char root[STRIP_TOPIC_ROOT_CAPACITY];
    int result = Strip_topicStorageInit(root);
    if (result < 0)
    {
        LOG_ERR("Cannot load MQTT topic from flash: %d", result);
        return result;
    }
    memcpy(configuredTopicRoot, root, strlen(root) + 1);
    configuredTopicRootAvailable = true;
    result = Strip_buildTopics(&stripTopics, root);
    if (result < 0)
    {
        return result;
    }
    int length = snprintf(discoveryPayload, sizeof(discoveryPayload),
                          "{\"name\":\"" STRIP_DEVICE_NAME "\","
                          "\"unique_id\":\"esp32_" STRIP_DEVICE_NAME "_01\",\"schema\":\"json\","
                          "\"command_topic\":\"%s\",\"state_topic\":\"%s\","
                          "\"brightness\":true,\"brightness_scale\":%u,"
                          "\"color_temp\":true,\"min_mireds\":%u,\"max_mireds\":%u,"
                          "\"supported_color_modes\":[\"color_temp\"],"
                          "\"device\":{\"identifiers\":[\"" STRIP_DEVICE_NAME "_id\"],"
                          "\"name\":\"" STRIP_DEVICE_NAME "\",\"model\":\"ESP32 MOS X4 CCT\","
                          "\"manufacturer\":\"Custom\"}}",
                          stripTopics.commands[STRIP_COMMAND_TOPIC_COUNT - 1], stripTopics.haState,
                          STRIP_BRIGHTNESS_MAX, STRIP_COLOR_TEMP_MIN, STRIP_COLOR_TEMP_MAX);
    return (length < 0 || (size_t)length >= sizeof(discoveryPayload)) ? -ENOSPC : 0;
}

/** Publishes a current snapshot of network, MQTT, light, and time status to the web UI. */
static void updateWebStatus(void)
{
    Strip_web_status_t status = { 0 };
    const struct in_addr *address = NULL;
    struct in_addr mask = { 0 };
    struct in_addr gateway = { 0 };
    int result;
    memcpy(status.ip, "Unavailable", sizeof("Unavailable"));
    memcpy(status.mask, "Unavailable", sizeof("Unavailable"));
    memcpy(status.gateway, "Unavailable", sizeof("Unavailable"));
    memcpy(status.broker, "Unavailable", sizeof("Unavailable"));
    if (networkReady())
    {
        address = net_if_ipv4_get_global_addr(wifiInterface, NET_ADDR_PREFERRED);
        if (address != NULL)
        {
            mask = net_if_ipv4_get_netmask_by_addr(wifiInterface, address);
            gateway = net_if_ipv4_get_gw(wifiInterface);
            if (net_addr_ntop(AF_INET, address, status.ip, sizeof(status.ip)) == NULL ||
                (!net_ipv4_is_addr_unspecified(&mask) &&
                 net_addr_ntop(AF_INET, &mask, status.mask, sizeof(status.mask)) == NULL) ||
                (!net_ipv4_is_addr_unspecified(&gateway) &&
                 net_addr_ntop(AF_INET, &gateway, status.gateway, sizeof(status.gateway)) == NULL))
            {
                LOG_WRN("Unable to format network addresses for web status");
            }
        }
    }
    if (brokerResolved && net_addr_ntop(AF_INET, &brokerAddress.sin_addr, status.broker, sizeof(status.broker)) == NULL)
    {
        LOG_WRN("Unable to format broker address for web status");
    }
    memcpy(status.root, stripTopics.root, sizeof(status.root));
    memcpy(status.configuredRoot, configuredTopicRoot, sizeof(status.configuredRoot));
    status.configuredRootAvailable = configuredTopicRootAvailable;
    status.port = CONFIG_STRIP_MQTT_PORT;
    status.mqttUp = networkReady() && mqttReady && mqttConnected && mqttSubscribed && sessionError == 0;
    status.light = lightState;
    result = timestampJson(status.utcJson, sizeof(status.utcJson));
    if (result < 0)
    {
        LOG_ERR("Cannot format UTC for web status: %d", result);
        memcpy(status.utcJson, "null", sizeof("null"));
    }
    k_mutex_lock(&clockMutex, K_FOREVER);
    status.ntpResult = ntpResult;
    k_mutex_unlock(&clockMutex);
    Strip_webSetStatus(&status);
}

K_THREAD_DEFINE(timeThread, STRIP_TIME_STACK_SIZE, timeWorker, NULL, NULL, NULL, STRIP_TIME_THREAD_PRIORITY, 0,
                SYS_FOREVER_MS); /**< SNTP worker thread, started by main after network setup. */

/** Formats synchronized UTC as a quoted JSON timestamp, or null until synchronized. */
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

/** Creates an MQTT UTF-8 view over text that remains valid for the MQTT call. */
static struct mqtt_utf8 mqttText(const char *text)
{
    struct mqtt_utf8 view = /**< Length-delimited MQTT UTF-8 view. */
        {
            .utf8 = (const uint8_t *)text,
            .size = (uint32_t)strlen(text),
        };
    return view;
}

/** Publishes a retained QoS 0 text or JSON value to an MQTT topic. */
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

/** Publishes the accepted light state and related retained MQTT state topics. */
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
        result = publishText(stripTopics.power, power);
    }
    length = snprintf(number, sizeof(number), "%u", lightState.brightness);
    if ((length < 0) || ((size_t)length >= sizeof(number)))
    {
        return -ENOSPC;
    }
    if (result == 0)
    {
        result = publishText(stripTopics.brightness, number);
    }
    length = snprintf(number, sizeof(number), "%u", lightState.colorTemp);
    if ((length < 0) || ((size_t)length >= sizeof(number)))
    {
        return -ENOSPC;
    }
    if (result == 0)
    {
        result = publishText(stripTopics.colorTemp, number);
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
        result = publishText(stripTopics.haState, json);
    }
    if (result == 0)
    {
        result = Strip_formatTasmotaState(&lightState, json, sizeof(json));
    }
    if (result == 0)
    {
        result = publishText(stripTopics.result, json);
    }
    if (result == 0)
    {
        result = publishText(stripTopics.telemetry, json);
    }
    return result;
}

/** Publishes OFF for manual flags whose five-second hold period has expired. */
static int clearExpiredFlags(void)
{
    const int64_t nowMs = k_uptime_get(); /**< Monotonic manual flag time base. */

    for (size_t i = 0; i < Strip_fieldCount; ++i) /**< Manual field index. */
    {
        if ((manualDeadlines[i] != 0) && (nowMs >= manualDeadlines[i]))
        {
            int result = publishText(stripTopics.manual[i], "OFF"); /**< Retained flag clear result. */
            if (result < 0)
            {
                return result;
            }
            manualDeadlines[i] = 0;
        }
    }
    return 0;
}

/** Applies queued web light commands and publishes their MQTT state changes. */
static int processWebCommands(void)
{
    Strip_web_command_t command;
    while (Strip_webTakeCommand(&command))
    {
        Strip_state_t previous = lightState;
        int result = Strip_hardwareApply(&command.state);
        if (result == 0)
        {
            lightState = command.state;
            if (mqttReady)
            {
                bool changed[Strip_fieldCount] = {
                    previous.power != lightState.power,
                    previous.brightness != lightState.brightness,
                    previous.colorTemp != lightState.colorTemp,
                };
                for (size_t i = 0; i < Strip_fieldCount && result == 0; ++i)
                {
                    if (changed[i])
                    {
                        manualDeadlines[i] = k_uptime_get() + STRIP_MANUAL_CLEAR_MS;
                        result = publishText(stripTopics.manual[i], "ON");
                    }
                }
                if (result == 0)
                {
                    result = publishState();
                }
            }
        }
        updateWebStatus();
        Strip_webCompleteCommand(command.id, result);
        if (result < 0)
        {
            LOG_ERR("Web light command failed: %d", result);
            return result;
        }
    }
    return 0;
}

/** Reads the full fragmented MQTT payload before processing another packet. */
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

/** Validates and applies one MQTT command, then acknowledges QoS 1 input. */
static void receiveCommand(const struct mqtt_publish_param *publication)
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
    const char *canonical = Strip_canonicalCommand(&stripTopics, topic);
    result = canonical == NULL ? -EINVAL :
             Strip_parseCommand(canonical, payload, publication->message.payload.len, &lightState, &command);
    if (result < 0)
    {
        LOG_WRN("Rejected invalid/unsupported command on %s: %d", topic, result);
    }
    else if (command.stateRequest)
    {
        sessionError = publishState();
        if (sessionError < 0)
        {
            return;
        }
    }
    else
    {
        result = Strip_hardwareTransition(&command.state, command.transitionMs, k_uptime_get());
        if (result < 0)
        {
            sessionError = result;
            return;
        }
        lightState = command.state;
        for (size_t i = 0; i < Strip_fieldCount; ++i) /**< Independent manual field timer index. */
        {
            if (command.touched[i])
            {
                manualDeadlines[i] = k_uptime_get() + STRIP_MANUAL_CLEAR_MS;
                result = publishText(stripTopics.manual[i], "ON");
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

/** Updates session state and dispatches incoming events from the MQTT client. */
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
            (event->param.suback.return_codes.len != STRIP_COMMAND_TOPIC_COUNT))
        {
            sessionError = -EACCES;
            break;
        }
        for (size_t i = 0; i < STRIP_COMMAND_TOPIC_COUNT; ++i) /**< Subscription return-code index. */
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

/** Polls the MQTT socket, processes packets, and services keepalive and timers. */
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
    Strip_hardwareUpdate(k_uptime_get());
    return clearExpiredFlags();
}

/** Services MQTT and web commands, then refreshes status snapshots. */
static int serviceMqtt(void)
{
    int result = serviceMqttCore(); /**< MQTT progress or failure status. */

    if (result == 0 && mqttReady)
    {
        result = processWebCommands();
    }
    if (result < 0)
    {
        mqttReady = false;
        mqttConnected = false;
        mqttSubscribed = false;
    }
    updateStatusDisplay();
    updateWebStatus();
    return result;
}

/** Services MQTT until a callback sets ready or the handshake times out. */
static int waitFor(const bool *ready)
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

/** Resolves the configured MQTT host to the broker's IPv4 address. */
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
    brokerResolved = true;
    zsock_freeaddrinfo(addresses);
    return 0;
}

/** Connects, subscribes, publishes initial state, and services one MQTT session. */
static int mqttSession(void)
{
    struct mqtt_utf8 username = mqttText(CONFIG_STRIP_MQTT_USERNAME); /**< Optional broker username. */
    struct mqtt_utf8 password = mqttText(CONFIG_STRIP_MQTT_PASSWORD); /**< Optional broker password. */
    struct mqtt_topic topics[STRIP_COMMAND_TOPIC_COUNT] = { 0 }; /**< Root-exact subscriptions at QoS 1. */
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
        LOG_WRN("MQTT TCP/CONNECT failed: %d", result);
        return result;
    }
    result = waitFor(&mqttConnected);
    if (result < 0)
    {
        LOG_WRN("MQTT CONNACK failed: %d", result);
    }
    for (size_t i = 0; i < STRIP_COMMAND_TOPIC_COUNT; ++i) /**< Subscription initialization index. */
    {
        topics[i].topic = mqttText(stripTopics.commands[i]);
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
        result = publishText(stripTopics.discovery, discoveryPayload);
    }
    if (result == 0)
    {
        result = publishState();
    }
    for (size_t i = 0; (result == 0) && (i < Strip_fieldCount); ++i) /**< Reconnect manual flag reset index. */
    {
        result = publishText(stripTopics.manual[i], "OFF");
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

/** Checks required Wi-Fi, MQTT, SNTP, and credential settings before startup. */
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

/** Requests Wi-Fi association or recovers a stalled association/DHCP attempt. */
static void requestWifi(int64_t nowMs)
{
    struct wifi_connect_req_params request = { 0 }; /**< Station association configuration. */
    struct wifi_iface_status status = { 0 };
    int result = 0; /**< Driver request status. */

    result = net_mgmt(NET_REQUEST_WIFI_IFACE_STATUS, wifiInterface, &status, sizeof(status));
    if (result < 0)
    {
        LOG_WRN("Cannot query Wi-Fi state: %d", result);
        return;
    }
    if (wifiRecoveryDeadlineMs == 0)
    {
        wifiRecoveryDeadlineMs = nowMs + wifiRecoveryMs;
    }
    if (nowMs >= wifiRecoveryDeadlineMs)
    {
        LOG_WRN("Wi-Fi/DHCP stalled for %d ms (state %s); disconnecting before retry",
                wifiRecoveryMs, wifi_state_txt(status.state));
        result = net_mgmt(NET_REQUEST_WIFI_DISCONNECT, wifiInterface, NULL, 0);
        if (result < 0)
        {
            LOG_WRN("Wi-Fi recovery disconnect failed: %d", result);
        }
        else
        {
            atomic_clear(&wifiConnected);
            net_dhcpv4_stop(wifiInterface);
        }
        wifiRecoveryDeadlineMs = nowMs + wifiRecoveryMs;
        return;
    }
    if (status.state == WIFI_STATE_COMPLETED)
    {
        /* Reconcile a missed association event without submitting another connect request. */
        if (atomic_get(&wifiConnected) == 0)
        {
            LOG_WRN("Wi-Fi already associated (channel %u, RSSI %d); restarting DHCP tracking",
                    status.channel, status.rssi);
            atomic_set(&wifiConnected, 1);
            net_dhcpv4_start(wifiInterface);
        }
        return;
    }
    if ((status.state >= WIFI_STATE_SCANNING) && (status.state < WIFI_STATE_COMPLETED))
    {
        LOG_INF("Wi-Fi connection pending: %s", wifi_state_txt(status.state));
        return;
    }
    if (status.state != WIFI_STATE_DISCONNECTED && status.state != WIFI_STATE_INACTIVE)
    {
        LOG_WRN("Wi-Fi cannot connect in state %s", wifi_state_txt(status.state));
        return;
    }
    if (atomic_get(&wifiConnected) != 0)
    {
        LOG_WRN("Wi-Fi link lost without a disconnect notification; discarding stale DHCP lease");
        atomic_clear(&wifiConnected);
        net_dhcpv4_stop(wifiInterface);
    }
    request.ssid = (const uint8_t *)CONFIG_STRIP_WIFI_SSID;
    request.ssid_length = strlen(CONFIG_STRIP_WIFI_SSID);
    request.psk = (const uint8_t *)CONFIG_STRIP_WIFI_PASSWORD;
    request.psk_length = strlen(CONFIG_STRIP_WIFI_PASSWORD);
    request.channel = WIFI_CHANNEL_ANY;
    request.band = WIFI_FREQ_BAND_2_4_GHZ;
    request.security = (request.psk_length == 0) ? WIFI_SECURITY_TYPE_NONE : WIFI_SECURITY_TYPE_PSK;
    request.mfp = WIFI_MFP_OPTIONAL;
    request.timeout = wifiTimeoutSeconds;
    LOG_INF("Requesting Wi-Fi association");
    result = net_mgmt(NET_REQUEST_WIFI_CONNECT, wifiInterface, &request, sizeof(request));
    if ((result < 0) && (result != -EALREADY))
    {
        LOG_WRN("Wi-Fi request failed: %d", result);
    }
}

/** Initializes the controller and runs its continuous control/reconnect loop. */
int main(void)
{
    int result = Strip_hardwareInit(); /**< Hardware initialization and later network-session result. */
    int64_t nextWifiMs = 0; /**< Next association attempt time. */
    int64_t nextMqttMs = 0; /**< Next broker connection attempt time. */
    int64_t nextTopicInitMs = 0; /**< Next topic initialization retry time. */

    if (result < 0)
    {
        /* PWM or GPIO devices may be unavailable, or output configuration may fail. */
        LOG_ERR("Strip_hardwareInit failed, error: %d; rebooting in %d second(s)", result, STRIP_REBOOT_DELAY_SECONDS);
        k_sleep(K_SECONDS(STRIP_REBOOT_DELAY_SECONDS));
        sys_reboot(SYS_REBOOT_COLD);
    }

    result = Strip_statusLedInit();  // Prints its own initialization status to the log.
    if (result < 0)
    {
        // inconsequential; continue without status LED.
    }

    if (!validConfiguration())  // Prints its own error message to the log.
    {
        k_sleep(K_SECONDS(STRIP_REBOOT_DELAY_SECONDS));  // Not enough information to continue, rebooting, though 
        sys_reboot(SYS_REBOOT_COLD);                     // that will not fix the underlying configuration issue.
    }

    wifiInterface = net_if_get_wifi_sta();
    if (wifiInterface == NULL)
    {
        for (;;)   // Critical error, there is no network interface for a network device
        {
            LOG_ERR("No Wi-Fi station interface, change hardware or configuration");
            k_sleep(K_SECONDS(STRIP_REBOOT_DELAY_SECONDS));
            sys_reboot(SYS_REBOOT_COLD);
        }
    }
    
    lightState = Strip_startupState;
    result = Strip_hardwareApply(&lightState);
    if (result < 0)
    {
        LOG_ERR("Cannot apply startup light state, error: %d, proceeding", result);
    }

    result = initTopics();
    if (result < 0)
    {
        topicInitFailed = true;
        LOG_ERR("Cannot initialize MQTT topics, error: %d, proceeding", result);
        nextTopicInitMs = k_uptime_get() + retryMs;
    }
    else
    {
        topicInitFailed = false;
    }

    net_mgmt_init_event_callback(&wifiCallback, wifiEvent,
                                 NET_EVENT_WIFI_CONNECT_RESULT | NET_EVENT_WIFI_DISCONNECT_RESULT);
    net_mgmt_add_event_callback(&wifiCallback);

    initStatusDisplay();
    
    updateWebStatus();
    result = Strip_webStart();
    if (result < 0)
    {
        LOG_ERR("Cannot start web server, error: %d, proceeding", result);
    }
    else
    {
    }

    k_thread_start(timeThread);
    for (;;)
    {
        const int64_t nowMs = k_uptime_get(); /**< Current reconnect time base. */
        Strip_hardwareUpdate(nowMs);

        result = processWebCommands();
        if (result < 0)
        {
            LOG_ERR("Web command returned failure: %d; moving on", result);
        }

        updateStatusDisplay();
        
        updateWebStatus();
        Strip_statusLedUpdate(nowMs, networkReady());

        if (networkReady())
        {
            wifiRecoveryDeadlineMs = 0;
        }
        else if (nowMs >= nextWifiMs)
        {
            requestWifi(nowMs);
            nextWifiMs = k_uptime_get() + wifiRetryMs;
        }
        if (topicInitFailed && (nowMs >= nextTopicInitMs))
        {
            result = initTopics();
            if (result < 0)
            {
                LOG_WRN("MQTT topic initialization retry failed: %d", result);
                nextTopicInitMs = k_uptime_get() + retryMs;
            }
            else
            {
                topicInitFailed = false;
                LOG_INF("MQTT topics initialized");
            }
        }
        if (!topicInitFailed && networkReady() && (nowMs >= nextMqttMs))
        {
            result = mqttSession();
            LOG_WRN("MQTT session ended: %d; preserving light settings and retrying", result);
            memset(manualDeadlines, 0, sizeof(manualDeadlines));
            nextMqttMs = k_uptime_get() + mqttRetryMs;
        }
        k_sleep(K_MSEC(pollMs));
    }
}
