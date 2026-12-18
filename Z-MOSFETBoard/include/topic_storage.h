#ifndef STRIP_TOPIC_STORAGE_H
#define STRIP_TOPIC_STORAGE_H /* Prevent repeated inclusion. */

#include "strip_control.h"

/** Loads the saved topic root, or copies the compiled default when none exists. */
int Strip_topicStorageInit(char root[STRIP_TOPIC_ROOT_CAPACITY]);
/** Persists a new topic root and verifies the stored value. */
int Strip_topicStorageSave(const char *root);

#endif
