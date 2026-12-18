#ifndef TEST_ZEPHYR_FLASH_H
#define TEST_ZEPHYR_FLASH_H

#include <stddef.h>
#include <zephyr/device.h>

struct flash_pages_info
{
    size_t size;
};

int flash_get_page_info_by_offs(const struct device *dev, int offset, struct flash_pages_info *info);

#endif
