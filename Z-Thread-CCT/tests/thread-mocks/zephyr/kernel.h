#ifndef TEST_THREAD_KERNEL_H
#define TEST_THREAD_KERNEL_H

#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <string.h>
#include <time.h>

#define ARG_UNUSED(value) (void)(value)
#define K_FOREVER (-1)
#define K_NO_WAIT 0
#define K_MSEC(value) (value)
#define SYS_FOREVER_MS (-1)
#define K_MUTEX_DEFINE(name) pthread_mutex_t name = PTHREAD_MUTEX_INITIALIZER

static inline int k_mutex_lock(pthread_mutex_t *mutex, int timeout)
{
    ARG_UNUSED(timeout);
    return pthread_mutex_lock(mutex);
}

static inline int k_mutex_unlock(pthread_mutex_t *mutex)
{
    return pthread_mutex_unlock(mutex);
}

struct k_msgq
{
    pthread_mutex_t mutex;
    pthread_cond_t changed;
    unsigned char *buffer;
    size_t itemSize;
    size_t capacity;
    size_t head;
    size_t count;
};

#define K_MSGQ_DEFINE(name, size, slots, alignment) \
    static unsigned char name##Buffer[(size) * (slots)]; \
    static struct k_msgq name = { PTHREAD_MUTEX_INITIALIZER, PTHREAD_COND_INITIALIZER, \
                                  name##Buffer, size, slots, 0, 0 }

static inline int k_msgq_put(struct k_msgq *queue, const void *item, int timeout)
{
    assert(timeout == K_NO_WAIT);
    pthread_mutex_lock(&queue->mutex);
    if (queue->count == queue->capacity)
    {
        pthread_mutex_unlock(&queue->mutex);
        return -ENOMSG;
    }
    size_t tail = (queue->head + queue->count) % queue->capacity;
    memcpy(queue->buffer + tail * queue->itemSize, item, queue->itemSize);
    ++queue->count;
    pthread_cond_signal(&queue->changed);
    pthread_mutex_unlock(&queue->mutex);
    return 0;
}

static inline int k_msgq_get(struct k_msgq *queue, void *item, int timeout)
{
    struct timespec deadline;
    assert(clock_gettime(CLOCK_REALTIME, &deadline) == 0);
    deadline.tv_sec += timeout / 1000;
    deadline.tv_nsec += (timeout % 1000) * 1000000L;
    deadline.tv_sec += deadline.tv_nsec / 1000000000L;
    deadline.tv_nsec %= 1000000000L;
    pthread_mutex_lock(&queue->mutex);
    while (queue->count == 0)
    {
        if (timeout == K_NO_WAIT)
        {
            pthread_mutex_unlock(&queue->mutex);
            return -ENOMSG;
        }
        int result = pthread_cond_timedwait(&queue->changed, &queue->mutex, &deadline);
        if (result == ETIMEDOUT)
        {
            pthread_mutex_unlock(&queue->mutex);
            return -EAGAIN;
        }
        assert(result == 0);
    }
    memcpy(item, queue->buffer + queue->head * queue->itemSize, queue->itemSize);
    queue->head = (queue->head + 1) % queue->capacity;
    --queue->count;
    pthread_mutex_unlock(&queue->mutex);
    return 0;
}

struct test_thread
{
    void (*entry)(void *, void *, void *);
};

#define K_THREAD_DEFINE(name, stack, entry, arg1, arg2, arg3, priority, options, delay) \
    static struct test_thread name##Storage = { entry }; \
    static struct test_thread *const name = &name##Storage

static inline void *testThreadEntry(void *argument)
{
    struct test_thread *thread = argument;
    thread->entry(NULL, NULL, NULL);
    return NULL;
}

static inline void k_thread_start(struct test_thread *thread)
{
    pthread_t id;
    assert(pthread_create(&id, NULL, testThreadEntry, thread) == 0);
    assert(pthread_detach(id) == 0);
}

int64_t k_uptime_get(void);

#endif
