/*
 * PROJECT:     LiberNT Linux kernel compatibility library
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Wound/wait mutexes and reservation objects
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <linux_compat.h>

DEFINE_WW_CLASS(reservation_ww_class);
static atomic64_t lc_ww_stamp_seq = ATOMIC64_INIT(0);

void ww_acquire_init(struct ww_acquire_ctx *ctx, struct ww_class *ww_class)
{
    ctx->ww_class = ww_class;
    ctx->stamp = (u64)atomic64_inc_return(&lc_ww_stamp_seq);
    ctx->acquired = 0;
    ctx->done_acquire = 0;
}

void ww_acquire_fini(struct ww_acquire_ctx *ctx)
{
    WARN_ON(ctx->acquired);
}

static int lc_ww_mutex_lock_common(struct ww_mutex *lock, struct ww_acquire_ctx *ctx, bool slow)
{
    struct lc_waiter waiter = { .queued = false };

    for (;;)
    {
        spin_lock(&lock->lc_lock);
        if (lock->lc_owner == NULL)
        {
            lock->lc_owner = lc_nt_current_thread();
            WRITE_ONCE(lock->ctx, ctx);
            if (ctx)
                ctx->acquired++;
            spin_unlock(&lock->lc_lock);
            lc_finish_wait(&lock->lc_wq, &waiter);
            return 0;
        }
        if (ctx && lock->ctx == ctx)
        {
            spin_unlock(&lock->lc_lock);
            lc_finish_wait(&lock->lc_wq, &waiter);
            return -EALREADY;
        }
        /* Wait-die deadlock avoidance: when holding at least one ww lock and
         * not in the slowpath, wait only on strictly younger ww transactions;
         * if held by an older transaction or non-ww lock, back off with -EDEADLK. */
        if (!slow && ctx && ctx->acquired > 0)
        {
            struct ww_acquire_ctx *holder = lock->ctx;

            if (!holder || holder->stamp < ctx->stamp)
            {
                spin_unlock(&lock->lc_lock);
                lc_finish_wait(&lock->lc_wq, &waiter);
                return -EDEADLK;
            }
        }
        lc_prepare_to_wait(&lock->lc_wq, &waiter);
        spin_unlock(&lock->lc_lock);
        lc_waiter_sleep(&waiter, MAX_SCHEDULE_TIMEOUT);
    }
}

int ww_mutex_lock(struct ww_mutex *lock, struct ww_acquire_ctx *ctx)
{
    return lc_ww_mutex_lock_common(lock, ctx, false);
}

void ww_mutex_lock_slow(struct ww_mutex *lock, struct ww_acquire_ctx *ctx)
{
    (void)lc_ww_mutex_lock_common(lock, ctx, true);
}

int ww_mutex_trylock(struct ww_mutex *lock, struct ww_acquire_ctx *ctx)
{
    int acquired = 0;

    spin_lock(&lock->lc_lock);
    if (lock->lc_owner == NULL)
    {
        lock->lc_owner = lc_nt_current_thread();
        WRITE_ONCE(lock->ctx, ctx);
        if (ctx)
            ctx->acquired++;
        acquired = 1;
    }
    spin_unlock(&lock->lc_lock);
    return acquired;
}

void ww_mutex_unlock(struct ww_mutex *lock)
{
    struct ww_acquire_ctx *ctx;

    spin_lock(&lock->lc_lock);
    WARN_ON(lock->lc_owner == NULL);
    ctx = lock->ctx;
    if (ctx && ctx->acquired > 0)
        ctx->acquired--;
    WRITE_ONCE(lock->ctx, NULL);
    WRITE_ONCE(lock->lc_owner, NULL);
    lc_wake_up_all(&lock->lc_wq);
    spin_unlock(&lock->lc_lock);
}

void dma_resv_init(struct dma_resv *obj)
{
    ww_mutex_init(&obj->lock, &reservation_ww_class);
    spin_lock_init(&obj->lc_entries_lock);
    obj->entries = NULL;
    obj->count = 0;
    obj->reserved = 0;
    obj->capacity = 0;
}

void dma_resv_fini(struct dma_resv *obj)
{
    unsigned int i;

    for (i = 0; i < obj->count; ++i)
        dma_fence_put(obj->entries[i].fence);
    kfree(obj->entries);
    obj->entries = NULL;
    obj->count = 0;
    obj->capacity = 0;
}

static int lc_resv_grow(struct dma_resv *obj, unsigned int needed, gfp_t gfp)
{
    struct dma_resv_entry *entries, *old;
    unsigned int capacity;

    if (needed <= obj->capacity)
        return 0;
    capacity = max(needed, obj->capacity ? obj->capacity * 2 : 4U);
    entries = kmalloc_array(capacity, sizeof(*entries), gfp);
    if (!entries)
        return -ENOMEM;
    spin_lock(&obj->lc_entries_lock);
    if (obj->count)
        memcpy(entries, obj->entries, obj->count * sizeof(*entries));
    old = obj->entries;
    obj->entries = entries;
    obj->capacity = capacity;
    spin_unlock(&obj->lc_entries_lock);
    kfree(old);
    return 0;
}

int dma_resv_reserve_fences(struct dma_resv *obj, unsigned int num_fences)
{
    int err = lc_resv_grow(obj, obj->count + num_fences, GFP_KERNEL);

    if (!err)
        obj->reserved = max(obj->reserved, num_fences);
    return err;
}

void dma_resv_add_fence(struct dma_resv *obj, struct dma_fence *fence, enum dma_resv_usage usage)
{
    struct dma_fence *old = NULL;
    unsigned int i;

    dma_fence_get(fence);
    spin_lock(&obj->lc_entries_lock);
    for (i = 0; i < obj->count; ++i)
    {
        struct dma_resv_entry *entry = &obj->entries[i];
        bool old_signaled = test_bit(DMA_FENCE_FLAG_SIGNALED_BIT, &entry->fence->flags);

        if (old_signaled ||
            (entry->fence->context == fence->context && dma_fence_is_later_or_same(fence, entry->fence)))
        {
            old = entry->fence;
            entry->fence = fence;
            /* Never downgrade an unsignaled KERNEL/WRITE fence to a weaker usage
             * (e.g. READ) when a later fence on the same ring context replaces it;
             * cross-ring syncs (such as GFX/DMA reading UVD output) rely on seeing
             * DMA_RESV_USAGE_WRITE until the write actually signals. */
            if (old_signaled || usage < entry->usage)
                entry->usage = usage;
            spin_unlock(&obj->lc_entries_lock);
            dma_fence_put(old);
            return;
        }
    }
    spin_unlock(&obj->lc_entries_lock);

    if (obj->count == obj->capacity)
    {
        WARN_ON(!obj->reserved);
        if (lc_resv_grow(obj, obj->count + 1, GFP_ATOMIC))
        {
            dma_fence_wait(fence, false);
            dma_fence_put(fence);
            return;
        }
    }

    spin_lock(&obj->lc_entries_lock);
    obj->entries[obj->count].fence = fence;
    obj->entries[obj->count].usage = usage;
    obj->count++;
    spin_unlock(&obj->lc_entries_lock);
    if (obj->reserved)
        obj->reserved--;
}

struct dma_fence *dma_resv_iter_first(struct dma_resv_iter *cursor)
{
    cursor->index = 0;
    cursor->is_restarted = true;
    return dma_resv_iter_next(cursor);
}

struct dma_fence *dma_resv_iter_next(struct dma_resv_iter *cursor)
{
    struct dma_resv *obj = cursor->obj;

    while (cursor->index < obj->count)
    {
        struct dma_resv_entry *entry = &obj->entries[cursor->index++];

        if (entry->usage <= cursor->usage)
        {
            if (cursor->fence)
                cursor->is_restarted = false;
            cursor->fence = entry->fence;
            cursor->fence_usage = entry->usage;
            return entry->fence;
        }
    }
    cursor->fence = NULL;
    return NULL;
}

void dma_resv_iter_end(struct dma_resv_iter *cursor)
{
    unsigned int i;

    if (!cursor || !cursor->lc_snapshot)
        return;
    for (i = 0; i < cursor->lc_snapshot_count; ++i)
        dma_fence_put(cursor->lc_snapshot[i].fence);
    kfree(cursor->lc_snapshot);
    cursor->lc_snapshot = NULL;
    cursor->lc_snapshot_count = 0;
    cursor->fence = NULL;
}

struct dma_fence *dma_resv_iter_next_unlocked(struct dma_resv_iter *cursor)
{
    if (!cursor || cursor->index >= cursor->lc_snapshot_count)
    {
        if (cursor)
            cursor->fence = NULL;
        return NULL;
    }
    if (cursor->fence)
        cursor->is_restarted = false;
    cursor->fence = cursor->lc_snapshot[cursor->index].fence;
    cursor->fence_usage = cursor->lc_snapshot[cursor->index].usage;
    cursor->index++;
    return cursor->fence;
}

struct dma_fence *dma_resv_iter_first_unlocked(struct dma_resv_iter *cursor)
{
    struct dma_resv *obj;
    struct dma_resv_entry *snap = NULL;
    unsigned int capacity, count = 0, i;

    if (!cursor || !cursor->obj)
        return NULL;
    dma_resv_iter_end(cursor);
    obj = cursor->obj;
    cursor->index = 0;
    cursor->is_restarted = true;

    for (;;)
    {
        capacity = READ_ONCE(obj->count);
        kfree(snap);
        snap = capacity ? kmalloc_array(capacity, sizeof(*snap), GFP_KERNEL) : NULL;
        if (capacity && !snap)
            return NULL;
        spin_lock(&obj->lc_entries_lock);
        if (obj->count > capacity)
        {
            spin_unlock(&obj->lc_entries_lock);
            continue;
        }
        count = 0;
        for (i = 0; i < obj->count; ++i)
        {
            if (obj->entries[i].usage <= cursor->usage)
            {
                snap[count].fence = dma_fence_get(obj->entries[i].fence);
                snap[count].usage = obj->entries[i].usage;
                count++;
            }
        }
        spin_unlock(&obj->lc_entries_lock);
        break;
    }

    cursor->lc_snapshot = snap;
    cursor->lc_snapshot_count = count;
    return dma_resv_iter_next_unlocked(cursor);
}

static unsigned int lc_resv_snapshot(struct dma_resv *obj, enum dma_resv_usage usage, struct dma_fence ***out)
{
    struct dma_fence **fences = NULL;
    unsigned int count = 0, capacity, i;

    for (;;)
    {
        capacity = READ_ONCE(obj->count);
        kfree(fences);
        fences = capacity ? kmalloc_array(capacity, sizeof(*fences), GFP_KERNEL) : NULL;
        if (capacity && !fences)
        {
            *out = NULL;
            return 0;
        }
        spin_lock(&obj->lc_entries_lock);
        if (obj->count > capacity)
        {
            spin_unlock(&obj->lc_entries_lock);
            continue;
        }
        for (i = 0; i < obj->count; ++i)
        {
            if (obj->entries[i].usage <= usage)
                fences[count++] = dma_fence_get(obj->entries[i].fence);
        }
        spin_unlock(&obj->lc_entries_lock);
        break;
    }
    *out = fences;
    return count;
}

bool dma_resv_test_signaled(struct dma_resv *obj, enum dma_resv_usage usage)
{
    struct dma_fence **fences;
    unsigned int count, i;
    bool signaled = true;

    count = lc_resv_snapshot(obj, usage, &fences);
    for (i = 0; i < count; ++i)
    {
        if (signaled && !dma_fence_is_signaled(fences[i]))
            signaled = false;
        dma_fence_put(fences[i]);
    }
    kfree(fences);
    return signaled;
}

long dma_resv_wait_timeout(struct dma_resv *obj, enum dma_resv_usage usage, bool intr, unsigned long timeout)
{
    struct dma_fence **fences;
    unsigned int count, i;
    long ret = timeout ? (long)timeout : 1;

    count = lc_resv_snapshot(obj, usage, &fences);
    for (i = 0; i < count; ++i)
    {
        if (ret > 0)
        {
            long r = dma_fence_wait_timeout(fences[i], intr, timeout ? ret : 0);

            ret = r;
        }
        dma_fence_put(fences[i]);
    }
    kfree(fences);
    return ret;
}

int dma_resv_get_singleton(struct dma_resv *obj, enum dma_resv_usage usage, struct dma_fence **fence)
{
    struct dma_fence **fences;
    struct dma_fence_array *array;
    unsigned int count;

    count = lc_resv_snapshot(obj, usage, &fences);
    if (!count)
    {
        kfree(fences);
        *fence = NULL;
        return 0;
    }
    if (count == 1)
    {
        *fence = fences[0];
        kfree(fences);
        return 0;
    }
    array = dma_fence_array_create((int)count, fences, dma_fence_context_alloc(1), 1, false);
    if (!array)
    {
        while (count--)
            dma_fence_put(fences[count]);
        kfree(fences);
        return -ENOMEM;
    }
    *fence = &array->base;
    return 0;
}

int dma_resv_copy_fences(struct dma_resv *dst, struct dma_resv *src)
{
    struct dma_resv_entry *copy = NULL, *old_entries;
    unsigned int old_count, count = 0, capacity = 0, i;

    if (!dst || !src)
        return -EINVAL;
    if (dst == src)
        return 0;

    for (;;)
    {
        capacity = READ_ONCE(src->count);
        kfree(copy);
        copy = capacity ? kmalloc_array(capacity, sizeof(*copy), GFP_KERNEL) : NULL;
        if (capacity && !copy)
            return -ENOMEM;
        spin_lock(&src->lc_entries_lock);
        if (src->count > capacity)
        {
            spin_unlock(&src->lc_entries_lock);
            continue;
        }
        count = 0;
        for (i = 0; i < src->count; ++i)
        {
            if (dma_fence_is_signaled(src->entries[i].fence))
                continue;
            copy[count].fence = dma_fence_get(src->entries[i].fence);
            copy[count].usage = src->entries[i].usage;
            count++;
        }
        spin_unlock(&src->lc_entries_lock);
        break;
    }

    spin_lock(&dst->lc_entries_lock);
    old_entries = dst->entries;
    old_count = dst->count;
    dst->entries = copy;
    dst->count = count;
    dst->capacity = capacity;
    dst->reserved = 0;
    spin_unlock(&dst->lc_entries_lock);

    for (i = 0; i < old_count; ++i)
        dma_fence_put(old_entries[i].fence);
    kfree(old_entries);
    return 0;
}
