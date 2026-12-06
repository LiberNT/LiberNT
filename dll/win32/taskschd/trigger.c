/*
 * PROJECT:     LiberNT Task Scheduler
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Time, calendar, idle, boot, event and session state change triggers, and named value collections
 * COPYRIGHT:   Copyright 2026 Anton Gerber <cagerber@gmail.com>
 */

#include <stdarg.h>
#include <assert.h>

#define COBJMACROS

#include "windef.h"
#include "winbase.h"
#include "objbase.h"
#include "taskschd.h"
#include "taskschd_private.h"

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(taskschd);

static HRESULT get_string(const WCHAR *value, BSTR *str)
{
    if (!str) return E_POINTER;

    if (!value)
    {
        *str = NULL;
        return S_OK;
    }

    *str = SysAllocString(value);
    return *str ? S_OK : E_OUTOFMEMORY;
}

static HRESULT put_string(WCHAR **value, const WCHAR *str)
{
    WCHAR *copy = NULL;

    if (str && !(copy = wcsdup(str))) return E_OUTOFMEMORY;

    free(*value);
    *value = copy;
    return S_OK;
}

typedef struct
{
    ITaskNamedValuePair ITaskNamedValuePair_iface;
    LONG ref;
    WCHAR *name;
    WCHAR *value;
} named_value_pair;

static inline named_value_pair *impl_from_ITaskNamedValuePair(ITaskNamedValuePair *iface)
{
    return CONTAINING_RECORD(iface, named_value_pair, ITaskNamedValuePair_iface);
}

static HRESULT WINAPI NamedValuePair_QueryInterface(ITaskNamedValuePair *iface, REFIID riid, void **ppv)
{
    named_value_pair *This = impl_from_ITaskNamedValuePair(iface);

    TRACE("(%p)->(%s %p)\n", This, debugstr_guid(riid), ppv);

    if (!ppv) return E_POINTER;

    if (IsEqualGUID(&IID_IUnknown, riid) ||
        IsEqualGUID(&IID_IDispatch, riid) ||
        IsEqualGUID(&IID_ITaskNamedValuePair, riid))
    {
        *ppv = &This->ITaskNamedValuePair_iface;
        ITaskNamedValuePair_AddRef(iface);
        return S_OK;
    }

    WARN("unsupported riid %s\n", debugstr_guid(riid));
    *ppv = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI NamedValuePair_AddRef(ITaskNamedValuePair *iface)
{
    named_value_pair *This = impl_from_ITaskNamedValuePair(iface);
    LONG ref = InterlockedIncrement(&This->ref);

    assert(ref > 1);
    return ref;
}

static ULONG WINAPI NamedValuePair_Release(ITaskNamedValuePair *iface)
{
    named_value_pair *This = impl_from_ITaskNamedValuePair(iface);
    LONG ref = InterlockedDecrement(&This->ref);

    assert(ref >= 0);
    if (!ref)
    {
        free(This->name);
        free(This->value);
        free(This);
    }
    return ref;
}

static HRESULT WINAPI NamedValuePair_GetTypeInfoCount(ITaskNamedValuePair *iface, UINT *count)
{
    if (!count) return E_POINTER;
    *count = 1;
    return S_OK;
}

static HRESULT WINAPI NamedValuePair_GetTypeInfo(ITaskNamedValuePair *iface, UINT index, LCID lcid, ITypeInfo **info)
{
    return dispatch_get_typeinfo(&IID_ITaskNamedValuePair, index, info);
}

static HRESULT WINAPI NamedValuePair_GetIDsOfNames(ITaskNamedValuePair *iface, REFIID riid, LPOLESTR *names,
                                                   UINT count, LCID lcid, DISPID *dispid)
{
    return dispatch_get_ids_of_names(&IID_ITaskNamedValuePair, names, count, dispid);
}

static HRESULT WINAPI NamedValuePair_Invoke(ITaskNamedValuePair *iface, DISPID dispid, REFIID riid, LCID lcid,
                                            WORD flags, DISPPARAMS *params, VARIANT *result, EXCEPINFO *excepinfo,
                                            UINT *argerr)
{
    return dispatch_invoke(&IID_ITaskNamedValuePair, (IDispatch *)iface, dispid, riid, flags, params, result,
                           excepinfo, argerr);
}

static HRESULT WINAPI NamedValuePair_get_Name(ITaskNamedValuePair *iface, BSTR *name)
{
    return get_string(impl_from_ITaskNamedValuePair(iface)->name, name);
}

static HRESULT WINAPI NamedValuePair_put_Name(ITaskNamedValuePair *iface, BSTR name)
{
    return put_string(&impl_from_ITaskNamedValuePair(iface)->name, name);
}

static HRESULT WINAPI NamedValuePair_get_Value(ITaskNamedValuePair *iface, BSTR *value)
{
    return get_string(impl_from_ITaskNamedValuePair(iface)->value, value);
}

static HRESULT WINAPI NamedValuePair_put_Value(ITaskNamedValuePair *iface, BSTR value)
{
    return put_string(&impl_from_ITaskNamedValuePair(iface)->value, value);
}

static const ITaskNamedValuePairVtbl NamedValuePair_vtbl =
{
    NamedValuePair_QueryInterface,
    NamedValuePair_AddRef,
    NamedValuePair_Release,
    NamedValuePair_GetTypeInfoCount,
    NamedValuePair_GetTypeInfo,
    NamedValuePair_GetIDsOfNames,
    NamedValuePair_Invoke,
    NamedValuePair_get_Name,
    NamedValuePair_put_Name,
    NamedValuePair_get_Value,
    NamedValuePair_put_Value
};

static HRESULT NamedValuePair_create(const WCHAR *name, const WCHAR *value, ITaskNamedValuePair **out)
{
    named_value_pair *pair;

    pair = calloc(1, sizeof(*pair));
    if (!pair) return E_OUTOFMEMORY;

    pair->ITaskNamedValuePair_iface.lpVtbl = &NamedValuePair_vtbl;
    pair->ref = 1;
    if (FAILED(put_string(&pair->name, name)) || FAILED(put_string(&pair->value, value)))
    {
        ITaskNamedValuePair_Release(&pair->ITaskNamedValuePair_iface);
        return E_OUTOFMEMORY;
    }

    *out = &pair->ITaskNamedValuePair_iface;
    return S_OK;
}

typedef struct
{
    ITaskNamedValueCollection ITaskNamedValueCollection_iface;
    LONG ref;
    ITaskNamedValuePair **items;
    LONG count;
} named_value_collection;

static inline named_value_collection *impl_from_ITaskNamedValueCollection(ITaskNamedValueCollection *iface)
{
    return CONTAINING_RECORD(iface, named_value_collection, ITaskNamedValueCollection_iface);
}

static HRESULT WINAPI NamedValueCollection_QueryInterface(ITaskNamedValueCollection *iface, REFIID riid, void **ppv)
{
    named_value_collection *This = impl_from_ITaskNamedValueCollection(iface);

    TRACE("(%p)->(%s %p)\n", This, debugstr_guid(riid), ppv);

    if (!ppv) return E_POINTER;

    if (IsEqualGUID(&IID_IUnknown, riid) ||
        IsEqualGUID(&IID_IDispatch, riid) ||
        IsEqualGUID(&IID_ITaskNamedValueCollection, riid))
    {
        *ppv = &This->ITaskNamedValueCollection_iface;
        ITaskNamedValueCollection_AddRef(iface);
        return S_OK;
    }

    WARN("unsupported riid %s\n", debugstr_guid(riid));
    *ppv = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI NamedValueCollection_AddRef(ITaskNamedValueCollection *iface)
{
    named_value_collection *This = impl_from_ITaskNamedValueCollection(iface);
    LONG ref = InterlockedIncrement(&This->ref);

    assert(ref > 1);
    return ref;
}

static HRESULT WINAPI NamedValueCollection_Clear(ITaskNamedValueCollection *iface);

static ULONG WINAPI NamedValueCollection_Release(ITaskNamedValueCollection *iface)
{
    named_value_collection *This = impl_from_ITaskNamedValueCollection(iface);
    LONG ref = InterlockedDecrement(&This->ref);

    assert(ref >= 0);
    if (!ref)
    {
        NamedValueCollection_Clear(iface);
        assert(!This->items && !This->count);
        free(This);
    }
    return ref;
}

static HRESULT WINAPI NamedValueCollection_GetTypeInfoCount(ITaskNamedValueCollection *iface, UINT *count)
{
    if (!count) return E_POINTER;
    *count = 1;
    return S_OK;
}

static HRESULT WINAPI NamedValueCollection_GetTypeInfo(ITaskNamedValueCollection *iface, UINT index, LCID lcid,
                                                       ITypeInfo **info)
{
    return dispatch_get_typeinfo(&IID_ITaskNamedValueCollection, index, info);
}

static HRESULT WINAPI NamedValueCollection_GetIDsOfNames(ITaskNamedValueCollection *iface, REFIID riid,
                                                         LPOLESTR *names, UINT count, LCID lcid, DISPID *dispid)
{
    return dispatch_get_ids_of_names(&IID_ITaskNamedValueCollection, names, count, dispid);
}

static HRESULT WINAPI NamedValueCollection_Invoke(ITaskNamedValueCollection *iface, DISPID dispid, REFIID riid,
                                                  LCID lcid, WORD flags, DISPPARAMS *params, VARIANT *result,
                                                  EXCEPINFO *excepinfo, UINT *argerr)
{
    return dispatch_invoke(&IID_ITaskNamedValueCollection, (IDispatch *)iface, dispid, riid, flags, params, result,
                           excepinfo, argerr);
}

static HRESULT WINAPI NamedValueCollection_get_Count(ITaskNamedValueCollection *iface, LONG *count)
{
    named_value_collection *This = impl_from_ITaskNamedValueCollection(iface);

    if (!count) return E_POINTER;
    *count = This->count;
    return S_OK;
}

static HRESULT WINAPI NamedValueCollection_get_Item(ITaskNamedValueCollection *iface, LONG index,
                                                    ITaskNamedValuePair **pair)
{
    named_value_collection *This = impl_from_ITaskNamedValueCollection(iface);

    if (!pair) return E_POINTER;
    if (index < 1 || index > This->count) return E_INVALIDARG;

    *pair = This->items[index - 1];
    ITaskNamedValuePair_AddRef(*pair);
    return S_OK;
}

static HRESULT WINAPI NamedValueCollection_get__NewEnum(ITaskNamedValueCollection *iface, IUnknown **penum)
{
    FIXME("(%p)->(%p)\n", iface, penum);
    return E_NOTIMPL;
}

static HRESULT WINAPI NamedValueCollection_Create(ITaskNamedValueCollection *iface, BSTR name, BSTR value,
                                                  ITaskNamedValuePair **pair)
{
    named_value_collection *This = impl_from_ITaskNamedValueCollection(iface);
    ITaskNamedValuePair *created, **items;
    HRESULT hr;

    TRACE("(%p)->(%s %s %p)\n", This, debugstr_w(name), debugstr_w(value), pair);

    hr = NamedValuePair_create(name, value, &created);
    if (FAILED(hr)) return hr;

    items = realloc(This->items, (This->count + 1) * sizeof(*items));
    if (!items)
    {
        ITaskNamedValuePair_Release(created);
        return E_OUTOFMEMORY;
    }
    This->items = items;
    This->items[This->count++] = created;

    if (pair)
    {
        ITaskNamedValuePair_AddRef(created);
        *pair = created;
    }
    return S_OK;
}

static HRESULT WINAPI NamedValueCollection_Remove(ITaskNamedValueCollection *iface, LONG index)
{
    named_value_collection *This = impl_from_ITaskNamedValueCollection(iface);

    if (index < 1 || index > This->count) return E_INVALIDARG;

    ITaskNamedValuePair_Release(This->items[index - 1]);
    memmove(&This->items[index - 1], &This->items[index], (This->count - index) * sizeof(*This->items));
    This->count--;
    return S_OK;
}

static HRESULT WINAPI NamedValueCollection_Clear(ITaskNamedValueCollection *iface)
{
    named_value_collection *This = impl_from_ITaskNamedValueCollection(iface);
    LONG i;

    for (i = 0; i < This->count; i++)
        ITaskNamedValuePair_Release(This->items[i]);
    free(This->items);
    This->items = NULL;
    This->count = 0;
    return S_OK;
}

static const ITaskNamedValueCollectionVtbl NamedValueCollection_vtbl =
{
    NamedValueCollection_QueryInterface,
    NamedValueCollection_AddRef,
    NamedValueCollection_Release,
    NamedValueCollection_GetTypeInfoCount,
    NamedValueCollection_GetTypeInfo,
    NamedValueCollection_GetIDsOfNames,
    NamedValueCollection_Invoke,
    NamedValueCollection_get_Count,
    NamedValueCollection_get_Item,
    NamedValueCollection_get__NewEnum,
    NamedValueCollection_Create,
    NamedValueCollection_Remove,
    NamedValueCollection_Clear
};

static HRESULT NamedValueCollection_create(ITaskNamedValueCollection **out)
{
    named_value_collection *collection;

    collection = calloc(1, sizeof(*collection));
    if (!collection) return E_OUTOFMEMORY;

    collection->ITaskNamedValueCollection_iface.lpVtbl = &NamedValueCollection_vtbl;
    collection->ref = 1;
    *out = &collection->ITaskNamedValueCollection_iface;
    return S_OK;
}

typedef struct
{
    ITrigger ITrigger_iface;
    LONG ref;
    TASK_TRIGGER_TYPE2 type;
    const IID *iid;
    VARIANT_BOOL enabled;
    WCHAR *id;
    WCHAR *start_boundary;
    WCHAR *end_boundary;
    WCHAR *execution_time_limit;
    WCHAR *delay;
    WCHAR *user_id;
    WCHAR *subscription;
    IRepetitionPattern *repetition;
    ITaskNamedValueCollection *value_queries;
    TASK_SESSION_STATE_CHANGE_TYPE state_change;
    LONG days_of_month;
    short days_of_week;
    short weeks_interval;
    short weeks_of_month;
    short months_of_year;
    VARIANT_BOOL last_day_of_month;
    VARIANT_BOOL last_week_of_month;
} trigger;

static inline trigger *impl_from_ITrigger(ITrigger *iface)
{
    return CONTAINING_RECORD(iface, trigger, ITrigger_iface);
}

static inline trigger *impl_from_iface(void *iface)
{
    return impl_from_ITrigger(iface);
}

static HRESULT trigger_QueryInterface(trigger *This, REFIID riid, void **ppv)
{
    TRACE("(%p)->(%s %p)\n", This, debugstr_guid(riid), ppv);

    if (!ppv) return E_POINTER;

    if (IsEqualGUID(&IID_IUnknown, riid) ||
        IsEqualGUID(&IID_IDispatch, riid) ||
        IsEqualGUID(&IID_ITrigger, riid) ||
        IsEqualGUID(This->iid, riid))
    {
        *ppv = &This->ITrigger_iface;
        ITrigger_AddRef(&This->ITrigger_iface);
        return S_OK;
    }

    WARN("unsupported riid %s\n", debugstr_guid(riid));
    *ppv = NULL;
    return E_NOINTERFACE;
}

static ULONG trigger_AddRef(trigger *This)
{
    LONG ref = InterlockedIncrement(&This->ref);

    assert(ref > 1);
    return ref;
}

static ULONG trigger_Release(trigger *This)
{
    LONG ref = InterlockedDecrement(&This->ref);

    assert(ref >= 0);
    if (!ref)
    {
        TRACE("destroying %p\n", This);
        free(This->id);
        free(This->start_boundary);
        free(This->end_boundary);
        free(This->execution_time_limit);
        free(This->delay);
        free(This->user_id);
        free(This->subscription);
        if (This->repetition) IRepetitionPattern_Release(This->repetition);
        if (This->value_queries) ITaskNamedValueCollection_Release(This->value_queries);
        free(This);
    }
    return ref;
}

static HRESULT trigger_get_Repetition(trigger *This, IRepetitionPattern **repeat)
{
    HRESULT hr;

    if (!repeat) return E_POINTER;

    if (!This->repetition && FAILED(hr = taskschd_create_repetition(&This->repetition)))
        return hr;

    IRepetitionPattern_AddRef(This->repetition);
    *repeat = This->repetition;
    return S_OK;
}

static HRESULT trigger_put_Repetition(trigger *This, IRepetitionPattern *repeat)
{
    IRepetitionPattern *own;
    VARIANT_BOOL stop;
    BSTR str;
    HRESULT hr;

    if (!repeat) return E_POINTER;
    if (FAILED(hr = trigger_get_Repetition(This, &own))) return hr;

    str = NULL;
    if (SUCCEEDED(hr = IRepetitionPattern_get_Interval(repeat, &str)))
        hr = IRepetitionPattern_put_Interval(own, str);
    SysFreeString(str);
    str = NULL;
    if (SUCCEEDED(hr) && SUCCEEDED(hr = IRepetitionPattern_get_Duration(repeat, &str)))
        hr = IRepetitionPattern_put_Duration(own, str);
    SysFreeString(str);
    if (SUCCEEDED(hr) && SUCCEEDED(hr = IRepetitionPattern_get_StopAtDurationEnd(repeat, &stop)))
        hr = IRepetitionPattern_put_StopAtDurationEnd(own, stop);

    IRepetitionPattern_Release(own);
    return hr;
}

static HRESULT trigger_get_Enabled(trigger *This, VARIANT_BOOL *enabled)
{
    if (!enabled) return E_POINTER;
    *enabled = This->enabled;
    return S_OK;
}

static HRESULT trigger_put_Enabled(trigger *This, VARIANT_BOOL enabled)
{
    This->enabled = enabled ? VARIANT_TRUE : VARIANT_FALSE;
    return S_OK;
}

static HRESULT trigger_get_Type(trigger *This, TASK_TRIGGER_TYPE2 *type)
{
    if (!type) return E_POINTER;
    *type = This->type;
    return S_OK;
}

static HRESULT get_short(short value, short *out)
{
    if (!out) return E_POINTER;
    *out = value;
    return S_OK;
}

static HRESULT get_bool(VARIANT_BOOL value, VARIANT_BOOL *out)
{
    if (!out) return E_POINTER;
    *out = value;
    return S_OK;
}

#define TRIGGER_COMMON(name, iface_type) \
static HRESULT WINAPI name##_QueryInterface(iface_type *iface, REFIID riid, void **ppv) \
{ return trigger_QueryInterface(impl_from_iface(iface), riid, ppv); } \
static ULONG WINAPI name##_AddRef(iface_type *iface) \
{ return trigger_AddRef(impl_from_iface(iface)); } \
static ULONG WINAPI name##_Release(iface_type *iface) \
{ return trigger_Release(impl_from_iface(iface)); } \
static HRESULT WINAPI name##_GetTypeInfoCount(iface_type *iface, UINT *count) \
{ if (!count) return E_POINTER; *count = 1; return S_OK; } \
static HRESULT WINAPI name##_GetTypeInfo(iface_type *iface, UINT index, LCID lcid, ITypeInfo **info) \
{ return dispatch_get_typeinfo(impl_from_iface(iface)->iid, index, info); } \
static HRESULT WINAPI name##_GetIDsOfNames(iface_type *iface, REFIID riid, LPOLESTR *names, UINT count, LCID lcid, \
                                           DISPID *dispid) \
{ return dispatch_get_ids_of_names(impl_from_iface(iface)->iid, names, count, dispid); } \
static HRESULT WINAPI name##_Invoke(iface_type *iface, DISPID dispid, REFIID riid, LCID lcid, WORD flags, \
                                    DISPPARAMS *params, VARIANT *result, EXCEPINFO *excepinfo, UINT *argerr) \
{ return dispatch_invoke(impl_from_iface(iface)->iid, (IDispatch *)iface, dispid, riid, flags, params, result, \
                         excepinfo, argerr); } \
static HRESULT WINAPI name##_get_Type(iface_type *iface, TASK_TRIGGER_TYPE2 *type) \
{ return trigger_get_Type(impl_from_iface(iface), type); } \
static HRESULT WINAPI name##_get_Id(iface_type *iface, BSTR *id) \
{ return get_string(impl_from_iface(iface)->id, id); } \
static HRESULT WINAPI name##_put_Id(iface_type *iface, BSTR id) \
{ return put_string(&impl_from_iface(iface)->id, id); } \
static HRESULT WINAPI name##_get_Repetition(iface_type *iface, IRepetitionPattern **repeat) \
{ return trigger_get_Repetition(impl_from_iface(iface), repeat); } \
static HRESULT WINAPI name##_put_Repetition(iface_type *iface, IRepetitionPattern *repeat) \
{ return trigger_put_Repetition(impl_from_iface(iface), repeat); } \
static HRESULT WINAPI name##_get_ExecutionTimeLimit(iface_type *iface, BSTR *limit) \
{ return get_string(impl_from_iface(iface)->execution_time_limit, limit); } \
static HRESULT WINAPI name##_put_ExecutionTimeLimit(iface_type *iface, BSTR limit) \
{ return put_string(&impl_from_iface(iface)->execution_time_limit, limit); } \
static HRESULT WINAPI name##_get_StartBoundary(iface_type *iface, BSTR *start) \
{ return get_string(impl_from_iface(iface)->start_boundary, start); } \
static HRESULT WINAPI name##_put_StartBoundary(iface_type *iface, BSTR start) \
{ return put_string(&impl_from_iface(iface)->start_boundary, start); } \
static HRESULT WINAPI name##_get_EndBoundary(iface_type *iface, BSTR *end) \
{ return get_string(impl_from_iface(iface)->end_boundary, end); } \
static HRESULT WINAPI name##_put_EndBoundary(iface_type *iface, BSTR end) \
{ return put_string(&impl_from_iface(iface)->end_boundary, end); } \
static HRESULT WINAPI name##_get_Enabled(iface_type *iface, VARIANT_BOOL *enabled) \
{ return trigger_get_Enabled(impl_from_iface(iface), enabled); } \
static HRESULT WINAPI name##_put_Enabled(iface_type *iface, VARIANT_BOOL enabled) \
{ return trigger_put_Enabled(impl_from_iface(iface), enabled); }

#define TRIGGER_COMMON_VTBL(name) \
    name##_QueryInterface, \
    name##_AddRef, \
    name##_Release, \
    name##_GetTypeInfoCount, \
    name##_GetTypeInfo, \
    name##_GetIDsOfNames, \
    name##_Invoke, \
    name##_get_Type, \
    name##_get_Id, \
    name##_put_Id, \
    name##_get_Repetition, \
    name##_put_Repetition, \
    name##_get_ExecutionTimeLimit, \
    name##_put_ExecutionTimeLimit, \
    name##_get_StartBoundary, \
    name##_put_StartBoundary, \
    name##_get_EndBoundary, \
    name##_put_EndBoundary, \
    name##_get_Enabled, \
    name##_put_Enabled

#define TRIGGER_STRING(name, iface_type, prop, field) \
static HRESULT WINAPI name##_get_##prop(iface_type *iface, BSTR *value) \
{ return get_string(impl_from_iface(iface)->field, value); } \
static HRESULT WINAPI name##_put_##prop(iface_type *iface, BSTR value) \
{ return put_string(&impl_from_iface(iface)->field, value); }

#define TRIGGER_SHORT(name, iface_type, prop, field) \
static HRESULT WINAPI name##_get_##prop(iface_type *iface, short *value) \
{ return get_short(impl_from_iface(iface)->field, value); } \
static HRESULT WINAPI name##_put_##prop(iface_type *iface, short value) \
{ impl_from_iface(iface)->field = value; return S_OK; }

#define TRIGGER_BOOL(name, iface_type, prop, field) \
static HRESULT WINAPI name##_get_##prop(iface_type *iface, VARIANT_BOOL *value) \
{ return get_bool(impl_from_iface(iface)->field, value); } \
static HRESULT WINAPI name##_put_##prop(iface_type *iface, VARIANT_BOOL value) \
{ impl_from_iface(iface)->field = value ? VARIANT_TRUE : VARIANT_FALSE; return S_OK; }

TRIGGER_COMMON(TimeTrigger, ITimeTrigger)
TRIGGER_STRING(TimeTrigger, ITimeTrigger, RandomDelay, delay)

static const ITimeTriggerVtbl TimeTrigger_vtbl =
{
    TRIGGER_COMMON_VTBL(TimeTrigger),
    TimeTrigger_get_RandomDelay,
    TimeTrigger_put_RandomDelay
};

TRIGGER_COMMON(WeeklyTrigger, IWeeklyTrigger)
TRIGGER_SHORT(WeeklyTrigger, IWeeklyTrigger, DaysOfWeek, days_of_week)
TRIGGER_SHORT(WeeklyTrigger, IWeeklyTrigger, WeeksInterval, weeks_interval)
TRIGGER_STRING(WeeklyTrigger, IWeeklyTrigger, RandomDelay, delay)

static const IWeeklyTriggerVtbl WeeklyTrigger_vtbl =
{
    TRIGGER_COMMON_VTBL(WeeklyTrigger),
    WeeklyTrigger_get_DaysOfWeek,
    WeeklyTrigger_put_DaysOfWeek,
    WeeklyTrigger_get_WeeksInterval,
    WeeklyTrigger_put_WeeksInterval,
    WeeklyTrigger_get_RandomDelay,
    WeeklyTrigger_put_RandomDelay
};

TRIGGER_COMMON(MonthlyTrigger, IMonthlyTrigger)
TRIGGER_SHORT(MonthlyTrigger, IMonthlyTrigger, MonthsOfYear, months_of_year)
TRIGGER_BOOL(MonthlyTrigger, IMonthlyTrigger, RunOnLastDayOfMonth, last_day_of_month)
TRIGGER_STRING(MonthlyTrigger, IMonthlyTrigger, RandomDelay, delay)

static HRESULT WINAPI MonthlyTrigger_get_DaysOfMonth(IMonthlyTrigger *iface, LONG *days)
{
    if (!days) return E_POINTER;
    *days = impl_from_iface(iface)->days_of_month;
    return S_OK;
}

static HRESULT WINAPI MonthlyTrigger_put_DaysOfMonth(IMonthlyTrigger *iface, LONG days)
{
    impl_from_iface(iface)->days_of_month = days;
    return S_OK;
}

static const IMonthlyTriggerVtbl MonthlyTrigger_vtbl =
{
    TRIGGER_COMMON_VTBL(MonthlyTrigger),
    MonthlyTrigger_get_DaysOfMonth,
    MonthlyTrigger_put_DaysOfMonth,
    MonthlyTrigger_get_MonthsOfYear,
    MonthlyTrigger_put_MonthsOfYear,
    MonthlyTrigger_get_RunOnLastDayOfMonth,
    MonthlyTrigger_put_RunOnLastDayOfMonth,
    MonthlyTrigger_get_RandomDelay,
    MonthlyTrigger_put_RandomDelay
};

TRIGGER_COMMON(MonthlyDOWTrigger, IMonthlyDOWTrigger)
TRIGGER_SHORT(MonthlyDOWTrigger, IMonthlyDOWTrigger, DaysOfWeek, days_of_week)
TRIGGER_SHORT(MonthlyDOWTrigger, IMonthlyDOWTrigger, WeeksOfMonth, weeks_of_month)
TRIGGER_SHORT(MonthlyDOWTrigger, IMonthlyDOWTrigger, MonthsOfYear, months_of_year)
TRIGGER_BOOL(MonthlyDOWTrigger, IMonthlyDOWTrigger, RunOnLastWeekOfMonth, last_week_of_month)
TRIGGER_STRING(MonthlyDOWTrigger, IMonthlyDOWTrigger, RandomDelay, delay)

static const IMonthlyDOWTriggerVtbl MonthlyDOWTrigger_vtbl =
{
    TRIGGER_COMMON_VTBL(MonthlyDOWTrigger),
    MonthlyDOWTrigger_get_DaysOfWeek,
    MonthlyDOWTrigger_put_DaysOfWeek,
    MonthlyDOWTrigger_get_WeeksOfMonth,
    MonthlyDOWTrigger_put_WeeksOfMonth,
    MonthlyDOWTrigger_get_MonthsOfYear,
    MonthlyDOWTrigger_put_MonthsOfYear,
    MonthlyDOWTrigger_get_RunOnLastWeekOfMonth,
    MonthlyDOWTrigger_put_RunOnLastWeekOfMonth,
    MonthlyDOWTrigger_get_RandomDelay,
    MonthlyDOWTrigger_put_RandomDelay
};

TRIGGER_COMMON(IdleTrigger, IIdleTrigger)

static const IIdleTriggerVtbl IdleTrigger_vtbl =
{
    TRIGGER_COMMON_VTBL(IdleTrigger)
};

TRIGGER_COMMON(BootTrigger, IBootTrigger)
TRIGGER_STRING(BootTrigger, IBootTrigger, Delay, delay)

static const IBootTriggerVtbl BootTrigger_vtbl =
{
    TRIGGER_COMMON_VTBL(BootTrigger),
    BootTrigger_get_Delay,
    BootTrigger_put_Delay
};

TRIGGER_COMMON(EventTrigger, IEventTrigger)
TRIGGER_STRING(EventTrigger, IEventTrigger, Subscription, subscription)
TRIGGER_STRING(EventTrigger, IEventTrigger, Delay, delay)

static HRESULT WINAPI EventTrigger_get_ValueQueries(IEventTrigger *iface, ITaskNamedValueCollection **queries)
{
    trigger *This = impl_from_iface(iface);
    HRESULT hr;

    if (!queries) return E_POINTER;

    if (!This->value_queries && FAILED(hr = NamedValueCollection_create(&This->value_queries)))
        return hr;

    ITaskNamedValueCollection_AddRef(This->value_queries);
    *queries = This->value_queries;
    return S_OK;
}

static HRESULT WINAPI EventTrigger_put_ValueQueries(IEventTrigger *iface, ITaskNamedValueCollection *queries)
{
    trigger *This = impl_from_iface(iface);
    ITaskNamedValueCollection *copy;
    ITaskNamedValuePair *pair;
    LONG count = 0, i;
    BSTR name, value;
    HRESULT hr;

    if (FAILED(hr = NamedValueCollection_create(&copy))) return hr;

    if (queries) hr = ITaskNamedValueCollection_get_Count(queries, &count);
    for (i = 1; SUCCEEDED(hr) && i <= count; i++)
    {
        if (FAILED(hr = ITaskNamedValueCollection_get_Item(queries, i, &pair))) break;
        name = value = NULL;
        hr = ITaskNamedValuePair_get_Name(pair, &name);
        if (SUCCEEDED(hr)) hr = ITaskNamedValuePair_get_Value(pair, &value);
        if (SUCCEEDED(hr)) hr = ITaskNamedValueCollection_Create(copy, name, value, NULL);
        SysFreeString(name);
        SysFreeString(value);
        ITaskNamedValuePair_Release(pair);
    }

    if (FAILED(hr))
    {
        ITaskNamedValueCollection_Release(copy);
        return hr;
    }

    if (This->value_queries) ITaskNamedValueCollection_Release(This->value_queries);
    This->value_queries = copy;
    return S_OK;
}

static const IEventTriggerVtbl EventTrigger_vtbl =
{
    TRIGGER_COMMON_VTBL(EventTrigger),
    EventTrigger_get_Subscription,
    EventTrigger_put_Subscription,
    EventTrigger_get_Delay,
    EventTrigger_put_Delay,
    EventTrigger_get_ValueQueries,
    EventTrigger_put_ValueQueries
};

TRIGGER_COMMON(SessionStateChangeTrigger, ISessionStateChangeTrigger)
TRIGGER_STRING(SessionStateChangeTrigger, ISessionStateChangeTrigger, Delay, delay)
TRIGGER_STRING(SessionStateChangeTrigger, ISessionStateChangeTrigger, UserId, user_id)

static HRESULT WINAPI SessionStateChangeTrigger_get_StateChange(ISessionStateChangeTrigger *iface,
                                                                TASK_SESSION_STATE_CHANGE_TYPE *type)
{
    if (!type) return E_POINTER;
    *type = impl_from_iface(iface)->state_change;
    return S_OK;
}

static HRESULT WINAPI SessionStateChangeTrigger_put_StateChange(ISessionStateChangeTrigger *iface,
                                                                TASK_SESSION_STATE_CHANGE_TYPE type)
{
    impl_from_iface(iface)->state_change = type;
    return S_OK;
}

static const ISessionStateChangeTriggerVtbl SessionStateChangeTrigger_vtbl =
{
    TRIGGER_COMMON_VTBL(SessionStateChangeTrigger),
    SessionStateChangeTrigger_get_Delay,
    SessionStateChangeTrigger_put_Delay,
    SessionStateChangeTrigger_get_UserId,
    SessionStateChangeTrigger_put_UserId,
    SessionStateChangeTrigger_get_StateChange,
    SessionStateChangeTrigger_put_StateChange
};

HRESULT Trigger_create(TASK_TRIGGER_TYPE2 type, ITrigger **out)
{
    trigger *This;
    const void *vtbl;
    const IID *iid;

    if (!out) return E_POINTER;

    switch (type)
    {
    case TASK_TRIGGER_TIME:
        vtbl = &TimeTrigger_vtbl;
        iid = &IID_ITimeTrigger;
        break;
    case TASK_TRIGGER_WEEKLY:
        vtbl = &WeeklyTrigger_vtbl;
        iid = &IID_IWeeklyTrigger;
        break;
    case TASK_TRIGGER_MONTHLY:
        vtbl = &MonthlyTrigger_vtbl;
        iid = &IID_IMonthlyTrigger;
        break;
    case TASK_TRIGGER_MONTHLYDOW:
        vtbl = &MonthlyDOWTrigger_vtbl;
        iid = &IID_IMonthlyDOWTrigger;
        break;
    case TASK_TRIGGER_IDLE:
        vtbl = &IdleTrigger_vtbl;
        iid = &IID_IIdleTrigger;
        break;
    case TASK_TRIGGER_BOOT:
        vtbl = &BootTrigger_vtbl;
        iid = &IID_IBootTrigger;
        break;
    case TASK_TRIGGER_EVENT:
        vtbl = &EventTrigger_vtbl;
        iid = &IID_IEventTrigger;
        break;
    case TASK_TRIGGER_SESSION_STATE_CHANGE:
        vtbl = &SessionStateChangeTrigger_vtbl;
        iid = &IID_ISessionStateChangeTrigger;
        break;
    default:
        return E_INVALIDARG;
    }

    This = calloc(1, sizeof(*This));
    if (!This) return E_OUTOFMEMORY;

    This->ITrigger_iface.lpVtbl = vtbl;
    This->ref = 1;
    This->type = type;
    This->iid = iid;
    This->enabled = VARIANT_TRUE;
    This->weeks_interval = 1;
    This->months_of_year = type == TASK_TRIGGER_MONTHLY ? 0xfff : 1;
    This->days_of_week = type == TASK_TRIGGER_MONTHLYDOW ? 1 : 0;
    This->weeks_of_month = 1;
    This->state_change = TASK_CONSOLE_CONNECT;
    This->last_day_of_month = VARIANT_FALSE;
    This->last_week_of_month = VARIANT_FALSE;

    *out = &This->ITrigger_iface;
    return S_OK;
}
