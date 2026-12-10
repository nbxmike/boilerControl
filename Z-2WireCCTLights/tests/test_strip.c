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

static void configurableTopicsAndWebInput(void)
{
    Strip_topics_t topics;
    Strip_topics_t defaults;
    Strip_state_t state = initialState;
    char longest[STRIP_TOPIC_ROOT_CAPACITY + 1];
    memset(longest, 'A', sizeof(longest));
    longest[STRIP_TOPIC_ROOT_CAPACITY - 1] = '\0';
    assert(Strip_buildTopics(&defaults, STRIP_TOPIC_ROOT) == 0);
    assert(Strip_buildTopics(&topics, "Other_12-xy") == 0);
    assert(strcmp(topics.commands[6], "cmnd/Other_12-xy/Backlog0") == 0);
    assert(strcmp(topics.manual[Strip_temperatureField], "stat/Other_12-xy/manuallyTriggeredColorTemp") == 0);
    assert(strcmp(topics.result, "stat/Other_12-xy/RESULT") == 0);
    assert(strcmp(topics.telemetry, "tele/Other_12-xy/STATE") == 0);
    assert(strcmp(topics.discovery, "homeassistant/light/Other_12-xy/light/config") == 0);
    for (size_t i = 0; i < STRIP_COMMAND_TOPIC_COUNT; ++i)
    {
        const char *canonical = Strip_canonicalCommand(&topics, topics.commands[i]);
        assert(canonical != NULL && strcmp(canonical, defaults.commands[i]) == 0);
    }
    assert(Strip_canonicalCommand(&topics, STRIP_COMMAND_PREFIX "POWER") == NULL);
    assert(Strip_buildTopics(&topics, "") == -EINVAL);
    assert(Strip_buildTopics(&topics, "bad/topic") == -EINVAL);
    assert(Strip_buildTopics(&topics, "bad+#") == -EINVAL);
    assert(Strip_buildTopics(&topics, "bad\"name") == -EINVAL);
    assert(Strip_buildTopics(&topics, longest) == 0);
    longest[STRIP_TOPIC_ROOT_CAPACITY - 1] = 'A';
    longest[STRIP_TOPIC_ROOT_CAPACITY] = '\0';
    assert(Strip_buildTopics(&topics, longest) == -EINVAL);
    assert(Strip_parseWebLight("ON 254 153", &state) == 0);
    assert(state.power && state.brightness == 254 && state.colorTemp == 153);
    assert(Strip_parseWebLight("OFF 1 500", &state) == 0);
    assert(!state.power && state.brightness == 1 && state.colorTemp == 500);
    assert(Strip_parseWebLight("ON 0 500", &state) == -EINVAL);
    assert(Strip_parseWebLight("ON 50 501", &state) == -EINVAL);
    assert(Strip_parseWebLight("ON 999999999999999999999 300", &state) == -EINVAL);
    assert(Strip_parseWebLight("ON 50 300 extra", &state) == -EINVAL);
    assert(Strip_parseWebLight("TOGGLE 50 300", &state) == -EINVAL);
    assert(!state.power && state.brightness == 1 && state.colorTemp == 500);
}

static void alexaTemperatureEndpoints(void)
{
    const struct
    {
        uint16_t input;
        uint16_t expected;
    } cases[] = {
        { 153, 153 }, { 204, 204 }, { 205, 153 }, { 206, 153 }, { 207, 153 }, { 208, 208 },
        { 300, 300 }, { 416, 416 }, { 417, 500 }, { 418, 500 }, { 419, 500 }, { 420, 420 }, { 500, 500 },
    };
    const struct
    {
        const char *topic;
        const char *format;
        bool power;
    } formats[] = {
        { STRIP_COMMAND_PREFIX "colorTemp", "%u", false },
        { STRIP_COMMAND_PREFIX "colorTempWithOnOff", "%u", true },
        { STRIP_COMMAND_PREFIX "Backlog0", "Fade2 1; Speed2 6; CT %u", true },
        { STRIP_HA_COMMAND, "{\"color_temp\":%u}", false },
        { STRIP_HA_COMMAND, "{\"color\":{\"temp\":%u}}", false },
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
    {
        for (size_t j = 0; j < sizeof(formats) / sizeof(formats[0]); ++j)
        {
            char payload[80];
            char reported[128];
            char expectedCt[32];
            snprintf(payload, sizeof(payload), formats[j].format, cases[i].input);
            Strip_command_t command = parse(formats[j].topic, payload, 0);
            assert(command.state.colorTemp == cases[i].expected);
            assert(command.state.power == formats[j].power);
            assert(command.state.brightness == initialState.brightness);
            assert(command.touched[Strip_temperatureField]);
            assert(command.transitionMs == (j == 2 ? 3000U : 0U));
            assert(Strip_formatTasmotaState(&command.state, reported, sizeof(reported)) == 0);
            snprintf(expectedCt, sizeof(expectedCt), "\"CT\":%u}", cases[i].expected);
            assert(strstr(reported, expectedCt) != NULL);
        }
    }
    const char *const otherTopics[] = {
        STRIP_COMMAND_PREFIX "POWER", STRIP_COMMAND_PREFIX "brightness", STRIP_COMMAND_PREFIX "STATE",
    };
    const char *const otherPayloads[] = { "ON", "100", "" };
    for (size_t i = 0; i < 2; ++i)
    {
        Strip_state_t current = initialState;
        current.colorTemp = i == 0 ? 206 : 418;
        for (size_t j = 0; j < sizeof(otherTopics) / sizeof(otherTopics[0]); ++j)
        {
            char payload[8];
            Strip_command_t command;
            strcpy(payload, otherPayloads[j]);
            assert(Strip_parseCommand(otherTopics[j], payload, strlen(payload), &current, &command) == 0);
            assert(command.state.colorTemp == current.colorTemp);
        }
        char payload[32];
        snprintf(payload, sizeof(payload), "ON 50 %u", current.colorTemp);
        Strip_state_t webState;
        assert(Strip_parseWebLight(payload, &webState) == 0);
        assert(webState.colorTemp == current.colorTemp);
    }
}

static void automationCommands(void)
{
    Strip_command_t command = parse(STRIP_COMMAND_PREFIX "STATE", "", 0);
    char json[128];

    assert(command.stateRequest && !command.state.power);
    for (size_t i = 0; i < Strip_fieldCount; ++i)
    {
        assert(!command.touched[i]);
    }
    Strip_state_t onState = { .power = true, .brightness = 200, .colorTemp = 300 };
    char empty[] = "";
    assert(Strip_parseCommand(STRIP_COMMAND_PREFIX "STATE", empty, 0, &onState, &command) == 0);
    assert(command.stateRequest && command.state.power && command.state.brightness == 200 &&
           command.state.colorTemp == 300 && command.transitionMs == 0);
    command = parse(STRIP_COMMAND_PREFIX "Backlog0", "Dimmer 50; CT 500", 0);
    assert(command.state.power && command.state.brightness == 127 && command.state.colorTemp == 500);
    assert(Strip_formatTasmotaState(&command.state, json, sizeof(json)) == 0);
    assert(strcmp(json, "{\"POWER\":\"ON\",\"Dimmer\":50,\"CT\":500}") == 0);
    assert(Strip_formatTasmotaState(&command.state, json, 4) == -ENOSPC);
    command = parse(STRIP_COMMAND_PREFIX "Backlog0", "Fade2 1; Speed2 6; Dimmer 15; Fade2 1; Speed2 6; CT 500", 0);
    assert(command.state.power && command.state.brightness == 38 && command.state.colorTemp == 500);
    assert(command.transitionMs == 3000);
    command = parse(STRIP_COMMAND_PREFIX "Backlog0", "Fade2 0; Power OFF", 0);
    assert(!command.state.power && command.transitionMs == 0);
    command = parse(STRIP_COMMAND_PREFIX "Backlog0", "fade2 1; speed2 40; ct 153", 0);
    assert(command.state.power && command.state.colorTemp == 153 && command.transitionMs == 20000);
    command = parse(STRIP_COMMAND_PREFIX "Backlog0", "Dimmer 0", 0);
    assert(!command.state.power && command.state.brightness == initialState.brightness);
    for (unsigned int dimmer = 1; dimmer <= 100; ++dimmer)
    {
        char text[32];
        char expected[32];
        snprintf(text, sizeof(text), "Dimmer %u", dimmer);
        command = parse(STRIP_COMMAND_PREFIX "Backlog0", text, 0);
        assert(Strip_formatTasmotaState(&command.state, json, sizeof(json)) == 0);
        snprintf(expected, sizeof(expected), "\"Dimmer\":%u,", dimmer);
        assert(strstr(json, expected) != NULL);
    }
    (void)parse(STRIP_COMMAND_PREFIX "Backlog0", "Fade2 2; Dimmer 50", -EINVAL);
    (void)parse(STRIP_COMMAND_PREFIX "Backlog0", "Speed2 0; CT 300", -EINVAL);
    (void)parse(STRIP_COMMAND_PREFIX "Backlog0", "Speed2 41; CT 300", -EINVAL);
    (void)parse(STRIP_COMMAND_PREFIX "Backlog0", "Dimmer 101", -EINVAL);
    (void)parse(STRIP_COMMAND_PREFIX "Backlog0", "Power ON; CT 501", -EINVAL);
    (void)parse(STRIP_COMMAND_PREFIX "Backlog0", "Power ON; Unknown 1", -ENOTSUP);
    (void)parse(STRIP_COMMAND_PREFIX "Backlog0", "Fade2 1", -ENOTSUP);
    (void)parse(STRIP_COMMAND_PREFIX "Backlog0", "", -EINVAL);
    (void)parse(STRIP_COMMAND_PREFIX "POWER", "", -EINVAL);
    (void)parse(STRIP_COMMAND_PREFIX "STATE", "ON", -EINVAL);
    char invalid[] = "Dimmer 50; CT bad";
    Strip_command_t before;
    memset(&command, 0x5a, sizeof(command));
    memcpy(&before, &command, sizeof(before));
    assert(Strip_parseCommand(STRIP_COMMAND_PREFIX "Backlog0", invalid, strlen(invalid), &initialState, &command) ==
           -EINVAL);
    assert(memcmp(&before, &command, sizeof(command)) == 0);
}

static void fadeFrames(void)
{
    Strip_fade_t fade = { .start = { 990000, 0 }, .target = { 0, 990000 }, .startedMs = 100, .durationMs = 3000 };
    Strip_pwm_t frame = Strip_fadePwm(&fade, 0);
    assert(frame.warmNs == 990000 && frame.coolNs == 0);
    frame = Strip_fadePwm(&fade, 1600);
    assert(frame.warmNs == 490000 && frame.coolNs == 500000);
    for (int64_t now = 100; now <= 3100; ++now)
    {
        frame = Strip_fadePwm(&fade, now);
        assert(frame.warmNs + frame.coolNs == 990000);
        assert(frame.warmNs % 10000 == 0 && frame.coolNs % 10000 == 0);
    }
    frame = Strip_fadePwm(&fade, 3100);
    assert(frame.warmNs == 0 && frame.coolNs == 990000);
    fade.durationMs = 0;
    frame = Strip_fadePwm(&fade, 100);
    assert(frame.warmNs == 0 && frame.coolNs == 990000);
    fade.start = (Strip_pwm_t){ 10000, 0 };
    fade.target = (Strip_pwm_t){ 0, 10000 };
    fade.durationMs = 1000;
    for (int64_t now = 100; now <= 1100; ++now)
    {
        frame = Strip_fadePwm(&fade, now);
        assert(frame.warmNs + frame.coolNs == 10000);
        assert(frame.warmNs % 10000 == 0 && frame.coolNs % 10000 == 0);
    }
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
    assert((pulses.warmNs == 80000) && (pulses.coolNs == 110000));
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
    configurableTopicsAndWebInput();
    scalarCommands();
    jsonCommands();
    alexaTemperatureEndpoints();
    automationCommands();
    fadeFrames();
    pwmMixing();
    atomicRejection();
    puts("PASS: scalar/JSON/automation/web commands, fades, atomic rejection and all 88,392 CCT duty combinations");
    return 0;
}
