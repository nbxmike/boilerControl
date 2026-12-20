#ifndef TEST_THREAD_ATOMIC_H
#define TEST_THREAD_ATOMIC_H

#include <stdatomic.h>

typedef atomic_int atomic_t;

static inline int atomic_get(atomic_t *value)
{
    return atomic_load(value);
}

static inline void atomic_set(atomic_t *value, int next)
{
    atomic_store(value, next);
}

#endif
