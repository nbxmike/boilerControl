#include "strip_light.h"
#include "strip_hardware.h"
#include "status_led.h"
#include "strip_web.h"

#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>
#include <string.h>
#include <time.h>

static pthread_t mainThread;
static pthread_t outputOwner;
static atomic_int applyError;
static atomic_uint fadeUpdates;
static atomic_uint completed;
static atomic_int completionResult;
static atomic_int delayNextMs;
static atomic_int delayEntered;
static uint32_t lastTransition;

static void sleepMs(int milliseconds)
{
    struct timespec delay = {
        .tv_sec = milliseconds / 1000,
        .tv_nsec = (milliseconds % 1000) * 1000000L,
    };
    nanosleep(&delay, NULL);
}

int64_t k_uptime_get(void)
{
    struct timespec now;
    assert(clock_gettime(CLOCK_MONOTONIC, &now) == 0);
    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

int Strip_hardwareInit(void)
{
    assert(pthread_equal(pthread_self(), mainThread));
    return 0;
}

int Strip_statusLedInit(void)
{
    return 0;
}

int Strip_hardwareApply(const Strip_state_t *state)
{
    assert(pthread_equal(pthread_self(), mainThread));
    assert(state->brightness == STRIP_BRIGHTNESS_DEFAULT);
    return 0;
}

int Strip_hardwareTransition(const Strip_state_t *state, uint32_t durationMs, int64_t nowMs)
{
    (void)state;
    assert(nowMs > 0 && !pthread_equal(pthread_self(), mainThread));
    if (atomic_load(&completed) == 0)
    {
        outputOwner = pthread_self();
    }
    assert(pthread_equal(pthread_self(), outputOwner));
    lastTransition = durationMs;
    int delay = atomic_exchange(&delayNextMs, 0);
    if (delay > 0)
    {
        atomic_store(&delayEntered, 1);
        sleepMs(delay);
    }
    return atomic_load(&applyError);
}

void Strip_hardwareUpdate(int64_t nowMs)
{
    assert(nowMs > 0 && pthread_equal(pthread_self(), outputOwner));
    atomic_fetch_add(&fadeUpdates, 1);
}

int Strip_statusLedUpdate(int64_t nowMs, bool hasIp)
{
    assert(nowMs > 0 && !hasIp && pthread_equal(pthread_self(), outputOwner));
    return 0;
}

void Strip_webCompleteCommand(uint32_t id, int result)
{
    assert(id == atomic_load(&completed) + 1);
    atomic_store(&completionResult, result);
    atomic_store(&completed, id);
}

static Strip_light_status_t execute(const char *topic, const char *payload, int expected, bool invalid)
{
    Strip_light_status_t status;
    bool rejected = false;
    int result = Strip_lightExecuteMqtt(topic, payload, strlen(payload), &status, &rejected);
    assert(result == expected && rejected == invalid);
    return status;
}

int main(void)
{
    mainThread = pthread_self();
    Strip_state_t web = { .power = true, .brightness = 90, .colorTemp = 250 };
    for (uint32_t id = 1; id <= 4; ++id)
    {
        web.brightness = (uint16_t)(90 + id);
        assert(Strip_lightSubmitWeb(id, &web) == 0);
    }
    assert(Strip_lightSubmitWeb(5, &web) == -ENOMSG);
    Strip_light_status_t full;
    bool rejected = true;
    assert(Strip_lightExecuteMqtt(STRIP_COMMAND_PREFIX "STATE", "", 0, &full, &rejected) == -ENOMSG);
    assert(!rejected);
    assert(Strip_lightInit() == 0);
    Strip_lightStart();

    /* Wait for the prefilled queue before submitting the synchronous barrier. */
    int64_t deadline = k_uptime_get() + 2000;
    while (atomic_load(&completed) != 4 && k_uptime_get() < deadline)
    {
        struct timespec delay = { .tv_nsec = 1000000 };
        nanosleep(&delay, NULL);
    }
    assert(atomic_load(&completed) == 4 && atomic_load(&completionResult) == 0);
    Strip_light_status_t status = execute(STRIP_COMMAND_PREFIX "STATE", "", 0, false);
    assert(status.state.brightness == 94 && status.state.colorTemp == 250);
    assert(status.revision == 4);

    status = execute(STRIP_COMMAND_PREFIX "colorTempWithOnOff", "418", 0, false);
    assert(status.state.colorTemp == 500 && status.state.brightness == 94);
    status = execute(STRIP_COMMAND_PREFIX "brightness", "120", 0, false);
    assert(status.state.colorTemp == 500 && status.state.brightness == 120);
    uint32_t revision = status.revision;
    uint32_t manualRevision = status.manualRevision[Strip_brightnessField];
    status = execute(STRIP_COMMAND_PREFIX "brightness", "garbage", -EINVAL, true);
    assert(status.revision == revision && status.state.brightness == 120);
    assert(status.manualRevision[Strip_brightnessField] == manualRevision);

    atomic_store(&applyError, -EIO);
    status = execute(STRIP_COMMAND_PREFIX "brightness", "160", -EIO, false);
    assert(status.revision == revision && status.state.brightness == 120);
    web.brightness = 160;
    assert(Strip_lightSubmitWeb(5, &web) == 0);
    status = execute(STRIP_COMMAND_PREFIX "STATE", "", 0, false);
    assert(atomic_load(&completed) == 5 && atomic_load(&completionResult) == -EIO);
    assert(status.revision == revision && status.state.brightness == 120);
    assert(status.manualRevision[Strip_brightnessField] == manualRevision);
    atomic_store(&applyError, 0);
    int64_t startedMs = k_uptime_get();
    status = execute(STRIP_COMMAND_PREFIX "Backlog0", "Fade2 1; Speed2 40; Dimmer 50", 0, false);
    assert(lastTransition == 20000 && k_uptime_get() - startedMs < 1000);
    Strip_lightSetNetworkReady(false);
    unsigned int before = atomic_load(&fadeUpdates);
    struct timespec delay = { .tv_nsec = 150000000 };
    nanosleep(&delay, NULL);
    assert(atomic_load(&fadeUpdates) >= before + 3);
    Strip_light_status_t after;
    Strip_lightGetStatus(&after);
    assert(after.revision == status.revision && after.state.brightness == status.state.brightness);

    /* A blocked setup times out; its later error must not satisfy the next request. */
    atomic_store(&applyError, -EIO);
    atomic_store(&delayNextMs, 5500);
    startedMs = k_uptime_get();
    rejected = true;
    after = status;
    assert(Strip_lightExecuteMqtt(STRIP_COMMAND_PREFIX "brightness", "170", 3, &after, &rejected) == -ETIMEDOUT);
    int64_t elapsedMs = k_uptime_get() - startedMs;
    assert(elapsedMs >= 4900 && elapsedMs < 6500 && !rejected);
    assert(after.revision == status.revision && after.state.brightness == status.state.brightness);
    after = execute(STRIP_COMMAND_PREFIX "STATE", "", 0, false);
    assert(after.revision == status.revision && after.state.brightness == status.state.brightness);
    atomic_store(&applyError, 0);

    /* Expired queued commands must not change the light after a blocked web setup. */
    web.brightness = 180;
    atomic_store(&delayEntered, 0);
    atomic_store(&delayNextMs, 5500);
    assert(Strip_lightSubmitWeb(6, &web) == 0);
    deadline = k_uptime_get() + 2000;
    while (!atomic_load(&delayEntered) && k_uptime_get() < deadline)
    {
        sleepMs(1);
    }
    assert(atomic_load(&delayEntered));
    startedMs = k_uptime_get();
    assert(Strip_lightExecuteMqtt(STRIP_COMMAND_PREFIX "brightness", "190", 3, &after, &rejected) == -ETIMEDOUT);
    elapsedMs = k_uptime_get() - startedMs;
    assert(elapsedMs >= 4900 && elapsedMs < 6500 && !rejected);
    after = execute(STRIP_COMMAND_PREFIX "STATE", "", 0, false);
    assert(after.state.brightness == 180 && after.revision == status.revision + 1);
    assert(atomic_load(&completed) == 6 && atomic_load(&completionResult) == 0);
    return 0;
}
