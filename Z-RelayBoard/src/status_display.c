#include <string.h>

#include <zephyr/device.h>
#include <zephyr/display/cfb.h>
#include <zephyr/drivers/display.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "display.h"

LOG_MODULE_REGISTER(status_display, LOG_LEVEL_INF);

#define STATUS_FONT_FIRST_CHAR 32
#define STATUS_FONT_LAST_CHAR 126

static const uint8_t status_font[STATUS_FONT_LAST_CHAR - STATUS_FONT_FIRST_CHAR + 1]
			       [STATUS_DISPLAY_FONT_WIDTH] = {
	[' ' - STATUS_FONT_FIRST_CHAR] = {0x00, 0x00, 0x00, 0x00, 0x00},
	['-' - STATUS_FONT_FIRST_CHAR] = {0x08, 0x08, 0x08, 0x08, 0x08},
	[':' - STATUS_FONT_FIRST_CHAR] = {0x00, 0x36, 0x36, 0x00, 0x00},
	['.' - STATUS_FONT_FIRST_CHAR] = {0x00, 0x60, 0x60, 0x00, 0x00},
	['?' - STATUS_FONT_FIRST_CHAR] = {0x02, 0x01, 0x51, 0x09, 0x06},
	['0' - STATUS_FONT_FIRST_CHAR] = {0x3e, 0x51, 0x49, 0x45, 0x3e},
	['1' - STATUS_FONT_FIRST_CHAR] = {0x00, 0x42, 0x7f, 0x40, 0x00},
	['2' - STATUS_FONT_FIRST_CHAR] = {0x42, 0x61, 0x51, 0x49, 0x46},
	['3' - STATUS_FONT_FIRST_CHAR] = {0x21, 0x41, 0x45, 0x4b, 0x31},
	['4' - STATUS_FONT_FIRST_CHAR] = {0x18, 0x14, 0x12, 0x7f, 0x10},
	['5' - STATUS_FONT_FIRST_CHAR] = {0x27, 0x45, 0x45, 0x45, 0x39},
	['6' - STATUS_FONT_FIRST_CHAR] = {0x3c, 0x4a, 0x49, 0x49, 0x30},
	['7' - STATUS_FONT_FIRST_CHAR] = {0x01, 0x71, 0x09, 0x05, 0x03},
	['8' - STATUS_FONT_FIRST_CHAR] = {0x36, 0x49, 0x49, 0x49, 0x36},
	['9' - STATUS_FONT_FIRST_CHAR] = {0x06, 0x49, 0x49, 0x29, 0x1e},
	['D' - STATUS_FONT_FIRST_CHAR] = {0x7f, 0x41, 0x41, 0x22, 0x1c},
	['F' - STATUS_FONT_FIRST_CHAR] = {0x7f, 0x09, 0x09, 0x09, 0x01},
	['M' - STATUS_FONT_FIRST_CHAR] = {0x7f, 0x02, 0x0c, 0x02, 0x7f},
	['Q' - STATUS_FONT_FIRST_CHAR] = {0x3e, 0x41, 0x51, 0x21, 0x5e},
	['T' - STATUS_FONT_FIRST_CHAR] = {0x01, 0x01, 0x7f, 0x01, 0x01},
	['U' - STATUS_FONT_FIRST_CHAR] = {0x3f, 0x40, 0x40, 0x40, 0x3f},
	['W' - STATUS_FONT_FIRST_CHAR] = {0x3f, 0x40, 0x38, 0x40, 0x3f},
	['Z' - STATUS_FONT_FIRST_CHAR] = {0x61, 0x51, 0x49, 0x45, 0x43},
	['b' - STATUS_FONT_FIRST_CHAR] = {0x7f, 0x48, 0x44, 0x44, 0x38},
	['f' - STATUS_FONT_FIRST_CHAR] = {0x08, 0x7e, 0x09, 0x01, 0x02},
	['i' - STATUS_FONT_FIRST_CHAR] = {0x00, 0x44, 0x7d, 0x40, 0x00},
	['n' - STATUS_FONT_FIRST_CHAR] = {0x7c, 0x08, 0x04, 0x04, 0x78},
	['o' - STATUS_FONT_FIRST_CHAR] = {0x38, 0x44, 0x44, 0x44, 0x38},
	['p' - STATUS_FONT_FIRST_CHAR] = {0x7c, 0x14, 0x14, 0x14, 0x08},
	['w' - STATUS_FONT_FIRST_CHAR] = {0x7c, 0x20, 0x18, 0x20, 0x7c},
	['y' - STATUS_FONT_FIRST_CHAR] = {0x0c, 0x50, 0x50, 0x50, 0x3c},
};

FONT_ENTRY_DEFINE(router_status_font, STATUS_DISPLAY_FONT_WIDTH, STATUS_DISPLAY_FONT_HEIGHT,
		  CFB_FONT_MONO_VPACKED, status_font, STATUS_FONT_FIRST_CHAR, STATUS_FONT_LAST_CHAR);

static int render(const struct device *display,
		  char lines[STATUS_DISPLAY_LINES][STATUS_DISPLAY_LINE_SIZE],
		  uint16_t *horizontal_offset)
{
	int result = status_display_fit_horizontal_offset(lines, *horizontal_offset);

	if (result < 0) {
		return result;
	}
	*horizontal_offset = (uint16_t)result;
	result = cfb_framebuffer_clear(display, false);
	for (unsigned int row = 0; result == 0 && row < STATUS_DISPLAY_LINES; ++row) {
		result = cfb_draw_text(display, lines[row], *horizontal_offset, row * 16);
	}
	if (result == 0) {
		result = cfb_framebuffer_finalize(display);
	}
	return result;
}

void status_display_thread(void *p1, void *p2, void *p3)
{
	ARG_UNUSED(p1);
	ARG_UNUSED(p2);
	ARG_UNUSED(p3);
	const struct device *display = DEVICE_DT_GET(DT_CHOSEN(zephyr_display));

	if (!device_is_ready(display)) {
		LOG_ERR("SH1106 display is not ready");
		return;
	}
	int result = display_set_pixel_format(display, PIXEL_FORMAT_MONO10);

	if (result < 0) {
		result = display_set_pixel_format(display, PIXEL_FORMAT_MONO01);
	}
	if (result < 0) {
		LOG_ERR("SH1106 pixel format setup failed: %d", result);
		return;
	}
	result = cfb_framebuffer_init(display);
	if (result < 0) {
		LOG_ERR("SH1106 framebuffer initialization failed: %d", result);
		return;
	}
	uint8_t width = 0;
	uint8_t height = 0;

	if (cfb_get_numof_fonts(display) < 1 ||
	    cfb_get_font_size(display, 0, &width, &height) < 0 ||
	    width != STATUS_DISPLAY_FONT_WIDTH || height != STATUS_DISPLAY_FONT_HEIGHT) {
		LOG_ERR("SH1106 requires the status 5x7 font");
		cfb_framebuffer_deinit(display);
		return;
	}
	result = cfb_framebuffer_set_font(display, 0);
	if (result == 0) {
		result = cfb_set_kerning(display, STATUS_DISPLAY_KERNING);
	}
	if (result == 0) {
		result = display_blanking_off(display);
	}
	if (result < 0) {
		LOG_ERR("SH1106 display setup failed: %d", result);
		cfb_framebuffer_deinit(display);
		return;
	}
	char previous[STATUS_DISPLAY_LINES][STATUS_DISPLAY_LINE_SIZE] = {0};
	bool have_previous = false;
	uint16_t horizontal_offset = 0;
	int64_t next_refresh = 0;
	int64_t retry_at = 0;

	for (;;) {
		struct app_network_status network = app_network_status();
		enum zone_mode modes[ROUTER_ZONE_COUNT];
		char lines[STATUS_DISPLAY_LINES][STATUS_DISPLAY_LINE_SIZE] = {0};

		app_zone_modes(modes);
		status_display_format(&network, modes, lines);
		int64_t now = k_uptime_get();

		if ((!have_previous || memcmp(lines, previous, sizeof(lines)) != 0 ||
		     now >= next_refresh) && now >= retry_at) {
			result = render(display, lines, &horizontal_offset);
			if (result < 0) {
				LOG_ERR("SH1106 refresh failed: %d", result);
				retry_at = now + 5000;
			} else {
				memcpy(previous, lines, sizeof(previous));
				have_previous = true;
				next_refresh = now + 60000;
				retry_at = 0;
				horizontal_offset += STATUS_DISPLAY_CHARACTER_ADVANCE;
			}
		}
		k_sleep(K_MSEC(250));
	}
}
