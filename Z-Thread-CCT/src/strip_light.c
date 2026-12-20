#include "strip_light.h"
#include "strip_hardware.h"
#include "status_led.h"
#include "strip_web.h"

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>
#include <errno.h>
#include <string.h>

LOG_MODULE_REGISTER(strip_light, LOG_LEVEL_INF);

static const int mqttCommandTimeoutMs = 5000;

struct light_completion
{
    uint32_t mqttId;
    Strip_light_status_t status;
    int result;
    bool rejected;
};

struct light_request
{
    uint32_t webId;
    Strip_state_t webState;
    char canonical[STRIP_TOPIC_CAPACITY];
    char payload[STRIP_COMMAND_CAPACITY + 1];
    size_t length;
    uint32_t mqttId;
    int64_t deadlineMs;
};

K_MSGQ_DEFINE(lightCommands, sizeof(struct light_request), 4, 4);
K_MSGQ_DEFINE(lightReplies, sizeof(struct light_completion), 1, 4);
K_MUTEX_DEFINE(lightStatusMutex);
static Strip_light_status_t lightStatus;
static atomic_t networkAvailable;
static bool statusLedReady;
static uint32_t nextMqttId; /**< Assigned only by the single MQTT worker. */

void Strip_lightGetStatus(Strip_light_status_t *status)
{
    k_mutex_lock(&lightStatusMutex, K_FOREVER);
    *status = lightStatus;
    k_mutex_unlock(&lightStatusMutex);
}

static void processCommand(struct light_request *request)
{
    Strip_light_status_t status;
    Strip_command_t command = { 0 };
    bool rejected = false;
    int result = 0;
    Strip_lightGetStatus(&status);
    const int64_t nowMs = k_uptime_get();
    if (request->mqttId != 0 && nowMs >= request->deadlineMs)
    {
        result = -ETIMEDOUT;
    }
    else if (request->mqttId != 0)
    {
        result = Strip_parseCommand(request->canonical, request->payload, request->length,
                                    &status.state, &command);
        rejected = result < 0;
    }
    else
    {
        command.state = request->webState;
        command.touched[Strip_powerField] = status.state.power != command.state.power;
        command.touched[Strip_brightnessField] = status.state.brightness != command.state.brightness;
        command.touched[Strip_temperatureField] = status.state.colorTemp != command.state.colorTemp;
    }
    if (result == 0 && !command.stateRequest)
    {
        result = Strip_hardwareTransition(&command.state, command.transitionMs, nowMs);
        if (result == 0)
        {
            status.state = command.state;
            ++status.revision;
            for (size_t i = 0; i < Strip_fieldCount; ++i)
            {
                if (command.touched[i])
                {
                    ++status.manualRevision[i];
                    status.manualTouchedMs[i] = nowMs;
                }
            }
            k_mutex_lock(&lightStatusMutex, K_FOREVER);
            lightStatus = status;
            k_mutex_unlock(&lightStatusMutex);
        }
    }
    if (result < 0)
    {
        LOG_WRN("Light command %s: %d", rejected ? "rejected" : "failed", result);
    }
    if (request->mqttId != 0)
    {
        struct light_completion completion = {
            .mqttId = request->mqttId,
            .status = status,
            .result = result,
            .rejected = rejected,
        };
        int sent = k_msgq_put(&lightReplies, &completion, K_NO_WAIT);
        if (sent == -ENOMSG)
        {
            /* One producer and one caller: a full slot contains an older reply. */
            struct light_completion stale;
            int removed = k_msgq_get(&lightReplies, &stale, K_NO_WAIT);
            if (removed == 0)
            {
                LOG_WRN("Discarded stale MQTT light reply: %u", (unsigned int)stale.mqttId);
            }
            else if (removed != -ENOMSG)
            {
                LOG_ERR("Cannot remove stale MQTT light reply: %d", removed);
            }
            sent = k_msgq_put(&lightReplies, &completion, K_NO_WAIT);
        }
        if (sent < 0)
        {
            LOG_ERR("Cannot send MQTT light reply %u: %d", (unsigned int)request->mqttId, sent);
        }
    }
    else
    {
        Strip_webCompleteCommand(request->webId, result);
    }
}

static void lightWorker(void *unused1, void *unused2, void *unused3)
{
    ARG_UNUSED(unused1);
    ARG_UNUSED(unused2);
    ARG_UNUSED(unused3);
    for (;;)
    {
        struct light_request request;
        int result = k_msgq_get(&lightCommands, &request, K_MSEC(20));
        if (result == 0)
        {
            processCommand(&request);
        }
        else if (result != -EAGAIN && result != -ENOMSG)
        {
            LOG_ERR("Light command receive failed: %d", result);
        }
        const int64_t nowMs = k_uptime_get();
        Strip_hardwareUpdate(nowMs);
        if (statusLedReady)
        {
            Strip_statusLedUpdate(nowMs, atomic_get(&networkAvailable) != 0);
        }
    }
}

K_THREAD_DEFINE(lightThread, 4096, lightWorker, NULL, NULL, NULL, 5, 0, SYS_FOREVER_MS);

int Strip_lightInit(void)
{
    int result = Strip_hardwareInit();
    if (result < 0)
    {
        return result;
    }
    result = Strip_statusLedInit();
    statusLedReady = result == 0;
    if (!statusLedReady)
    {
        LOG_WRN("Continuing without onboard status LED: %d", result);
    }
    return 0;
}

void Strip_lightStart(void)
{
    lightStatus.state = Strip_startupState;
    int result = Strip_hardwareApply(&lightStatus.state);
    if (result < 0)
    {
        LOG_ERR("Cannot apply startup light state: %d", result);
    }
    k_thread_start(lightThread);
}

int Strip_lightSubmitWeb(uint32_t id, const Strip_state_t *state)
{
    struct light_request request = { .webId = id, .webState = *state };
    return k_msgq_put(&lightCommands, &request, K_NO_WAIT);
}

int Strip_lightExecuteMqtt(const char *canonical, const char *payload, size_t length,
                          Strip_light_status_t *status, bool *rejected)
{
    struct light_request request = {
        .length = length,
        .deadlineMs = k_uptime_get() + mqttCommandTimeoutMs,
    };
    *rejected = false;
    if (strlen(canonical) >= sizeof(request.canonical) || length > STRIP_COMMAND_CAPACITY)
    {
        LOG_ERR("MQTT light input exceeds queue capacity");
        return -EMSGSIZE;
    }
    memcpy(request.canonical, canonical, strlen(canonical) + 1);
    memcpy(request.payload, payload, length);
    request.mqttId = ++nextMqttId;
    if (request.mqttId == 0)
    {
        request.mqttId = ++nextMqttId;
    }
    int result = k_msgq_put(&lightCommands, &request, K_NO_WAIT);
    if (result < 0)
    {
        LOG_ERR("MQTT light command queue is full: %d", result);
        return result;
    }
    for (;;)
    {
        struct light_completion completion;
        int64_t remainingMs = request.deadlineMs - k_uptime_get();
        result = remainingMs > 0 ?
            k_msgq_get(&lightReplies, &completion, K_MSEC(remainingMs)) : -EAGAIN;
        if (result < 0)
        {
            if (result == -EAGAIN)
            {
                LOG_ERR("MQTT light command %u timed out after %d ms; application outcome may be unknown",
                        (unsigned int)request.mqttId, mqttCommandTimeoutMs);
                return -ETIMEDOUT;
            }
            LOG_ERR("MQTT light reply receive failed: %d", result);
            return result;
        }
        if (completion.mqttId != request.mqttId)
        {
            LOG_WRN("Ignored late MQTT light reply: %u", (unsigned int)completion.mqttId);
            continue;
        }
        *status = completion.status;
        *rejected = completion.rejected;
        return completion.result;
    }
}

void Strip_lightSetNetworkReady(bool ready)
{
    atomic_set(&networkAvailable, ready);
}
