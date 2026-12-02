#include "strip_control.h"
#include "board_pins.h"

#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

static const Strip_state_t initialState = /**< Sample's initial OFF state. */
    {
        .power = false,
        .brightness = STRIP_BRIGHTNESS_DEFAULT,
        .colorTemp = STRIP_COLOR_TEMP_MAX,
    };

static Strip_command_t parse(const char *topic, /**< Command topic under test. */
                             const char *text, /**< Scalar or JSON test payload. */
                             int expected) /**< Expected parser result. */
{
    char payload[STRIP_COMMAND_CAPACITY + 1]; /**< Mutable command payload. */
    Strip_command_t command = { 0 }; /**< Validated parser output. */
    size_t length = strlen(text); /**< Command byte count. */
    int result = 0; /**< Actual parser result. */

    assert(length < sizeof(payload));
    memcpy(payload, text, length + 1);
    result = Strip_parseCommand(topic, payload, length, &initialState, &command);
    if (result != expected)
    {
        fprintf(stderr, "Unexpected result %d (expected %d): %s\n", result, expected, text);
    }
    assert(result == expected);
    return command;
}

static void identityAndTopics(void)
{
    assert(strcmp(STRIP_DEVICE_NAME, "CCT2WireLights") == 0);
    assert(strcmp(STRIP_COMMAND_PREFIX, "cmnd/TwoWireCctLight/") == 0);
    assert(strcmp(STRIP_STATE_PREFIX, "stat/TwoWireCctLight/") == 0);
    assert(strcmp(STRIP_HA_COMMAND, "lights/TwoWireCctLight/set") == 0);
    assert(strcmp(STRIP_HA_STATE, "lights/TwoWireCctLight/state") == 0);
    assert(strcmp(STRIP_HA_DISCOVERY, "homeassistant/light/TwoWireCctLight/light/config") == 0);
}

static void scalarCommands(void)
{
    Strip_command_t command = parse(STRIP_COMMAND_PREFIX "POWER", " yes \n", 0); /**< Scalar result. */

    assert(command.state.power && command.touched[Strip_powerField]);
    command = parse(STRIP_COMMAND_PREFIX "SET", "off", 0);
    assert(!command.state.power);
    command = parse(STRIP_COMMAND_PREFIX "brightness", "128.9", 0);
    assert(command.state.brightness == 128);
    assert(!command.state.power && command.touched[Strip_brightnessField]);
    command = parse(STRIP_COMMAND_PREFIX "brightnessWithOnOff", "-20", 0);
    assert(command.state.power && (command.state.brightness == STRIP_BRIGHTNESS_MIN));
    assert(!command.touched[Strip_powerField]);
    command = parse(STRIP_COMMAND_PREFIX "colorTemp", "999", 0);
    assert(!command.state.power && (command.state.colorTemp == STRIP_COLOR_TEMP_MAX));
    command = parse(STRIP_COMMAND_PREFIX "colorTempWithOnOff", "153.99", 0);
    assert(command.state.power && (command.state.colorTemp == STRIP_COLOR_TEMP_MIN));
    (void)parse(STRIP_COMMAND_PREFIX "POWER", "TOGGLE", -EINVAL);
    (void)parse(STRIP_COMMAND_PREFIX "brightness", "NaN", -EINVAL);
    (void)parse(STRIP_COMMAND_PREFIX "brightness", "Inf", -EINVAL);
    (void)parse(STRIP_COMMAND_PREFIX "brightness", "12xyz", -EINVAL);
    (void)parse(STRIP_COMMAND_PREFIX "brightness", "0x10", -EINVAL);
    (void)parse("cmnd/kitchenGhostly/POWER", "ON", -ENOTSUP);
    (void)parse("cmnd/KitchenLedStrip/POWER", "ON", -ENOTSUP);
}

static void jsonCommands(void)
{
    Strip_command_t command = parse(STRIP_HA_COMMAND, /**< Combined command result. */
                                    "{\"state\":\"ON\",\"brightness\":\"200.8\",\"color\":{\"temp\":300}}", 0);

    assert(command.state.power && (command.state.brightness == 200) && (command.state.colorTemp == 300));
    for (size_t i = 0; i < Strip_fieldCount; ++i) /**< Supported manual field index. */
    {
        assert(command.touched[i]);
    }
    command = parse(STRIP_HA_COMMAND, "{\"brightness\":100}", 0);
    assert(!command.state.power && !command.touched[Strip_powerField]);
    command = parse(STRIP_HA_COMMAND, "{\"brightness\":128.9,\"color_temp\":3e2}", 0);
    assert((command.state.brightness == 128) && (command.state.colorTemp == 300));
    command = parse(STRIP_HA_COMMAND, "{\"state\":true}", 0);
    assert(command.state.power);
    command = parse(STRIP_HA_COMMAND, "{\"state\":-2}", 0);
    assert(command.state.power);
    command = parse(STRIP_HA_COMMAND, "{\"state\":false}", 0);
    assert(!command.state.power);
    command = parse(STRIP_HA_COMMAND, "{\"color_temp\":200,\"color\":{\"temp\":400}}", 0);
    assert(command.state.colorTemp == 200);
    command = parse(STRIP_HA_COMMAND, "{\"color\":{\"temp\":400},\"color_temp\":200}", 0);
    assert(command.state.colorTemp == 200);
    (void)parse(STRIP_HA_COMMAND, "{\"state\":\"ON\",\"brightness\":\"bad\"}", -EINVAL);
    (void)parse(STRIP_HA_COMMAND, "{\"state\":\"ON\",\"color_temp\":null}", -EINVAL);
    (void)parse(STRIP_HA_COMMAND, "{\"brightness\":NaN}", -EINVAL);
    (void)parse(STRIP_HA_COMMAND, "{\"brightness\":50", -EINVAL);
    (void)parse(STRIP_HA_COMMAND, "{\"state\":\"ON\" \"brightness\":50}", -EINVAL);
    (void)parse(STRIP_HA_COMMAND, "{\"state\":\"ON\",}", -EINVAL);
    (void)parse(STRIP_HA_COMMAND, "{\"color\":{\"temp\":300 \"extra\":true}}", -EINVAL);
    (void)parse(STRIP_HA_COMMAND, "{\"state\":true}garbage", -EINVAL);
    (void)parse(STRIP_HA_COMMAND, "[]", -EINVAL);
    (void)parse(STRIP_HA_COMMAND, "{}", -ENOTSUP);
    (void)parse(STRIP_HA_COMMAND, "{\"effect\":\"unknown\"}", -ENOTSUP);
}

/* Exhaust all settings to prove quantized warm/cool pulses stay within one period. */
static void pwmMixing(void)
{
    Strip_state_t state = initialState; /**< Settings swept across the supported range. */
    Strip_pwm_t pulses = Strip_computePwm(&state, STRIP_PWM_PERIOD_NS); /**< Calculated PWM outputs. */
    uint32_t expectedTotal = 0; /**< Expected sum of white-channel pulse widths. */
    uint32_t expectedPercent = 0; /**< Expected quantized MCPWM duty. */

    assert((pulses.warmNs == 0) && (pulses.coolNs == 0));
    state.power = true;
    state.brightness = STRIP_BRIGHTNESS_MAX;
    state.colorTemp = STRIP_COLOR_TEMP_MIN;
    pulses = Strip_computePwm(&state, STRIP_PWM_PERIOD_NS);
    assert((pulses.warmNs == 0) && (pulses.coolNs == 990000));
    state.colorTemp = STRIP_COLOR_TEMP_MAX;
    pulses = Strip_computePwm(&state, STRIP_PWM_PERIOD_NS);
    assert((pulses.warmNs == 990000) && (pulses.coolNs == 0));
    state.brightness = STRIP_BRIGHTNESS_DEFAULT;
    state.colorTemp = 300;
    pulses = Strip_computePwm(&state, STRIP_PWM_PERIOD_NS);
    assert((pulses.warmNs == 240000) && (pulses.coolNs == 250000));
    state.brightness = STRIP_BRIGHTNESS_MIN;
    state.colorTemp = STRIP_COLOR_TEMP_MIN;
    pulses = Strip_computePwm(&state, STRIP_PWM_PERIOD_NS);
    assert((pulses.warmNs == 0) && (pulses.coolNs == 10000));
    for (uint16_t i = STRIP_BRIGHTNESS_MIN; i <= STRIP_BRIGHTNESS_MAX; ++i) /**< Brightness sweep index. */
    {
        state.brightness = i;
        expectedPercent = ((uint32_t)i * STRIP_PWM_MAX_DUTY_PERCENT) / STRIP_BRIGHTNESS_MAX;
        if (expectedPercent == 0U)
        {
            expectedPercent = 1U;
        }
        expectedTotal = (uint32_t)(((uint64_t)STRIP_PWM_PERIOD_NS * expectedPercent) / STRIP_PWM_DUTY_STEPS);
        for (uint16_t j = STRIP_COLOR_TEMP_MIN; j <= STRIP_COLOR_TEMP_MAX; ++j) /**< Temperature sweep index. */
        {
            state.colorTemp = j;
            pulses = Strip_computePwm(&state, STRIP_PWM_PERIOD_NS);
            assert((pulses.warmNs + pulses.coolNs) == expectedTotal);
            assert((pulses.warmNs <= STRIP_PWM_PERIOD_NS) && (pulses.coolNs <= STRIP_PWM_PERIOD_NS));
            assert((pulses.warmNs % 10000U) == 0U);
            assert((pulses.coolNs % 10000U) == 0U);
        }
    }
}

static void atomicRejection(void)
{
    char payload[] = "{\"state\":\"ON\",\"brightness\":\"bad\"}"; /**< Invalid combined command. */
    Strip_command_t command = { 0 }; /**< Output sentinel that must remain unchanged. */
    Strip_command_t before = { 0 }; /**< Byte-exact sentinel copy. */
    int result = 0; /**< Rejected parser result. */

    memset(&command, 0x5a, sizeof(command));
    memcpy(&before, &command, sizeof(before));
    result = Strip_parseCommand(STRIP_HA_COMMAND, payload, strlen(payload), &initialState, &command);
    assert(result == -EINVAL);
    assert(memcmp(&before, &command, sizeof(command)) == 0);
    result = Strip_parseCommand(STRIP_COMMAND_PREFIX "brightnessWithOnOff", payload, strlen(payload), &initialState,
                                &command);
    assert(result == -EINVAL);
    assert(memcmp(&before, &command, sizeof(command)) == 0);
    result = Strip_parseCommand(STRIP_HA_COMMAND, payload, STRIP_COMMAND_CAPACITY + 1, &initialState, &command);
    assert(result == -EINVAL);
}

int main(void)
{
    identityAndTopics();
    scalarCommands();
    jsonCommands();
    pwmMixing();
    atomicRejection();
    puts("PASS: scalar/JSON commands, atomic rejection and all 76,708 CCT duty combinations");
    return 0;
}
