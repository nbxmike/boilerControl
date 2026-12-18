#ifndef TEST_ZEPHYR_NVS_H
#define TEST_ZEPHYR_NVS_H

#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>
#include <zephyr/device.h>

struct nvs_fs
{
    const struct device *flash_device;
    int offset;
    size_t sector_size;
    unsigned int sector_count;
};

int nvs_mount(struct nvs_fs *fs);
ssize_t nvs_read(struct nvs_fs *fs, uint16_t id, void *data, size_t length);
ssize_t nvs_write(struct nvs_fs *fs, uint16_t id, const void *data, size_t length);

#endif
