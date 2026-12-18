#ifndef TEST_ZEPHYR_DEVICE_H
#define TEST_ZEPHYR_DEVICE_H

#include <stdbool.h>

struct device
{
    int unused;
};

extern const struct device testDisplay;

#define DT_CHOSEN(name) 0
#define DEVICE_DT_GET(node) (&testDisplay)

bool device_is_ready(const struct device *dev);
int device_init(const struct device *dev);
int display_set_pixel_format(const struct device *dev, int format);
int display_blanking_off(const struct device *dev);

#define PIXEL_FORMAT_MONO10 0
#define PIXEL_FORMAT_MONO01 1

#endif
