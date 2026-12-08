#ifndef TEST_ZEPHYR_CFB_H
#define TEST_ZEPHYR_CFB_H

#include <zephyr/device.h>
#include <stdint.h>

#define CFB_FONT_MONO_VPACKED 0
#define FONT_ENTRY_DEFINE(name, width, height, caps, data, first, last) \
    static const void *const name __attribute__((unused)) = (data)

int cfb_framebuffer_init(const struct device *dev);
void cfb_framebuffer_deinit(const struct device *dev);
int cfb_framebuffer_set_font(const struct device *dev, uint8_t font);
int cfb_set_kerning(const struct device *dev, uint8_t kerning);
int cfb_framebuffer_clear(const struct device *dev, bool clearDisplay);
int cfb_framebuffer_finalize(const struct device *dev);
int cfb_draw_text(const struct device *dev, const char *text, int16_t x, int16_t y);

#endif
