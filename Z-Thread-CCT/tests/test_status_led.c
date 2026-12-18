#include "status_led.h"

#include <zephyr/drivers/pwm.h>
#include <assert.h>
#include <errno.h>

static bool ready;
static int pwmResult;
static int calls;
static uint32_t lastPulse;

bool pwm_is_ready_dt(const struct pwm_dt_spec *spec)
{
    assert(spec->period == 1000000U);
    return ready;
}

int pwm_set_pulse_dt(const struct pwm_dt_spec *spec, uint32_t pulse)
{
    assert(spec->period == 1000000U);
    calls++;
    lastPulse = pulse;
    return pwmResult;
}

int main(void)
{
    assert(Strip_statusLedInit() == -ENODEV);
    assert(calls == 0);
    ready = true;
    pwmResult = -EIO;
    assert(Strip_statusLedInit() == -EIO);
    pwmResult = 0;
    assert(Strip_statusLedInit() == 0);
    assert(lastPulse == 0);

    assert(Strip_statusLedUpdate(0, false) == 0);
    assert(lastPulse == 10000U);
    int previousCalls = calls;
    assert(Strip_statusLedUpdate(249, false) == 0);
    assert(calls == previousCalls);
    assert(Strip_statusLedUpdate(250, false) == 0);
    assert(lastPulse == 0);

    assert(Strip_statusLedUpdate(300, true) == 0);
    assert(lastPulse == 10000U);
    previousCalls = calls;
    assert(Strip_statusLedUpdate(799, true) == 0);
    assert(calls == previousCalls);
    pwmResult = -EIO;
    assert(Strip_statusLedUpdate(800, true) == -EIO);
    assert(lastPulse == 0);
    pwmResult = 0;
    assert(Strip_statusLedUpdate(800, true) == 0);
    assert(lastPulse == 0);
    assert(Strip_statusLedUpdate(900, false) == 0);
    assert(lastPulse == 10000U);
    previousCalls = calls;
    assert(Strip_statusLedUpdate(1149, false) == 0);
    assert(calls == previousCalls);
    assert(Strip_statusLedUpdate(1150, false) == 0);
    assert(lastPulse == 0);
    return 0;
}
