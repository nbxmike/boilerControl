#include <string.h>

#include <zephyr/device.h>
#include <zephyr/display/cfb.h>
#include <zephyr/drivers/display.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "display.h"

LOG_MODULE_REGISTER(status_display, LOG_LEVEL_INF);

static const struct i2c_dt_spec display_i2c = I2C_DT_SPEC_GET(DT_NODELABEL(sh1106));

static int render(const struct device *display,
		  char lines[STATUS_DISPLAY_LINES][STATUS_DISPLAY_LINE_SIZE], uint8_t start_line)
{
	int result = cfb_framebuffer_clear(display, false);

	for (unsigned int row = 0; result == 0 && row < STATUS_DISPLAY_LINES; ++row) {
		result = cfb_draw_text(display, lines[row], 0, row * 16);
	}
	if (result == 0) {
		result = cfb_framebuffer_finalize(display);
	}
	if (result == 0) {
		const uint8_t command[] = {0x00, (uint8_t)(0x40 | start_line)};

		result = i2c_write_dt(&display_i2c, command, sizeof(command));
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
	    width != 10 || height != 16) {
		LOG_ERR("SH1106 requires the built-in 10x16 font");
		cfb_framebuffer_deinit(display);
		return;
	}
	result = cfb_framebuffer_set_font(display, 0);
	if (result == 0) {
		result = cfb_set_kerning(display, -2);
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
	uint8_t start_line = 0;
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
			result = render(display, lines, start_line);
			if (result < 0) {
				LOG_ERR("SH1106 refresh failed: %d", result);
				retry_at = now + 5000;
			} else {
				memcpy(previous, lines, sizeof(previous));
				have_previous = true;
				next_refresh = now + 60000;
				retry_at = 0;
				start_line = start_line == 32 ? 0 : start_line + 1;
			}
		}
		k_sleep(K_MSEC(250));
	}
}
