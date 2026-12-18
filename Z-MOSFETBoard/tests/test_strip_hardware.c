#include "strip_hardware.h"
#include "board_pins.h"

#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/pwm.h>
#include <assert.h>
#include <errno.h>
#include <string.h>

static uint32_t pulses[2];
static unsigned int calls;
static unsigned int firstChannel;
static unsigned int failCall;
static unsigned int secondFailCall;

bool pwm_is_ready_dt(const struct pwm_dt_spec *spec)
{
    (void)spec;
    return true;
}

bool gpio_is_ready_dt(const struct gpio_dt_spec *spec)
{
    (void)spec;
    return true;
}

int gpio_pin_configure_dt(const struct gpio_dt_spec *spec, int flags)
{
    (void)spec;
    assert(flags == GPIO_OUTPUT_INACTIVE);
    return 0;
}

int pwm_set_dt(const struct pwm_dt_spec *spec, uint32_t period, uint32_t pulse)
{
    assert(spec->channel < 2 && period == STRIP_PWM_PERIOD_NS && pulse <= period);
    if (calls == 0)
    {
        firstChannel = spec->channel;
    }
    ++calls;
    if (calls == failCall || calls == secondFailCall)
    {
        return -EIO;
    }
    pulses[spec->channel] = pulse;
    return 0;
}

int main(void)
{
    Strip_state_t state = { .power = true, .brightness = 254, .colorTemp = 500 };
    char published[128];

    assert(Strip_hardwareInit() == 0);
    assert(pulses[0] == 0 && pulses[1] == 0);
    assert(Strip_hardwareApply(&Strip_startupState) == 0);
    assert(Strip_startupState.power && Strip_startupState.brightness == 50 && Strip_startupState.colorTemp == 500);
    assert(pulses[0] == 196850 && pulses[1] == 0);
    assert(Strip_formatTasmotaState(&Strip_startupState, published, sizeof(published)) == 0);
    assert(strcmp(published, "{\"POWER\":\"ON\",\"Dimmer\":20,\"CT\":500}") == 0);
    state.power = false;
    assert(Strip_hardwareApply(&state) == 0);
    state.power = true;
    assert(Strip_hardwareTransition(&state, 3000, 100) == 0);
    assert(pulses[0] == 0 && pulses[1] == 0);
    Strip_hardwareUpdate(1600);
    assert(pulses[0] == 500000 && pulses[1] == 0);

    state.colorTemp = 153;
    assert(Strip_hardwareTransition(&state, 1000, 1600) == 0);
    assert(pulses[0] == 500000 && pulses[1] == 0);
    calls = 0;
    Strip_hardwareUpdate(2100);
    assert(firstChannel == 0);
    assert(pulses[0] == 250000 && pulses[1] == 500000);
    Strip_hardwareUpdate(2600);
    assert(pulses[0] == 0 && pulses[1] == 1000000);
    calls = 0;
    Strip_hardwareUpdate(2700);
    assert(calls == 0);

    state.colorTemp = 500;
    calls = 0;
    assert(Strip_hardwareApply(&state) == 0);
    assert(firstChannel == 1);
    assert(pulses[0] == 1000000 && pulses[1] == 0);
    state.power = false;
    assert(Strip_hardwareTransition(&state, 3000, 3000) == 0);
    Strip_hardwareUpdate(4500);
    assert(pulses[0] == 500000 && pulses[1] == 0);
    assert(Strip_hardwareApply(&state) == 0);
    assert(pulses[0] == 0 && pulses[1] == 0);
    Strip_hardwareUpdate(5000);
    assert(pulses[0] == 0 && pulses[1] == 0);

    state.power = true;
    assert(Strip_hardwareTransition(&state, 1000, 5000) == 0);
    calls = 0;
    failCall = 1;
    Strip_hardwareUpdate(5500);
    assert(pulses[0] == 1000000 && pulses[1] == 0);
    failCall = 0;
    calls = 0;
    Strip_hardwareUpdate(6000);
    assert(calls == 0);
    assert(Strip_hardwareApply(&state) == 0);

    state.colorTemp = 153;
    assert(Strip_hardwareTransition(&state, 1000, 7000) == 0);
    calls = 0;
    failCall = 2;
    Strip_hardwareUpdate(7500);
    assert(pulses[0] == 0 && pulses[1] == 1000000);
    failCall = 0;
    calls = 0;
    Strip_hardwareUpdate(8000);
    assert(calls == 0);

    state.colorTemp = 500;
    assert(Strip_hardwareTransition(&state, 1000, 9000) == 0);
    calls = 0;
    failCall = 1;
    secondFailCall = 2;
    Strip_hardwareUpdate(9500);
    assert(calls == 2);
    assert(pulses[0] == 0 && pulses[1] == 1000000);
    failCall = 0;
    secondFailCall = 0;
    calls = 0;
    Strip_hardwareUpdate(10000);
    assert(calls == 0);
    assert(pulses[0] == 0 && pulses[1] == 1000000);
    assert(Strip_hardwareTransition(&state, 1000, 10000) == 0);
    assert(pulses[0] == 0 && pulses[1] == 1000000);
    Strip_hardwareUpdate(10500);
    assert(pulses[0] == 500000 && pulses[1] == 500000);
    Strip_hardwareUpdate(11000);
    assert(pulses[0] == 1000000 && pulses[1] == 0);

    state.colorTemp = 153;
    calls = 0;
    failCall = 1;
    assert(Strip_hardwareApply(&state) == -EIO);
    assert(calls == 1);
    assert(pulses[0] == 1000000 && pulses[1] == 0);
    calls = 0;
    failCall = 2;
    assert(Strip_hardwareApply(&state) == -EIO);
    assert(calls == 2);
    assert(pulses[0] == 0 && pulses[1] == 0);
    failCall = 0;
    assert(Strip_hardwareTransition(&state, 1000, 12000) == 0);
    assert(pulses[0] == 0 && pulses[1] == 0);
    Strip_hardwareUpdate(12500);
    assert(pulses[0] == 0 && pulses[1] == 500000);
    Strip_hardwareUpdate(13000);
    assert(pulses[0] == 0 && pulses[1] == 1000000);
    return 0;
}
