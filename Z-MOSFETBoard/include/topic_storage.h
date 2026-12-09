#ifndef STRIP_TOPIC_STORAGE_H
#define STRIP_TOPIC_STORAGE_H

#include "strip_control.h"

int Strip_topicStorageInit(char root[STRIP_TOPIC_ROOT_CAPACITY]);
int Strip_topicStorageSave(const char *root);

#endif
