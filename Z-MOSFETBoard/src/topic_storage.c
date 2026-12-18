#include "topic_storage.h"

#include <zephyr/device.h>
#include <zephyr/drivers/flash.h>
#include <zephyr/kernel.h>
#include <zephyr/kvss/nvs.h>
#include <zephyr/storage/flash_map.h>
#include <errno.h>
#include <string.h>

#define STRIP_TOPIC_STORAGE_ID 1 /* NVS record identifier for the persisted topic root. */
#define STRIP_TOPIC_STORAGE_SECTORS 3 /* Flash sectors reserved for topic settings. */

static struct nvs_fs topicStorage; /**< NVS filesystem mounted on the storage partition. */
static bool topicStorageMounted; /**< True after the NVS filesystem is mounted. */
K_MUTEX_DEFINE(topicStorageMutex); /**< Serializes NVS initialization, reads, and writes. */

/** Mounts topic storage if needed and reads the saved root or its default. */
static int initTopicStorage(char root[STRIP_TOPIC_ROOT_CAPACITY])
{
    struct flash_pages_info page = { 0 };
    ssize_t length;
    int result;

    if (!topicStorageMounted)
    {
        topicStorage.flash_device = PARTITION_DEVICE(storage_partition);
        topicStorage.offset = PARTITION_OFFSET(storage_partition);
        if (!device_is_ready(topicStorage.flash_device))
        {
            return -ENODEV;
        }
        result = flash_get_page_info_by_offs(topicStorage.flash_device, topicStorage.offset, &page);
        if (result < 0)
        {
            return result;
        }
        if ((page.size == 0) || (page.size * STRIP_TOPIC_STORAGE_SECTORS > PARTITION_SIZE(storage_partition)))
        {
            return -EINVAL;
        }
        topicStorage.sector_size = page.size;
        topicStorage.sector_count = STRIP_TOPIC_STORAGE_SECTORS;
        result = nvs_mount(&topicStorage);
        if (result < 0)
        {
            return result;
        }
        topicStorageMounted = true;
    }
    length = nvs_read(&topicStorage, STRIP_TOPIC_STORAGE_ID, root, STRIP_TOPIC_ROOT_CAPACITY);
    if (length == -ENOENT)
    {
        memcpy(root, STRIP_TOPIC_ROOT, sizeof(STRIP_TOPIC_ROOT));
        return 0;
    }
    if (length < 0)
    {
        return (int)length;
    }
    if ((length == 0) || (length > STRIP_TOPIC_ROOT_CAPACITY) || root[length - 1] != '\0' ||
        strlen(root) != (size_t)length - 1)
    {
        return -EINVAL;
    }
    return 0;
}

/** Persists a topic root and verifies the stored value by reading it back. */
static int saveTopicStorage(const char *root)
{
    char saved[STRIP_TOPIC_ROOT_CAPACITY];
    ssize_t written;
    ssize_t read;
    size_t length;

    if (root == NULL)
    {
        return -EINVAL;
    }
    length = strlen(root) + 1;
    if (length > sizeof(saved))
    {
        return -ENOSPC;
    }
    if (!topicStorageMounted)
    {
        return -ENODEV;
    }
    written = nvs_write(&topicStorage, STRIP_TOPIC_STORAGE_ID, root, length);
    if (written < 0)
    {
        return (int)written;
    }
    if ((size_t)written != length && written != 0)
    {
        return -EIO;
    }
    read = nvs_read(&topicStorage, STRIP_TOPIC_STORAGE_ID, saved, sizeof(saved));
    if (read < 0)
    {
        return (int)read;
    }
    return ((size_t)read == length && memcmp(saved, root, length) == 0) ? 0 : -EIO;
}

/** Loads the persisted topic root, using the compiled default when none exists. */
int Strip_topicStorageInit(char root[STRIP_TOPIC_ROOT_CAPACITY])
{
    k_mutex_lock(&topicStorageMutex, K_FOREVER);
    int result = initTopicStorage(root);
    k_mutex_unlock(&topicStorageMutex);
    return result;
}

/** Saves a validated topic root to non-volatile storage. */
int Strip_topicStorageSave(const char *root)
{
    k_mutex_lock(&topicStorageMutex, K_FOREVER);
    int result = saveTopicStorage(root);
    k_mutex_unlock(&topicStorageMutex);
    return result;
}
