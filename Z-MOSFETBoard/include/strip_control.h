#ifndef STRIP_CONTROL_H /* CCT state and command API. */
#define STRIP_CONTROL_H /* Prevent repeated inclusion. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define STRIP_TOPIC_ROOT "KitchenLedStrip" /* Existing root retained for MQTT topic compatibility. */
#define STRIP_DEVICE_NAME "CCTLedStrip" /* Generic device and MQTT client identifier. */
#define STRIP_COMMAND_PREFIX "cmnd/" STRIP_TOPIC_ROOT "/" /* Scalar command topic prefix. */
#define STRIP_STATE_PREFIX "stat/" STRIP_TOPIC_ROOT "/" /* Retained scalar state prefix. */
#define STRIP_HA_COMMAND "lights/" STRIP_TOPIC_ROOT "/set" /* Home Assistant JSON command topic. */
#define STRIP_HA_STATE "lights/" STRIP_TOPIC_ROOT "/state" /* Home Assistant JSON state topic. */
#define STRIP_HA_DISCOVERY "homeassistant/light/" STRIP_TOPIC_ROOT "/light/config" /* Discovery topic. */
#define STRIP_BRIGHTNESS_MIN 1 /* Lowest stored brightness, matching the sample. */
#define STRIP_BRIGHTNESS_MAX 254 /* Full-scale brightness, matching the sample. */
#define STRIP_BRIGHTNESS_DEFAULT 127 /* Initial stored brightness while powered off. */
#define STRIP_COLOR_TEMP_MIN 153 /* Cool-white endpoint in mireds. */
#define STRIP_COLOR_TEMP_MAX 454 /* Warm-white endpoint in mireds. */
#define STRIP_MANUAL_CLEAR_MS 5000 /* Retained manual flags clear five seconds after the last command. */
#define STRIP_COMMAND_CAPACITY 512 /* Maximum accepted command bytes, excluding terminator. */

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
    uint16_t colorTemp; /**< Stored color temperature in mireds, 153..454. */
} Strip_state_t;

typedef struct
{
    Strip_state_t state; /**< Fully validated candidate state; never partially committed. */
    bool touched[Strip_fieldCount]; /**< Supported fields supplied by this command. */
} Strip_command_t;

typedef struct
{
    uint32_t warmNs; /**< Warm channel pulse width in nanoseconds. */
    uint32_t coolNs; /**< Cool channel pulse width in nanoseconds. */
} Strip_pwm_t;

/* Parse sample-compatible scalar or JSON commands without altering current state on failure. */
int Strip_parseCommand(const char *topic, /**< NUL-terminated MQTT destination topic. */
                       char *payload, /**< Mutable command buffer with a trailing NUL. */
                       size_t length, /**< Payload bytes, not including the terminator. */
                       const Strip_state_t *current, /**< Last successfully applied hardware state. */
                       Strip_command_t *command); /**< Validated output, usable only when the return value is zero. */

/* Constant-total-duty linear blending in mireds; OFF preserves settings but produces zero pulses. */
Strip_pwm_t Strip_computePwm(const Strip_state_t *state, /**< Validated brightness, temperature and power settings. */
                             uint32_t periodNs); /**< PWM period in nanoseconds. */

#endif
