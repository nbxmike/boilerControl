#include "strip_hardware.h"
#include "board_pins.h"

#include <zephyr/drivers/pwm.h>
#include <assert.h>
#include <errno.h>
#include <stdio.h>

static uint32_t warm;
static uint32_t cool;
static unsigned int calls;
static unsigned int failCall;
static unsigned int firstChannel;
static bool ready = true;

bool pwm_is_ready_dt(const struct pwm_dt_spec *spec)
{
    (void)spec;
    return ready;
}

int pwm_set_dt(const struct pwm_dt_spec *spec, uint32_t period, uint32_t pulse)
{
    assert(period == STRIP_PWM_PERIOD_NS && pulse <= period);
    assert(pulse % 10000 == 0);
    if (++calls == 1)
    {
        firstChannel = spec->channel;
    }
    if (calls == failCall)
    {
        return -EIO;
    }
    if (spec->channel == TEST_NODE_warm_output)
    {
        warm = pulse;
    }
    else
    {
        cool = period - pulse;
    }
    assert(warm + cool <= 990000);
    return 0;
}

static void reset(void)
{
    calls = 0;
    failCall = 0;
}

int main(void)
{
    Strip_state_t state = { .power = true, .brightness = 254, .colorTemp = STRIP_COLOR_TEMP_MIN };
    assert(Strip_hardwareUpdate(0) == -ENODEV);
    assert(Strip_hardwareInit() == 0);
    assert(warm == 0 && cool == 0);
    assert(Strip_hardwareApply(&Strip_startupState) == 0);
    assert(warm == 190000 && cool == 0);
    assert(Strip_hardwareApply(&state) == 0);
    assert(warm == 0 && cool == 990000);
    state.colorTemp = STRIP_COLOR_TEMP_MAX;
    reset();
    assert(Strip_hardwareTransition(&state, 3000, 100) == 0);
    assert(warm == 0 && cool == 990000);
    for (int64_t now = 101; now <= 3100; ++now)
    {
        uint32_t previousWarm = warm;
        reset();
        assert(Strip_hardwareUpdate(now) == 0);
        assert(firstChannel == (warm > previousWarm ? TEST_NODE_cool_output : TEST_NODE_warm_output));
    }
    assert(warm == 990000 && cool == 0);

    state.colorTemp = STRIP_COLOR_TEMP_MIN;
    reset();
    assert(Strip_hardwareTransition(&state, 3000, 4000) == 0);
    assert(Strip_hardwareUpdate(5500) == 0);
    assert(warm == 490000 && cool == 500000);
    state.power = false;
    reset();
    assert(Strip_hardwareTransition(&state, 1000, 5500) == 0);
    assert(warm == 490000 && cool == 500000);
    assert(Strip_hardwareUpdate(6000) == 0);
    assert(warm == 240000 && cool == 250000);
    assert(Strip_hardwareUpdate(6500) == 0);
    assert(warm == 0 && cool == 0);
    assert(Strip_hardwareUpdate(9000) == 0);

    state.power = true;
    assert(Strip_hardwareTransition(&state, 3000, 10000) == 0);
    assert(Strip_hardwareUpdate(11000) == 0);
    state.colorTemp = STRIP_COLOR_TEMP_MAX;
    assert(Strip_hardwareApply(&state) == 0);
    assert(warm == 990000 && cool == 0);
    assert(Strip_hardwareUpdate(14000) == 0);
    assert(warm == 990000 && cool == 0);

    for (unsigned int fail = 1; fail <= 2; ++fail)
    {
        for (unsigned int direction = 0; direction < 2; ++direction)
        {
            reset();
            assert(Strip_hardwareInit() == 0);
            state.colorTemp = direction ? STRIP_COLOR_TEMP_MIN : STRIP_COLOR_TEMP_MAX;
            assert(Strip_hardwareApply(&state) == 0);
            state.colorTemp = direction ? STRIP_COLOR_TEMP_MAX : STRIP_COLOR_TEMP_MIN;
            reset();
            assert(Strip_hardwareTransition(&state, 1000, 0) == 0);
            reset();
            failCall = fail;
            assert(Strip_hardwareUpdate(500) == -EIO);
            assert(warm == 0 && cool == 0);
            assert(calls == fail + 2);
            reset();
            assert(Strip_hardwareApply(&state) == -ENODEV);
            assert(Strip_hardwareUpdate(1000) == -ENODEV);
            assert(calls == 0);
        }
    }
    ready = false;
    assert(Strip_hardwareInit() == -ENODEV);
    puts("PASS: H-bridge startup, quantized fades, interruption, non-overlap and latched PWM faults");
    return 0;
}
