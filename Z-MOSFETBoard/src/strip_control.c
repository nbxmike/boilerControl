#include "strip_control.h"

#include <zephyr/data/json.h>
#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define STRIP_SCALAR_CAPACITY 64 /* Maximum decoded scalar length including NUL. */

const Strip_state_t Strip_startupState = {
    .power = true,
    .brightness = STRIP_BRIGHTNESS_DEFAULT,
    .colorTemp = STRIP_COLOR_TEMP_MAX,
};

/* Trim scalar commands and JSON string values without mutating the caller's source span. */
static int scalarText(const char *source, /**< Borrowed scalar span. */
                      size_t length, /**< Number of bytes in the span. */
                      char *text, /**< Destination scalar buffer. */
                      size_t capacity) /**< Destination capacity including terminator. */
{
    while ((length > 0) && isspace((unsigned char)*source))
    {
        ++source;
        --length;
    }
    while ((length > 0) && isspace((unsigned char)source[length - 1]))
    {
        --length;
    }
    if ((length == 0) || (length >= capacity) || (memchr(source, '\0', length) != NULL))
    {
        return -EINVAL;
    }
    memcpy(text, source, length);
    text[length] = '\0';
    return 0;
}

static bool equalIgnoreCase(const char *left, /**< Trimmed command text. */
                            const char *right) /**< Comparison text, uppercase. */
{
    while ((*left != '\0') && (*right != '\0'))
    {
        if (toupper((unsigned char)*left) != *right)
        {
            return false;
        }
        ++left;
        ++right;
    }
    return *left == *right;
}

static int booleanText(const char *text, /**< Trimmed sample-compatible boolean text. */
                       bool *value) /**< Decoded power value. */
{
    if (equalIgnoreCase(text, "ON") || equalIgnoreCase(text, "TRUE") || equalIgnoreCase(text, "YES") ||
        (strcmp(text, "1") == 0))
    {
        *value = true;
        return 0;
    }
    if (equalIgnoreCase(text, "OFF") || equalIgnoreCase(text, "FALSE") || equalIgnoreCase(text, "NO") ||
        (strcmp(text, "0") == 0))
    {
        *value = false;
        return 0;
    }
    return -EINVAL;
}

/* Match Python int(float(value)): truncate towards zero, then clamp, but reject non-finite input. */
static int numericText(const char *text, /**< Trimmed decimal numeric text. */
                       uint16_t minimum, /**< Accepted lower endpoint. */
                       uint16_t maximum, /**< Accepted upper endpoint. */
                       uint16_t *value) /**< Clamped and truncated result. */
{
    char *end = NULL; /**< First byte not consumed by numeric conversion. */
    double number = 0; /**< Parsed finite brightness or mired value. */

    /* strtod also accepts hexadecimal floats; the sample's float() does not. */
    if ((strchr(text, 'x') != NULL) || (strchr(text, 'X') != NULL))
    {
        return -EINVAL;
    }
    errno = 0;
    number = strtod(text, &end);
    if ((end == text) || (*end != '\0') || !isfinite(number) || (errno == ERANGE))
    {
        return -EINVAL;
    }
    if (number <= minimum)
    {
        *value = minimum;
    }
    else if (number >= maximum)
    {
        *value = maximum;
    }
    else
    {
        *value = (uint16_t)number;
    }
    return 0;
}

/* JSON keys are compared exactly; the key span is not NUL-terminated, so compare by length. */
static bool keyMatches(const struct json_obj_key_value *member, /**< Borrowed key/value from Zephyr's JSON walker. */
                       const char *name) /**< Expected lowercase command field name. */
{
    return (member->key_len == strlen(name)) && (strncmp(member->key, name, member->key_len) == 0);
}

/* The Zephyr walker tolerates omitted commas; reject them before accepting an application command. */
static int nextMember(struct json_obj *object, /**< Initialized Zephyr JSON object walker. */
                      struct json_obj_key_value *member, /**< Next borrowed member or closing brace. */
                      const char **cursor, /**< End of previous value, or start of the object. */
                      bool *first) /**< Whether no members have been consumed. */
{
    int result = json_obj_next_key_value(object, member); /**< Walker status. */
    const char *limit = NULL; /**< Start of the next key's quote or closing brace. */
    const char *gap = *cursor; /**< Whitespace/separator scan position. */

    if (result < 0)
    {
        return result;
    }
    limit = (member->key == NULL) ? member->value.start : (member->key - 1);
    while ((gap < limit) && isspace((unsigned char)*gap))
    {
        ++gap;
    }
    if (*first)
    {
        if ((gap >= limit) || (*gap != '{'))
        {
            return -EINVAL;
        }
        ++gap;
    }
    else if (member->key != NULL)
    {
        if ((gap >= limit) || (*gap != ','))
        {
            return -EINVAL;
        }
        ++gap;
    }
    while ((gap < limit) && isspace((unsigned char)*gap))
    {
        ++gap;
    }
    if (gap != limit)
    {
        return -EINVAL;
    }
    *first = false;
    *cursor = member->value.end;
    if (member->value.type == JSON_TOK_STRING)
    {
        ++(*cursor);
    }
    return 0;
}

static int tokenText(const struct json_token *token, /**< Raw scalar token supplied by Zephyr. */
                     char *text, /**< Decoded scalar buffer. */
                     size_t capacity) /**< Buffer bytes including NUL. */
{
    if ((token->type != JSON_TOK_STRING) && (token->type != JSON_TOK_NUMBER) && (token->type != JSON_TOK_TRUE) &&
        (token->type != JSON_TOK_FALSE))
    {
        return -EINVAL;
    }
    return scalarText(token->start, (size_t)(token->end - token->start), text, capacity);
}

/* Decode color.temp separately; a top-level color_temp always takes precedence regardless of order. */
static int nestedTemperature(const struct json_token *token, /**< Complete raw color object span. */
                             struct json_token *temperature, /**< Last nested temp token when supplied. */
                             bool *present) /**< Whether a nested temp field was found. */
{
    struct json_obj object = { 0 }; /**< Zephyr parser state for the color object. */
    struct json_obj_key_value member = { 0 }; /**< Borrowed nested member. */
    int result = 0; /**< JSON walker status. */
    const char *cursor = token->start; /**< Next expected separator in the raw color object. */
    bool first = true; /**< First nested member has no preceding comma. */

    if (token->type != JSON_TOK_OBJECT_START)
    {
        return 0;
    }
    result = json_obj_separate_parse_init(&object, token->start, (size_t)(token->end - token->start));
    while (result == 0)
    {
        result = nextMember(&object, &member, &cursor, &first);
        if ((result < 0) || (member.key == NULL))
        {
            break;
        }
        if (keyMatches(&member, "temp"))
        {
            *temperature = member.value;
            *present = true;
        }
    }
    return result;
}

/* Collect fields first, then validate all of them before exposing an updated candidate state. */
static int jsonCommand(char *payload, /**< Mutable JSON object payload. */
                       size_t length, /**< JSON span length. */
                       Strip_command_t *command) /**< Candidate state initialized from current settings. */
{
    struct json_obj object = { 0 }; /**< Top-level Zephyr parser state. */
    struct json_obj_key_value member = { 0 }; /**< Current borrowed member span. */
    struct json_token fields[Strip_fieldCount] = { 0 }; /**< Last value for each supported top-level field. */
    struct json_token nested = { 0 }; /**< Optional nested color.temp token. */
    bool hasNested = false; /**< Whether color.temp was supplied. */
    bool first = true; /**< First top-level member has no preceding comma. */
    const char *cursor = payload; /**< Raw top-level separator validation position. */
    char text[STRIP_SCALAR_CAPACITY]; /**< Decoded scalar storage. */
    int result = json_obj_separate_parse_init(&object, payload, length); /**< Parse/validation status. */

    while (result == 0)
    {
        result = nextMember(&object, &member, &cursor, &first);
        if (result < 0)
        {
            return result;
        }
        if (member.key == NULL)
        {
            /* Do not accept trailing garbage or multiple objects as a single command. */
            const char *tail = member.value.end; /**< First byte after the closing brace. */
            while ((tail < (payload + length)) && isspace((unsigned char)*tail))
            {
                ++tail;
            }
            if (tail != (payload + length))
            {
                return -EINVAL;
            }
            break;
        }
        if (keyMatches(&member, "state"))
        {
            fields[Strip_powerField] = member.value;
            command->touched[Strip_powerField] = true;
        }
        else if (keyMatches(&member, "brightness"))
        {
            fields[Strip_brightnessField] = member.value;
            command->touched[Strip_brightnessField] = true;
        }
        else if (keyMatches(&member, "color_temp"))
        {
            fields[Strip_temperatureField] = member.value;
            command->touched[Strip_temperatureField] = true;
        }
        else if (keyMatches(&member, "color"))
        {
            hasNested = false;
            result = nestedTemperature(&member.value, &nested, &hasNested);
        }
    }
    if (result < 0)
    {
        return result;
    }
    if (!command->touched[Strip_temperatureField] && hasNested)
    {
        fields[Strip_temperatureField] = nested;
        command->touched[Strip_temperatureField] = true;
    }
    if (command->touched[Strip_powerField])
    {
        result = tokenText(&fields[Strip_powerField], text, sizeof(text));
        if (result == 0)
        {
            if (fields[Strip_powerField].type == JSON_TOK_NUMBER)
            {
                char *end = NULL; /**< End of JSON numeric boolean conversion. */
                double number = strtod(text, &end); /**< Python-style numeric truth value. */
                if ((end == text) || (*end != '\0') || !isfinite(number))
                {
                    return -EINVAL;
                }
                command->state.power = number != 0;
            }
            else
            {
                result = booleanText(text, &command->state.power);
            }
        }
        if (result < 0)
        {
            return result;
        }
    }
    if (command->touched[Strip_brightnessField])
    {
        result = tokenText(&fields[Strip_brightnessField], text, sizeof(text));
        if (result == 0)
        {
            result = numericText(text, STRIP_BRIGHTNESS_MIN, STRIP_BRIGHTNESS_MAX, &command->state.brightness);
        }
        if (result < 0)
        {
            return result;
        }
    }
    if (command->touched[Strip_temperatureField])
    {
        result = tokenText(&fields[Strip_temperatureField], text, sizeof(text));
        if (result == 0)
        {
            result = numericText(text, STRIP_COLOR_TEMP_MIN, STRIP_COLOR_TEMP_MAX, &command->state.colorTemp);
        }
        if (result < 0)
        {
            return result;
        }
    }
    return (command->touched[Strip_powerField] || command->touched[Strip_brightnessField] ||
            command->touched[Strip_temperatureField])
               ? 0
               : -ENOTSUP;
}

static int tasmotaInteger(const char *text, uint16_t minimum, uint16_t maximum, uint16_t *value)
{
    unsigned long number = 0;
    char *end = NULL;

    if ((*text < '0') || (*text > '9'))
    {
        return -EINVAL;
    }
    errno = 0;
    number = strtoul(text, &end, 10);
    if ((*end != '\0') || (errno == ERANGE) || (number < minimum) || (number > maximum))
    {
        return -EINVAL;
    }
    *value = (uint16_t)number;
    return 0;
}

/* Backlog0 is an atomic light update, with one-shot Fade2/Speed2 prefixes per light command. */
static int tasmotaBacklog(char *payload, Strip_command_t *command)
{
    char *entry = payload;
    bool fade = false;
    uint16_t speed = 1;
    bool actionable = false;

    while (entry != NULL)
    {
        char text[STRIP_SCALAR_CAPACITY];
        char *next = strchr(entry, ';');
        char *argument = NULL;
        uint16_t value = 0;
        int result = 0;

        if (next != NULL)
        {
            *next++ = '\0';
        }
        result = scalarText(entry, strlen(entry), text, sizeof(text));
        if (result < 0)
        {
            return result;
        }
        argument = text;
        while ((*argument != '\0') && !isspace((unsigned char)*argument))
        {
            ++argument;
        }
        if (*argument == '\0')
        {
            return -EINVAL;
        }
        *argument++ = '\0';
        while (isspace((unsigned char)*argument))
        {
            ++argument;
        }
        if (equalIgnoreCase(text, "FADE2"))
        {
            result = tasmotaInteger(argument, 0, 1, &value);
            fade = value != 0;
        }
        else if (equalIgnoreCase(text, "SPEED2"))
        {
            result = tasmotaInteger(argument, 1, 40, &speed);
        }
        else
        {
            if (equalIgnoreCase(text, "POWER"))
            {
                result = booleanText(argument, &command->state.power);
                command->touched[Strip_powerField] = true;
            }
            else if (equalIgnoreCase(text, "DIMMER"))
            {
                result = tasmotaInteger(argument, 0, 100, &value);
                if (result == 0)
                {
                    command->state.power = value != 0;
                    if (value != 0)
                    {
                        command->state.brightness = (value * STRIP_BRIGHTNESS_MAX + 50U) / 100U;
                    }
                    command->touched[Strip_brightnessField] = true;
                }
            }
            else if (equalIgnoreCase(text, "CT"))
            {
                result =
                    tasmotaInteger(argument, STRIP_COLOR_TEMP_MIN, STRIP_COLOR_TEMP_MAX, &command->state.colorTemp);
                command->state.power = true;
                command->touched[Strip_temperatureField] = true;
            }
            else
            {
                return -ENOTSUP;
            }
            command->transitionMs = fade ? speed * 500U : 0U;
            fade = false;
            speed = 1;
            actionable = true;
        }
        if (result < 0)
        {
            return result;
        }
        entry = next;
    }
    return actionable ? 0 : -ENOTSUP;
}

int Strip_parseCommand(const char *topic, /**< MQTT command topic. */
                       char *payload, /**< NUL-terminated command payload. */
                       size_t length, /**< Payload bytes excluding terminator. */
                       const Strip_state_t *current, /**< Current accepted target settings. */
                       Strip_command_t *command) /**< Validated candidate command. */
{
    Strip_command_t candidate = { 0 }; /**< Private state preventing partial updates after validation failure. */
    char text[STRIP_SCALAR_CAPACITY]; /**< Trimmed scalar command storage. */
    int result = 0; /**< Command decoding status. */
    bool withOnOff = false; /**< Whether the scalar topic explicitly turns power on. */

    if ((topic == NULL) || (payload == NULL) || (current == NULL) || (command == NULL) ||
        (length > STRIP_COMMAND_CAPACITY) || (memchr(payload, '\0', length) != NULL))
    {
        return -EINVAL;
    }
    candidate.state = *current;
    if (strcmp(topic, STRIP_COMMAND_PREFIX "STATE") == 0)
    {
        if (length != 0)
        {
            return -EINVAL;
        }
        candidate.stateRequest = true;
    }
    else if (length == 0)
    {
        return -EINVAL;
    }
    else if (strcmp(topic, STRIP_COMMAND_PREFIX "Backlog0") == 0)
    {
        result = tasmotaBacklog(payload, &candidate);
    }
    else if (strcmp(topic, STRIP_HA_COMMAND) == 0)
    {
        result = jsonCommand(payload, length, &candidate);
    }
    else
    {
        result = scalarText(payload, length, text, sizeof(text));
        if (result < 0)
        {
            return result;
        }
        if ((strcmp(topic, STRIP_COMMAND_PREFIX "POWER") == 0) || (strcmp(topic, STRIP_COMMAND_PREFIX "SET") == 0))
        {
            result = booleanText(text, &candidate.state.power);
            candidate.touched[Strip_powerField] = true;
        }
        else if ((strcmp(topic, STRIP_COMMAND_PREFIX "brightness") == 0) ||
                 (strcmp(topic, STRIP_COMMAND_PREFIX "brightnessWithOnOff") == 0))
        {
            result = numericText(text, STRIP_BRIGHTNESS_MIN, STRIP_BRIGHTNESS_MAX, &candidate.state.brightness);
            candidate.touched[Strip_brightnessField] = true;
            withOnOff = strcmp(topic, STRIP_COMMAND_PREFIX "brightnessWithOnOff") == 0;
        }
        else if ((strcmp(topic, STRIP_COMMAND_PREFIX "colorTemp") == 0) ||
                 (strcmp(topic, STRIP_COMMAND_PREFIX "colorTempWithOnOff") == 0))
        {
            result = numericText(text, STRIP_COLOR_TEMP_MIN, STRIP_COLOR_TEMP_MAX, &candidate.state.colorTemp);
            candidate.touched[Strip_temperatureField] = true;
            withOnOff = strcmp(topic, STRIP_COMMAND_PREFIX "colorTempWithOnOff") == 0;
        }
        else
        {
            result = -ENOTSUP;
        }
        if (withOnOff && (result == 0))
        {
            candidate.state.power = true;
        }
    }
    if (result == 0)
    {
        *command = candidate;
    }
    return result;
}

Strip_pwm_t Strip_computePwm(const Strip_state_t *state, /**< Validated light settings. */
                             uint32_t periodNs) /**< Hardware period in nanoseconds. */
{
    Strip_pwm_t pulses = { 0 }; /**< Computed output pulse widths, initially off. */
    uint64_t totalNs = 0; /**< Combined duty in nanoseconds using overflow-safe arithmetic. */
    uint32_t warmFraction = 0; /**< Warm mix numerator in mireds. */
    const uint32_t temperatureSpan = STRIP_COLOR_TEMP_MAX - STRIP_COLOR_TEMP_MIN; /**< Mix denominator. */

    if ((state == NULL) || !state->power || (state->brightness < STRIP_BRIGHTNESS_MIN) ||
        (state->brightness > STRIP_BRIGHTNESS_MAX) || (state->colorTemp < STRIP_COLOR_TEMP_MIN) ||
        (state->colorTemp > STRIP_COLOR_TEMP_MAX))
    {
        return pulses;
    }

    totalNs = ((uint64_t)periodNs * state->brightness) / STRIP_BRIGHTNESS_MAX;
    warmFraction = state->colorTemp - STRIP_COLOR_TEMP_MIN;
    pulses.warmNs = (uint32_t)((totalNs * warmFraction) / temperatureSpan);
    pulses.coolNs = (uint32_t)(totalNs - pulses.warmNs);
    return pulses;
}

Strip_pwm_t Strip_fadePwm(const Strip_fade_t *fade, int64_t nowMs)
{
    Strip_pwm_t pulses = fade->start;
    int64_t elapsed = nowMs - fade->startedMs;

    if ((fade->durationMs == 0) || (elapsed >= fade->durationMs))
    {
        return fade->target;
    }
    if (elapsed > 0)
    {
        pulses.warmNs += ((int64_t)fade->target.warmNs - fade->start.warmNs) * elapsed / fade->durationMs;
        pulses.coolNs += ((int64_t)fade->target.coolNs - fade->start.coolNs) * elapsed / fade->durationMs;
    }
    return pulses;
}

int Strip_formatTasmotaState(const Strip_state_t *state, char *payload, size_t capacity)
{
    unsigned int dimmer = (state->brightness * 100U + STRIP_BRIGHTNESS_MAX / 2U) / STRIP_BRIGHTNESS_MAX;
    int length = snprintf(payload, capacity, "{\"POWER\":\"%s\",\"Dimmer\":%u,\"CT\":%u}", state->power ? "ON" : "OFF",
                          dimmer, state->colorTemp);

    return ((length < 0) || ((size_t)length >= capacity)) ? -ENOSPC : 0;
}
