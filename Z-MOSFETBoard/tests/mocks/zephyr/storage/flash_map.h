#ifndef TEST_ZEPHYR_FLASH_MAP_H
#define TEST_ZEPHYR_FLASH_MAP_H

#include <zephyr/device.h>

#define PARTITION_DEVICE(name) (&testDisplay)
#define PARTITION_OFFSET(name) 0
#define PARTITION_SIZE(name) 12288

#endif
