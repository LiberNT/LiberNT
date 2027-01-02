/*
 * PROJECT:     LiberNT Task Scheduler client
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Triggers of a task and the value queries of an event trigger
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stdarg.h>

#define COBJMACROS

#include "windef.h"
#include "winbase.h"
#include "objbase.h"
#include "taskschd.h"
#include "taskschd_private.h"

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(taskschd);

typedef struct
{
    ITriggerVtbl trigger;
    HRESULT (WINAPI *get_Subscription)(ITrigger *, BSTR *);
    HRESULT (WINAPI *put_Subscription)(ITrigger *, BSTR);
    HRESULT (WINAPI *get_Delay)(ITrigger *, BSTR *);
    HRESULT (WINAPI *put_Delay)(ITrigger *, BSTR);
    HRESULT (WINAPI *get_ValueQueries)(ITrigger *, ITaskNamedValueCollection **);
    HRESULT (WINAPI *put_ValueQueries)(ITrigger *, ITaskNamedValueCollection *);
} event_trigger_vtbl;

typedef struct
{
    ITriggerVtbl trigger;
    HRESULT (WINAPI *get_Delay)(ITrigger *, BSTR *);
    HRESULT (WINAPI *put_Delay)(ITrigger *, BSTR);
} delay_trigger_vtbl;

typedef struct
{
    ITriggerVtbl trigger;
    HRESULT (WINAPI *get_DaysInterval)(ITrigger *, short *);
    HRESULT (WINAPI *put_DaysInterval)(ITrigger *, short);
    HRESULT (WINAPI *get_RandomDelay)(ITrigger *, BSTR *);
    HRESULT (WINAPI *put_RandomDelay)(ITrigger *, BSTR);
} daily_trigger_vtbl;

typedef struct
{
    ITriggerVtbl trigger;
    HRESULT (WINAPI *get_DaysOfWeek)(ITrigger *, short *);
    HRESULT (WINAPI *put_DaysOfWeek)(ITrigger *, short);
    HRESULT (WINAPI *get_WeeksInterval)(ITrigger *, short *);
    HRESULT (WINAPI *put_WeeksInterval)(ITrigger *, short);
    HRESULT (WINAPI *get_RandomDelay)(ITrigger *, BSTR *);
    HRESULT (WINAPI *put_RandomDelay)(ITrigger *, BSTR);
} weekly_trigger_vtbl;

typedef struct
{
    ITriggerVtbl trigger;
    HRESULT (WINAPI *get_DaysOfMonth)(ITrigger *, LONG *);
    HRESULT (WINAPI *put_DaysOfMonth)(ITrigger *, LONG);
    HRESULT (WINAPI *get_MonthsOfYear)(ITrigger *, short *);
    HRESULT (WINAPI *put_MonthsOfYear)(ITrigger *, short);
    HRESULT (WINAPI *get_RunOnLastDayOfMonth)(ITrigger *, VARIANT_BOOL *);
    HRESULT (WINAPI *put_RunOnLastDayOfMonth)(ITrigger *, VARIANT_BOOL);
    HRESULT (WINAPI *get_RandomDelay)(ITrigger *, BSTR *);
    HRESULT (WINAPI *put_RandomDelay)(ITrigger *, BSTR);
} monthly_trigger_vtbl;

typedef struct
{
    ITriggerVtbl trigger;
    HRESULT (WINAPI *get_DaysOfWeek)(ITrigger *, short *);
    HRESULT (WINAPI *put_DaysOfWeek)(ITrigger *, short);
    HRESULT (WINAPI *get_WeeksOfMonth)(ITrigger *, short *);
    HRESULT (WINAPI *put_WeeksOfMonth)(ITrigger *, short);
    HRESULT (WINAPI *get_MonthsOfYear)(ITrigger *, short *);
    HRESULT (WINAPI *put_MonthsOfYear)(ITrigger *, short);
    HRESULT (WINAPI *get_RunOnLastWeekOfMonth)(ITrigger *, VARIANT_BOOL *);
    HRESULT (WINAPI *put_RunOnLastWeekOfMonth)(ITrigger *, VARIANT_BOOL);
    HRESULT (WINAPI *get_RandomDelay)(ITrigger *, BSTR *);
    HRESULT (WINAPI *put_RandomDelay)(ITrigger *, BSTR);
} monthly_dow_trigger_vtbl;

typedef struct
{
    ITriggerVtbl trigger;
    HRESULT (WINAPI *get_Delay)(ITrigger *, BSTR *);
    HRESULT (WINAPI *put_Delay)(ITrigger *, BSTR);
    HRESULT (WINAPI *get_UserId)(ITrigger *, BSTR *);
    HRESULT (WINAPI *put_UserId)(ITrigger *, BSTR);
} logon_trigger_vtbl;

typedef struct
{
    ITriggerVtbl trigger;
    HRESULT (WINAPI *get_Delay)(ITrigger *, BSTR *);
    HRESULT (WINAPI *put_Delay)(ITrigger *, BSTR);
    HRESULT (WINAPI *get_UserId)(ITrigger *, BSTR *);
    HRESULT (WINAPI *put_UserId)(ITrigger *, BSTR);
    HRESULT (WINAPI *get_StateChange)(ITrigger *, TASK_SESSION_STATE_CHANGE_TYPE *);
    HRESULT (WINAPI *put_StateChange)(ITrigger *, TASK_SESSION_STATE_CHANGE_TYPE);
} session_trigger_vtbl;

C_ASSERT(sizeof(event_trigger_vtbl) == sizeof(IEventTriggerVtbl));
C_ASSERT(sizeof(delay_trigger_vtbl) == sizeof(ITimeTriggerVtbl));
C_ASSERT(sizeof(delay_trigger_vtbl) == sizeof(IBootTriggerVtbl));
C_ASSERT(sizeof(delay_trigger_vtbl) == sizeof(IRegistrationTriggerVtbl));
C_ASSERT(sizeof(daily_trigger_vtbl) == sizeof(IDailyTriggerVtbl));
C_ASSERT(sizeof(weekly_trigger_vtbl) == sizeof(IWeeklyTriggerVtbl));
C_ASSERT(sizeof(monthly_trigger_vtbl) == sizeof(IMonthlyTriggerVtbl));
C_ASSERT(sizeof(monthly_dow_trigger_vtbl) == sizeof(IMonthlyDOWTriggerVtbl));
C_ASSERT(sizeof(ITriggerVtbl) == sizeof(IIdleTriggerVtbl));
C_ASSERT(sizeof(logon_trigger_vtbl) == sizeof(ILogonTriggerVtbl));
C_ASSERT(sizeof(session_trigger_vtbl) == sizeof(ISessionStateChangeTriggerVtbl));

static HRESULT WINAPI trigger_QueryInterface(ITrigger *iface, REFIID riid, void **obj)
{
    task_trigger *trigger = impl_from_ITrigger(iface);

    TRACE("%p,%s,%p\n", iface, debugstr_guid(riid), obj);

    if (!obj) return E_POINTER;

    if (IsEqualGUID(riid, &IID_IUnknown) || IsEqualGUID(riid, &IID_IDispatch) ||
        IsEqualGUID(riid, &IID_ITrigger) || IsEqualGUID(riid, trigger->iid))
    {
        ITrigger_AddRef(iface);
        *obj = iface;
        return S_OK;
    }

    *obj = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI trigger_AddRef(ITrigger *iface)
{
    LONG ref = InterlockedIncrement(&impl_from_ITrigger(iface)->ref);

    assert(ref > 1);
    return ref;
}

static ULONG WINAPI trigger_Release(ITrigger *iface)
{
    task_trigger *trigger = impl_from_ITrigger(iface);
    LONG ref = InterlockedDecrement(&trigger->ref);

    assert(ref >= 0);
    if (!ref)
    {
        if (trigger->queries) ITaskNamedValueCollection_Release(trigger->queries);
        if (trigger->repetition) IRepetitionPattern_Release(trigger->repetition);
        free(trigger->id);
        free(trigger->execution_time_limit);
        free(trigger->start_boundary);
        free(trigger->end_boundary);
        free(trigger->delay);
        free(trigger->user_id);
        free(trigger->subscription);
        free(trigger);
    }

    return ref;
}

static HRESULT WINAPI trigger_GetTypeInfoCount(ITrigger *iface, UINT *count)
{
    return dispatch_get_type_info_count(count);
}

static HRESULT WINAPI trigger_GetTypeInfo(ITrigger *iface, UINT index, LCID lcid, ITypeInfo **info)
{
    return dispatch_get_type_info(impl_from_ITrigger(iface)->iid, index, info);
}

static HRESULT WINAPI trigger_GetIDsOfNames(ITrigger *iface, REFIID riid, LPOLESTR *names, UINT count, LCID lcid, DISPID *dispid)
{
    return dispatch_get_ids_of_names(impl_from_ITrigger(iface)->iid, names, count, dispid);
}

static HRESULT WINAPI trigger_Invoke(ITrigger *iface, DISPID dispid, REFIID riid, LCID lcid, WORD flags,
                                     DISPPARAMS *params, VARIANT *result, EXCEPINFO *excepinfo, UINT *argerr)
{
    return dispatch_invoke(iface, impl_from_ITrigger(iface)->iid, dispid, flags, params, result, excepinfo, argerr);
}

#define TRIGGER_VALUE(name, field, value_type) \
static HRESULT WINAPI trigger_get_##name(ITrigger *iface, value_type *value) \
{ \
    TRACE("%p,%p\n", iface, value); \
    if (!value) return E_POINTER; \
    *value = impl_from_ITrigger(iface)->field; \
    return S_OK; \
}

#define TRIGGER_CHECKED_VALUE(name, field, value_type, valid) \
TRIGGER_VALUE(name, field, value_type) \
static HRESULT WINAPI trigger_put_##name(ITrigger *iface, value_type value) \
{ \
    TRACE("%p,%ld\n", iface, (LONG)value); \
    if (!(valid)) return E_INVALIDARG; \
    impl_from_ITrigger(iface)->field = value; \
    return S_OK; \
}

#define TRIGGER_STRING(name, field) \
static HRESULT WINAPI trigger_get_##name(ITrigger *iface, BSTR *value) \
{ \
    TRACE("%p,%p\n", iface, value); \
    return task_get_string(impl_from_ITrigger(iface)->field, value); \
} \
static HRESULT WINAPI trigger_put_##name(ITrigger *iface, BSTR value) \
{ \
    TRACE("%p,%s\n", iface, debugstr_w(value)); \
    return task_put_string(&impl_from_ITrigger(iface)->field, value); \
}

TRIGGER_VALUE(Type, type, TASK_TRIGGER_TYPE2)
TRIGGER_STRING(Id, id)
TRIGGER_STRING(ExecutionTimeLimit, execution_time_limit)
TRIGGER_STRING(StartBoundary, start_boundary)
TRIGGER_STRING(EndBoundary, end_boundary)
TRIGGER_CHECKED_VALUE(Enabled, enabled, VARIANT_BOOL, TRUE)
TRIGGER_STRING(Delay, delay)
TRIGGER_STRING(Subscription, subscription)
TRIGGER_CHECKED_VALUE(Interval, interval, short, value > 0)
TRIGGER_CHECKED_VALUE(DaysOfWeek, days_of_week, short, value > 0 && value <= ALL_DAYS_OF_WEEK)
TRIGGER_CHECKED_VALUE(DaysOfMonth, days_of_month, LONG, value >= 0)
TRIGGER_CHECKED_VALUE(MonthsOfYear, months, short, value >= 0 && value <= ALL_MONTHS)
TRIGGER_CHECKED_VALUE(RunOnLast, run_on_last, VARIANT_BOOL, TRUE)
TRIGGER_VALUE(WeeksOfMonth, weeks_of_month, short)
TRIGGER_CHECKED_VALUE(StateChange, state_change, TASK_SESSION_STATE_CHANGE_TYPE,
                      (value >= TASK_CONSOLE_CONNECT && value <= TASK_REMOTE_DISCONNECT) ||
                      value == TASK_SESSION_LOCK || value == TASK_SESSION_UNLOCK)

static HRESULT WINAPI trigger_put_DaysOfWeekOrNone(ITrigger *iface, short value)
{
    TRACE("%p,%d\n", iface, value);

    if (value < 0 || value > ALL_DAYS_OF_WEEK) return E_INVALIDARG;
    impl_from_ITrigger(iface)->days_of_week = value;
    return S_OK;
}

static HRESULT WINAPI trigger_put_WeeksOfMonth(ITrigger *iface, short value)
{
    task_trigger *trigger = impl_from_ITrigger(iface);

    TRACE("%p,%d\n", iface, value);

    if (value < 0 || value > (ALL_WEEKS | LAST_WEEK)) return E_INVALIDARG;
    trigger->weeks_of_month = value & ALL_WEEKS;
    trigger->run_on_last = (value & LAST_WEEK) ? VARIANT_TRUE : VARIANT_FALSE;
    return S_OK;
}

static HRESULT WINAPI trigger_get_UserId(ITrigger *iface, BSTR *value)
{
    TRACE("%p,%p\n", iface, value);

    return task_get_account(impl_from_ITrigger(iface)->user_id, value);
}

static HRESULT WINAPI trigger_put_UserId(ITrigger *iface, BSTR value)
{
    TRACE("%p,%s\n", iface, debugstr_w(value));

    return task_put_string(&impl_from_ITrigger(iface)->user_id, value);
}

static HRESULT WINAPI trigger_get_Repetition(ITrigger *iface, IRepetitionPattern **repetition)
{
    task_trigger *trigger = impl_from_ITrigger(iface);

    TRACE("%p,%p\n", iface, repetition);

    if (!repetition) return E_POINTER;
    assert(trigger->repetition != NULL);
    IRepetitionPattern_AddRef(trigger->repetition);
    *repetition = trigger->repetition;
    return S_OK;
}

static HRESULT WINAPI trigger_put_Repetition(ITrigger *iface, IRepetitionPattern *repetition)
{
    task_trigger *trigger = impl_from_ITrigger(iface);
    HRESULT hr;

    TRACE("%p,%p\n", iface, repetition);

    if (repetition) IRepetitionPattern_AddRef(repetition);
    else if (FAILED(hr = RepetitionPattern_create(&repetition))) return hr;
    IRepetitionPattern_Release(trigger->repetition);
    trigger->repetition = repetition;
    return S_OK;
}

static HRESULT WINAPI trigger_get_ValueQueries(ITrigger *iface, ITaskNamedValueCollection **queries)
{
    task_trigger *trigger = impl_from_ITrigger(iface);

    TRACE("%p,%p\n", iface, queries);

    if (!queries) return E_POINTER;
    assert(trigger->queries != NULL);
    ITaskNamedValueCollection_AddRef(trigger->queries);
    *queries = trigger->queries;
    return S_OK;
}

static HRESULT WINAPI trigger_put_ValueQueries(ITrigger *iface, ITaskNamedValueCollection *queries)
{
    task_trigger *trigger = impl_from_ITrigger(iface);
    HRESULT hr;

    TRACE("%p,%p\n", iface, queries);

    if (queries) ITaskNamedValueCollection_AddRef(queries);
    else if (FAILED(hr = NamedValueCollection_create(&queries))) return hr;
    ITaskNamedValueCollection_Release(trigger->queries);
    trigger->queries = queries;
    return S_OK;
}

#define TRIGGER_VTBL \
    { \
        trigger_QueryInterface, trigger_AddRef, trigger_Release, \
        trigger_GetTypeInfoCount, trigger_GetTypeInfo, trigger_GetIDsOfNames, trigger_Invoke, \
        trigger_get_Type, trigger_get_Id, trigger_put_Id, trigger_get_Repetition, trigger_put_Repetition, \
        trigger_get_ExecutionTimeLimit, trigger_put_ExecutionTimeLimit, \
        trigger_get_StartBoundary, trigger_put_StartBoundary, trigger_get_EndBoundary, trigger_put_EndBoundary, \
        trigger_get_Enabled, trigger_put_Enabled \
    }

static const event_trigger_vtbl event_vtbl =
{
    TRIGGER_VTBL, trigger_get_Subscription, trigger_put_Subscription, trigger_get_Delay, trigger_put_Delay,
    trigger_get_ValueQueries, trigger_put_ValueQueries
};
static const delay_trigger_vtbl delay_vtbl = { TRIGGER_VTBL, trigger_get_Delay, trigger_put_Delay };
static const daily_trigger_vtbl daily_vtbl =
{
    TRIGGER_VTBL, trigger_get_Interval, trigger_put_Interval, trigger_get_Delay, trigger_put_Delay
};
static const weekly_trigger_vtbl weekly_vtbl =
{
    TRIGGER_VTBL, trigger_get_DaysOfWeek, trigger_put_DaysOfWeek, trigger_get_Interval, trigger_put_Interval,
    trigger_get_Delay, trigger_put_Delay
};
static const monthly_trigger_vtbl monthly_vtbl =
{
    TRIGGER_VTBL, trigger_get_DaysOfMonth, trigger_put_DaysOfMonth, trigger_get_MonthsOfYear, trigger_put_MonthsOfYear,
    trigger_get_RunOnLast, trigger_put_RunOnLast, trigger_get_Delay, trigger_put_Delay
};
static const monthly_dow_trigger_vtbl monthly_dow_vtbl =
{
    TRIGGER_VTBL, trigger_get_DaysOfWeek, trigger_put_DaysOfWeekOrNone, trigger_get_WeeksOfMonth, trigger_put_WeeksOfMonth,
    trigger_get_MonthsOfYear, trigger_put_MonthsOfYear, trigger_get_RunOnLast, trigger_put_RunOnLast,
    trigger_get_Delay, trigger_put_Delay
};
static const ITriggerVtbl idle_vtbl = TRIGGER_VTBL;
static const logon_trigger_vtbl logon_vtbl =
{
    TRIGGER_VTBL, trigger_get_Delay, trigger_put_Delay, trigger_get_UserId, trigger_put_UserId
};
static const session_trigger_vtbl session_vtbl =
{
    TRIGGER_VTBL, trigger_get_Delay, trigger_put_Delay, trigger_get_UserId, trigger_put_UserId,
    trigger_get_StateChange, trigger_put_StateChange
};

static const struct { const ITriggerVtbl *vtbl; const IID *iid; } trigger_kinds[] =
{
    [TASK_TRIGGER_EVENT] = { &event_vtbl.trigger, &IID_IEventTrigger },
    [TASK_TRIGGER_TIME] = { &delay_vtbl.trigger, &IID_ITimeTrigger },
    [TASK_TRIGGER_DAILY] = { &daily_vtbl.trigger, &IID_IDailyTrigger },
    [TASK_TRIGGER_WEEKLY] = { &weekly_vtbl.trigger, &IID_IWeeklyTrigger },
    [TASK_TRIGGER_MONTHLY] = { &monthly_vtbl.trigger, &IID_IMonthlyTrigger },
    [TASK_TRIGGER_MONTHLYDOW] = { &monthly_dow_vtbl.trigger, &IID_IMonthlyDOWTrigger },
    [TASK_TRIGGER_IDLE] = { &idle_vtbl, &IID_IIdleTrigger },
    [TASK_TRIGGER_REGISTRATION] = { &delay_vtbl.trigger, &IID_IRegistrationTrigger },
    [TASK_TRIGGER_BOOT] = { &delay_vtbl.trigger, &IID_IBootTrigger },
    [TASK_TRIGGER_LOGON] = { &logon_vtbl.trigger, &IID_ILogonTrigger },
    [TASK_TRIGGER_SESSION_STATE_CHANGE] = { &session_vtbl.trigger, &IID_ISessionStateChangeTrigger },
};

void trigger_set_type(task_trigger *trigger, TASK_TRIGGER_TYPE2 type)
{
    assert(trigger->ref == 1);
    assert((UINT)type < ARRAY_SIZE(trigger_kinds) && trigger_kinds[type].vtbl);

    trigger->ITrigger_iface.lpVtbl = trigger_kinds[type].vtbl;
    trigger->iid = trigger_kinds[type].iid;
    trigger->type = type;
}

HRESULT Trigger_create(TASK_TRIGGER_TYPE2 type, ITrigger **out)
{
    task_trigger *trigger;
    HRESULT hr;

    if ((UINT)type >= ARRAY_SIZE(trigger_kinds) || !trigger_kinds[type].vtbl) return E_INVALIDARG;
    if (!(trigger = calloc(1, sizeof(*trigger)))) return E_OUTOFMEMORY;

    trigger->ref = 1;
    trigger_set_type(trigger, type);
    trigger->enabled = VARIANT_TRUE;
    trigger->interval = 1;
    trigger->months = ALL_MONTHS;
    trigger->state_change = TASK_CONSOLE_CONNECT;
    if (type == TASK_TRIGGER_MONTHLYDOW)
    {
        trigger->days_of_week = 1;
        trigger->weeks_of_month = 1;
        trigger->months = 1;
    }

    hr = RepetitionPattern_create(&trigger->repetition);
    if (SUCCEEDED(hr) && type == TASK_TRIGGER_EVENT) hr = NamedValueCollection_create(&trigger->queries);
    if (FAILED(hr))
    {
        ITrigger_Release(&trigger->ITrigger_iface);
        return hr;
    }

    *out = &trigger->ITrigger_iface;
    return S_OK;
}

typedef struct
{
    ITaskNamedValuePair ITaskNamedValuePair_iface;
    LONG ref;
    WCHAR *name;
    WCHAR *value;
} named_value;

static inline named_value *impl_from_ITaskNamedValuePair(ITaskNamedValuePair *iface)
{
    return CONTAINING_RECORD(iface, named_value, ITaskNamedValuePair_iface);
}

static HRESULT WINAPI named_value_QueryInterface(ITaskNamedValuePair *iface, REFIID riid, void **obj)
{
    TRACE("%p,%s,%p\n", iface, debugstr_guid(riid), obj);

    if (!obj) return E_POINTER;

    if (IsEqualGUID(riid, &IID_IUnknown) || IsEqualGUID(riid, &IID_IDispatch) || IsEqualGUID(riid, &IID_ITaskNamedValuePair))
    {
        ITaskNamedValuePair_AddRef(iface);
        *obj = iface;
        return S_OK;
    }

    *obj = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI named_value_AddRef(ITaskNamedValuePair *iface)
{
    LONG ref = InterlockedIncrement(&impl_from_ITaskNamedValuePair(iface)->ref);

    assert(ref > 1);
    return ref;
}

static ULONG WINAPI named_value_Release(ITaskNamedValuePair *iface)
{
    named_value *pair = impl_from_ITaskNamedValuePair(iface);
    LONG ref = InterlockedDecrement(&pair->ref);

    assert(ref >= 0);
    if (!ref)
    {
        free(pair->name);
        free(pair->value);
        free(pair);
    }

    return ref;
}

static HRESULT WINAPI named_value_GetTypeInfoCount(ITaskNamedValuePair *iface, UINT *count)
{
    return dispatch_get_type_info_count(count);
}

static HRESULT WINAPI named_value_GetTypeInfo(ITaskNamedValuePair *iface, UINT index, LCID lcid, ITypeInfo **info)
{
    return dispatch_get_type_info(&IID_ITaskNamedValuePair, index, info);
}

static HRESULT WINAPI named_value_GetIDsOfNames(ITaskNamedValuePair *iface, REFIID riid, LPOLESTR *names, UINT count,
                                                LCID lcid, DISPID *dispid)
{
    return dispatch_get_ids_of_names(&IID_ITaskNamedValuePair, names, count, dispid);
}

static HRESULT WINAPI named_value_Invoke(ITaskNamedValuePair *iface, DISPID dispid, REFIID riid, LCID lcid, WORD flags,
                                         DISPPARAMS *params, VARIANT *result, EXCEPINFO *excepinfo, UINT *argerr)
{
    return dispatch_invoke(iface, &IID_ITaskNamedValuePair, dispid, flags, params, result, excepinfo, argerr);
}

static HRESULT WINAPI named_value_get_Name(ITaskNamedValuePair *iface, BSTR *name)
{
    return task_get_string(impl_from_ITaskNamedValuePair(iface)->name, name);
}

static HRESULT WINAPI named_value_put_Name(ITaskNamedValuePair *iface, BSTR name)
{
    return task_put_string(&impl_from_ITaskNamedValuePair(iface)->name, name);
}

static HRESULT WINAPI named_value_get_Value(ITaskNamedValuePair *iface, BSTR *value)
{
    return task_get_string(impl_from_ITaskNamedValuePair(iface)->value, value);
}

static HRESULT WINAPI named_value_put_Value(ITaskNamedValuePair *iface, BSTR value)
{
    return task_put_string(&impl_from_ITaskNamedValuePair(iface)->value, value);
}

static const ITaskNamedValuePairVtbl named_value_vtbl =
{
    named_value_QueryInterface,
    named_value_AddRef,
    named_value_Release,
    named_value_GetTypeInfoCount,
    named_value_GetTypeInfo,
    named_value_GetIDsOfNames,
    named_value_Invoke,
    named_value_get_Name,
    named_value_put_Name,
    named_value_get_Value,
    named_value_put_Value
};

typedef struct
{
    ITaskNamedValueCollection ITaskNamedValueCollection_iface;
    LONG ref;
    LONG count;
    ITaskNamedValuePair **items;
} named_values;

static inline named_values *impl_from_ITaskNamedValueCollection(ITaskNamedValueCollection *iface)
{
    return CONTAINING_RECORD(iface, named_values, ITaskNamedValueCollection_iface);
}

static HRESULT WINAPI named_values_QueryInterface(ITaskNamedValueCollection *iface, REFIID riid, void **obj)
{
    TRACE("%p,%s,%p\n", iface, debugstr_guid(riid), obj);

    if (!obj) return E_POINTER;

    if (IsEqualGUID(riid, &IID_IUnknown) || IsEqualGUID(riid, &IID_IDispatch) ||
        IsEqualGUID(riid, &IID_ITaskNamedValueCollection))
    {
        ITaskNamedValueCollection_AddRef(iface);
        *obj = iface;
        return S_OK;
    }

    *obj = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI named_values_AddRef(ITaskNamedValueCollection *iface)
{
    LONG ref = InterlockedIncrement(&impl_from_ITaskNamedValueCollection(iface)->ref);

    assert(ref > 1);
    return ref;
}

static HRESULT WINAPI named_values_Clear(ITaskNamedValueCollection *iface)
{
    named_values *values = impl_from_ITaskNamedValueCollection(iface);

    TRACE("%p\n", iface);

    while (values->count)
        ITaskNamedValuePair_Release(values->items[--values->count]);
    return S_OK;
}

static ULONG WINAPI named_values_Release(ITaskNamedValueCollection *iface)
{
    named_values *values = impl_from_ITaskNamedValueCollection(iface);
    LONG ref = InterlockedDecrement(&values->ref);

    assert(ref >= 0);
    if (!ref)
    {
        named_values_Clear(iface);
        free(values->items);
        free(values);
    }

    return ref;
}

static HRESULT WINAPI named_values_GetTypeInfoCount(ITaskNamedValueCollection *iface, UINT *count)
{
    return dispatch_get_type_info_count(count);
}

static HRESULT WINAPI named_values_GetTypeInfo(ITaskNamedValueCollection *iface, UINT index, LCID lcid, ITypeInfo **info)
{
    return dispatch_get_type_info(&IID_ITaskNamedValueCollection, index, info);
}

static HRESULT WINAPI named_values_GetIDsOfNames(ITaskNamedValueCollection *iface, REFIID riid, LPOLESTR *names, UINT count,
                                                 LCID lcid, DISPID *dispid)
{
    return dispatch_get_ids_of_names(&IID_ITaskNamedValueCollection, names, count, dispid);
}

static HRESULT WINAPI named_values_Invoke(ITaskNamedValueCollection *iface, DISPID dispid, REFIID riid, LCID lcid, WORD flags,
                                          DISPPARAMS *params, VARIANT *result, EXCEPINFO *excepinfo, UINT *argerr)
{
    return dispatch_invoke(iface, &IID_ITaskNamedValueCollection, dispid, flags, params, result, excepinfo, argerr);
}

static HRESULT WINAPI named_values_get_Count(ITaskNamedValueCollection *iface, LONG *count)
{
    TRACE("%p,%p\n", iface, count);

    if (!count) return E_POINTER;
    *count = impl_from_ITaskNamedValueCollection(iface)->count;
    return S_OK;
}

static HRESULT WINAPI named_values_get_Item(ITaskNamedValueCollection *iface, LONG index, ITaskNamedValuePair **pair)
{
    named_values *values = impl_from_ITaskNamedValueCollection(iface);

    TRACE("%p,%ld,%p\n", iface, index, pair);

    if (!pair) return E_POINTER;
    if (index < 1 || index > values->count) return E_INVALIDARG;
    ITaskNamedValuePair_AddRef(values->items[index - 1]);
    *pair = values->items[index - 1];
    return S_OK;
}

static HRESULT WINAPI named_values_get__NewEnum(ITaskNamedValueCollection *iface, IUnknown **penum)
{
    named_values *values = impl_from_ITaskNamedValueCollection(iface);

    TRACE("%p,%p\n", iface, penum);

    return dispatch_new_enum((IDispatch **)values->items, values->count, penum);
}

static HRESULT named_values_add(named_values *values, LONG index, const WCHAR *name, const WCHAR *value, ITaskNamedValuePair **pair)
{
    ITaskNamedValuePair **items;
    named_value *created;
    HRESULT hr;

    assert(index >= 0 && index <= values->count);
    items = realloc(values->items, (values->count + 1) * sizeof(*items));
    if (!items) return E_OUTOFMEMORY;
    values->items = items;

    if (!(created = calloc(1, sizeof(*created)))) return E_OUTOFMEMORY;
    created->ITaskNamedValuePair_iface.lpVtbl = &named_value_vtbl;
    created->ref = 1;
    hr = task_put_string(&created->name, name);
    if (SUCCEEDED(hr)) hr = task_put_string(&created->value, value);
    if (FAILED(hr))
    {
        ITaskNamedValuePair_Release(&created->ITaskNamedValuePair_iface);
        return hr;
    }

    memmove(&items[index + 1], &items[index], (values->count - index) * sizeof(*items));
    items[index] = &created->ITaskNamedValuePair_iface;
    values->count++;
    if (pair)
    {
        ITaskNamedValuePair_AddRef(&created->ITaskNamedValuePair_iface);
        *pair = &created->ITaskNamedValuePair_iface;
    }
    return S_OK;
}

static HRESULT WINAPI named_values_Create(ITaskNamedValueCollection *iface, BSTR name, BSTR value, ITaskNamedValuePair **pair)
{
    named_values *values = impl_from_ITaskNamedValueCollection(iface);

    TRACE("%p,%s,%s,%p\n", iface, debugstr_w(name), debugstr_w(value), pair);

    return named_values_add(values, values->count, name, value, pair);
}

static HRESULT WINAPI named_values_Remove(ITaskNamedValueCollection *iface, LONG index)
{
    named_values *values = impl_from_ITaskNamedValueCollection(iface);

    TRACE("%p,%ld\n", iface, index);

    if (index < 1 || index > values->count) return E_INVALIDARG;
    ITaskNamedValuePair_Release(values->items[index - 1]);
    memmove(&values->items[index - 1], &values->items[index], (values->count - index) * sizeof(*values->items));
    values->count--;
    return S_OK;
}

static const ITaskNamedValueCollectionVtbl named_values_vtbl =
{
    named_values_QueryInterface,
    named_values_AddRef,
    named_values_Release,
    named_values_GetTypeInfoCount,
    named_values_GetTypeInfo,
    named_values_GetIDsOfNames,
    named_values_Invoke,
    named_values_get_Count,
    named_values_get_Item,
    named_values_get__NewEnum,
    named_values_Create,
    named_values_Remove,
    named_values_Clear
};

HRESULT NamedValueCollection_create(ITaskNamedValueCollection **out)
{
    named_values *values;

    if (!(values = calloc(1, sizeof(*values)))) return E_OUTOFMEMORY;
    values->ITaskNamedValueCollection_iface.lpVtbl = &named_values_vtbl;
    values->ref = 1;
    *out = &values->ITaskNamedValueCollection_iface;
    return S_OK;
}

HRESULT named_values_insert(ITaskNamedValueCollection *iface, const WCHAR *name, const WCHAR *value)
{
    named_values *values = impl_from_ITaskNamedValueCollection(iface);
    LONG i;

    assert(iface->lpVtbl == &named_values_vtbl);
    for (i = 0; i < values->count; i++)
    {
        int order = wcscmp(impl_from_ITaskNamedValuePair(values->items[i])->name, name);

        if (!order) return S_OK;
        if (order > 0) break;
    }
    return named_values_add(values, i, name, value, NULL);
}
