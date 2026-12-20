#include "topic_storage.h"

#include <zephyr/drivers/flash.h>
#include <zephyr/kvss/nvs.h>
#include <assert.h>
#include <errno.h>
#include <string.h>

const struct device testDisplay = { 0 };
static char saved[STRIP_TOPIC_ROOT_CAPACITY];
static size_t savedLength;
static unsigned int mountCount;

bool device_is_ready(const struct device *dev)
{
    return dev == &testDisplay;
}

int flash_get_page_info_by_offs(const struct device *dev, int offset, struct flash_pages_info *info)
{
    assert(dev == &testDisplay && offset == 0);
    info->size = 4096;
    return 0;
}

int nvs_mount(struct nvs_fs *fs)
{
    assert(fs->sector_size == 4096 && fs->sector_count == 3);
    ++mountCount;
    return 0;
}

ssize_t nvs_read(struct nvs_fs *fs, uint16_t id, void *data, size_t length)
{
    (void)fs;
    assert(id == 1);
    if (savedLength == 0)
    {
        return -ENOENT;
    }
    assert(savedLength <= length);
    memcpy(data, saved, savedLength);
    return (ssize_t)savedLength;
}

ssize_t nvs_write(struct nvs_fs *fs, uint16_t id, const void *data, size_t length)
{
    (void)fs;
    assert(id == 1 && length <= sizeof(saved));
    memcpy(saved, data, length);
    savedLength = length;
    return (ssize_t)length;
}

int main(void)
{
    char root[STRIP_TOPIC_ROOT_CAPACITY];
    Strip_topics_t topics;
    char longest[STRIP_TOPIC_ROOT_CAPACITY + 1];

    assert(Strip_topicStorageSave("topic") == -ENODEV);
    assert(Strip_topicStorageInit(root) == 0);
    assert(strcmp(root, STRIP_TOPIC_ROOT) == 0);
    assert(mountCount == 1);

    assert(Strip_topicStorageSave("KitchenCombinedStrip") == 0);
    assert(Strip_topicStorageInit(root) == 0);
    assert(strcmp(root, "KitchenCombinedStrip") == 0);
    assert(Strip_buildTopics(&topics, root) == 0);
    assert(strcmp(topics.commands[0], "cmnd/KitchenCombinedStrip/POWER") == 0);

    assert(Strip_topicStorageSave("bad/\"topic") == 0);
    assert(Strip_topicStorageInit(root) == 0);
    assert(strcmp(root, "bad/\"topic") == 0);
    assert(Strip_buildTopics(&topics, root) == -EINVAL);
    assert(mountCount == 1);

    assert(Strip_topicStorageSave("") == 0);
    assert(Strip_topicStorageInit(root) == 0 && root[0] == '\0');
    assert(Strip_buildTopics(&topics, root) == -EINVAL);

    assert(Strip_topicStorageSave(" \xc3\xa9 ") == 0);
    assert(Strip_topicStorageInit(root) == 0);
    assert(strcmp(root, " \xc3\xa9 ") == 0);
    assert(Strip_buildTopics(&topics, root) == -EINVAL);

    memset(longest, 'A', sizeof(longest));
    longest[STRIP_TOPIC_ROOT_CAPACITY - 1] = '\0';
    assert(Strip_topicStorageSave(longest) == 0);
    longest[STRIP_TOPIC_ROOT_CAPACITY - 1] = 'A';
    longest[STRIP_TOPIC_ROOT_CAPACITY] = '\0';
    assert(Strip_topicStorageSave(longest) == -ENOSPC);
    assert(Strip_topicStorageInit(root) == 0 && strlen(root) == STRIP_TOPIC_ROOT_CAPACITY - 1);
    assert(Strip_buildTopics(&topics, root) == 0);
    assert(Strip_topicStorageSave(NULL) == -EINVAL);
    return 0;
}
