#ifndef TEST_ZEPHYR_KERNEL_H
#define TEST_ZEPHYR_KERNEL_H

#include <stdint.h>

int64_t k_uptime_get(void);

#define K_MUTEX_DEFINE(name) int name
#define K_FOREVER 0

static inline int k_mutex_lock(int *mutex, int timeout)
{
    (void)mutex;
    (void)timeout;
    return 0;
}

static inline int k_mutex_unlock(int *mutex)
{
    (void)mutex;
    return 0;
}

#endif
