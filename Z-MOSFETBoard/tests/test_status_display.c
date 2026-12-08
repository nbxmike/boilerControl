#include "status_display.h"

#include <zephyr/device.h>
#include <zephyr/display/cfb.h>
#include <assert.h>
#include <string.h>

const struct device testDisplay = { 0 };
static int64_t nowMs;
static int expectedX;
static int drawCount;
static char drawnLines[4][32];

bool device_is_ready(const struct device *dev) { return dev == &testDisplay; }
int display_set_pixel_format(const struct device *dev, int format) { (void)dev; (void)format; return 0; }
int display_blanking_off(const struct device *dev) { (void)dev; return 0; }
int cfb_framebuffer_init(const struct device *dev) { (void)dev; return 0; }
void cfb_framebuffer_deinit(const struct device *dev) { (void)dev; }
int cfb_framebuffer_set_font(const struct device *dev, uint8_t font) { (void)dev; (void)font; return 0; }
int cfb_set_kerning(const struct device *dev, uint8_t kerning) { (void)dev; (void)kerning; return 0; }
int cfb_framebuffer_clear(const struct device *dev, bool clearDisplay) { (void)dev; (void)clearDisplay; return 0; }
int cfb_framebuffer_finalize(const struct device *dev) { (void)dev; return 0; }
int64_t k_uptime_get(void) { return nowMs; }

int cfb_draw_text(const struct device *dev, const char *text, int16_t x, int16_t y)
{
    size_t length = strlen(text);

    assert(dev == &testDisplay);
    assert(x == expectedX);
    assert(y == (drawCount % 4) * 16);
    assert(length == 0 || (size_t)x + (length * 6) - 1 <= 128);
    assert(length < sizeof(drawnLines[0]));
    memcpy(drawnLines[drawCount % 4], text, length + 1);
    drawCount++;
    return 0;
}

static void redraw(const Strip_display_state_t *state, int x)
{
    int previousDrawCount = drawCount;

    expectedX = x;
    assert(Strip_statusDisplayUpdate(state) == 0);
    assert(drawCount == previousDrawCount + 4);
}

int main(void)
{
    Strip_display_state_t state = { .ipAddress = "255.255.255.255", .brightness = 128, .mireds = 300 };

    assert(Strip_statusDisplayInit() == 0);
    redraw(&state, 0);
    assert(strcmp(drawnLines[2], "OFF Brt:128") == 0);
    assert(strcmp(drawnLines[3], "Mir:300") == 0);
    nowMs = 14999;
    assert(Strip_statusDisplayUpdate(&state) == 0);
    assert(drawCount == 4);
    for (int x = 6; x <= 36; x += 6)
    {
        nowMs += (x == 6) ? 1 : 15000;
        redraw(&state, x);
    }
    nowMs += 15000;
    redraw(&state, 0);

    strcpy(state.ipAddress, "down");
    redraw(&state, 6);
    for (int x = 12; x <= 42; x += 6)
    {
        nowMs += 15000;
        redraw(&state, x);
    }
    strcpy(state.ipAddress, "255.255.255.255");
    redraw(&state, 0);

    state.brightness = 0;
    state.mireds = 1;
    redraw(&state, 6);
    assert(strcmp(drawnLines[2], "OFF Brt:0") == 0);
    assert(strcmp(drawnLines[3], "Mir:1") == 0);
    state.brightness = 5;
    state.mireds = 15;
    redraw(&state, 12);
    assert(strcmp(drawnLines[2], "OFF Brt:5") == 0);
    assert(strcmp(drawnLines[3], "Mir:15") == 0);
    state.brightness = UINT16_MAX;
    state.mireds = UINT16_MAX;
    redraw(&state, 18);
    assert(strcmp(drawnLines[2], "OFF Brt:65535") == 0);
    assert(strcmp(drawnLines[3], "Mir:65535") == 0);
    return 0;
}
