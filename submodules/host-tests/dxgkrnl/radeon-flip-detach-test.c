/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise Radeon slot retirement against the DMA fence implementation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <linux_compat.h>
#include "drivers/directx/radeon/glue/radeon_flip_detach.h"

static pthread_mutex_t FenceLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t Gate = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t Changed = PTHREAD_COND_INITIALIZER;
static bool InCallback;
static bool Contended;
static unsigned int Calls;
static unsigned int Releases;
static unsigned int Waits;
static unsigned int Checks;
static unsigned int Failures;

#define CHECK(Expression) do { \
    ++Checks; \
    if (!(Expression)) { \
        fprintf(stderr, "%d: %s failed\n", __LINE__, #Expression); \
        ++Failures; \
    } \
} while (0)

void
lc_nt_spin_acquire(lc_nt_spinlock *Lock)
{
    (void)Lock;
    pthread_mutex_lock(&Gate);
    if (InCallback)
    {
        Contended = true;
        pthread_cond_broadcast(&Changed);
    }
    pthread_mutex_unlock(&Gate);
    pthread_mutex_lock(&FenceLock);
}

void
lc_nt_spin_release(lc_nt_spinlock *Lock)
{
    (void)Lock;
    pthread_mutex_unlock(&FenceLock);
}

uint64_t
lc_nt_time_ns(void)
{
    return 1;
}

void lc_warn_report(const char *File, int Line) { fprintf(stderr, "%s:%d\n", File, Line); abort(); }
void lc_call_rcu(struct rcu_head *Head, rcu_callback_t Callback) { abort(); }
void lc_kvfree_rcu_cb(struct rcu_head *Head) { abort(); }
void lc_init_waitqueue_head(wait_queue_head_t *Queue) { abort(); }
void lc_prepare_to_wait(wait_queue_head_t *Queue, struct lc_waiter *Waiter) { abort(); }
void lc_finish_wait(wait_queue_head_t *Queue, struct lc_waiter *Waiter) { abort(); }
long lc_waiter_sleep(struct lc_waiter *Waiter, long Timeout) { abort(); }
void lc_wake_up_all(wait_queue_head_t *Queue) { abort(); }

static
long
WaitForFence(struct dma_fence *Fence, bool Interruptible, long Timeout)
{
    ++Waits;
    return 0;
}

static
void
ReleaseFence(struct dma_fence *Fence)
{
    ++Releases;
}

static
void
CountFlip(struct dma_fence *Fence, struct dma_fence_cb *Callback)
{
    ++Calls;
}

static
void
BlockFlip(struct dma_fence *Fence, struct dma_fence_cb *Callback)
{
    pthread_mutex_lock(&Gate);
    InCallback = true;
    pthread_cond_broadcast(&Changed);
    while (!Contended)
        pthread_cond_wait(&Changed, &Gate);
    ++Calls;
    InCallback = false;
    pthread_mutex_unlock(&Gate);
}

static
void *
SignalFence(void *Argument)
{
    dma_fence_signal(Argument);
    return NULL;
}

int
main(void)
{
    static const struct dma_fence_ops Ops = {.wait = WaitForFence, .release = ReleaseFence};
    struct dma_fence Fence;
    struct dma_fence *Slot;
    struct dma_fence_cb Callback;
    spinlock_t Lock = {0};
    pthread_t Worker;

    dma_fence_init(&Fence, &Ops, &Lock, 1, 1);
    Slot = dma_fence_get(&Fence);
    CHECK(dma_fence_add_callback(&Fence, &Callback, CountFlip) == 0);
    RadeonRetireFlipSlot(&Slot, &Callback, 2000);
    CHECK(Waits == 1 && Slot == NULL);
    CHECK(list_empty(&Fence.cb_list));
    CHECK(kref_read(&Fence.refcount) == 1);
    RadeonRetireFlipSlot(&Slot, &Callback, 2000);
    CHECK(Waits == 1 && !Releases);
    CHECK(dma_fence_signal(&Fence) == 0);
    CHECK(Calls == 0);
    dma_fence_put(&Fence);
    CHECK(Releases == 1);

    dma_fence_init(&Fence, &Ops, &Lock, 1, 2);
    Slot = dma_fence_get(&Fence);
    CHECK(dma_fence_signal(&Fence) == 0);
    CHECK(dma_fence_add_callback(&Fence, &Callback, CountFlip) == -ENOENT);
    RadeonRetireFlipSlot(&Slot, &Callback, 0);
    CHECK(!Slot && Waits == 1 && kref_read(&Fence.refcount) == 1);
    dma_fence_put(&Fence);
    CHECK(Releases == 2);

    dma_fence_init(&Fence, &Ops, &Lock, 1, 3);
    Slot = dma_fence_get(&Fence);
    CHECK(dma_fence_add_callback(&Fence, &Callback, BlockFlip) == 0);
    if (pthread_create(&Worker, NULL, SignalFence, &Fence))
        return 1;
    pthread_mutex_lock(&Gate);
    while (!InCallback)
        pthread_cond_wait(&Changed, &Gate);
    pthread_mutex_unlock(&Gate);
    RadeonRetireFlipSlot(&Slot, &Callback, 0);
    CHECK(pthread_join(Worker, NULL) == 0);
    CHECK(Contended && !InCallback && Calls == 1);
    CHECK(!Slot && kref_read(&Fence.refcount) == 1);
    dma_fence_put(&Fence);
    CHECK(Releases == 3);
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
