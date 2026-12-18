#include "status_display.h"

#include <zephyr/device.h>
#include <zephyr/display/cfb.h>
#include <zephyr/kernel.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#define STRIP_DISPLAY_FONT_FIRST_CHAR 32 /* First ASCII code supported by the display font. */
#define STRIP_DISPLAY_FONT_LAST_CHAR 126 /* Last ASCII code supported by the display font. */
#define STRIP_DISPLAY_FONT_WIDTH 5 /* Glyph width in pixels. */
#define STRIP_DISPLAY_FONT_HEIGHT 7 /* Glyph height in pixels. */
#define STRIP_DISPLAY_LINE_COUNT 4 /* Number of status lines drawn per refresh. */
#define STRIP_DISPLAY_LINE_SPACING 16 /* Vertical distance between status lines, in pixels. */
#define STRIP_DISPLAY_REFRESH_MS 15000 /* Maximum interval between unchanged status refreshes. */
#define STRIP_DISPLAY_WIDTH 128 /* OLED display width in pixels. */
#define STRIP_DISPLAY_CHARACTER_ADVANCE (STRIP_DISPLAY_FONT_WIDTH + 1) /* Horizontal step between glyphs. */

static const uint8_t statusFont[STRIP_DISPLAY_FONT_LAST_CHAR - STRIP_DISPLAY_FONT_FIRST_CHAR + 1]
                              [STRIP_DISPLAY_FONT_WIDTH] /**< Sparse glyph columns indexed by ASCII character. */ =
    {
        [' ' - STRIP_DISPLAY_FONT_FIRST_CHAR] = {0x00, 0x00, 0x00, 0x00, 0x00},
        [':' - STRIP_DISPLAY_FONT_FIRST_CHAR] = {0x00, 0x36, 0x36, 0x00, 0x00},
        ['.' - STRIP_DISPLAY_FONT_FIRST_CHAR] = {0x00, 0x60, 0x60, 0x00, 0x00},
        ['0' - STRIP_DISPLAY_FONT_FIRST_CHAR] = {0x3e, 0x51, 0x49, 0x45, 0x3e},
        ['1' - STRIP_DISPLAY_FONT_FIRST_CHAR] = {0x00, 0x42, 0x7f, 0x40, 0x00},
        ['2' - STRIP_DISPLAY_FONT_FIRST_CHAR] = {0x42, 0x61, 0x51, 0x49, 0x46},
        ['3' - STRIP_DISPLAY_FONT_FIRST_CHAR] = {0x21, 0x41, 0x45, 0x4b, 0x31},
        ['4' - STRIP_DISPLAY_FONT_FIRST_CHAR] = {0x18, 0x14, 0x12, 0x7f, 0x10},
        ['5' - STRIP_DISPLAY_FONT_FIRST_CHAR] = {0x27, 0x45, 0x45, 0x45, 0x39},
        ['6' - STRIP_DISPLAY_FONT_FIRST_CHAR] = {0x3c, 0x4a, 0x49, 0x49, 0x30},
        ['7' - STRIP_DISPLAY_FONT_FIRST_CHAR] = {0x01, 0x71, 0x09, 0x05, 0x03},
        ['8' - STRIP_DISPLAY_FONT_FIRST_CHAR] = {0x36, 0x49, 0x49, 0x49, 0x36},
        ['9' - STRIP_DISPLAY_FONT_FIRST_CHAR] = {0x06, 0x49, 0x49, 0x29, 0x1e},
        ['B' - STRIP_DISPLAY_FONT_FIRST_CHAR] = {0x7f, 0x49, 0x49, 0x49, 0x36},
        ['D' - STRIP_DISPLAY_FONT_FIRST_CHAR] = {0x7f, 0x41, 0x41, 0x22, 0x1c},
        ['F' - STRIP_DISPLAY_FONT_FIRST_CHAR] = {0x7f, 0x09, 0x09, 0x09, 0x01},
        ['M' - STRIP_DISPLAY_FONT_FIRST_CHAR] = {0x7f, 0x02, 0x0c, 0x02, 0x7f},
        ['N' - STRIP_DISPLAY_FONT_FIRST_CHAR] = {0x7f, 0x04, 0x08, 0x10, 0x7f},
        ['O' - STRIP_DISPLAY_FONT_FIRST_CHAR] = {0x3e, 0x41, 0x41, 0x41, 0x3e},
        ['Q' - STRIP_DISPLAY_FONT_FIRST_CHAR] = {0x3e, 0x41, 0x51, 0x21, 0x5e},
        ['T' - STRIP_DISPLAY_FONT_FIRST_CHAR] = {0x01, 0x01, 0x7f, 0x01, 0x01},
        ['U' - STRIP_DISPLAY_FONT_FIRST_CHAR] = {0x3f, 0x40, 0x40, 0x40, 0x3f},
        ['d' - STRIP_DISPLAY_FONT_FIRST_CHAR] = {0x38, 0x44, 0x44, 0x48, 0x7f},
        ['i' - STRIP_DISPLAY_FONT_FIRST_CHAR] = {0x00, 0x44, 0x7d, 0x40, 0x00},
        ['n' - STRIP_DISPLAY_FONT_FIRST_CHAR] = {0x7c, 0x08, 0x04, 0x04, 0x78},
        ['o' - STRIP_DISPLAY_FONT_FIRST_CHAR] = {0x38, 0x44, 0x44, 0x44, 0x38},
        ['p' - STRIP_DISPLAY_FONT_FIRST_CHAR] = {0x7c, 0x14, 0x14, 0x14, 0x08},
        ['r' - STRIP_DISPLAY_FONT_FIRST_CHAR] = {0x7c, 0x08, 0x04, 0x04, 0x08},
        ['t' - STRIP_DISPLAY_FONT_FIRST_CHAR] = {0x04, 0x3f, 0x44, 0x40, 0x20},
        ['w' - STRIP_DISPLAY_FONT_FIRST_CHAR] = {0x7c, 0x20, 0x18, 0x20, 0x7c},
    };

FONT_ENTRY_DEFINE(stripStatusFont, STRIP_DISPLAY_FONT_WIDTH, STRIP_DISPLAY_FONT_HEIGHT, CFB_FONT_MONO_VPACKED,
                  statusFont, STRIP_DISPLAY_FONT_FIRST_CHAR, STRIP_DISPLAY_FONT_LAST_CHAR); /**< Registered OLED font. */

static const struct device *const statusDisplay = DEVICE_DT_GET(DT_CHOSEN(zephyr_display)); /**< Configured OLED device. */
static Strip_display_state_t previousState; /**< Last successfully rendered status snapshot. */
static int64_t previousUpdateMs; /**< Uptime of the last successful framebuffer update. */
static uint16_t horizontalOffset; /**< Horizontal text position for the next refresh. */
static bool framebufferReady; /**< True after framebuffer initialization succeeds. */
static bool hasPreviousState; /**< True after a complete status snapshot has been rendered. */

/** Reports whether display-visible status differs from the last rendered snapshot. */
static bool stateChanged(const Strip_display_state_t *state)
{
    return !hasPreviousState || (strcmp(state->ipAddress, previousState.ipAddress) != 0) ||
           (state->mqttUp != previousState.mqttUp) || (state->power != previousState.power) ||
           (state->brightness != previousState.brightness) || (state->mireds != previousState.mireds);
}

/** Initializes the OLED framebuffer, font, and text rendering settings. */
int Strip_statusDisplayInit(void)
{
    int result = 0;

    if (framebufferReady)
    {
        cfb_framebuffer_deinit(statusDisplay);
        framebufferReady = false;
    }
    hasPreviousState = false;
    horizontalOffset = 0;
    if (!device_is_ready(statusDisplay))
    {
        result = device_init(statusDisplay);
        if (result < 0)
        {
            return result;
        }
    }
    result = display_set_pixel_format(statusDisplay, PIXEL_FORMAT_MONO10);
    if (result != 0)
    {
        result = display_set_pixel_format(statusDisplay, PIXEL_FORMAT_MONO01);
    }
    if (result != 0)
    {
        return result;
    }
    result = cfb_framebuffer_init(statusDisplay);
    if (result < 0)
    {
        return result;
    }
    framebufferReady = true;
    result = cfb_framebuffer_set_font(statusDisplay, 0);
    if (result == 0)
    {
        result = cfb_set_kerning(statusDisplay, 1);
    }
    if (result == 0)
    {
        result = cfb_framebuffer_clear(statusDisplay, false);
    }
    if (result == 0)
    {
        result = cfb_framebuffer_finalize(statusDisplay);
    }
    if (result == 0)
    {
        result = display_blanking_off(statusDisplay);
        if (result == -ENOSYS)
        {
            result = 0;
        }
    }
    if (result < 0)
    {
        cfb_framebuffer_deinit(statusDisplay);
        framebufferReady = false;
        return result;
    }
    return 0;
}

/** Draws changed or periodically refreshed network and light status on the OLED. */
int Strip_statusDisplayUpdate(const Strip_display_state_t *state)
{
    char mqttLine[16];
    char applicationLine[24];
    char temperatureLine[16];
    const char *lines[STRIP_DISPLAY_LINE_COUNT];
    size_t maxWidth = 0;
    const int64_t nowMs = k_uptime_get();
    int result = 0;

    if (!framebufferReady)
    {
        return -ENODEV;
    }
    if ((state == NULL) || (memchr(state->ipAddress, '\0', sizeof(state->ipAddress)) == NULL))
    {
        return -EINVAL;
    }
    if (!stateChanged(state) && ((nowMs - previousUpdateMs) < STRIP_DISPLAY_REFRESH_MS))
    {
        return 0;
    }
    result = snprintf(mqttLine, sizeof(mqttLine), "MQTT %s", state->mqttUp ? "Up" : "Down");
    if ((result < 0) || ((size_t)result >= sizeof(mqttLine)))
    {
        return -ENOSPC;
    }
    result = snprintf(applicationLine, sizeof(applicationLine), "%s Brt:%u", state->power ? "ON" : "OFF",
                      (unsigned int)state->brightness);
    if ((result < 0) || ((size_t)result >= sizeof(applicationLine)))
    {
        return -ENOSPC;
    }
    result = snprintf(temperatureLine, sizeof(temperatureLine), "Mir:%u", (unsigned int)state->mireds);
    if ((result < 0) || ((size_t)result >= sizeof(temperatureLine)))
    {
        return -ENOSPC;
    }

    lines[0] = state->ipAddress;
    lines[1] = mqttLine;
    lines[2] = applicationLine;
    lines[3] = temperatureLine;
    for (size_t i = 0; i < STRIP_DISPLAY_LINE_COUNT; i++)
    {
        const size_t length = strlen(lines[i]);
        const size_t width = length == 0 ? 0 : (length * STRIP_DISPLAY_CHARACTER_ADVANCE) - 1;

        if (width > maxWidth)
        {
            maxWidth = width;
        }
    }
    if (maxWidth > STRIP_DISPLAY_WIDTH)
    {
        return -ENOSPC;
    }
    if (horizontalOffset > (STRIP_DISPLAY_WIDTH - maxWidth))
    {
        horizontalOffset = 0;
    }

    result = cfb_framebuffer_clear(statusDisplay, false);
    for (size_t i = 0; (i < STRIP_DISPLAY_LINE_COUNT) && (result == 0); i++)
    {
        result = cfb_draw_text(statusDisplay, lines[i], horizontalOffset, i * STRIP_DISPLAY_LINE_SPACING);
    }
    if (result == 0)
    {
        result = cfb_framebuffer_finalize(statusDisplay);
    }
    if (result < 0)
    {
        return result;
    }
    previousState = *state;
    previousUpdateMs = nowMs;
    hasPreviousState = true;
    horizontalOffset += STRIP_DISPLAY_CHARACTER_ADVANCE;
    return 0;
}
