/*
 * PROJECT:     LiberNT Windows Animation
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Animation manager, animation variables and storyboards
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "uianimation_private.h"

WINE_DEFAULT_DEBUG_CHANNEL(uianimation);

struct manager;
struct storyboard;

struct variable
{
    IUIAnimationVariable IUIAnimationVariable_iface;
    LONG ref;
    struct manager *manager;
    struct list entry;
    double value;
    double previous;
    double next_value;
    struct storyboard *next_owner;
    BOOL changed;
    BOOL has_lower;
    BOOL has_upper;
    double lower;
    double upper;
    UI_ANIMATION_ROUNDING_MODE rounding;
    BOOL has_tag;
    IUnknown *tag_object;
    UINT32 tag_id;
    IUIAnimationVariableChangeHandler *change_handler;
    IUIAnimationVariableIntegerChangeHandler *integer_handler;
};

enum item_kind
{
    ITEM_TRANSITION,
    ITEM_KEYFRAME,
};

/* A transition or a keyframe of a storyboard, kept in the order they were added */
struct sb_item
{
    struct list entry;
    enum item_kind kind;
    struct variable *variable;
    struct transition *transition;
    BOOL at_key;
    struct sb_item *start_key;
    BOOL has_end_key;
    struct sb_item *end_key;
    struct sb_item *base;
    double offset;
    struct sb_item *after;
    double begin;
    double duration;
    double time;
};

struct loop
{
    struct list entry;
    struct sb_item *start_key;
    struct sb_item *end_key;
    INT32 count;
    INT32 plays;
    double begin;
    double length;
};

struct hold
{
    struct list entry;
    struct variable *variable;
};

struct track
{
    struct variable *variable;
    double x0;
    double v0;
    struct sb_item **segments;
    unsigned int count;
    BOOL trimmed;
    double trim_time;
    double final_value;
};

struct storyboard
{
    IUIAnimationStoryboard IUIAnimationStoryboard_iface;
    LONG ref;
    struct manager *manager;
    struct list entry;
    struct list active_entry;
    BOOL active;
    struct list items;
    struct list loops;
    struct list holds;
    UI_ANIMATION_STORYBOARD_STATUS status;
    BOOL sealed;
    BOOL has_tag;
    IUnknown *tag_object;
    UINT32 tag_id;
    IUIAnimationStoryboardEventHandler *handler;
    BOOL has_delay;
    double delay;

    double start;
    struct track *tracks;
    unsigned int track_count;
    double base_duration;
    double duration;
    BOOL compressed;
    double compress_time;
    double compress_local;
    double compress_span;

    BOOL finishing;
    BOOL changed;
};

enum event_type
{
    EVENT_STORYBOARD_STATUS,
    EVENT_STORYBOARD_UPDATED,
    EVENT_VALUE,
    EVENT_INTEGER_VALUE,
    EVENT_MANAGER_STATUS,
    EVENT_TIMER_CLIENT_STATUS,
};

struct event
{
    enum event_type type;
    IUnknown *handler;
    IUIAnimationStoryboard *storyboard;
    IUIAnimationVariable *variable;
    double value;
    double previous;
    INT32 integer_value;
    INT32 integer_previous;
    int status;
    int previous_status;
};

struct manager
{
    IUIAnimationManager IUIAnimationManager_iface;
    IUIAnimationTimerUpdateHandler IUIAnimationTimerUpdateHandler_iface;
    LONG ref;
    CRITICAL_SECTION cs;
    BOOL shutdown;
    struct list variables;
    struct list storyboards;
    struct list active;
    double last_update;
    double offset;
    BOOL paused;
    BOOL resume_pending;
    UI_ANIMATION_MODE mode;
    UI_ANIMATION_MANAGER_STATUS status;
    double default_delay;
    IUIAnimationManagerEventHandler *event_handler;
    IUIAnimationPriorityComparison *cancel;
    IUIAnimationPriorityComparison *trim;
    IUIAnimationPriorityComparison *compress;
    IUIAnimationPriorityComparison *conclude;
    IUIAnimationTimerClientEventHandler *timer_client;
    struct event *events;
    SIZE_T event_count;
    SIZE_T event_capacity;
    SIZE_T event_head;
};

static const IUIAnimationVariableVtbl variable_vtbl;
static const IUIAnimationStoryboardVtbl storyboard_vtbl;

static inline struct manager *impl_from_IUIAnimationManager(IUIAnimationManager *iface)
{
    return CONTAINING_RECORD(iface, struct manager, IUIAnimationManager_iface);
}

static inline struct manager *impl_from_IUIAnimationTimerUpdateHandler(IUIAnimationTimerUpdateHandler *iface)
{
    return CONTAINING_RECORD(iface, struct manager, IUIAnimationTimerUpdateHandler_iface);
}

static inline struct variable *impl_from_IUIAnimationVariable(IUIAnimationVariable *iface)
{
    return CONTAINING_RECORD(iface, struct variable, IUIAnimationVariable_iface);
}

static inline struct storyboard *impl_from_IUIAnimationStoryboard(IUIAnimationStoryboard *iface)
{
    return CONTAINING_RECORD(iface, struct storyboard, IUIAnimationStoryboard_iface);
}

static struct variable *unsafe_impl_from_IUIAnimationVariable(IUIAnimationVariable *iface)
{
    if (!iface || iface->lpVtbl != &variable_vtbl)
        return NULL;
    return impl_from_IUIAnimationVariable(iface);
}

static BOOL addref_if_alive(LONG *ref)
{
    LONG old;

    do
    {
        old = InterlockedCompareExchange(ref, 0, 0);
        if (!old)
            return FALSE;
    } while (InterlockedCompareExchange(ref, old + 1, old) != old);
    return TRUE;
}

static void replace_interface(IUnknown **slot, IUnknown *value)
{
    if (value)
        IUnknown_AddRef(value);
    if (*slot)
        IUnknown_Release(*slot);
    *slot = value;
}

static BOOL is_valid_delay(double delay)
{
    return delay >= 0.0 || delay == UI_ANIMATION_SECONDS_EVENTUALLY;
}

/* Events, delivered in the order they were queued */

static void manager_queue_event(struct manager *manager, const struct event *event)
{
    struct event *events;
    SIZE_T capacity;

    if (!event->handler)
        return;
    if (manager->event_count == manager->event_capacity)
    {
        capacity = max(manager->event_capacity * 2, 16);
        if (manager->events)
            events = HeapReAlloc(GetProcessHeap(), 0, manager->events, capacity * sizeof(*events));
        else
            events = HeapAlloc(GetProcessHeap(), 0, capacity * sizeof(*events));
        if (!events)
        {
            ERR("Out of memory, event %u dropped\n", event->type);
            return;
        }
        manager->events = events;
        manager->event_capacity = capacity;
    }
    manager->events[manager->event_count] = *event;
    IUnknown_AddRef(event->handler);
    if (event->storyboard)
        IUIAnimationStoryboard_AddRef(event->storyboard);
    if (event->variable)
        IUIAnimationVariable_AddRef(event->variable);
    manager->event_count++;
}

static void manager_flush_events(struct manager *manager)
{
    struct event event;

    while (manager->event_head < manager->event_count)
    {
        event = manager->events[manager->event_head++];
        if (manager->event_head == manager->event_count)
            manager->event_head = manager->event_count = 0;

        switch (event.type)
        {
        case EVENT_STORYBOARD_STATUS:
            IUIAnimationStoryboardEventHandler_OnStoryboardStatusChanged((IUIAnimationStoryboardEventHandler *)event.handler,
                event.storyboard, event.status, event.previous_status);
            break;
        case EVENT_STORYBOARD_UPDATED:
            IUIAnimationStoryboardEventHandler_OnStoryboardUpdated((IUIAnimationStoryboardEventHandler *)event.handler,
                event.storyboard);
            break;
        case EVENT_VALUE:
            IUIAnimationVariableChangeHandler_OnValueChanged((IUIAnimationVariableChangeHandler *)event.handler,
                event.storyboard, event.variable, event.value, event.previous);
            break;
        case EVENT_INTEGER_VALUE:
            IUIAnimationVariableIntegerChangeHandler_OnIntegerValueChanged(
                (IUIAnimationVariableIntegerChangeHandler *)event.handler, event.storyboard, event.variable,
                event.integer_value, event.integer_previous);
            break;
        case EVENT_MANAGER_STATUS:
            IUIAnimationManagerEventHandler_OnManagerStatusChanged((IUIAnimationManagerEventHandler *)event.handler,
                event.status, event.previous_status);
            break;
        case EVENT_TIMER_CLIENT_STATUS:
            IUIAnimationTimerClientEventHandler_OnTimerClientStatusChanged(
                (IUIAnimationTimerClientEventHandler *)event.handler, event.status, event.previous_status);
            break;
        }
        IUnknown_Release(event.handler);
        if (event.storyboard)
            IUIAnimationStoryboard_Release(event.storyboard);
        if (event.variable)
            IUIAnimationVariable_Release(event.variable);
    }
}

static void storyboard_set_status(struct storyboard *sb, UI_ANIMATION_STORYBOARD_STATUS status,
                                  UI_ANIMATION_STORYBOARD_STATUS reported_previous)
{
    struct event event = { EVENT_STORYBOARD_STATUS };

    sb->status = status;
    event.handler = (IUnknown *)sb->handler;
    event.storyboard = &sb->IUIAnimationStoryboard_iface;
    event.status = status;
    event.previous_status = reported_previous;
    manager_queue_event(sb->manager, &event);
}

static void storyboard_queue_updated(struct storyboard *sb)
{
    struct event event = { EVENT_STORYBOARD_UPDATED };

    event.handler = (IUnknown *)sb->handler;
    event.storyboard = &sb->IUIAnimationStoryboard_iface;
    manager_queue_event(sb->manager, &event);
}

static void manager_refresh_status(struct manager *manager)
{
    UI_ANIMATION_MANAGER_STATUS status;
    struct event event = { EVENT_MANAGER_STATUS };

    status = (!manager->paused && !list_empty(&manager->active)) ? UI_ANIMATION_MANAGER_BUSY : UI_ANIMATION_MANAGER_IDLE;
    if (status == manager->status)
        return;
    event.status = status;
    event.previous_status = manager->status;
    manager->status = status;
    event.handler = (IUnknown *)manager->event_handler;
    manager_queue_event(manager, &event);
    event.type = EVENT_TIMER_CLIENT_STATUS;
    event.handler = (IUnknown *)manager->timer_client;
    manager_queue_event(manager, &event);
}

static double manager_now(const struct manager *manager)
{
    return manager->last_update - manager->offset;
}

static BOOL manager_animation_disabled(const struct manager *manager)
{
    BOOL enabled = TRUE;

    if (manager->mode == UI_ANIMATION_MODE_DISABLED)
        return TRUE;
    if (manager->mode == UI_ANIMATION_MODE_ENABLED)
        return FALSE;
    if (!SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &enabled, 0))
        return FALSE;
    return !enabled;
}

/* Variables */

static double variable_clamp(const struct variable *var, double value)
{
    if (var->has_lower && value < var->lower)
        value = var->lower;
    if (var->has_upper && value > var->upper)
        value = var->upper;
    return value;
}

static INT32 variable_round(const struct variable *var, double value)
{
    double rounded;

    value = variable_clamp(var, value);
    switch (var->rounding)
    {
    case UI_ANIMATION_ROUNDING_FLOOR:
        rounded = floor(value);
        break;
    case UI_ANIMATION_ROUNDING_CEILING:
        rounded = ceil(value);
        break;
    default:
        rounded = floor(value + 0.5);
        break;
    }
    if (isnan(rounded))
        return 0;
    if (rounded <= -2147483648.0)
        return INT_MIN;
    if (rounded >= 2147483647.0)
        return INT_MAX;
    return (INT32)rounded;
}

/* Storyboard timelines */

static struct track *storyboard_track(const struct storyboard *sb, const struct variable *var)
{
    unsigned int i;

    for (i = 0; i < sb->track_count; i++)
    {
        if (sb->tracks[i].variable == var)
            return &sb->tracks[i];
    }
    return NULL;
}

static double storyboard_real_duration(const struct storyboard *sb)
{
    const struct loop *loop;
    double duration = sb->base_duration;

    LIST_FOR_EACH_ENTRY(loop, &sb->loops, struct loop, entry)
    {
        if (loop->length <= 0.0)
            continue;
        if (loop->plays < 0)
            return INFINITY;
        duration += (loop->plays - 1) * loop->length;
    }
    return duration;
}

static double storyboard_base_time(const struct storyboard *sb, double local)
{
    const struct loop *loop;
    double shift = 0.0, start;

    LIST_FOR_EACH_ENTRY(loop, &sb->loops, struct loop, entry)
    {
        if (loop->length <= 0.0)
            continue;
        start = loop->begin + shift;
        if (local < start)
            break;
        if (loop->plays < 0 || local < start + loop->plays * loop->length)
            return loop->begin + fmod(local - start, loop->length);
        shift += (loop->plays - 1) * loop->length;
    }
    return local - shift;
}

static double storyboard_local_time(const struct storyboard *sb, double t)
{
    if (sb->compressed && t >= sb->compress_time)
    {
        if (sb->compress_span <= 0.0)
            return sb->duration;
        return sb->compress_local + (t - sb->compress_time) * (sb->duration - sb->compress_local) / sb->compress_span;
    }
    return t - sb->start;
}

static double storyboard_natural_end(const struct storyboard *sb)
{
    if (sb->compressed)
        return sb->compress_time + max(sb->compress_span, 0.0);
    return sb->start + sb->duration;
}

/* Time at which a point of the storyboard's base timeline is reached, last loop iteration included */
static double storyboard_time_of_base(const struct storyboard *sb, double base)
{
    const struct loop *loop;
    double shift = 0.0, local;

    LIST_FOR_EACH_ENTRY(loop, &sb->loops, struct loop, entry)
    {
        if (loop->length <= 0.0)
            continue;
        if (base <= loop->begin)
            break;
        if (loop->plays < 0)
            return INFINITY;
        shift += (loop->plays - 1) * loop->length;
    }
    local = base + shift;
    if (sb->compressed && local >= sb->compress_local)
    {
        if (sb->duration <= sb->compress_local)
            return sb->compress_time;
        return sb->compress_time + (local - sb->compress_local) * sb->compress_span / (sb->duration - sb->compress_local);
    }
    return sb->start + local;
}

/* Time at which the storyboard stops changing a variable */
static double track_end(const struct storyboard *sb, const struct track *track)
{
    const struct sb_item *last;
    double natural = storyboard_natural_end(sb);

    if (!track->count)
        return -INFINITY;
    last = track->segments[track->count - 1];
    return min(natural, storyboard_time_of_base(sb, last->begin + last->duration));
}

static BOOL storyboard_truncated(const struct storyboard *sb)
{
    unsigned int i;

    for (i = 0; i < sb->track_count; i++)
    {
        if (sb->tracks[i].trimmed && sb->tracks[i].trim_time < max(track_end(sb, &sb->tracks[i]), sb->start))
            return TRUE;
    }
    return FALSE;
}

/* A trimmed storyboard ends when the variables left to it end. */
static double storyboard_end(const struct storyboard *sb)
{
    double natural = storyboard_natural_end(sb), end = -INFINITY, trim_end = -INFINITY, track_time;
    BOOL trimmed = FALSE;
    unsigned int i;

    for (i = 0; i < sb->track_count; i++)
        trimmed |= sb->tracks[i].trimmed;
    if (!trimmed)
        return natural;
    for (i = 0; i < sb->track_count; i++)
    {
        track_time = track_end(sb, &sb->tracks[i]);
        if (sb->tracks[i].trimmed)
        {
            trim_end = max(trim_end, min(sb->tracks[i].trim_time, natural));
            track_time = min(track_time, sb->tracks[i].trim_time);
        }
        end = max(end, track_time);
    }
    if (end == -INFINITY)
        return trim_end;
    return end;
}

static void track_sample(const struct track *track, double base, double *value, double *velocity)
{
    const struct sb_item *segment;
    unsigned int i;

    *value = track->x0;
    *velocity = base <= 0.0 ? track->v0 : 0.0;
    for (i = 0; i < track->count; i++)
    {
        segment = track->segments[i];
        if (base < segment->begin)
            return;
        if (base < segment->begin + segment->duration)
        {
            transition_sample(segment->transition, base - segment->begin, value, velocity);
            return;
        }
        *value = segment->transition->final_value;
        *velocity = 0.0;
    }
}

static void track_state(const struct storyboard *sb, const struct track *track, double t, double *value, double *velocity)
{
    double local;

    if (t >= storyboard_natural_end(sb))
    {
        *value = track->final_value;
        *velocity = 0.0;
        return;
    }
    local = storyboard_local_time(sb, t);
    if (local < 0.0)
    {
        *value = track->x0;
        *velocity = 0.0;
        return;
    }
    track_sample(track, storyboard_base_time(sb, local), value, velocity);
    if (sb->compressed && t >= sb->compress_time && sb->compress_span > 0.0)
        *velocity *= (sb->duration - sb->compress_local) / sb->compress_span;
}

/* Value, velocity and controlling storyboard of a variable at an animation time */
static void variable_state_at(struct manager *manager, struct variable *var, double t, const struct storyboard *exclude,
                              double *value, double *velocity, struct storyboard **owner)
{
    struct storyboard *sb;
    struct track *track;

    LIST_FOR_EACH_ENTRY_REV(sb, &manager->active, struct storyboard, active_entry)
    {
        if (sb == exclude)
            continue;
        track = storyboard_track(sb, var);
        if (!track || t < sb->start)
            continue;
        if (track->trimmed && t > track->trim_time)
            continue;
        track_state(sb, track, t, value, velocity);
        if (owner)
            *owner = sb;
        return;
    }
    *value = var->value;
    *velocity = 0.0;
    if (owner)
        *owner = NULL;
}

static struct storyboard *variable_current_storyboard(struct variable *var)
{
    struct manager *manager = var->manager;
    double now = manager_now(manager);
    struct storyboard *sb;
    struct track *track;

    LIST_FOR_EACH_ENTRY_REV(sb, &manager->active, struct storyboard, active_entry)
    {
        track = storyboard_track(sb, var);
        if (!track)
            continue;
        if (track->trimmed && track->trim_time <= now)
            continue;
        return sb;
    }
    return NULL;
}

static double variable_final_value(struct variable *var)
{
    struct storyboard *sb = variable_current_storyboard(var);

    if (!sb)
        return var->value;
    return storyboard_track(sb, var)->final_value;
}

static struct sb_item *item_previous_on_variable(struct storyboard *sb, struct sb_item *item)
{
    struct list *cursor;
    struct sb_item *prev;

    for (cursor = list_prev(&sb->items, &item->entry); cursor; cursor = list_prev(&sb->items, cursor))
    {
        prev = LIST_ENTRY(cursor, struct sb_item, entry);
        if (prev->kind == ITEM_TRANSITION && prev->variable == item->variable)
            return prev;
    }
    return NULL;
}

static BOOL item_static_end(struct storyboard *sb, struct sb_item *item, double *end);

static BOOL keyframe_static_time(struct storyboard *sb, struct sb_item *key, double *time)
{
    double base;

    if (!key)
    {
        *time = 0.0;
        return TRUE;
    }
    if (key->after)
        return item_static_end(sb, key->after, time);
    if (!keyframe_static_time(sb, key->base, &base))
        return FALSE;
    *time = base + key->offset;
    return TRUE;
}

static BOOL item_static_begin(struct storyboard *sb, struct sb_item *item, double *begin)
{
    struct sb_item *prev;

    if (item->at_key)
        return keyframe_static_time(sb, item->start_key, begin);
    prev = item_previous_on_variable(sb, item);
    if (!prev)
    {
        *begin = 0.0;
        return TRUE;
    }
    return item_static_end(sb, prev, begin);
}

static BOOL item_static_end(struct storyboard *sb, struct sb_item *item, double *end)
{
    double begin, duration;

    if (!item_static_begin(sb, item, &begin))
        return FALSE;
    if (FAILED(transition_get_duration(item->transition, &duration)))
        return FALSE;
    *end = begin + duration;
    return TRUE;
}

static void storyboard_free_tracks(struct storyboard *sb)
{
    unsigned int i;

    for (i = 0; i < sb->track_count; i++)
        HeapFree(GetProcessHeap(), 0, sb->tracks[i].segments);
    HeapFree(GetProcessHeap(), 0, sb->tracks);
    sb->tracks = NULL;
    sb->track_count = 0;
}

static HRESULT storyboard_add_track(struct storyboard *sb, struct variable *var, unsigned int capacity)
{
    struct track *track;

    if (storyboard_track(sb, var))
        return S_OK;
    track = &sb->tracks[sb->track_count];
    memset(track, 0, sizeof(*track));
    track->variable = var;
    if (capacity)
    {
        track->segments = HeapAlloc(GetProcessHeap(), 0, capacity * sizeof(*track->segments));
        if (!track->segments)
            return E_OUTOFMEMORY;
    }
    sb->track_count++;
    return S_OK;
}

static int __cdecl loop_compare(const void *a, const void *b)
{
    const struct loop *x = *(const struct loop *const *)a, *y = *(const struct loop *const *)b;

    if (x->begin < y->begin)
        return -1;
    return x->begin > y->begin;
}

static HRESULT storyboard_sort_loops(struct storyboard *sb)
{
    struct loop **sorted, *loop;
    unsigned int count = list_count(&sb->loops), i = 0;

    if (count < 2)
        return S_OK;
    sorted = HeapAlloc(GetProcessHeap(), 0, count * sizeof(*sorted));
    if (!sorted)
        return E_OUTOFMEMORY;
    LIST_FOR_EACH_ENTRY(loop, &sb->loops, struct loop, entry)
        sorted[i++] = loop;
    qsort(sorted, count, sizeof(*sorted), loop_compare);
    list_init(&sb->loops);
    for (i = 0; i < count; i++)
    {
        list_add_tail(&sb->loops, &sorted[i]->entry);
        if (i && sorted[i]->begin < sorted[i - 1]->begin + sorted[i - 1]->length)
        {
            HeapFree(GetProcessHeap(), 0, sorted);
            return UI_E_LOOPS_OVERLAP;
        }
    }
    HeapFree(GetProcessHeap(), 0, sorted);
    return S_OK;
}

/* Lays the storyboard out from the state of its variables at its start time. */
static HRESULT storyboard_build(struct storyboard *sb, double start)
{
    struct manager *manager = sb->manager;
    unsigned int capacity = 0, per_variable;
    struct sb_item *item, *other, *last;
    struct track *track;
    struct hold *hold;
    struct loop *loop;
    double begin, end, x, v, forced;
    unsigned int i;
    HRESULT hr;

    storyboard_free_tracks(sb);
    sb->start = start;
    sb->compressed = FALSE;
    LIST_FOR_EACH_ENTRY(item, &sb->items, struct sb_item, entry)
        capacity += item->kind == ITEM_TRANSITION;
    capacity += list_count(&sb->holds);
    if (capacity)
    {
        sb->tracks = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, capacity * sizeof(*sb->tracks));
        if (!sb->tracks)
            return E_OUTOFMEMORY;
    }

    LIST_FOR_EACH_ENTRY(item, &sb->items, struct sb_item, entry)
    {
        if (item->kind != ITEM_TRANSITION || storyboard_track(sb, item->variable))
            continue;
        per_variable = 0;
        LIST_FOR_EACH_ENTRY(other, &sb->items, struct sb_item, entry)
            per_variable += other->kind == ITEM_TRANSITION && other->variable == item->variable;
        hr = storyboard_add_track(sb, item->variable, per_variable);
        if (FAILED(hr))
            return hr;
    }
    LIST_FOR_EACH_ENTRY(hold, &sb->holds, struct hold, entry)
    {
        hr = storyboard_add_track(sb, hold->variable, 0);
        if (FAILED(hr))
            return hr;
    }
    for (i = 0; i < sb->track_count; i++)
    {
        track = &sb->tracks[i];
        variable_state_at(manager, track->variable, start, sb, &track->x0, &track->v0, NULL);
    }

    sb->base_duration = 0.0;
    LIST_FOR_EACH_ENTRY(item, &sb->items, struct sb_item, entry)
    {
        if (item->kind == ITEM_KEYFRAME)
        {
            if (item->after)
                item->time = item->after->begin + item->after->duration;
            else
                item->time = (item->base ? item->base->time : 0.0) + item->offset;
            continue;
        }

        track = storyboard_track(sb, item->variable);
        assert(track);
        last = track->count ? track->segments[track->count - 1] : NULL;
        end = last ? last->begin + last->duration : 0.0;
        begin = item->at_key ? (item->start_key ? item->start_key->time : 0.0) : end;
        if (last)
        {
            transition_end_state(last->transition, &x, &v);
            if (begin != end)
                v = 0.0;
        }
        else
        {
            x = track->x0;
            v = begin == 0.0 ? track->v0 : 0.0;
        }
        if (item->has_end_key)
        {
            forced = (item->end_key ? item->end_key->time : 0.0) - begin;
            if (forced < 0.0)
                return UI_E_START_KEYFRAME_AFTER_END;
            item->transition->has_forced_duration = TRUE;
            item->transition->forced_duration = forced;
        }
        hr = transition_prepare(item->transition, x, v);
        if (FAILED(hr))
            return hr;
        item->begin = begin;
        item->duration = item->transition->duration;
        track->segments[track->count++] = item;
        sb->base_duration = max(sb->base_duration, begin + item->duration);
    }

    for (i = 0; i < sb->track_count; i++)
    {
        track = &sb->tracks[i];
        track->final_value = track->count ? track->segments[track->count - 1]->transition->final_value : track->x0;
    }

    LIST_FOR_EACH_ENTRY(loop, &sb->loops, struct loop, entry)
    {
        loop->begin = loop->start_key ? loop->start_key->time : 0.0;
        end = loop->end_key ? loop->end_key->time : 0.0;
        if (end < loop->begin)
            return UI_E_START_KEYFRAME_AFTER_END;
        loop->length = end - loop->begin;
        loop->plays = loop->count;
        sb->base_duration = max(sb->base_duration, end);
    }
    hr = storyboard_sort_loops(sb);
    if (FAILED(hr))
        return hr;
    sb->duration = storyboard_real_duration(sb);
    return S_OK;
}

/* Ends every indefinite loop with the iteration playing at the given time. */
static void storyboard_conclude_loops(struct storyboard *sb, double t)
{
    double local = storyboard_local_time(sb, t), shift = 0.0, start;
    struct loop *loop;

    LIST_FOR_EACH_ENTRY(loop, &sb->loops, struct loop, entry)
    {
        if (loop->length <= 0.0)
            continue;
        start = loop->begin + shift;
        if (loop->plays < 0)
            loop->plays = local < start ? 1 : (INT32)floor((local - start) / loop->length) + 1;
        shift += (loop->plays - 1) * loop->length;
    }
    sb->duration = storyboard_real_duration(sb);
}

static void storyboard_unconclude_loops(struct storyboard *sb)
{
    struct loop *loop;

    LIST_FOR_EACH_ENTRY(loop, &sb->loops, struct loop, entry)
        loop->plays = loop->count;
    sb->duration = storyboard_real_duration(sb);
}

/* Compresses what is left of the storyboard from a time so that it ends within a span. */
static void storyboard_compress(struct storyboard *sb, double from, double span)
{
    double local;

    if (isinf(sb->duration))
        storyboard_conclude_loops(sb, from);
    if (storyboard_natural_end(sb) <= from + span)
        return;
    local = storyboard_local_time(sb, from);
    local = max(0.0, min(local, sb->duration));
    sb->compress_time = from;
    sb->compress_local = local;
    sb->compress_span = span;
    sb->compressed = TRUE;
}

static void storyboard_finish(struct storyboard *sb, double span)
{
    double now = manager_now(sb->manager);

    storyboard_compress(sb, sb->status == UI_ANIMATION_STORYBOARD_SCHEDULED ? max(sb->start, now) : now, span);
}

static void storyboard_deactivate(struct storyboard *sb, struct list *retired)
{
    assert(sb->active);
    list_remove(&sb->active_entry);
    sb->active = FALSE;
    list_add_tail(retired, &sb->active_entry);
}

static void release_retired(struct list *retired)
{
    struct storyboard *sb, *next;

    LIST_FOR_EACH_ENTRY_SAFE(sb, next, retired, struct storyboard, active_entry)
    {
        list_remove(&sb->active_entry);
        IUIAnimationStoryboard_Release(&sb->IUIAnimationStoryboard_iface);
    }
}

static void storyboard_abandon(struct storyboard *sb, struct list *retired)
{
    UI_ANIMATION_STORYBOARD_STATUS previous = sb->status;

    storyboard_deactivate(sb, retired);
    if (previous == UI_ANIMATION_STORYBOARD_PLAYING)
    {
        storyboard_set_status(sb, UI_ANIMATION_STORYBOARD_READY, previous);
        return;
    }
    storyboard_set_status(sb, UI_ANIMATION_STORYBOARD_CANCELLED, previous);
    storyboard_set_status(sb, UI_ANIMATION_STORYBOARD_READY, UI_ANIMATION_STORYBOARD_CANCELLED);
}

static BOOL storyboard_shares_variables(const struct storyboard *sb, const struct storyboard *other, double t)
{
    const struct track *track;
    unsigned int i;

    for (i = 0; i < sb->track_count; i++)
    {
        track = storyboard_track(other, sb->tracks[i].variable);
        if (track && !(track->trimmed && track->trim_time <= t))
            return TRUE;
    }
    return FALSE;
}

enum conflict_action
{
    ACTION_CANCEL,
    ACTION_TRIM,
    ACTION_DELAY,
    ACTION_COMPRESS,
    ACTION_FINISH_PENDING,
};

struct conflict
{
    struct storyboard *storyboard;
    enum conflict_action action;
    BOOL concluded;
};

static BOOL comparison_grants(IUIAnimationPriorityComparison *comparison, struct storyboard *scheduled,
                              struct storyboard *sb, UI_ANIMATION_PRIORITY_EFFECT effect, BOOL missing)
{
    if (!comparison)
        return missing;
    return IUIAnimationPriorityComparison_HasPriority(comparison, &scheduled->IUIAnimationStoryboard_iface,
                                                       &sb->IUIAnimationStoryboard_iface, effect) == S_OK;
}

static UI_ANIMATION_PRIORITY_EFFECT conflict_effect(const struct storyboard *scheduled, double start, double delay)
{
    double remaining = storyboard_end(scheduled) - start;

    if (isinf(remaining))
        return UI_ANIMATION_PRIORITY_EFFECT_FAILURE;
    if (delay == UI_ANIMATION_SECONDS_EVENTUALLY || remaining <= delay)
        return UI_ANIMATION_PRIORITY_EFFECT_DELAY;
    return UI_ANIMATION_PRIORITY_EFFECT_FAILURE;
}

/* Decides how a scheduled storyboard yields to a new one; FALSE when the new one cannot be scheduled. */
static BOOL conflict_decide(struct manager *manager, struct storyboard *sb, struct conflict *conflict, double start,
                            double delay)
{
    struct storyboard *scheduled = conflict->storyboard;
    UI_ANIMATION_PRIORITY_EFFECT effect = conflict_effect(scheduled, start, delay);

    if (scheduled->status == UI_ANIMATION_STORYBOARD_SCHEDULED)
    {
        if (comparison_grants(manager->cancel, scheduled, sb, effect, FALSE))
            conflict->action = ACTION_CANCEL;
        else if (comparison_grants(manager->trim, scheduled, sb, effect, TRUE))
            conflict->action = ACTION_TRIM;
        else
            conflict->action = ACTION_FINISH_PENDING;
        return TRUE;
    }

    if (comparison_grants(manager->trim, scheduled, sb, effect, TRUE))
    {
        conflict->action = ACTION_TRIM;
        return TRUE;
    }
    if (effect == UI_ANIMATION_PRIORITY_EFFECT_DELAY)
    {
        conflict->action = ACTION_DELAY;
        return TRUE;
    }
    if (isinf(scheduled->duration))
    {
        if (!comparison_grants(manager->conclude, scheduled, sb, effect, FALSE))
            return FALSE;
        storyboard_conclude_loops(scheduled, manager_now(manager));
        conflict->concluded = TRUE;
        effect = conflict_effect(scheduled, start, delay);
        if (comparison_grants(manager->trim, scheduled, sb, effect, TRUE))
        {
            conflict->action = ACTION_TRIM;
            return TRUE;
        }
        if (effect == UI_ANIMATION_PRIORITY_EFFECT_DELAY)
        {
            conflict->action = ACTION_DELAY;
            return TRUE;
        }
    }
    /* FIXME: a missing compress comparison refuses compression; not measured. */
    if (comparison_grants(manager->compress, scheduled, sb, effect, FALSE))
    {
        conflict->action = ACTION_COMPRESS;
        return TRUE;
    }
    if (conflict->concluded)
    {
        storyboard_unconclude_loops(scheduled);
        conflict->concluded = FALSE;
    }
    return FALSE;
}

static HRESULT storyboard_schedule(struct storyboard *sb, double time, UI_ANIMATION_SCHEDULING_RESULT *result)
{
    struct manager *manager = sb->manager;
    UI_ANIMATION_STORYBOARD_STATUS previous;
    struct conflict *conflicts = NULL;
    unsigned int count = 0, i;
    struct storyboard *other;
    double start, delay, now;
    struct list retired;
    BOOL failed = FALSE;
    struct track *track;
    unsigned int t;
    HRESULT hr;

    if (result)
        *result = UI_ANIMATION_SCHEDULING_UNEXPECTED_FAILURE;
    if (manager->shutdown)
        return UI_E_SHUTDOWN_CALLED;
    if (sb->status == UI_ANIMATION_STORYBOARD_SCHEDULED || sb->status == UI_ANIMATION_STORYBOARD_PLAYING)
    {
        if (result)
            *result = UI_ANIMATION_SCHEDULING_ALREADY_SCHEDULED;
        return S_OK;
    }

    start = time - manager->offset;
    now = manager_now(manager);
    delay = sb->has_delay ? sb->delay : manager->default_delay;
    hr = storyboard_build(sb, start);
    if (FAILED(hr))
    {
        storyboard_free_tracks(sb);
        return hr;
    }

    list_init(&retired);
    if (!list_empty(&manager->active))
    {
        conflicts = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, list_count(&manager->active) * sizeof(*conflicts));
        if (!conflicts)
            return E_OUTOFMEMORY;
    }
    LIST_FOR_EACH_ENTRY(other, &manager->active, struct storyboard, active_entry)
    {
        if (!storyboard_shares_variables(sb, other, start) || storyboard_end(other) <= start)
            continue;
        conflicts[count].storyboard = other;
        if (!conflict_decide(manager, sb, &conflicts[count], start, delay))
        {
            failed = TRUE;
            break;
        }
        count++;
    }

    if (failed)
    {
        for (i = 0; i < count; i++)
        {
            if (conflicts[i].concluded)
                storyboard_unconclude_loops(conflicts[i].storyboard);
        }
        HeapFree(GetProcessHeap(), 0, conflicts);
        storyboard_free_tracks(sb);
        sb->sealed = TRUE;
        storyboard_set_status(sb, UI_ANIMATION_STORYBOARD_INSUFFICIENT_PRIORITY, UI_ANIMATION_STORYBOARD_SCHEDULED);
        storyboard_set_status(sb, UI_ANIMATION_STORYBOARD_READY, UI_ANIMATION_STORYBOARD_INSUFFICIENT_PRIORITY);
        if (result)
            *result = UI_ANIMATION_SCHEDULING_INSUFFICIENT_PRIORITY;
        manager_flush_events(manager);
        return S_OK;
    }

    for (i = 0; i < count; i++)
    {
        if (conflicts[i].action == ACTION_DELAY)
            start = max(start, storyboard_end(conflicts[i].storyboard));
        else if (conflicts[i].action == ACTION_COMPRESS && delay > 0.0)
            start = max(start, time - manager->offset + delay);
    }
    for (i = 0; i < count; i++)
    {
        other = conflicts[i].storyboard;
        switch (conflicts[i].action)
        {
        case ACTION_CANCEL:
            storyboard_abandon(other, &retired);
            break;
        case ACTION_TRIM:
            for (t = 0; t < sb->track_count; t++)
            {
                track = storyboard_track(other, sb->tracks[t].variable);
                if (!track)
                    continue;
                if (!track->trimmed || track->trim_time > start)
                    track->trim_time = start;
                track->trimmed = TRUE;
            }
            break;
        case ACTION_COMPRESS:
            storyboard_compress(other, now, max(0.0, start - now));
            break;
        case ACTION_FINISH_PENDING:
            other->start = min(other->start, start);
            storyboard_compress(other, min(max(other->start, now), start), 0.0);
            break;
        case ACTION_DELAY:
            break;
        }
    }
    HeapFree(GetProcessHeap(), 0, conflicts);

    if (start != sb->start || count)
    {
        hr = storyboard_build(sb, start);
        if (FAILED(hr))
        {
            storyboard_free_tracks(sb);
            release_retired(&retired);
            manager_flush_events(manager);
            return hr;
        }
    }

    previous = sb->status;
    sb->sealed = TRUE;
    IUIAnimationStoryboard_AddRef(&sb->IUIAnimationStoryboard_iface);
    list_add_tail(&manager->active, &sb->active_entry);
    sb->active = TRUE;
    storyboard_set_status(sb, UI_ANIMATION_STORYBOARD_SCHEDULED, previous);
    manager_refresh_status(manager);
    if (result)
        *result = UI_ANIMATION_SCHEDULING_SUCCEEDED;
    release_retired(&retired);
    manager_flush_events(manager);
    return S_OK;
}

static HRESULT manager_update(struct manager *manager, double time, UI_ANIMATION_UPDATE_RESULT *result)
{
    struct storyboard *sb, *next;
    struct variable *var;
    struct list retired;
    double t, value, velocity, old_value, new_value;
    struct event event;
    BOOL changed = FALSE;

    if (result)
        *result = UI_ANIMATION_UPDATE_NO_CHANGE;
    if (manager->shutdown)
        return UI_E_SHUTDOWN_CALLED;
    if (!(time >= 0.0))
        return E_INVALIDARG;
    if (time < manager->last_update)
        return UI_E_TIME_BEFORE_LAST_UPDATE;
    if (time == manager->last_update)
        return S_OK;
    if (manager->paused || manager->resume_pending)
    {
        manager->offset += time - manager->last_update;
        manager->last_update = time;
        manager->resume_pending = FALSE;
        return S_OK;
    }
    manager->last_update = time;
    t = manager_now(manager);

    if (manager_animation_disabled(manager))
    {
        LIST_FOR_EACH_ENTRY(sb, &manager->active, struct storyboard, active_entry)
            storyboard_compress(sb, t, 0.0);
    }

    LIST_FOR_EACH_ENTRY(sb, &manager->active, struct storyboard, active_entry)
    {
        sb->finishing = storyboard_end(sb) <= t;
        sb->changed = FALSE;
    }
    LIST_FOR_EACH_ENTRY(var, &manager->variables, struct variable, entry)
    {
        variable_state_at(manager, var, t, NULL, &value, &velocity, &var->next_owner);
        var->next_value = value;
        var->changed = variable_clamp(var, value) != variable_clamp(var, var->value);
        if (var->changed && var->next_owner)
            var->next_owner->changed = TRUE;
        changed |= var->changed;
    }

    list_init(&retired);
    LIST_FOR_EACH_ENTRY_SAFE(sb, next, &manager->active, struct storyboard, active_entry)
    {
        UI_ANIMATION_STORYBOARD_STATUS previous = sb->status;

        if (!sb->finishing)
            continue;
        if (storyboard_truncated(sb))
        {
            storyboard_set_status(sb, UI_ANIMATION_STORYBOARD_TRUNCATED, previous);
            storyboard_set_status(sb, UI_ANIMATION_STORYBOARD_READY, UI_ANIMATION_STORYBOARD_TRUNCATED);
        }
        else
        {
            if (sb->changed)
                storyboard_queue_updated(sb);
            storyboard_set_status(sb, UI_ANIMATION_STORYBOARD_FINISHED, previous);
            storyboard_set_status(sb, UI_ANIMATION_STORYBOARD_READY, UI_ANIMATION_STORYBOARD_FINISHED);
        }
    }
    LIST_FOR_EACH_ENTRY(sb, &manager->active, struct storyboard, active_entry)
    {
        if (!sb->finishing && sb->status == UI_ANIMATION_STORYBOARD_SCHEDULED && sb->start <= t)
            storyboard_set_status(sb, UI_ANIMATION_STORYBOARD_PLAYING, UI_ANIMATION_STORYBOARD_SCHEDULED);
    }
    LIST_FOR_EACH_ENTRY(sb, &manager->active, struct storyboard, active_entry)
    {
        if (!sb->finishing && sb->status == UI_ANIMATION_STORYBOARD_PLAYING && sb->changed)
            storyboard_queue_updated(sb);
    }

    LIST_FOR_EACH_ENTRY(var, &manager->variables, struct variable, entry)
    {
        old_value = var->value;
        var->previous = var->value;
        var->value = var->next_value;
        if (!var->changed)
            continue;
        memset(&event, 0, sizeof(event));
        event.storyboard = (var->next_owner && !var->next_owner->finishing) ?
                           &var->next_owner->IUIAnimationStoryboard_iface : NULL;
        event.variable = &var->IUIAnimationVariable_iface;
        new_value = variable_clamp(var, var->value);
        event.type = EVENT_VALUE;
        event.handler = (IUnknown *)var->change_handler;
        event.value = new_value;
        event.previous = variable_clamp(var, old_value);
        manager_queue_event(manager, &event);
        event.type = EVENT_INTEGER_VALUE;
        event.handler = (IUnknown *)var->integer_handler;
        event.integer_value = variable_round(var, var->value);
        event.integer_previous = variable_round(var, old_value);
        if (event.integer_value != event.integer_previous)
            manager_queue_event(manager, &event);
    }

    LIST_FOR_EACH_ENTRY_SAFE(sb, next, &manager->active, struct storyboard, active_entry)
    {
        if (sb->finishing)
            storyboard_deactivate(sb, &retired);
    }
    manager_refresh_status(manager);
    if (result && changed)
        *result = UI_ANIMATION_UPDATE_VARIABLES_CHANGED;
    release_retired(&retired);
    manager_flush_events(manager);
    return S_OK;
}

/* IUIAnimationVariable */

static HRESULT WINAPI variable_QueryInterface(IUIAnimationVariable *iface, REFIID iid, void **out)
{
    TRACE("(%p, %s, %p)\n", iface, debugstr_guid(iid), out);

    if (!out)
        return E_POINTER;
    if (IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_IUIAnimationVariable))
    {
        *out = iface;
        IUIAnimationVariable_AddRef(iface);
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI variable_AddRef(IUIAnimationVariable *iface)
{
    struct variable *var = impl_from_IUIAnimationVariable(iface);
    LONG ref = InterlockedIncrement(&var->ref);

    assert(ref > 1);
    return ref;
}

static ULONG WINAPI variable_Release(IUIAnimationVariable *iface)
{
    struct variable *var = impl_from_IUIAnimationVariable(iface);
    struct manager *manager = var->manager;
    LONG ref = InterlockedDecrement(&var->ref);

    assert(ref >= 0);
    if (!ref)
    {
        EnterCriticalSection(&manager->cs);
        list_remove(&var->entry);
        LeaveCriticalSection(&manager->cs);
        if (var->tag_object)
            IUnknown_Release(var->tag_object);
        if (var->change_handler)
            IUIAnimationVariableChangeHandler_Release(var->change_handler);
        if (var->integer_handler)
            IUIAnimationVariableIntegerChangeHandler_Release(var->integer_handler);
        HeapFree(GetProcessHeap(), 0, var);
        IUIAnimationManager_Release(&manager->IUIAnimationManager_iface);
    }
    return ref;
}

static HRESULT variable_get(IUIAnimationVariable *iface, double *value, int which)
{
    struct variable *var = impl_from_IUIAnimationVariable(iface);
    struct manager *manager = var->manager;

    if (!value)
        return E_POINTER;
    EnterCriticalSection(&manager->cs);
    if (which == 0)
        *value = variable_clamp(var, var->value);
    else if (which == 1)
        *value = variable_clamp(var, variable_final_value(var));
    else
        *value = variable_clamp(var, var->previous);
    LeaveCriticalSection(&manager->cs);
    return S_OK;
}

static HRESULT variable_get_integer(IUIAnimationVariable *iface, INT32 *value, int which)
{
    struct variable *var = impl_from_IUIAnimationVariable(iface);
    double result;
    HRESULT hr;

    if (!value)
        return E_POINTER;
    hr = variable_get(iface, &result, which);
    if (FAILED(hr))
        return hr;
    *value = variable_round(var, result);
    return S_OK;
}

static HRESULT WINAPI variable_GetValue(IUIAnimationVariable *iface, DOUBLE *value)
{
    TRACE("(%p, %p)\n", iface, value);
    return variable_get(iface, value, 0);
}

static HRESULT WINAPI variable_GetFinalValue(IUIAnimationVariable *iface, DOUBLE *value)
{
    TRACE("(%p, %p)\n", iface, value);
    return variable_get(iface, value, 1);
}

static HRESULT WINAPI variable_GetPreviousValue(IUIAnimationVariable *iface, DOUBLE *value)
{
    TRACE("(%p, %p)\n", iface, value);
    return variable_get(iface, value, 2);
}

static HRESULT WINAPI variable_GetIntegerValue(IUIAnimationVariable *iface, INT32 *value)
{
    TRACE("(%p, %p)\n", iface, value);
    return variable_get_integer(iface, value, 0);
}

static HRESULT WINAPI variable_GetFinalIntegerValue(IUIAnimationVariable *iface, INT32 *value)
{
    TRACE("(%p, %p)\n", iface, value);
    return variable_get_integer(iface, value, 1);
}

static HRESULT WINAPI variable_GetPreviousIntegerValue(IUIAnimationVariable *iface, INT32 *value)
{
    TRACE("(%p, %p)\n", iface, value);
    return variable_get_integer(iface, value, 2);
}

static HRESULT WINAPI variable_GetCurrentStoryboard(IUIAnimationVariable *iface, IUIAnimationStoryboard **storyboard)
{
    struct variable *var = impl_from_IUIAnimationVariable(iface);
    struct manager *manager = var->manager;
    struct storyboard *sb;

    TRACE("(%p, %p)\n", iface, storyboard);

    if (!storyboard)
        return E_POINTER;
    EnterCriticalSection(&manager->cs);
    sb = variable_current_storyboard(var);
    *storyboard = sb ? &sb->IUIAnimationStoryboard_iface : NULL;
    if (*storyboard)
        IUIAnimationStoryboard_AddRef(*storyboard);
    LeaveCriticalSection(&manager->cs);
    return S_OK;
}

static HRESULT WINAPI variable_SetLowerBound(IUIAnimationVariable *iface, DOUBLE bound)
{
    struct variable *var = impl_from_IUIAnimationVariable(iface);

    TRACE("(%p, %f)\n", iface, bound);

    EnterCriticalSection(&var->manager->cs);
    var->lower = bound;
    var->has_lower = TRUE;
    LeaveCriticalSection(&var->manager->cs);
    return S_OK;
}

static HRESULT WINAPI variable_SetUpperBound(IUIAnimationVariable *iface, DOUBLE bound)
{
    struct variable *var = impl_from_IUIAnimationVariable(iface);

    TRACE("(%p, %f)\n", iface, bound);

    EnterCriticalSection(&var->manager->cs);
    var->upper = bound;
    var->has_upper = TRUE;
    LeaveCriticalSection(&var->manager->cs);
    return S_OK;
}

static HRESULT WINAPI variable_SetRoundingMode(IUIAnimationVariable *iface, UI_ANIMATION_ROUNDING_MODE mode)
{
    struct variable *var = impl_from_IUIAnimationVariable(iface);

    TRACE("(%p, %d)\n", iface, mode);

    if (mode != UI_ANIMATION_ROUNDING_NEAREST && mode != UI_ANIMATION_ROUNDING_FLOOR &&
        mode != UI_ANIMATION_ROUNDING_CEILING)
        return E_INVALIDARG;
    EnterCriticalSection(&var->manager->cs);
    var->rounding = mode;
    LeaveCriticalSection(&var->manager->cs);
    return S_OK;
}

static HRESULT WINAPI variable_SetTag(IUIAnimationVariable *iface, IUnknown *object, UINT32 id)
{
    struct variable *var = impl_from_IUIAnimationVariable(iface);

    TRACE("(%p, %p, %u)\n", iface, object, id);

    EnterCriticalSection(&var->manager->cs);
    replace_interface(&var->tag_object, object);
    var->tag_id = id;
    var->has_tag = TRUE;
    LeaveCriticalSection(&var->manager->cs);
    return S_OK;
}

static HRESULT WINAPI variable_GetTag(IUIAnimationVariable *iface, IUnknown **object, UINT32 *id)
{
    struct variable *var = impl_from_IUIAnimationVariable(iface);
    HRESULT hr = S_OK;

    TRACE("(%p, %p, %p)\n", iface, object, id);

    EnterCriticalSection(&var->manager->cs);
    if (!var->has_tag)
        hr = UI_E_VALUE_NOT_SET;
    if (object)
    {
        *object = var->has_tag ? var->tag_object : NULL;
        if (*object)
            IUnknown_AddRef(*object);
    }
    if (id)
        *id = var->has_tag ? var->tag_id : 0;
    LeaveCriticalSection(&var->manager->cs);
    return hr;
}

static HRESULT WINAPI variable_SetVariableChangeHandler(IUIAnimationVariable *iface,
                                                        IUIAnimationVariableChangeHandler *handler)
{
    struct variable *var = impl_from_IUIAnimationVariable(iface);

    TRACE("(%p, %p)\n", iface, handler);

    EnterCriticalSection(&var->manager->cs);
    replace_interface((IUnknown **)&var->change_handler, (IUnknown *)handler);
    LeaveCriticalSection(&var->manager->cs);
    return S_OK;
}

static HRESULT WINAPI variable_SetVariableIntegerChangeHandler(IUIAnimationVariable *iface,
                                                               IUIAnimationVariableIntegerChangeHandler *handler)
{
    struct variable *var = impl_from_IUIAnimationVariable(iface);

    TRACE("(%p, %p)\n", iface, handler);

    EnterCriticalSection(&var->manager->cs);
    replace_interface((IUnknown **)&var->integer_handler, (IUnknown *)handler);
    LeaveCriticalSection(&var->manager->cs);
    return S_OK;
}

static const IUIAnimationVariableVtbl variable_vtbl =
{
    variable_QueryInterface,
    variable_AddRef,
    variable_Release,
    variable_GetValue,
    variable_GetFinalValue,
    variable_GetPreviousValue,
    variable_GetIntegerValue,
    variable_GetFinalIntegerValue,
    variable_GetPreviousIntegerValue,
    variable_GetCurrentStoryboard,
    variable_SetLowerBound,
    variable_SetUpperBound,
    variable_SetRoundingMode,
    variable_SetTag,
    variable_GetTag,
    variable_SetVariableChangeHandler,
    variable_SetVariableIntegerChangeHandler,
};

/* IUIAnimationStoryboard */

BOOL transition_storyboard_active(const struct transition *transition)
{
    const struct storyboard *owner = transition->owner;

    return owner && owner->active;
}

static HRESULT WINAPI storyboard_QueryInterface(IUIAnimationStoryboard *iface, REFIID iid, void **out)
{
    TRACE("(%p, %s, %p)\n", iface, debugstr_guid(iid), out);

    if (!out)
        return E_POINTER;
    if (IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_IUIAnimationStoryboard))
    {
        *out = iface;
        IUIAnimationStoryboard_AddRef(iface);
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI storyboard_AddRef(IUIAnimationStoryboard *iface)
{
    struct storyboard *sb = impl_from_IUIAnimationStoryboard(iface);
    LONG ref = InterlockedIncrement(&sb->ref);

    assert(ref > 1);
    return ref;
}

static ULONG WINAPI storyboard_Release(IUIAnimationStoryboard *iface)
{
    struct storyboard *sb = impl_from_IUIAnimationStoryboard(iface);
    struct manager *manager = sb->manager;
    LONG ref = InterlockedDecrement(&sb->ref);
    struct sb_item *item, *next_item;
    struct hold *hold, *next_hold;
    struct loop *loop, *next_loop;

    assert(ref >= 0);
    if (!ref)
    {
        assert(!sb->active);
        EnterCriticalSection(&manager->cs);
        list_remove(&sb->entry);
        LeaveCriticalSection(&manager->cs);
        storyboard_free_tracks(sb);
        LIST_FOR_EACH_ENTRY_SAFE(item, next_item, &sb->items, struct sb_item, entry)
        {
            if (item->kind == ITEM_TRANSITION)
            {
                item->transition->owner = NULL;
                IUIAnimationTransition_Release(&item->transition->IUIAnimationTransition_iface);
                IUIAnimationVariable_Release(&item->variable->IUIAnimationVariable_iface);
            }
            HeapFree(GetProcessHeap(), 0, item);
        }
        LIST_FOR_EACH_ENTRY_SAFE(hold, next_hold, &sb->holds, struct hold, entry)
        {
            IUIAnimationVariable_Release(&hold->variable->IUIAnimationVariable_iface);
            HeapFree(GetProcessHeap(), 0, hold);
        }
        LIST_FOR_EACH_ENTRY_SAFE(loop, next_loop, &sb->loops, struct loop, entry)
            HeapFree(GetProcessHeap(), 0, loop);
        if (sb->tag_object)
            IUnknown_Release(sb->tag_object);
        if (sb->handler)
            IUIAnimationStoryboardEventHandler_Release(sb->handler);
        HeapFree(GetProcessHeap(), 0, sb);
        IUIAnimationManager_Release(&manager->IUIAnimationManager_iface);
    }
    return ref;
}

static BOOL storyboard_has_keyframe(struct storyboard *sb, UI_ANIMATION_KEYFRAME keyframe, struct sb_item **item)
{
    struct sb_item *cursor;

    if (keyframe == UI_ANIMATION_KEYFRAME_STORYBOARD_START)
    {
        *item = NULL;
        return TRUE;
    }
    LIST_FOR_EACH_ENTRY(cursor, &sb->items, struct sb_item, entry)
    {
        if (cursor->kind == ITEM_KEYFRAME && (UI_ANIMATION_KEYFRAME)cursor == keyframe)
        {
            *item = cursor;
            return TRUE;
        }
    }
    return FALSE;
}

static struct sb_item *storyboard_find_transition(struct storyboard *sb, struct transition *transition)
{
    struct sb_item *item;

    LIST_FOR_EACH_ENTRY(item, &sb->items, struct sb_item, entry)
    {
        if (item->kind == ITEM_TRANSITION && item->transition == transition)
            return item;
    }
    return NULL;
}

static HRESULT storyboard_add_transition(struct storyboard *sb, IUIAnimationVariable *variable,
                                         IUIAnimationTransition *transition, BOOL at_key, UI_ANIMATION_KEYFRAME start_key,
                                         BOOL has_end_key, UI_ANIMATION_KEYFRAME end_key)
{
    struct sb_item *item = NULL, *start = NULL, *end = NULL;
    struct variable *var;
    struct transition *tr;
    double begin, finish;
    HRESULT hr = S_OK;

    if (!variable || !transition)
        return E_POINTER;
    var = unsafe_impl_from_IUIAnimationVariable(variable);
    tr = unsafe_impl_from_IUIAnimationTransition(transition);
    if (!var || !tr || var->manager != sb->manager)
        return E_INVALIDARG;

    EnterCriticalSection(&sb->manager->cs);
    if (sb->sealed)
        hr = UI_E_OBJECT_SEALED;
    else if (tr->used)
        hr = UI_E_TRANSITION_ALREADY_USED;
    else if ((at_key && !storyboard_has_keyframe(sb, start_key, &start)) ||
             (has_end_key && !storyboard_has_keyframe(sb, end_key, &end)))
        hr = E_INVALIDARG;
    else if (!(item = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*item))))
        hr = E_OUTOFMEMORY;
    if (FAILED(hr))
    {
        LeaveCriticalSection(&sb->manager->cs);
        return hr;
    }

    item->kind = ITEM_TRANSITION;
    item->variable = var;
    item->transition = tr;
    item->at_key = at_key;
    item->start_key = start;
    item->has_end_key = has_end_key;
    item->end_key = end;
    if (has_end_key && keyframe_static_time(sb, start, &begin) && keyframe_static_time(sb, end, &finish))
    {
        if (finish < begin)
        {
            HeapFree(GetProcessHeap(), 0, item);
            LeaveCriticalSection(&sb->manager->cs);
            return UI_E_START_KEYFRAME_AFTER_END;
        }
        tr->has_forced_duration = TRUE;
        tr->forced_duration = finish - begin;
    }
    IUIAnimationVariable_AddRef(variable);
    IUIAnimationTransition_AddRef(transition);
    tr->owner = sb;
    tr->used = TRUE;
    list_add_tail(&sb->items, &item->entry);
    LeaveCriticalSection(&sb->manager->cs);
    return S_OK;
}

static HRESULT WINAPI storyboard_AddTransition(IUIAnimationStoryboard *iface, IUIAnimationVariable *variable,
                                               IUIAnimationTransition *transition)
{
    struct storyboard *sb = impl_from_IUIAnimationStoryboard(iface);

    TRACE("(%p, %p, %p)\n", iface, variable, transition);
    return storyboard_add_transition(sb, variable, transition, FALSE, NULL, FALSE, NULL);
}

static HRESULT storyboard_add_keyframe(struct storyboard *sb, struct sb_item *base, double offset,
                                       struct sb_item *after, UI_ANIMATION_KEYFRAME *keyframe)
{
    struct sb_item *item;

    item = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*item));
    if (!item)
        return E_OUTOFMEMORY;
    item->kind = ITEM_KEYFRAME;
    item->base = base;
    item->offset = offset;
    item->after = after;
    list_add_tail(&sb->items, &item->entry);
    *keyframe = (UI_ANIMATION_KEYFRAME)item;
    return S_OK;
}

static HRESULT WINAPI storyboard_AddKeyframeAtOffset(IUIAnimationStoryboard *iface, UI_ANIMATION_KEYFRAME existingframe,
                                                     UI_ANIMATION_SECONDS offset, UI_ANIMATION_KEYFRAME *keyframe)
{
    struct storyboard *sb = impl_from_IUIAnimationStoryboard(iface);
    struct sb_item *base;
    HRESULT hr;

    TRACE("(%p, %p, %f, %p)\n", iface, existingframe, offset, keyframe);

    if (!keyframe)
        return E_POINTER;
    EnterCriticalSection(&sb->manager->cs);
    if (sb->sealed)
        hr = UI_E_OBJECT_SEALED;
    else if (!storyboard_has_keyframe(sb, existingframe, &base))
        hr = E_INVALIDARG;
    else
        hr = storyboard_add_keyframe(sb, base, offset, NULL, keyframe);
    LeaveCriticalSection(&sb->manager->cs);
    return hr;
}

static HRESULT WINAPI storyboard_AddKeyframeAfterTransition(IUIAnimationStoryboard *iface,
                                                            IUIAnimationTransition *transition,
                                                            UI_ANIMATION_KEYFRAME *keyframe)
{
    struct storyboard *sb = impl_from_IUIAnimationStoryboard(iface);
    struct transition *tr = unsafe_impl_from_IUIAnimationTransition(transition);
    struct sb_item *after;
    HRESULT hr;

    TRACE("(%p, %p, %p)\n", iface, transition, keyframe);

    if (!transition || !keyframe)
        return E_POINTER;
    EnterCriticalSection(&sb->manager->cs);
    after = tr ? storyboard_find_transition(sb, tr) : NULL;
    if (sb->sealed)
        hr = UI_E_OBJECT_SEALED;
    else if (!after)
        hr = UI_E_TRANSITION_NOT_IN_STORYBOARD;
    else
        hr = storyboard_add_keyframe(sb, NULL, 0.0, after, keyframe);
    LeaveCriticalSection(&sb->manager->cs);
    return hr;
}

static HRESULT WINAPI storyboard_AddTransitionAtKeyframe(IUIAnimationStoryboard *iface, IUIAnimationVariable *variable,
                                                         IUIAnimationTransition *transition,
                                                         UI_ANIMATION_KEYFRAME start_key)
{
    struct storyboard *sb = impl_from_IUIAnimationStoryboard(iface);

    TRACE("(%p, %p, %p, %p)\n", iface, variable, transition, start_key);
    return storyboard_add_transition(sb, variable, transition, TRUE, start_key, FALSE, NULL);
}

static HRESULT WINAPI storyboard_AddTransitionBetweenKeyframes(IUIAnimationStoryboard *iface,
                                                               IUIAnimationVariable *variable,
                                                               IUIAnimationTransition *transition,
                                                               UI_ANIMATION_KEYFRAME start_key,
                                                               UI_ANIMATION_KEYFRAME end_key)
{
    struct storyboard *sb = impl_from_IUIAnimationStoryboard(iface);

    TRACE("(%p, %p, %p, %p, %p)\n", iface, variable, transition, start_key, end_key);
    return storyboard_add_transition(sb, variable, transition, TRUE, start_key, TRUE, end_key);
}

static HRESULT WINAPI storyboard_RepeatBetweenKeyframes(IUIAnimationStoryboard *iface, UI_ANIMATION_KEYFRAME start_key,
                                                        UI_ANIMATION_KEYFRAME end_key, INT32 count)
{
    struct storyboard *sb = impl_from_IUIAnimationStoryboard(iface);
    struct sb_item *start = NULL, *end = NULL;
    double begin, finish, other_begin, other_end;
    struct loop *loop;
    HRESULT hr = S_OK;

    TRACE("(%p, %p, %p, %d)\n", iface, start_key, end_key, count);

    if (count < UI_ANIMATION_REPEAT_INDEFINITELY)
        return E_INVALIDARG;
    EnterCriticalSection(&sb->manager->cs);
    if (sb->sealed)
        hr = UI_E_OBJECT_SEALED;
    else if (!storyboard_has_keyframe(sb, start_key, &start) || !storyboard_has_keyframe(sb, end_key, &end))
        hr = E_INVALIDARG;
    else if (keyframe_static_time(sb, start, &begin) && keyframe_static_time(sb, end, &finish))
    {
        if (finish < begin)
            hr = UI_E_START_KEYFRAME_AFTER_END;
        LIST_FOR_EACH_ENTRY(loop, &sb->loops, struct loop, entry)
        {
            if (SUCCEEDED(hr) && keyframe_static_time(sb, loop->start_key, &other_begin) &&
                keyframe_static_time(sb, loop->end_key, &other_end) && begin < other_end && other_begin < finish)
                hr = UI_E_LOOPS_OVERLAP;
        }
    }
    /* FIXME: a repeat count of 0 skips the segment; not measured. */
    if (SUCCEEDED(hr))
    {
        loop = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*loop));
        if (!loop)
            hr = E_OUTOFMEMORY;
        else
        {
            loop->start_key = start;
            loop->end_key = end;
            loop->count = loop->plays = count;
            list_add_tail(&sb->loops, &loop->entry);
        }
    }
    LeaveCriticalSection(&sb->manager->cs);
    return hr;
}

static HRESULT WINAPI storyboard_HoldVariable(IUIAnimationStoryboard *iface, IUIAnimationVariable *variable)
{
    struct storyboard *sb = impl_from_IUIAnimationStoryboard(iface);
    struct variable *var = unsafe_impl_from_IUIAnimationVariable(variable);
    struct hold *hold;
    HRESULT hr = S_OK;

    TRACE("(%p, %p)\n", iface, variable);

    if (!variable)
        return E_POINTER;
    if (!var || var->manager != sb->manager)
        return E_INVALIDARG;
    EnterCriticalSection(&sb->manager->cs);
    if (sb->sealed)
        hr = UI_E_OBJECT_SEALED;
    else if (!(hold = HeapAlloc(GetProcessHeap(), 0, sizeof(*hold))))
        hr = E_OUTOFMEMORY;
    else
    {
        hold->variable = var;
        IUIAnimationVariable_AddRef(variable);
        list_add_tail(&sb->holds, &hold->entry);
    }
    LeaveCriticalSection(&sb->manager->cs);
    return hr;
}

static HRESULT WINAPI storyboard_SetLongestAcceptableDelay(IUIAnimationStoryboard *iface, UI_ANIMATION_SECONDS delay)
{
    struct storyboard *sb = impl_from_IUIAnimationStoryboard(iface);

    TRACE("(%p, %f)\n", iface, delay);

    if (!is_valid_delay(delay))
        return E_INVALIDARG;
    EnterCriticalSection(&sb->manager->cs);
    sb->delay = delay;
    sb->has_delay = TRUE;
    LeaveCriticalSection(&sb->manager->cs);
    return S_OK;
}

static HRESULT WINAPI storyboard_Schedule(IUIAnimationStoryboard *iface, UI_ANIMATION_SECONDS now,
                                          UI_ANIMATION_SCHEDULING_RESULT *result)
{
    struct storyboard *sb = impl_from_IUIAnimationStoryboard(iface);
    HRESULT hr;

    TRACE("(%p, %f, %p)\n", iface, now, result);

    EnterCriticalSection(&sb->manager->cs);
    hr = storyboard_schedule(sb, now, result);
    LeaveCriticalSection(&sb->manager->cs);
    return hr;
}

static HRESULT WINAPI storyboard_Conclude(IUIAnimationStoryboard *iface)
{
    struct storyboard *sb = impl_from_IUIAnimationStoryboard(iface);

    TRACE("(%p)\n", iface);

    EnterCriticalSection(&sb->manager->cs);
    if (sb->active)
        storyboard_conclude_loops(sb, manager_now(sb->manager));
    LeaveCriticalSection(&sb->manager->cs);
    return S_OK;
}

static HRESULT WINAPI storyboard_Finish(IUIAnimationStoryboard *iface, UI_ANIMATION_SECONDS deadline)
{
    struct storyboard *sb = impl_from_IUIAnimationStoryboard(iface);

    TRACE("(%p, %f)\n", iface, deadline);

    if (!(deadline >= 0.0))
        return E_INVALIDARG;
    EnterCriticalSection(&sb->manager->cs);
    if (sb->active)
        storyboard_finish(sb, deadline);
    LeaveCriticalSection(&sb->manager->cs);
    return S_OK;
}

static HRESULT WINAPI storyboard_Abandon(IUIAnimationStoryboard *iface)
{
    struct storyboard *sb = impl_from_IUIAnimationStoryboard(iface);
    struct manager *manager = sb->manager;
    struct list retired;

    TRACE("(%p)\n", iface);

    list_init(&retired);
    EnterCriticalSection(&manager->cs);
    if (sb->active)
    {
        storyboard_abandon(sb, &retired);
        manager_refresh_status(manager);
    }
    release_retired(&retired);
    manager_flush_events(manager);
    LeaveCriticalSection(&manager->cs);
    return S_OK;
}

static HRESULT WINAPI storyboard_SetTag(IUIAnimationStoryboard *iface, IUnknown *object, UINT32 id)
{
    struct storyboard *sb = impl_from_IUIAnimationStoryboard(iface);

    TRACE("(%p, %p, %u)\n", iface, object, id);

    EnterCriticalSection(&sb->manager->cs);
    replace_interface(&sb->tag_object, object);
    sb->tag_id = id;
    sb->has_tag = TRUE;
    LeaveCriticalSection(&sb->manager->cs);
    return S_OK;
}

static HRESULT WINAPI storyboard_GetTag(IUIAnimationStoryboard *iface, IUnknown **object, UINT32 *id)
{
    struct storyboard *sb = impl_from_IUIAnimationStoryboard(iface);
    HRESULT hr = S_OK;

    TRACE("(%p, %p, %p)\n", iface, object, id);

    EnterCriticalSection(&sb->manager->cs);
    if (!sb->has_tag)
        hr = UI_E_VALUE_NOT_SET;
    if (object)
    {
        *object = sb->has_tag ? sb->tag_object : NULL;
        if (*object)
            IUnknown_AddRef(*object);
    }
    if (id)
        *id = sb->has_tag ? sb->tag_id : 0;
    LeaveCriticalSection(&sb->manager->cs);
    return hr;
}

static HRESULT WINAPI storyboard_GetStatus(IUIAnimationStoryboard *iface, UI_ANIMATION_STORYBOARD_STATUS *status)
{
    struct storyboard *sb = impl_from_IUIAnimationStoryboard(iface);

    TRACE("(%p, %p)\n", iface, status);

    if (!status)
        return E_POINTER;
    EnterCriticalSection(&sb->manager->cs);
    *status = sb->status;
    LeaveCriticalSection(&sb->manager->cs);
    return S_OK;
}

static HRESULT WINAPI storyboard_GetElapsedTime(IUIAnimationStoryboard *iface, UI_ANIMATION_SECONDS *elapsed)
{
    struct storyboard *sb = impl_from_IUIAnimationStoryboard(iface);
    HRESULT hr = S_OK;

    TRACE("(%p, %p)\n", iface, elapsed);

    if (!elapsed)
        return E_POINTER;
    EnterCriticalSection(&sb->manager->cs);
    if (sb->status == UI_ANIMATION_STORYBOARD_PLAYING)
        *elapsed = max(0.0, storyboard_local_time(sb, manager_now(sb->manager)));
    else
    {
        *elapsed = 0.0;
        hr = UI_E_STORYBOARD_NOT_PLAYING;
    }
    LeaveCriticalSection(&sb->manager->cs);
    return hr;
}

static HRESULT WINAPI storyboard_SetStoryboardEventHandler(IUIAnimationStoryboard *iface,
                                                           IUIAnimationStoryboardEventHandler *handler)
{
    struct storyboard *sb = impl_from_IUIAnimationStoryboard(iface);

    TRACE("(%p, %p)\n", iface, handler);

    EnterCriticalSection(&sb->manager->cs);
    replace_interface((IUnknown **)&sb->handler, (IUnknown *)handler);
    LeaveCriticalSection(&sb->manager->cs);
    return S_OK;
}

static const IUIAnimationStoryboardVtbl storyboard_vtbl =
{
    storyboard_QueryInterface,
    storyboard_AddRef,
    storyboard_Release,
    storyboard_AddTransition,
    storyboard_AddKeyframeAtOffset,
    storyboard_AddKeyframeAfterTransition,
    storyboard_AddTransitionAtKeyframe,
    storyboard_AddTransitionBetweenKeyframes,
    storyboard_RepeatBetweenKeyframes,
    storyboard_HoldVariable,
    storyboard_SetLongestAcceptableDelay,
    storyboard_Schedule,
    storyboard_Conclude,
    storyboard_Finish,
    storyboard_Abandon,
    storyboard_SetTag,
    storyboard_GetTag,
    storyboard_GetStatus,
    storyboard_GetElapsedTime,
    storyboard_SetStoryboardEventHandler,
};

static HRESULT storyboard_create(struct manager *manager, struct storyboard **out)
{
    struct storyboard *sb;

    sb = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*sb));
    if (!sb)
        return E_OUTOFMEMORY;
    sb->IUIAnimationStoryboard_iface.lpVtbl = &storyboard_vtbl;
    sb->ref = 1;
    sb->manager = manager;
    IUIAnimationManager_AddRef(&manager->IUIAnimationManager_iface);
    list_init(&sb->items);
    list_init(&sb->loops);
    list_init(&sb->holds);
    sb->status = UI_ANIMATION_STORYBOARD_BUILDING;
    list_add_tail(&manager->storyboards, &sb->entry);
    *out = sb;
    return S_OK;
}

/* IUIAnimationManager */

static HRESULT WINAPI manager_QueryInterface(IUIAnimationManager *iface, REFIID iid, void **out)
{
    struct manager *manager = impl_from_IUIAnimationManager(iface);

    TRACE("(%p, %s, %p)\n", iface, debugstr_guid(iid), out);

    if (!out)
        return E_POINTER;
    if (IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_IUIAnimationManager))
        *out = &manager->IUIAnimationManager_iface;
    else if (IsEqualIID(iid, &IID_IUIAnimationTimerUpdateHandler))
        *out = &manager->IUIAnimationTimerUpdateHandler_iface;
    else
    {
        *out = NULL;
        return E_NOINTERFACE;
    }
    IUnknown_AddRef((IUnknown *)*out);
    return S_OK;
}

static ULONG WINAPI manager_AddRef(IUIAnimationManager *iface)
{
    struct manager *manager = impl_from_IUIAnimationManager(iface);
    LONG ref = InterlockedIncrement(&manager->ref);

    assert(ref > 1);
    return ref;
}

static void manager_shutdown(struct manager *manager)
{
    struct storyboard *sb, *next;
    struct list retired;

    list_init(&retired);
    manager->shutdown = TRUE;
    LIST_FOR_EACH_ENTRY_SAFE(sb, next, &manager->active, struct storyboard, active_entry)
        storyboard_deactivate(sb, &retired);
    replace_interface((IUnknown **)&manager->event_handler, NULL);
    replace_interface((IUnknown **)&manager->cancel, NULL);
    replace_interface((IUnknown **)&manager->trim, NULL);
    replace_interface((IUnknown **)&manager->compress, NULL);
    replace_interface((IUnknown **)&manager->conclude, NULL);
    replace_interface((IUnknown **)&manager->timer_client, NULL);
    release_retired(&retired);
}

static ULONG WINAPI manager_Release(IUIAnimationManager *iface)
{
    struct manager *manager = impl_from_IUIAnimationManager(iface);
    LONG ref = InterlockedDecrement(&manager->ref);

    assert(ref >= 0);
    if (!ref)
    {
        /* Variables and storyboards hold the manager, and active storyboards are released at shutdown. */
        assert(list_empty(&manager->variables));
        assert(list_empty(&manager->storyboards));
        assert(list_empty(&manager->active));
        DeleteCriticalSection(&manager->cs);
        HeapFree(GetProcessHeap(), 0, manager->events);
        HeapFree(GetProcessHeap(), 0, manager);
    }
    return ref;
}

static HRESULT WINAPI manager_CreateAnimationVariable(IUIAnimationManager *iface, UI_ANIMATION_SECONDS initial,
                                                      IUIAnimationVariable **variable)
{
    struct manager *manager = impl_from_IUIAnimationManager(iface);
    struct variable *var;

    TRACE("(%p, %f, %p)\n", iface, initial, variable);

    if (!variable)
        return E_POINTER;
    *variable = NULL;
    EnterCriticalSection(&manager->cs);
    if (manager->shutdown)
    {
        LeaveCriticalSection(&manager->cs);
        return UI_E_SHUTDOWN_CALLED;
    }
    var = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*var));
    if (!var)
    {
        LeaveCriticalSection(&manager->cs);
        return E_OUTOFMEMORY;
    }
    var->IUIAnimationVariable_iface.lpVtbl = &variable_vtbl;
    var->ref = 1;
    var->manager = manager;
    IUIAnimationManager_AddRef(iface);
    var->value = var->previous = initial;
    var->rounding = UI_ANIMATION_ROUNDING_NEAREST;
    list_add_tail(&manager->variables, &var->entry);
    LeaveCriticalSection(&manager->cs);
    *variable = &var->IUIAnimationVariable_iface;
    return S_OK;
}

static HRESULT WINAPI manager_ScheduleTransition(IUIAnimationManager *iface, IUIAnimationVariable *variable,
                                                 IUIAnimationTransition *transition, UI_ANIMATION_SECONDS now)
{
    struct manager *manager = impl_from_IUIAnimationManager(iface);
    struct storyboard *sb;
    HRESULT hr;

    TRACE("(%p, %p, %p, %f)\n", iface, variable, transition, now);

    if (!variable || !transition)
        return E_POINTER;
    EnterCriticalSection(&manager->cs);
    if (manager->shutdown)
        hr = UI_E_SHUTDOWN_CALLED;
    else
        hr = storyboard_create(manager, &sb);
    if (SUCCEEDED(hr))
    {
        hr = storyboard_add_transition(sb, variable, transition, FALSE, NULL, FALSE, NULL);
        if (SUCCEEDED(hr))
            hr = storyboard_schedule(sb, now, NULL);
        IUIAnimationStoryboard_Release(&sb->IUIAnimationStoryboard_iface);
    }
    LeaveCriticalSection(&manager->cs);
    return hr;
}

static HRESULT WINAPI manager_CreateStoryboard(IUIAnimationManager *iface, IUIAnimationStoryboard **storyboard)
{
    struct manager *manager = impl_from_IUIAnimationManager(iface);
    struct storyboard *sb;
    HRESULT hr;

    TRACE("(%p, %p)\n", iface, storyboard);

    if (!storyboard)
        return E_POINTER;
    *storyboard = NULL;
    EnterCriticalSection(&manager->cs);
    if (manager->shutdown)
        hr = UI_E_SHUTDOWN_CALLED;
    else
        hr = storyboard_create(manager, &sb);
    if (SUCCEEDED(hr))
        *storyboard = &sb->IUIAnimationStoryboard_iface;
    LeaveCriticalSection(&manager->cs);
    return hr;
}

static HRESULT WINAPI manager_FinishAllStoryboards(IUIAnimationManager *iface, UI_ANIMATION_SECONDS deadline)
{
    struct manager *manager = impl_from_IUIAnimationManager(iface);
    struct storyboard *sb;

    TRACE("(%p, %f)\n", iface, deadline);

    EnterCriticalSection(&manager->cs);
    if (manager->shutdown)
    {
        LeaveCriticalSection(&manager->cs);
        return UI_E_SHUTDOWN_CALLED;
    }
    /* FIXME: a negative deadline is accepted and finishes at once; not measured. */
    LIST_FOR_EACH_ENTRY(sb, &manager->active, struct storyboard, active_entry)
        storyboard_finish(sb, max(deadline, 0.0));
    LeaveCriticalSection(&manager->cs);
    return S_OK;
}

static HRESULT WINAPI manager_AbandonAllStoryboards(IUIAnimationManager *iface)
{
    struct manager *manager = impl_from_IUIAnimationManager(iface);
    struct storyboard *sb, *next;
    struct list retired;

    TRACE("(%p)\n", iface);

    list_init(&retired);
    EnterCriticalSection(&manager->cs);
    if (manager->shutdown)
    {
        LeaveCriticalSection(&manager->cs);
        return UI_E_SHUTDOWN_CALLED;
    }
    LIST_FOR_EACH_ENTRY_SAFE(sb, next, &manager->active, struct storyboard, active_entry)
        storyboard_abandon(sb, &retired);
    manager_refresh_status(manager);
    release_retired(&retired);
    manager_flush_events(manager);
    LeaveCriticalSection(&manager->cs);
    return S_OK;
}

static HRESULT WINAPI manager_Update(IUIAnimationManager *iface, UI_ANIMATION_SECONDS now,
                                     UI_ANIMATION_UPDATE_RESULT *result)
{
    struct manager *manager = impl_from_IUIAnimationManager(iface);
    HRESULT hr;

    TRACE("(%p, %f, %p)\n", iface, now, result);

    EnterCriticalSection(&manager->cs);
    hr = manager_update(manager, now, result);
    LeaveCriticalSection(&manager->cs);
    return hr;
}

static HRESULT WINAPI manager_GetVariableFromTag(IUIAnimationManager *iface, IUnknown *object, UINT32 id,
                                                 IUIAnimationVariable **variable)
{
    struct manager *manager = impl_from_IUIAnimationManager(iface);
    struct variable *var;

    TRACE("(%p, %p, %u, %p)\n", iface, object, id, variable);

    if (!variable)
        return E_POINTER;
    *variable = NULL;
    EnterCriticalSection(&manager->cs);
    if (manager->shutdown)
    {
        LeaveCriticalSection(&manager->cs);
        return UI_E_SHUTDOWN_CALLED;
    }
    LIST_FOR_EACH_ENTRY(var, &manager->variables, struct variable, entry)
    {
        if (var->has_tag && var->tag_object == object && var->tag_id == id && addref_if_alive(&var->ref))
        {
            *variable = &var->IUIAnimationVariable_iface;
            break;
        }
    }
    LeaveCriticalSection(&manager->cs);
    return S_OK;
}

static HRESULT WINAPI manager_GetStoryboardFromTag(IUIAnimationManager *iface, IUnknown *object, UINT32 id,
                                                   IUIAnimationStoryboard **storyboard)
{
    struct manager *manager = impl_from_IUIAnimationManager(iface);
    struct storyboard *sb;

    TRACE("(%p, %p, %u, %p)\n", iface, object, id, storyboard);

    if (!storyboard)
        return E_POINTER;
    *storyboard = NULL;
    EnterCriticalSection(&manager->cs);
    if (manager->shutdown)
    {
        LeaveCriticalSection(&manager->cs);
        return UI_E_SHUTDOWN_CALLED;
    }
    LIST_FOR_EACH_ENTRY(sb, &manager->storyboards, struct storyboard, entry)
    {
        if (sb->has_tag && sb->tag_object == object && sb->tag_id == id && addref_if_alive(&sb->ref))
        {
            *storyboard = &sb->IUIAnimationStoryboard_iface;
            break;
        }
    }
    LeaveCriticalSection(&manager->cs);
    return S_OK;
}

static HRESULT WINAPI manager_GetStatus(IUIAnimationManager *iface, UI_ANIMATION_MANAGER_STATUS *status)
{
    struct manager *manager = impl_from_IUIAnimationManager(iface);

    TRACE("(%p, %p)\n", iface, status);

    if (!status)
        return E_POINTER;
    EnterCriticalSection(&manager->cs);
    *status = manager->status;
    LeaveCriticalSection(&manager->cs);
    return S_OK;
}

static HRESULT WINAPI manager_SetAnimationMode(IUIAnimationManager *iface, UI_ANIMATION_MODE mode)
{
    struct manager *manager = impl_from_IUIAnimationManager(iface);

    TRACE("(%p, %d)\n", iface, mode);

    if (mode != UI_ANIMATION_MODE_DISABLED && mode != UI_ANIMATION_MODE_SYSTEM_DEFAULT &&
        mode != UI_ANIMATION_MODE_ENABLED)
        return E_INVALIDARG;
    EnterCriticalSection(&manager->cs);
    manager->mode = mode;
    LeaveCriticalSection(&manager->cs);
    return S_OK;
}

static HRESULT WINAPI manager_Pause(IUIAnimationManager *iface)
{
    struct manager *manager = impl_from_IUIAnimationManager(iface);

    TRACE("(%p)\n", iface);

    EnterCriticalSection(&manager->cs);
    if (manager->shutdown)
    {
        LeaveCriticalSection(&manager->cs);
        return UI_E_SHUTDOWN_CALLED;
    }
    manager->paused = TRUE;
    manager_refresh_status(manager);
    manager_flush_events(manager);
    LeaveCriticalSection(&manager->cs);
    return S_OK;
}

static HRESULT WINAPI manager_Resume(IUIAnimationManager *iface)
{
    struct manager *manager = impl_from_IUIAnimationManager(iface);

    TRACE("(%p)\n", iface);

    EnterCriticalSection(&manager->cs);
    if (manager->shutdown)
    {
        LeaveCriticalSection(&manager->cs);
        return UI_E_SHUTDOWN_CALLED;
    }
    if (manager->paused)
    {
        manager->paused = FALSE;
        manager->resume_pending = TRUE;
    }
    manager_refresh_status(manager);
    manager_flush_events(manager);
    LeaveCriticalSection(&manager->cs);
    return S_OK;
}

static HRESULT manager_set_interface(struct manager *manager, IUnknown **slot, IUnknown *value)
{
    EnterCriticalSection(&manager->cs);
    if (manager->shutdown)
    {
        LeaveCriticalSection(&manager->cs);
        return UI_E_SHUTDOWN_CALLED;
    }
    replace_interface(slot, value);
    LeaveCriticalSection(&manager->cs);
    return S_OK;
}

static HRESULT WINAPI manager_SetManagerEventHandler(IUIAnimationManager *iface, IUIAnimationManagerEventHandler *handler)
{
    struct manager *manager = impl_from_IUIAnimationManager(iface);

    TRACE("(%p, %p)\n", iface, handler);
    return manager_set_interface(manager, (IUnknown **)&manager->event_handler, (IUnknown *)handler);
}

static HRESULT WINAPI manager_SetCancelPriorityComparison(IUIAnimationManager *iface,
                                                          IUIAnimationPriorityComparison *comparison)
{
    struct manager *manager = impl_from_IUIAnimationManager(iface);

    TRACE("(%p, %p)\n", iface, comparison);
    return manager_set_interface(manager, (IUnknown **)&manager->cancel, (IUnknown *)comparison);
}

static HRESULT WINAPI manager_SetTrimPriorityComparison(IUIAnimationManager *iface,
                                                        IUIAnimationPriorityComparison *comparison)
{
    struct manager *manager = impl_from_IUIAnimationManager(iface);

    TRACE("(%p, %p)\n", iface, comparison);
    return manager_set_interface(manager, (IUnknown **)&manager->trim, (IUnknown *)comparison);
}

static HRESULT WINAPI manager_SetCompressPriorityComparison(IUIAnimationManager *iface,
                                                            IUIAnimationPriorityComparison *comparison)
{
    struct manager *manager = impl_from_IUIAnimationManager(iface);

    TRACE("(%p, %p)\n", iface, comparison);
    return manager_set_interface(manager, (IUnknown **)&manager->compress, (IUnknown *)comparison);
}

static HRESULT WINAPI manager_SetConcludePriorityComparison(IUIAnimationManager *iface,
                                                            IUIAnimationPriorityComparison *comparison)
{
    struct manager *manager = impl_from_IUIAnimationManager(iface);

    TRACE("(%p, %p)\n", iface, comparison);
    return manager_set_interface(manager, (IUnknown **)&manager->conclude, (IUnknown *)comparison);
}

static HRESULT WINAPI manager_SetDefaultLongestAcceptableDelay(IUIAnimationManager *iface, UI_ANIMATION_SECONDS delay)
{
    struct manager *manager = impl_from_IUIAnimationManager(iface);

    TRACE("(%p, %f)\n", iface, delay);

    if (!is_valid_delay(delay))
        return E_INVALIDARG;
    EnterCriticalSection(&manager->cs);
    manager->default_delay = delay;
    LeaveCriticalSection(&manager->cs);
    return S_OK;
}

static HRESULT WINAPI manager_Shutdown(IUIAnimationManager *iface)
{
    struct manager *manager = impl_from_IUIAnimationManager(iface);

    TRACE("(%p)\n", iface);

    EnterCriticalSection(&manager->cs);
    if (!manager->shutdown)
        manager_shutdown(manager);
    LeaveCriticalSection(&manager->cs);
    return S_OK;
}

static const IUIAnimationManagerVtbl manager_vtbl =
{
    manager_QueryInterface,
    manager_AddRef,
    manager_Release,
    manager_CreateAnimationVariable,
    manager_ScheduleTransition,
    manager_CreateStoryboard,
    manager_FinishAllStoryboards,
    manager_AbandonAllStoryboards,
    manager_Update,
    manager_GetVariableFromTag,
    manager_GetStoryboardFromTag,
    manager_GetStatus,
    manager_SetAnimationMode,
    manager_Pause,
    manager_Resume,
    manager_SetManagerEventHandler,
    manager_SetCancelPriorityComparison,
    manager_SetTrimPriorityComparison,
    manager_SetCompressPriorityComparison,
    manager_SetConcludePriorityComparison,
    manager_SetDefaultLongestAcceptableDelay,
    manager_Shutdown,
};

/* IUIAnimationTimerUpdateHandler */

static HRESULT WINAPI update_handler_QueryInterface(IUIAnimationTimerUpdateHandler *iface, REFIID iid, void **out)
{
    struct manager *manager = impl_from_IUIAnimationTimerUpdateHandler(iface);

    return IUIAnimationManager_QueryInterface(&manager->IUIAnimationManager_iface, iid, out);
}

static ULONG WINAPI update_handler_AddRef(IUIAnimationTimerUpdateHandler *iface)
{
    struct manager *manager = impl_from_IUIAnimationTimerUpdateHandler(iface);

    return IUIAnimationManager_AddRef(&manager->IUIAnimationManager_iface);
}

static ULONG WINAPI update_handler_Release(IUIAnimationTimerUpdateHandler *iface)
{
    struct manager *manager = impl_from_IUIAnimationTimerUpdateHandler(iface);

    return IUIAnimationManager_Release(&manager->IUIAnimationManager_iface);
}

static HRESULT WINAPI update_handler_OnUpdate(IUIAnimationTimerUpdateHandler *iface, UI_ANIMATION_SECONDS now,
                                              UI_ANIMATION_UPDATE_RESULT *result)
{
    struct manager *manager = impl_from_IUIAnimationTimerUpdateHandler(iface);

    TRACE("(%p, %f, %p)\n", iface, now, result);
    return IUIAnimationManager_Update(&manager->IUIAnimationManager_iface, now, result);
}

static HRESULT WINAPI update_handler_SetTimerClientEventHandler(IUIAnimationTimerUpdateHandler *iface,
                                                                IUIAnimationTimerClientEventHandler *handler)
{
    struct manager *manager = impl_from_IUIAnimationTimerUpdateHandler(iface);
    HRESULT hr = S_OK;

    TRACE("(%p, %p)\n", iface, handler);

    if (!handler)
        return E_POINTER;
    EnterCriticalSection(&manager->cs);
    if (manager->shutdown)
        hr = UI_E_SHUTDOWN_CALLED;
    else if (manager->timer_client)
        hr = UI_E_TIMER_CLIENT_ALREADY_CONNECTED;
    else
        replace_interface((IUnknown **)&manager->timer_client, (IUnknown *)handler);
    LeaveCriticalSection(&manager->cs);
    return hr;
}

static HRESULT WINAPI update_handler_ClearTimerClientEventHandler(IUIAnimationTimerUpdateHandler *iface)
{
    struct manager *manager = impl_from_IUIAnimationTimerUpdateHandler(iface);

    TRACE("(%p)\n", iface);

    EnterCriticalSection(&manager->cs);
    replace_interface((IUnknown **)&manager->timer_client, NULL);
    LeaveCriticalSection(&manager->cs);
    return S_OK;
}

static const IUIAnimationTimerUpdateHandlerVtbl update_handler_vtbl =
{
    update_handler_QueryInterface,
    update_handler_AddRef,
    update_handler_Release,
    update_handler_OnUpdate,
    update_handler_SetTimerClientEventHandler,
    update_handler_ClearTimerClientEventHandler,
};

HRESULT manager_create(REFIID iid, void **out)
{
    struct manager *manager;
    HRESULT hr;

    *out = NULL;
    manager = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*manager));
    if (!manager)
        return E_OUTOFMEMORY;
    manager->IUIAnimationManager_iface.lpVtbl = &manager_vtbl;
    manager->IUIAnimationTimerUpdateHandler_iface.lpVtbl = &update_handler_vtbl;
    manager->ref = 1;
    InitializeCriticalSection(&manager->cs);
    list_init(&manager->variables);
    list_init(&manager->storyboards);
    list_init(&manager->active);
    manager->mode = UI_ANIMATION_MODE_SYSTEM_DEFAULT;
    manager->status = UI_ANIMATION_MANAGER_IDLE;

    hr = IUIAnimationManager_QueryInterface(&manager->IUIAnimationManager_iface, iid, out);
    IUIAnimationManager_Release(&manager->IUIAnimationManager_iface);
    return hr;
}
