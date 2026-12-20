#ifndef STRIP_CONTROL_H /* CCT state and command API. */
#define STRIP_CONTROL_H /* Prevent repeated inclusion. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define STRIP_TOPIC_ROOT "ZThreadedCCT" /* Isolated default topic root for threaded-controller testing. */
#define STRIP_DEVICE_NAME "ZThreadedCCT" /* Distinct discovery device and MQTT client identifier. */
#define STRIP_COMMAND_PREFIX "cmnd/" STRIP_TOPIC_ROOT "/" /* Scalar command topic prefix. */
#define STRIP_STATE_PREFIX "stat/" STRIP_TOPIC_ROOT "/" /* Retained scalar state prefix. */
#define STRIP_HA_COMMAND "lights/" STRIP_TOPIC_ROOT "/set" /* Home Assistant JSON command topic. */
#define STRIP_HA_STATE "lights/" STRIP_TOPIC_ROOT "/state" /* Home Assistant JSON state topic. */
#define STRIP_HA_DISCOVERY "homeassistant/light/" STRIP_TOPIC_ROOT "/light/config" /* Discovery topic. */
#define STRIP_TASMOTA_RESULT STRIP_STATE_PREFIX "RESULT" /* Tasmota-compatible command result topic. */
#define STRIP_TASMOTA_STATE "tele/" STRIP_TOPIC_ROOT "/STATE" /* Tasmota-compatible telemetry topic. */
#define STRIP_BRIGHTNESS_MIN 1 /* Lowest stored brightness, matching the sample. */
#define STRIP_BRIGHTNESS_MAX 254 /* Full-scale brightness, matching the sample. */
#define STRIP_BRIGHTNESS_DEFAULT 50 /* Startup brightness on the 1..254 scale. */
#define STRIP_COLOR_TEMP_MIN 153 /* Cool-white endpoint in mireds. */
#define STRIP_COLOR_TEMP_MAX 500 /* Warm-white endpoint used by the kitchen automations. */
#define STRIP_MANUAL_CLEAR_MS 5000 /* Retained manual flags clear five seconds after the last command. */
#define STRIP_COMMAND_CAPACITY 512 /* Maximum accepted command bytes, excluding terminator. */
#define STRIP_TOPIC_ROOT_CAPACITY 41 /* Topic root plus NUL; ASCII letters, digits, underscore and hyphen. */
#define STRIP_TOPIC_CAPACITY 128 /* Maximum bytes in a built MQTT topic. */
#define STRIP_COMMAND_TOPIC_COUNT 9 /* Number of accepted command topics. */

typedef enum
{
    Strip_powerField, /* Manual power flag index. */
    Strip_brightnessField, /* Manual brightness flag index. */
    Strip_temperatureField, /* Manual color-temperature flag index. */
    Strip_fieldCount /* Number of independently timed manual flags. */
} Strip_field_t;

typedef struct
{
    bool power; /**< Whether either LED output may emit light. */
    uint16_t brightness; /**< Stored brightness in the sample's 1..254 scale. */
    uint16_t colorTemp; /**< Stored color temperature in mireds, 153..500. */
} Strip_state_t;

extern const Strip_state_t Strip_startupState; /**< Initial light settings applied on each boot. */

typedef struct
{
    char root[STRIP_TOPIC_ROOT_CAPACITY];
    char commands[STRIP_COMMAND_TOPIC_COUNT][STRIP_TOPIC_CAPACITY];
    char manual[Strip_fieldCount][STRIP_TOPIC_CAPACITY];
    char power[STRIP_TOPIC_CAPACITY];
    char brightness[STRIP_TOPIC_CAPACITY];
    char colorTemp[STRIP_TOPIC_CAPACITY];
    char haState[STRIP_TOPIC_CAPACITY];
    char discovery[STRIP_TOPIC_CAPACITY];
    char result[STRIP_TOPIC_CAPACITY];
    char telemetry[STRIP_TOPIC_CAPACITY];
} Strip_topics_t;

/** Builds all MQTT topics associated with a validated topic root. */
int Strip_buildTopics(Strip_topics_t *topics, const char *root);
/** Validates the bounded ASCII topic-root syntax. */
bool Strip_validTopicRoot(const char *root);
/** Maps an exact command topic to its canonical command name. */
const char *Strip_canonicalCommand(const Strip_topics_t *topics, const char *topic);
/** Parses the web form's power, brightness, and color-temperature fields. */
int Strip_parseWebLight(const char *text, Strip_state_t *state);

typedef struct
{
    Strip_state_t state; /**< Fully validated candidate state; never partially committed. */
    bool touched[Strip_fieldCount]; /**< Supported fields supplied by this command. */
    bool stateRequest; /**< Read-only STATE request; never touches PWM or manual flags. */
    uint32_t transitionMs; /**< One-shot fade duration; zero applies immediately. */
} Strip_command_t;

typedef struct
{
    uint32_t warmNs; /**< Warm channel pulse width in nanoseconds. */
    uint32_t coolNs; /**< Cool channel pulse width in nanoseconds. */
} Strip_pwm_t;

typedef struct
{
    Strip_pwm_t start;
    Strip_pwm_t target;
    int64_t startedMs;
    uint32_t durationMs;
} Strip_fade_t;

/** Parses a scalar, JSON, Backlog0, or read-only STATE command atomically. */
int Strip_parseCommand(const char *topic, /**< NUL-terminated MQTT destination topic. */
                       char *payload, /**< Mutable command buffer with a trailing NUL. */
                       size_t length, /**< Payload bytes, not including the terminator. */
                       const Strip_state_t *current, /**< Last accepted target settings. */
                       Strip_command_t *command); /**< Validated output, usable only when the return value is zero. */

/** Converts brightness and mireds to constant-duty warm/cool PWM pulses. */
Strip_pwm_t Strip_computePwm(const Strip_state_t *state, /**< Validated brightness, temperature and power settings. */
                             uint32_t periodNs); /**< PWM period in nanoseconds. */

/** Interpolates both PWM channels at the supplied monotonic time. */
Strip_pwm_t Strip_fadePwm(const Strip_fade_t *fade, int64_t nowMs);

/** Formats POWER/Dimmer/CT JSON for existing automation consumers. */
int Strip_formatTasmotaState(const Strip_state_t *state, char *payload, size_t capacity);

#endif
