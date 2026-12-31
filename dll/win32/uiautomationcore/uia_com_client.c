/*
 * Copyright 2022 Connor McAdams for CodeWeavers
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include "uia_private.h"

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(uiautomation);

static HRESULT get_uia_condition_struct_from_iface(IUIAutomationCondition *condition, struct UiaCondition **cond_struct);

/*
 * IUIAutomationOrCondition interface.
 */
struct uia_and_or_condition {
    union {
        IUIAutomationAndCondition and_iface;
        IUIAutomationOrCondition or_iface;
    } u;
    LONG ref;

    IUIAutomationCondition **child_ifaces;
    struct UiaAndOrCondition condition;
};

static HRESULT and_or_condition_query_interface(struct uia_and_or_condition *condition, REFIID interface_id,
        REFIID riid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(riid, interface_id) && !IsEqualIID(riid, &IID_IUIAutomationCondition) &&
            !IsEqualIID(riid, &IID_IUnknown))
        return E_NOINTERFACE;

    *out = &condition->u;
    InterlockedIncrement(&condition->ref);
    return S_OK;
}

static ULONG and_or_condition_release(struct uia_and_or_condition *condition)
{
    ULONG ref = InterlockedDecrement(&condition->ref);
    int i;

    if (!ref)
    {
        for (i = 0; i < condition->condition.cConditions; i++)
            IUIAutomationCondition_Release(condition->child_ifaces[i]);
        free(condition->child_ifaces);
        free(condition->condition.ppConditions);
        free(condition);
    }
    return ref;
}

static HRESULT and_or_condition_get_count(struct uia_and_or_condition *condition, int *count)
{
    if (!count)
        return E_POINTER;

    *count = condition->condition.cConditions;
    return S_OK;
}

static HRESULT and_or_condition_get_native_array(struct uia_and_or_condition *condition,
        IUIAutomationCondition ***out, int *count)
{
    IUIAutomationCondition **children;
    int i;

    if (!out)
        return E_POINTER;
    *out = NULL;
    if (!count)
        return E_POINTER;

    if (!(children = CoTaskMemAlloc(condition->condition.cConditions * sizeof(*children))))
        return E_OUTOFMEMORY;

    for (i = 0; i < condition->condition.cConditions; i++)
    {
        children[i] = condition->child_ifaces[i];
        IUIAutomationCondition_AddRef(children[i]);
    }
    *out = children;
    *count = condition->condition.cConditions;
    return S_OK;
}

static HRESULT and_or_condition_get_array(struct uia_and_or_condition *condition, SAFEARRAY **out)
{
    SAFEARRAY *array;
    HRESULT hr;
    LONG i;

    if (!out)
        return E_POINTER;
    *out = NULL;
    if (!(array = SafeArrayCreateVector(VT_UNKNOWN, 0, condition->condition.cConditions)))
        return E_OUTOFMEMORY;

    for (i = 0; i < condition->condition.cConditions; i++)
    {
        hr = SafeArrayPutElement(array, &i, condition->child_ifaces[i]);
        if (FAILED(hr))
        {
            SafeArrayDestroy(array);
            return hr;
        }
    }
    *out = array;
    return S_OK;
}

static inline struct uia_and_or_condition *impl_from_IUIAutomationAndCondition(IUIAutomationAndCondition *iface)
{
    return CONTAINING_RECORD(iface, struct uia_and_or_condition, u.and_iface);
}

static HRESULT WINAPI uia_and_condition_QueryInterface(IUIAutomationAndCondition *iface, REFIID riid, void **out)
{
    return and_or_condition_query_interface(impl_from_IUIAutomationAndCondition(iface), &IID_IUIAutomationAndCondition, riid, out);
}

static ULONG WINAPI uia_and_condition_AddRef(IUIAutomationAndCondition *iface)
{
    return InterlockedIncrement(&impl_from_IUIAutomationAndCondition(iface)->ref);
}

static ULONG WINAPI uia_and_condition_Release(IUIAutomationAndCondition *iface)
{
    return and_or_condition_release(impl_from_IUIAutomationAndCondition(iface));
}

static HRESULT WINAPI uia_and_condition_get_ChildCount(IUIAutomationAndCondition *iface, int *count)
{
    return and_or_condition_get_count(impl_from_IUIAutomationAndCondition(iface), count);
}

static HRESULT WINAPI uia_and_condition_GetChildrenAsNativeArray(IUIAutomationAndCondition *iface,
        IUIAutomationCondition ***out, int *count)
{
    return and_or_condition_get_native_array(impl_from_IUIAutomationAndCondition(iface), out, count);
}

static HRESULT WINAPI uia_and_condition_GetChildren(IUIAutomationAndCondition *iface, SAFEARRAY **out)
{
    return and_or_condition_get_array(impl_from_IUIAutomationAndCondition(iface), out);
}

static const IUIAutomationAndConditionVtbl uia_and_condition_vtbl = {
    uia_and_condition_QueryInterface,
    uia_and_condition_AddRef,
    uia_and_condition_Release,
    uia_and_condition_get_ChildCount,
    uia_and_condition_GetChildrenAsNativeArray,
    uia_and_condition_GetChildren,
};

static inline struct uia_and_or_condition *impl_from_IUIAutomationOrCondition(IUIAutomationOrCondition *iface)
{
    return CONTAINING_RECORD(iface, struct uia_and_or_condition, u.or_iface);
}

static HRESULT WINAPI uia_or_condition_QueryInterface(IUIAutomationOrCondition *iface, REFIID riid, void **out)
{
    return and_or_condition_query_interface(impl_from_IUIAutomationOrCondition(iface), &IID_IUIAutomationOrCondition, riid, out);
}

static ULONG WINAPI uia_or_condition_AddRef(IUIAutomationOrCondition *iface)
{
    return InterlockedIncrement(&impl_from_IUIAutomationOrCondition(iface)->ref);
}

static ULONG WINAPI uia_or_condition_Release(IUIAutomationOrCondition *iface)
{
    return and_or_condition_release(impl_from_IUIAutomationOrCondition(iface));
}

static HRESULT WINAPI uia_or_condition_get_ChildCount(IUIAutomationOrCondition *iface, int *count)
{
    return and_or_condition_get_count(impl_from_IUIAutomationOrCondition(iface), count);
}

static HRESULT WINAPI uia_or_condition_GetChildrenAsNativeArray(IUIAutomationOrCondition *iface,
        IUIAutomationCondition ***out, int *count)
{
    return and_or_condition_get_native_array(impl_from_IUIAutomationOrCondition(iface), out, count);
}

static HRESULT WINAPI uia_or_condition_GetChildren(IUIAutomationOrCondition *iface, SAFEARRAY **out)
{
    return and_or_condition_get_array(impl_from_IUIAutomationOrCondition(iface), out);
}

static const IUIAutomationOrConditionVtbl uia_or_condition_vtbl = {
    uia_or_condition_QueryInterface,
    uia_or_condition_AddRef,
    uia_or_condition_Release,
    uia_or_condition_get_ChildCount,
    uia_or_condition_GetChildrenAsNativeArray,
    uia_or_condition_GetChildren,
};

static HRESULT create_uia_and_or_condition(IUIAutomationCondition **children, int count, enum ConditionType type,
        IUIAutomationCondition **out)
{
    struct uia_and_or_condition *condition;
    HRESULT hr;
    int i;

    if (!out)
        return E_POINTER;
    *out = NULL;
    if (count < 0)
        return E_INVALIDARG;

    if (!(condition = calloc(1, sizeof(*condition))))
        return E_OUTOFMEMORY;

    condition->ref = 1;
    condition->condition.ConditionType = type;
    if (count)
    {
        condition->child_ifaces = calloc(count, sizeof(*condition->child_ifaces));
        condition->condition.ppConditions = calloc(count, sizeof(*condition->condition.ppConditions));
        if (!condition->child_ifaces || !condition->condition.ppConditions)
        {
            and_or_condition_release(condition);
            return E_OUTOFMEMORY;
        }
    }

    for (i = 0; i < count; i++)
    {
        hr = get_uia_condition_struct_from_iface(children[i], &condition->condition.ppConditions[i]);
        if (FAILED(hr))
        {
            and_or_condition_release(condition);
            return hr;
        }

        condition->child_ifaces[i] = children[i];
        IUIAutomationCondition_AddRef(children[i]);
        condition->condition.cConditions++;
    }

    if (type == ConditionType_And)
        condition->u.and_iface.lpVtbl = &uia_and_condition_vtbl;
    else
        condition->u.or_iface.lpVtbl = &uia_or_condition_vtbl;
    *out = (IUIAutomationCondition *)&condition->u;
    return S_OK;
}

static HRESULT create_uia_and_or_condition_from_native_array(IUIAutomationCondition **children, int count,
        enum ConditionType type, IUIAutomationCondition **out)
{
    if (!out)
        return E_POINTER;
    if (!children)
    {
        *out = NULL;
        return E_POINTER;
    }

    return create_uia_and_or_condition(children, count, type, out);
}

static HRESULT create_uia_and_or_condition_from_array(SAFEARRAY *array, enum ConditionType type,
        IUIAutomationCondition **out)
{
    IUIAutomationCondition **children;
    LONG lower, count, i;
    VARTYPE vartype;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    *out = NULL;
    if (!array)
        return E_POINTER;
    if (FAILED(SafeArrayGetVartype(array, &vartype)) || vartype != VT_UNKNOWN ||
            FAILED(get_safearray_bounds(array, &lower, &count)) || count < 0)
        return E_INVALIDARG;

    if (!count)
        return create_uia_and_or_condition(NULL, 0, type, out);
    if (!(children = calloc(count, sizeof(*children))))
        return E_OUTOFMEMORY;

    for (i = 0; i < count; i++)
    {
        LONG index = lower + i;
        IUnknown *child;

        hr = SafeArrayGetElement(array, &index, &child);
        if (FAILED(hr))
            break;
        if (!child)
        {
            hr = E_INVALIDARG;
            break;
        }
        hr = IUnknown_QueryInterface(child, &IID_IUIAutomationCondition, (void **)&children[i]);
        IUnknown_Release(child);
        if (FAILED(hr))
            break;
    }
    if (i == count)
        hr = create_uia_and_or_condition(children, count, type, out);
    while (i)
        IUIAutomationCondition_Release(children[--i]);
    free(children);
    return hr == E_NOINTERFACE ? E_INVALIDARG : hr;
}

/*
 * IUIAutomationNotCondition interface.
 */
struct uia_not_condition {
    IUIAutomationNotCondition IUIAutomationNotCondition_iface;
    LONG ref;

    IUIAutomationCondition *child_iface;
    struct UiaNotCondition condition;
};

static inline struct uia_not_condition *impl_from_IUIAutomationNotCondition(IUIAutomationNotCondition *iface)
{
    return CONTAINING_RECORD(iface, struct uia_not_condition, IUIAutomationNotCondition_iface);
}

static HRESULT WINAPI uia_not_condition_QueryInterface(IUIAutomationNotCondition *iface, REFIID riid, void **ppv)
{
    *ppv = NULL;
    if (IsEqualIID(riid, &IID_IUIAutomationNotCondition) || IsEqualIID(riid, &IID_IUIAutomationCondition) ||
            IsEqualIID(riid, &IID_IUnknown))
        *ppv = iface;
    else
        return E_NOINTERFACE;

    IUIAutomationNotCondition_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI uia_not_condition_AddRef(IUIAutomationNotCondition *iface)
{
    struct uia_not_condition *uia_not_condition = impl_from_IUIAutomationNotCondition(iface);
    ULONG ref = InterlockedIncrement(&uia_not_condition->ref);

    TRACE("%p, refcount %ld\n", uia_not_condition, ref);
    return ref;
}

static ULONG WINAPI uia_not_condition_Release(IUIAutomationNotCondition *iface)
{
    struct uia_not_condition *uia_not_condition = impl_from_IUIAutomationNotCondition(iface);
    ULONG ref = InterlockedDecrement(&uia_not_condition->ref);

    TRACE("%p, refcount %ld\n", uia_not_condition, ref);
    if (!ref)
    {
        IUIAutomationCondition_Release(uia_not_condition->child_iface);
        free(uia_not_condition);
    }

    return ref;
}

static HRESULT WINAPI uia_not_condition_GetChild(IUIAutomationNotCondition *iface, IUIAutomationCondition **child)
{
    struct uia_not_condition *uia_not_condition = impl_from_IUIAutomationNotCondition(iface);

    TRACE("%p, %p\n", iface, child);

    if (!child)
        return E_POINTER;

    IUIAutomationCondition_AddRef(uia_not_condition->child_iface);
    *child = uia_not_condition->child_iface;

    return S_OK;
}

static const IUIAutomationNotConditionVtbl uia_not_condition_vtbl = {
    uia_not_condition_QueryInterface,
    uia_not_condition_AddRef,
    uia_not_condition_Release,
    uia_not_condition_GetChild,
};

static HRESULT create_uia_not_condition_iface(IUIAutomationCondition **out_cond, IUIAutomationCondition *in_cond)
{
    struct uia_not_condition *uia_not_condition;
    struct UiaCondition *cond_struct;
    HRESULT hr;

    if (!out_cond)
        return E_POINTER;

    *out_cond = NULL;
    hr = get_uia_condition_struct_from_iface(in_cond, &cond_struct);
    if (FAILED(hr))
        return hr;

    uia_not_condition = calloc(1, sizeof(*uia_not_condition));
    if (!uia_not_condition)
        return E_OUTOFMEMORY;

    uia_not_condition->IUIAutomationNotCondition_iface.lpVtbl = &uia_not_condition_vtbl;
    uia_not_condition->condition.ConditionType = ConditionType_Not;
    uia_not_condition->condition.pConditions = cond_struct;
    uia_not_condition->ref = 1;
    uia_not_condition->child_iface = in_cond;
    IUIAutomationCondition_AddRef(in_cond);

    *out_cond = (IUIAutomationCondition *)&uia_not_condition->IUIAutomationNotCondition_iface;
    return S_OK;
}

/*
 * IUIAutomationPropertyCondition interface.
 */
struct uia_property_condition {
    IUIAutomationPropertyCondition IUIAutomationPropertyCondition_iface;
    LONG ref;

    struct UiaPropertyCondition condition;
};

static inline struct uia_property_condition *impl_from_IUIAutomationPropertyCondition(IUIAutomationPropertyCondition *iface)
{
    return CONTAINING_RECORD(iface, struct uia_property_condition, IUIAutomationPropertyCondition_iface);
}

static HRESULT WINAPI uia_property_condition_QueryInterface(IUIAutomationPropertyCondition *iface, REFIID riid, void **ppv)
{
    *ppv = NULL;
    if (IsEqualIID(riid, &IID_IUIAutomationPropertyCondition) || IsEqualIID(riid, &IID_IUIAutomationCondition) ||
            IsEqualIID(riid, &IID_IUnknown))
        *ppv = iface;
    else
        return E_NOINTERFACE;

    IUIAutomationPropertyCondition_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI uia_property_condition_AddRef(IUIAutomationPropertyCondition *iface)
{
    struct uia_property_condition *uia_property_condition = impl_from_IUIAutomationPropertyCondition(iface);
    ULONG ref = InterlockedIncrement(&uia_property_condition->ref);

    TRACE("%p, refcount %ld\n", uia_property_condition, ref);
    return ref;
}

static ULONG WINAPI uia_property_condition_Release(IUIAutomationPropertyCondition *iface)
{
    struct uia_property_condition *uia_property_condition = impl_from_IUIAutomationPropertyCondition(iface);
    ULONG ref = InterlockedDecrement(&uia_property_condition->ref);

    TRACE("%p, refcount %ld\n", uia_property_condition, ref);

    if (!ref)
    {
        VariantClear(&uia_property_condition->condition.Value);
        free(uia_property_condition);
    }

    return ref;
}

static HRESULT WINAPI uia_property_condition_get_PropertyId(IUIAutomationPropertyCondition *iface, PROPERTYID *prop_id)
{
    struct uia_property_condition *uia_property_condition = impl_from_IUIAutomationPropertyCondition(iface);

    TRACE("%p, %p\n", iface, prop_id);

    if (!prop_id)
        return E_POINTER;

    *prop_id = uia_property_condition->condition.PropertyId;

    return S_OK;
}

static HRESULT WINAPI uia_property_condition_get_PropertyValue(IUIAutomationPropertyCondition *iface, VARIANT *val)
{
    struct uia_property_condition *uia_property_condition = impl_from_IUIAutomationPropertyCondition(iface);

    TRACE("%p, %p\n", iface, val);

    if (!val)
        return E_POINTER;

    VariantCopy(val, &uia_property_condition->condition.Value);

    return S_OK;
}

static HRESULT WINAPI uia_property_condition_get_PropertyConditionFlags(IUIAutomationPropertyCondition *iface,
        enum PropertyConditionFlags *flags)
{
    struct uia_property_condition *uia_property_condition = impl_from_IUIAutomationPropertyCondition(iface);

    TRACE("%p, %p\n", iface, flags);

    if (!flags)
        return E_POINTER;

    *flags = uia_property_condition->condition.Flags;

    return S_OK;
}

static const IUIAutomationPropertyConditionVtbl uia_property_condition_vtbl = {
    uia_property_condition_QueryInterface,
    uia_property_condition_AddRef,
    uia_property_condition_Release,
    uia_property_condition_get_PropertyId,
    uia_property_condition_get_PropertyValue,
    uia_property_condition_get_PropertyConditionFlags,
};

static HRESULT create_uia_property_condition_iface(IUIAutomationCondition **out_cond, PROPERTYID prop_id, VARIANT val,
        enum PropertyConditionFlags prop_flags)
{
    const struct uia_prop_info *prop_info = uia_prop_info_from_id(prop_id);
    struct uia_property_condition *uia_property_condition;
    HRESULT hr;

    if (!out_cond)
        return E_POINTER;

    *out_cond = NULL;
    if (!prop_info)
        return E_INVALIDARG;

    switch (prop_info->type)
    {
    case UIAutomationType_Bool:
        if (V_VT(&val) != VT_BOOL)
            return E_INVALIDARG;
        break;

#ifdef __LIBERNT__
    case UIAutomationType_Int:
        if (V_VT(&val) != VT_I4)
            return E_INVALIDARG;
        break;

    case UIAutomationType_String:
        if (V_VT(&val) != VT_BSTR)
            return E_INVALIDARG;
        break;
#endif

    case UIAutomationType_IntArray:
        if (V_VT(&val) != (VT_I4 | VT_ARRAY))
            return E_INVALIDARG;
        break;

    default:
        FIXME("Property condition evaluation for property type %#x unimplemented\n", prop_info->type);
        return E_NOTIMPL;
    }

    uia_property_condition = calloc(1, sizeof(*uia_property_condition));
    if (!uia_property_condition)
        return E_OUTOFMEMORY;

    uia_property_condition->IUIAutomationPropertyCondition_iface.lpVtbl = &uia_property_condition_vtbl;
    uia_property_condition->condition.ConditionType = ConditionType_Property;
    uia_property_condition->condition.PropertyId = prop_id;
    hr = VariantCopy(&uia_property_condition->condition.Value, &val);
    if (FAILED(hr))
    {
        free(uia_property_condition);
        return hr;
    }
    uia_property_condition->condition.Flags = prop_flags;
    uia_property_condition->ref = 1;

    *out_cond = (IUIAutomationCondition *)&uia_property_condition->IUIAutomationPropertyCondition_iface;
    return S_OK;
}

/*
 * IUIAutomationBoolCondition interface.
 */
struct uia_bool_condition {
    IUIAutomationBoolCondition IUIAutomationBoolCondition_iface;
    LONG ref;

    struct UiaCondition condition;
};

static inline struct uia_bool_condition *impl_from_IUIAutomationBoolCondition(IUIAutomationBoolCondition *iface)
{
    return CONTAINING_RECORD(iface, struct uia_bool_condition, IUIAutomationBoolCondition_iface);
}

static HRESULT WINAPI uia_bool_condition_QueryInterface(IUIAutomationBoolCondition *iface, REFIID riid, void **ppv)
{
    *ppv = NULL;
    if (IsEqualIID(riid, &IID_IUIAutomationBoolCondition) || IsEqualIID(riid, &IID_IUIAutomationCondition) ||
            IsEqualIID(riid, &IID_IUnknown))
        *ppv = iface;
    else
        return E_NOINTERFACE;

    IUIAutomationBoolCondition_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI uia_bool_condition_AddRef(IUIAutomationBoolCondition *iface)
{
    struct uia_bool_condition *uia_bool_condition = impl_from_IUIAutomationBoolCondition(iface);
    ULONG ref = InterlockedIncrement(&uia_bool_condition->ref);

    TRACE("%p, refcount %ld\n", uia_bool_condition, ref);
    return ref;
}

static ULONG WINAPI uia_bool_condition_Release(IUIAutomationBoolCondition *iface)
{
    struct uia_bool_condition *uia_bool_condition = impl_from_IUIAutomationBoolCondition(iface);
    ULONG ref = InterlockedDecrement(&uia_bool_condition->ref);

    TRACE("%p, refcount %ld\n", uia_bool_condition, ref);
    if (!ref)
        free(uia_bool_condition);

    return ref;
}

static HRESULT WINAPI uia_bool_condition_get_BooleanValue(IUIAutomationBoolCondition *iface, BOOL *ret_val)
{
    struct uia_bool_condition *uia_bool_condition = impl_from_IUIAutomationBoolCondition(iface);

    TRACE("%p, %p\n", iface, ret_val);

    if (!ret_val)
        return E_POINTER;

    if (uia_bool_condition->condition.ConditionType == ConditionType_True)
        *ret_val = TRUE;
    else
        *ret_val = FALSE;

    return S_OK;
}

static const IUIAutomationBoolConditionVtbl uia_bool_condition_vtbl = {
    uia_bool_condition_QueryInterface,
    uia_bool_condition_AddRef,
    uia_bool_condition_Release,
    uia_bool_condition_get_BooleanValue,
};

static HRESULT create_uia_bool_condition_iface(IUIAutomationCondition **out_cond, enum ConditionType cond_type)
{
    struct uia_bool_condition *uia_bool_condition;

    if (!out_cond)
        return E_POINTER;

    uia_bool_condition = calloc(1, sizeof(*uia_bool_condition));
    if (!uia_bool_condition)
        return E_OUTOFMEMORY;

    uia_bool_condition->IUIAutomationBoolCondition_iface.lpVtbl = &uia_bool_condition_vtbl;
    uia_bool_condition->condition.ConditionType = cond_type;
    uia_bool_condition->ref = 1;

    *out_cond = (IUIAutomationCondition *)&uia_bool_condition->IUIAutomationBoolCondition_iface;
    return S_OK;
}

static HRESULT get_uia_condition_struct_from_iface(IUIAutomationCondition *condition, struct UiaCondition **cond_struct)
{
    *cond_struct = NULL;
    if (!condition)
        return E_POINTER;

    if (condition->lpVtbl == (IUIAutomationConditionVtbl *)&uia_bool_condition_vtbl)
    {
        struct uia_bool_condition *cond;

        cond = impl_from_IUIAutomationBoolCondition((IUIAutomationBoolCondition *)condition);
        *cond_struct = &cond->condition;
    }
    else if (condition->lpVtbl == (IUIAutomationConditionVtbl *)&uia_property_condition_vtbl)
    {
        struct uia_property_condition *cond;

        cond = impl_from_IUIAutomationPropertyCondition((IUIAutomationPropertyCondition *)condition);
        *cond_struct = (struct UiaCondition *)&cond->condition;
    }
    else if (condition->lpVtbl == (IUIAutomationConditionVtbl *)&uia_not_condition_vtbl)
    {
        struct uia_not_condition *cond;

        cond = impl_from_IUIAutomationNotCondition((IUIAutomationNotCondition *)condition);
        *cond_struct = (struct UiaCondition *)&cond->condition;
    }
    else if (condition->lpVtbl == (IUIAutomationConditionVtbl *)&uia_and_condition_vtbl)
    {
        struct uia_and_or_condition *cond;

        cond = impl_from_IUIAutomationAndCondition((IUIAutomationAndCondition *)condition);
        *cond_struct = (struct UiaCondition *)&cond->condition;
    }
    else if (condition->lpVtbl == (IUIAutomationConditionVtbl *)&uia_or_condition_vtbl)
    {
        struct uia_and_or_condition *cond;

        cond = impl_from_IUIAutomationOrCondition((IUIAutomationOrCondition *)condition);
        *cond_struct = (struct UiaCondition *)&cond->condition;
    }
    else
        return E_FAIL;

    return S_OK;
}

static HRESULT create_control_view_condition_iface(IUIAutomationCondition **out_condition)
{
    IUIAutomationCondition *prop_cond;
    HRESULT hr;
    VARIANT v;

    if (!out_condition)
        return E_POINTER;

    *out_condition = NULL;

    V_VT(&v) = VT_BOOL;
    V_BOOL(&v) = VARIANT_FALSE;
    hr = create_uia_property_condition_iface(&prop_cond, UIA_IsControlElementPropertyId, v, PropertyConditionFlags_None);
    if (FAILED(hr))
        return hr;

    hr = create_uia_not_condition_iface(out_condition, prop_cond);
    IUIAutomationCondition_Release(prop_cond);
    return hr;
}

static HRESULT create_content_view_condition_iface(IUIAutomationCondition **out_condition)
{
    IUIAutomationCondition *props[2], *excluded;
    HRESULT hr;
    VARIANT v;

    *out_condition = NULL;
    V_VT(&v) = VT_BOOL;
    V_BOOL(&v) = VARIANT_FALSE;
    hr = create_uia_property_condition_iface(&props[0], UIA_IsControlElementPropertyId, v, PropertyConditionFlags_None);
    if (FAILED(hr))
        return hr;

    hr = create_uia_property_condition_iface(&props[1], UIA_IsContentElementPropertyId, v, PropertyConditionFlags_None);
    if (SUCCEEDED(hr))
    {
        hr = create_uia_and_or_condition(props, ARRAY_SIZE(props), ConditionType_Or, &excluded);
        IUIAutomationCondition_Release(props[1]);
        if (SUCCEEDED(hr))
        {
            hr = create_uia_not_condition_iface(out_condition, excluded);
            IUIAutomationCondition_Release(excluded);
        }
    }
    IUIAutomationCondition_Release(props[0]);
    return hr;
}

/*
 * IUIAutomationCacheRequest interface.
 */
struct uia_cache_request {
    IUIAutomationCacheRequest IUIAutomationCacheRequest_iface;
    LONG ref;

    IUIAutomationCondition *view_condition;
    struct UiaCacheRequest cache_req;

    int *prop_ids;
    int prop_ids_count;
    SIZE_T prop_ids_arr_size;
    SIZE_T pattern_ids_capacity;
};

static inline struct uia_cache_request *impl_from_IUIAutomationCacheRequest(IUIAutomationCacheRequest *iface)
{
    return CONTAINING_RECORD(iface, struct uia_cache_request, IUIAutomationCacheRequest_iface);
}

static HRESULT WINAPI uia_cache_request_QueryInterface(IUIAutomationCacheRequest *iface, REFIID riid, void **ppv)
{
    *ppv = NULL;
    if (IsEqualIID(riid, &IID_IUIAutomationCacheRequest) || IsEqualIID(riid, &IID_IUnknown))
        *ppv = iface;
    else
        return E_NOINTERFACE;

    IUIAutomationCacheRequest_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI uia_cache_request_AddRef(IUIAutomationCacheRequest *iface)
{
    struct uia_cache_request *uia_cache_request = impl_from_IUIAutomationCacheRequest(iface);
    ULONG ref = InterlockedIncrement(&uia_cache_request->ref);

    TRACE("%p, refcount %ld\n", uia_cache_request, ref);
    return ref;
}

static ULONG WINAPI uia_cache_request_Release(IUIAutomationCacheRequest *iface)
{
    struct uia_cache_request *uia_cache_request = impl_from_IUIAutomationCacheRequest(iface);
    ULONG ref = InterlockedDecrement(&uia_cache_request->ref);

    TRACE("%p, refcount %ld\n", uia_cache_request, ref);

    if (!ref)
    {
        IUIAutomationCondition_Release(uia_cache_request->view_condition);
        free(uia_cache_request->cache_req.pPatterns);
        free(uia_cache_request->prop_ids);
        free(uia_cache_request);
    }

    return ref;
}

static HRESULT WINAPI uia_cache_request_AddProperty(IUIAutomationCacheRequest *iface, PROPERTYID prop_id)
{
    struct uia_cache_request *uia_cache_request = impl_from_IUIAutomationCacheRequest(iface);
    const struct uia_prop_info *prop_info = uia_prop_info_from_id(prop_id);
    int i;

    TRACE("%p, %d\n", iface, prop_id);

    if (!prop_info)
        return E_INVALIDARG;

    /* Don't add a duplicate property to the cache request. */
    for (i = 0; i < uia_cache_request->prop_ids_count; i++)
    {
        if (uia_cache_request->prop_ids[i] == prop_id)
            return S_OK;
    }

    if (!uia_array_reserve((void **)&uia_cache_request->prop_ids, &uia_cache_request->prop_ids_arr_size,
                uia_cache_request->prop_ids_count + 1, sizeof(*uia_cache_request->prop_ids)))
        return E_OUTOFMEMORY;

    uia_cache_request->prop_ids[uia_cache_request->prop_ids_count] = prop_id;
    uia_cache_request->prop_ids_count++;

    uia_cache_request->cache_req.pProperties = uia_cache_request->prop_ids;
    uia_cache_request->cache_req.cProperties = uia_cache_request->prop_ids_count;

    return S_OK;
}

static HRESULT WINAPI uia_cache_request_AddPattern(IUIAutomationCacheRequest *iface, PATTERNID pattern_id)
{
    struct uia_cache_request *request = impl_from_IUIAutomationCacheRequest(iface);
    struct UiaCacheRequest *cache = &request->cache_req;
    int i;

    TRACE("%p, %d\n", iface, pattern_id);

    if (!uia_pattern_info_from_id(pattern_id))
        return E_INVALIDARG;
    for (i = 0; i < cache->cPatterns; i++)
        if (cache->pPatterns[i] == pattern_id)
            return S_OK;

    if (!uia_array_reserve((void **)&cache->pPatterns, &request->pattern_ids_capacity,
            cache->cPatterns + 1, sizeof(*cache->pPatterns)))
        return E_OUTOFMEMORY;

    cache->pPatterns[cache->cPatterns++] = pattern_id;
    return S_OK;
}

static HRESULT create_uia_cache_request_iface(IUIAutomationCacheRequest **out_cache_req);

static HRESULT WINAPI uia_cache_request_Clone(IUIAutomationCacheRequest *iface, IUIAutomationCacheRequest **out_req)
{
    struct uia_cache_request *request = impl_from_IUIAutomationCacheRequest(iface);
    struct uia_cache_request *clone;
    IUIAutomationCacheRequest *copy;
    HRESULT hr;

    TRACE("%p, %p\n", iface, out_req);

    if (!out_req)
        return E_POINTER;
    *out_req = NULL;

    hr = create_uia_cache_request_iface(&copy);
    if (FAILED(hr))
        return hr;

    clone = impl_from_IUIAutomationCacheRequest(copy);
    if (request->prop_ids_count)
    {
        SIZE_T size = request->prop_ids_count * sizeof(*clone->prop_ids);

        if (!(clone->prop_ids = malloc(size)))
        {
            IUIAutomationCacheRequest_Release(copy);
            return E_OUTOFMEMORY;
        }

        memcpy(clone->prop_ids, request->prop_ids, size);
        clone->prop_ids_count = request->prop_ids_count;
        clone->prop_ids_arr_size = request->prop_ids_count;
    }

    if (request->cache_req.cPatterns)
    {
        SIZE_T size = request->cache_req.cPatterns * sizeof(*clone->cache_req.pPatterns);

        if (!(clone->cache_req.pPatterns = malloc(size)))
        {
            IUIAutomationCacheRequest_Release(copy);
            return E_OUTOFMEMORY;
        }

        memcpy(clone->cache_req.pPatterns, request->cache_req.pPatterns, size);
        clone->cache_req.cPatterns = request->cache_req.cPatterns;
        clone->pattern_ids_capacity = request->cache_req.cPatterns;
    }

    IUIAutomationCondition_AddRef(request->view_condition);
    IUIAutomationCondition_Release(clone->view_condition);
    clone->view_condition = request->view_condition;
    clone->cache_req.pViewCondition = request->cache_req.pViewCondition;
    clone->cache_req.Scope = request->cache_req.Scope;
    clone->cache_req.automationElementMode = request->cache_req.automationElementMode;
    clone->cache_req.pProperties = clone->prop_ids;
    clone->cache_req.cProperties = clone->prop_ids_count;
    *out_req = copy;
    return S_OK;
}

static HRESULT WINAPI uia_cache_request_get_TreeScope(IUIAutomationCacheRequest *iface, enum TreeScope *scope)
{
    struct uia_cache_request *uia_cache_request = impl_from_IUIAutomationCacheRequest(iface);

    TRACE("%p, %p\n", iface, scope);

    if (!scope)
        return E_POINTER;

    *scope = uia_cache_request->cache_req.Scope;

    return S_OK;
}

static HRESULT WINAPI uia_cache_request_put_TreeScope(IUIAutomationCacheRequest *iface, enum TreeScope scope)
{
    struct uia_cache_request *uia_cache_request = impl_from_IUIAutomationCacheRequest(iface);

    TRACE("%p, %#x\n", iface, scope);

    if (!scope || (scope & ~TreeScope_Subtree))
        return E_INVALIDARG;

#ifndef __LIBERNT__
    if ((scope & TreeScope_Children) || (scope & TreeScope_Descendants))
    {
        FIXME("Unimplemented TreeScope %#x\n", scope);
        return E_NOTIMPL;
    }
#endif

    uia_cache_request->cache_req.Scope = scope;

    return S_OK;
}

static HRESULT WINAPI uia_cache_request_get_TreeFilter(IUIAutomationCacheRequest *iface,
        IUIAutomationCondition **filter)
{
    struct uia_cache_request *uia_cache_request = impl_from_IUIAutomationCacheRequest(iface);

    TRACE("%p, %p\n", iface, filter);

    if (!filter)
        return E_POINTER;

    IUIAutomationCondition_AddRef(uia_cache_request->view_condition);
    *filter = uia_cache_request->view_condition;

    return S_OK;
}

static HRESULT WINAPI uia_cache_request_put_TreeFilter(IUIAutomationCacheRequest *iface, IUIAutomationCondition *filter)
{
    struct uia_cache_request *uia_cache_request = impl_from_IUIAutomationCacheRequest(iface);
    struct UiaCondition *cond_struct;
    HRESULT hr;

    TRACE("%p, %p\n", iface, filter);

    if (!filter)
        return E_POINTER;

    hr = get_uia_condition_struct_from_iface(filter, &cond_struct);
    if (FAILED(hr))
        return hr;

    uia_cache_request->cache_req.pViewCondition = cond_struct;
    IUIAutomationCondition_Release(uia_cache_request->view_condition);
    uia_cache_request->view_condition = filter;
    IUIAutomationCondition_AddRef(filter);

    return S_OK;
}

static HRESULT WINAPI uia_cache_request_get_AutomationElementMode(IUIAutomationCacheRequest *iface,
        enum AutomationElementMode *mode)
{
    struct uia_cache_request *uia_cache_request = impl_from_IUIAutomationCacheRequest(iface);

    TRACE("%p, %p\n", iface, mode);

    if (!mode)
        return E_POINTER;

    *mode = uia_cache_request->cache_req.automationElementMode;

    return S_OK;
}

static HRESULT WINAPI uia_cache_request_put_AutomationElementMode(IUIAutomationCacheRequest *iface,
        enum AutomationElementMode mode)
{
    struct uia_cache_request *uia_cache_request = impl_from_IUIAutomationCacheRequest(iface);

    TRACE("%p, %d\n", iface, mode);

    if ((mode != AutomationElementMode_Full) && (mode != AutomationElementMode_None))
        return E_INVALIDARG;

#ifndef __LIBERNT__
    if (mode == AutomationElementMode_None)
    {
        FIXME("AutomationElementMode_None unsupported\n");
        return E_NOTIMPL;
    }
#endif

    uia_cache_request->cache_req.automationElementMode = mode;

    return S_OK;
}

static const IUIAutomationCacheRequestVtbl uia_cache_request_vtbl = {
    uia_cache_request_QueryInterface,
    uia_cache_request_AddRef,
    uia_cache_request_Release,
    uia_cache_request_AddProperty,
    uia_cache_request_AddPattern,
    uia_cache_request_Clone,
    uia_cache_request_get_TreeScope,
    uia_cache_request_put_TreeScope,
    uia_cache_request_get_TreeFilter,
    uia_cache_request_put_TreeFilter,
    uia_cache_request_get_AutomationElementMode,
    uia_cache_request_put_AutomationElementMode,
};

static HRESULT create_uia_cache_request_iface(IUIAutomationCacheRequest **out_cache_req)
{
    struct uia_cache_request *uia_cache_request;
    IUIAutomationCondition *view_condition;
    HRESULT hr;

    if (!out_cache_req)
        return E_POINTER;

    *out_cache_req = NULL;
    hr = create_control_view_condition_iface(&view_condition);
    if (FAILED(hr))
        return hr;

    uia_cache_request = calloc(1, sizeof(*uia_cache_request));
    if (!uia_cache_request)
    {
        IUIAutomationCondition_Release(view_condition);
        return E_OUTOFMEMORY;
    }

    uia_cache_request->IUIAutomationCacheRequest_iface.lpVtbl = &uia_cache_request_vtbl;
    uia_cache_request->ref = 1;

    uia_cache_request->view_condition = view_condition;
    get_uia_condition_struct_from_iface(view_condition, &uia_cache_request->cache_req.pViewCondition);
    uia_cache_request->cache_req.Scope = TreeScope_Element;
    uia_cache_request->cache_req.automationElementMode = AutomationElementMode_Full;

    *out_cache_req = &uia_cache_request->IUIAutomationCacheRequest_iface;
    return S_OK;
}

static HRESULT get_uia_cache_request_struct_from_iface(IUIAutomationCacheRequest *cache_request,
        struct UiaCacheRequest **cache_req_struct)
{
    struct uia_cache_request *cache_req_data;

    *cache_req_struct = NULL;
    if (!cache_request)
        return E_POINTER;

    if (cache_request->lpVtbl != &uia_cache_request_vtbl)
        return E_FAIL;

    cache_req_data = impl_from_IUIAutomationCacheRequest(cache_request);
    *cache_req_struct = &cache_req_data->cache_req;

    return S_OK;
}

/*
 * COM API UI Automation event related functions.
 */
static struct uia_com_event_handlers
{
    struct rb_tree handler_event_id_map;
    struct rb_tree handler_map;

    LONG handler_count;
} com_event_handlers;

static CRITICAL_SECTION com_event_handlers_cs;
static CRITICAL_SECTION_DEBUG com_event_handlers_cs_debug =
{
    0, 0, &com_event_handlers_cs,
    { &com_event_handlers_cs_debug.ProcessLocksList, &com_event_handlers_cs_debug.ProcessLocksList },
      0, 0, { (DWORD_PTR)(__FILE__ ": com_event_handlers_cs") }
};
static CRITICAL_SECTION com_event_handlers_cs = { &com_event_handlers_cs_debug, -1, 0, 0, 0, 0 };

struct uia_event_handler_event_id_map_entry
{
    struct rb_entry entry;
    int event_id;

    struct list handlers_list;
};

static int uia_com_event_handler_event_id_compare(const void *key, const struct rb_entry *entry)
{
    struct uia_event_handler_event_id_map_entry *event_entry = RB_ENTRY_VALUE(entry, struct uia_event_handler_event_id_map_entry, entry);
    int event_id = *((int *)key);

    return (event_entry->event_id > event_id) - (event_entry->event_id < event_id);
}

struct uia_event_handler_identifier {
    IUnknown *handler_iface;
    SAFEARRAY *runtime_id;
    int event_id;
};

struct uia_event_handler_map_entry
{
    struct rb_entry entry;

    IUnknown *handler_iface;
    SAFEARRAY *runtime_id;
    int event_id;

    struct list handlers_list;

    struct uia_event_handler_event_id_map_entry *handler_event_id_map;
    struct list handler_event_id_map_list_entry;
};

static int uia_com_event_handler_id_compare(const void *key, const struct rb_entry *entry)
{
    struct uia_event_handler_map_entry *map_entry = RB_ENTRY_VALUE(entry, struct uia_event_handler_map_entry, entry);
    struct uia_event_handler_identifier *event_id = (struct uia_event_handler_identifier *)key;

    if (event_id->event_id != map_entry->event_id)
        return (event_id->event_id > map_entry->event_id) - (event_id->event_id < map_entry->event_id);
    else if (event_id->handler_iface != map_entry->handler_iface)
        return (event_id->handler_iface > map_entry->handler_iface) - (event_id->handler_iface < map_entry->handler_iface);
    else if (event_id->runtime_id && map_entry->runtime_id)
        return uia_compare_safearrays(event_id->runtime_id, map_entry->runtime_id, UIAutomationType_IntArray);
    else
        return (event_id->runtime_id > map_entry->runtime_id) - (event_id->runtime_id < map_entry->runtime_id);
}

struct uia_com_event {
    LONG ref;
    DWORD git_cookie;
    HUIAEVENT event;
    BOOL from_cui8;
    BOOL text_edit_handler;
    enum TextEditChangeType text_edit_change_type;

    struct rb_tree focus_hwnd_map;
    struct list event_handler_map_list_entry;
    struct uia_event_handler_map_entry *handler_map;
};

static HRESULT uia_com_focus_win_event_callback(struct uia_event *event, void *user_data)
{
    struct uia_node *node = impl_from_IWineUiaNode((IWineUiaNode *)user_data);
    VARIANT v, v2;
    HRESULT hr;

    /* Only match desktop events. */
    if (!event->desktop_subtree_event)
        return S_OK;

    VariantInit(&v);
    VariantInit(&v2);

    hr = create_node_from_node_provider(&node->IWineUiaNode_iface, 0, PROV_METHOD_FLAG_RETURN_NODE_LRES, &v);
    if (FAILED(hr))
    {
        WARN("Failed to create new node lres with hr %#lx\n", hr);
        return hr;
    }

    if (V_VT(&v) == VT_I4)
    {
        hr = IWineUiaEvent_raise_event(&event->IWineUiaEvent_iface, v, v2);
        if (FAILED(hr))
        {
            WARN("raise_event failed with hr %#lx\n", hr);
            uia_node_lresult_release(V_I4(&v));
        }
    }
    VariantClear(&v);

    return hr;
}

static BOOL uia_com_focus_handler_advise_node(struct uia_com_event *event, HUIANODE node, HWND hwnd)
{
    HRESULT hr;

    hr = uia_event_advise_node((struct uia_event *)event->event, node);
    if (FAILED(hr))
    {
        WARN("uia_event_advise_node failed with hr %#lx\n", hr);
        goto exit;
    }

    hr = uia_hwnd_map_add_hwnd(&event->focus_hwnd_map, hwnd);
    if (FAILED(hr))
        WARN("Failed to add hwnd for focus winevent, hr %#lx\n", hr);

exit:
    return SUCCEEDED(hr);
}

static void uia_com_focus_win_event_handler(HUIANODE node, HWND hwnd, struct uia_event_handler_event_id_map_entry *event_id_map)
{
    struct uia_event_handler_map_entry *entry;
    HRESULT hr;
    VARIANT v;

    LIST_FOR_EACH_ENTRY(entry, &event_id_map->handlers_list, struct uia_event_handler_map_entry, handler_event_id_map_list_entry)
    {
        struct uia_com_event *event;

        LIST_FOR_EACH_ENTRY(event, &entry->handlers_list, struct uia_com_event, event_handler_map_list_entry)
        {
            if (uia_hwnd_map_check_hwnd(&event->focus_hwnd_map, hwnd) ||
                    !uia_com_focus_handler_advise_node(event, node, hwnd))
                continue;

            hr = get_focus_from_node_provider((IWineUiaNode *)node, 0, PROV_METHOD_FLAG_RETURN_NODE_LRES, &v);
            if (V_VT(&v) == VT_I4)
            {
                HUIANODE focus_node = NULL;

                hr = uia_node_from_lresult(V_I4(&v), &focus_node, NODE_FLAG_IGNORE_CLIENTSIDE_HWND_PROVS);
                if (SUCCEEDED(hr))
                {
                    hr = uia_event_for_each(UIA_AutomationFocusChangedEventId, uia_com_focus_win_event_callback,
                            (void *)focus_node, TRUE);
                    if (FAILED(hr))
                        WARN("uia_event_for_each on focus_node failed with hr %#lx\n", hr);
                }
                UiaNodeRelease(focus_node);
            }
            VariantClear(&v);
        }
    }

    VariantInit(&v);
    hr = UiaGetPropertyValue(node, UIA_HasKeyboardFocusPropertyId, &v);
    if (SUCCEEDED(hr) && (V_VT(&v) == VT_BOOL && V_BOOL(&v) == VARIANT_TRUE))
    {
        hr = uia_event_for_each(UIA_AutomationFocusChangedEventId, uia_com_focus_win_event_callback, (void *)node, TRUE);
        if (FAILED(hr))
            WARN("uia_event_for_each failed with hr %#lx\n", hr);
    }

    VariantClear(&v);
}

static HRESULT uia_com_focus_win_event_msaa_callback(struct uia_event *event, void *user_data)
{
    struct uia_event_args args = { .simple_args = { EventArgsType_Simple, UIA_AutomationFocusChangedEventId } };
    HUIANODE node = (HUIANODE)user_data;

    /* Only match desktop events. */
    if (!event->desktop_subtree_event)
        return S_OK;

    return uia_event_invoke(node, NULL, &args, event);
}

static void uia_com_focus_win_event_msaa_handler(HWND hwnd, LONG child_id)
{
    IRawElementProviderFragmentRoot *elroot;
    IRawElementProviderFragment *elfrag;
    IRawElementProviderSimple *elprov;
    HRESULT hr;
    VARIANT v;

    hr = create_msaa_provider_from_hwnd(hwnd, child_id, &elprov);
    if (FAILED(hr))
    {
        WARN("create_msaa_provider_from_hwnd failed with hr %#lx\n", hr);
        return;
    }

    hr = IRawElementProviderSimple_QueryInterface(elprov, &IID_IRawElementProviderFragmentRoot, (void **)&elroot);
    if (FAILED(hr))
        goto exit;

    hr = IRawElementProviderFragmentRoot_GetFocus(elroot, &elfrag);
    IRawElementProviderFragmentRoot_Release(elroot);
    if (FAILED(hr))
        goto exit;

    if (elfrag)
    {
        IRawElementProviderSimple *elprov2;

        hr = IRawElementProviderFragment_QueryInterface(elfrag, &IID_IRawElementProviderSimple, (void **)&elprov2);
        IRawElementProviderFragment_Release(elfrag);
        if (FAILED(hr))
            goto exit;

        IRawElementProviderSimple_Release(elprov);
        elprov = elprov2;
    }

    VariantInit(&v);
    hr = IRawElementProviderSimple_GetPropertyValue(elprov, UIA_HasKeyboardFocusPropertyId, &v);
    if (FAILED(hr))
        goto exit;

    if (V_VT(&v) == VT_BOOL && V_BOOL(&v) == VARIANT_TRUE)
    {
        HUIANODE node;

        hr = create_uia_node_from_elprov(elprov, &node, TRUE, 0);
        if (SUCCEEDED(hr))
        {
            hr = uia_event_for_each(UIA_AutomationFocusChangedEventId, uia_com_focus_win_event_msaa_callback, (void *)node, TRUE);
            if (FAILED(hr))
                WARN("uia_event_for_each failed with hr %#lx\n", hr);
            UiaNodeRelease(node);
        }
    }

exit:
    IRawElementProviderSimple_Release(elprov);
}

HRESULT uia_com_win_event_callback(DWORD event_id, HWND hwnd, LONG obj_id, LONG child_id, DWORD thread_id, DWORD event_time)
{
    LONG handler_count;

    TRACE("%ld, %p, %ld, %ld, %ld, %ld\n", event_id, hwnd, obj_id, child_id, thread_id, event_time);

    EnterCriticalSection(&com_event_handlers_cs);
    handler_count = com_event_handlers.handler_count;
    LeaveCriticalSection(&com_event_handlers_cs);

    if (!handler_count)
        return S_OK;

    switch (event_id)
    {
    case EVENT_OBJECT_SHOW:
    {
        struct uia_event_handler_map_entry *entry;
        SAFEARRAY *rt_id = NULL;
        HUIANODE node;
        HRESULT hr;

        if (obj_id != OBJID_WINDOW || !uia_hwnd_is_visible(hwnd))
            break;

        hr = UiaNodeFromHandle(hwnd, &node);
        if (FAILED(hr))
            return hr;

        hr = UiaGetRuntimeId(node, &rt_id);
        if (FAILED(hr))
        {
            UiaNodeRelease(node);
            return hr;
        }

        EnterCriticalSection(&com_event_handlers_cs);

        RB_FOR_EACH_ENTRY(entry, &com_event_handlers.handler_map, struct uia_event_handler_map_entry, entry)
        {
            struct uia_com_event *event;

            /*
             * Focus change event handlers only listen for EVENT_OBJECT_SHOW
             * on the desktop HWND.
             */
            if ((entry->event_id == UIA_AutomationFocusChangedEventId) && (hwnd != GetDesktopWindow()))
                continue;

            LIST_FOR_EACH_ENTRY(event, &entry->handlers_list, struct uia_com_event, event_handler_map_list_entry)
            {
                hr = uia_event_check_node_within_event_scope((struct uia_event *)event->event, node, rt_id, NULL);
                if (FAILED(hr))
                    WARN("uia_event_check_node_within_scope failed with hr %#lx\n", hr);
                else if (hr == S_OK)
                {
                    hr = uia_event_advise_node((struct uia_event *)event->event, node);
                    if (FAILED(hr))
                        WARN("uia_event_advise_node failed with hr %#lx\n", hr);
                }
            }
        }

        LeaveCriticalSection(&com_event_handlers_cs);

        UiaNodeRelease(node);
        break;
    }

    case EVENT_OBJECT_FOCUS:
    {
        static const int uia_event_id = UIA_AutomationFocusChangedEventId;
        struct rb_entry *rb_entry;
        HRESULT hr;

        if (obj_id != OBJID_CLIENT)
            break;

        EnterCriticalSection(&com_event_handlers_cs);

        if ((rb_entry = rb_get(&com_event_handlers.handler_event_id_map, &uia_event_id)))
        {
            struct uia_event_handler_event_id_map_entry *event_id_map;
            HUIANODE node = NULL;

            event_id_map = RB_ENTRY_VALUE(rb_entry, struct uia_event_handler_event_id_map_entry, entry);
            hr = create_uia_node_from_hwnd(hwnd, &node, NODE_FLAG_IGNORE_CLIENTSIDE_HWND_PROVS);
            if (SUCCEEDED(hr))
                uia_com_focus_win_event_handler(node, hwnd, event_id_map);
            else
                uia_com_focus_win_event_msaa_handler(hwnd, child_id);

            UiaNodeRelease(node);
        }

        LeaveCriticalSection(&com_event_handlers_cs);
        break;
    }

    case EVENT_OBJECT_DESTROY:
    {
        static const int uia_event_id = UIA_AutomationFocusChangedEventId;
        struct rb_entry *rb_entry;

        if (obj_id != OBJID_WINDOW)
            break;

        EnterCriticalSection(&com_event_handlers_cs);

        if ((rb_entry = rb_get(&com_event_handlers.handler_event_id_map, &uia_event_id)))
        {
            struct uia_event_handler_event_id_map_entry *event_id_map;
            struct uia_event_handler_map_entry *entry;

            event_id_map = RB_ENTRY_VALUE(rb_entry, struct uia_event_handler_event_id_map_entry, entry);
            LIST_FOR_EACH_ENTRY(entry, &event_id_map->handlers_list, struct uia_event_handler_map_entry,
                    handler_event_id_map_list_entry)
            {
                struct uia_com_event *event;

                LIST_FOR_EACH_ENTRY(event, &entry->handlers_list, struct uia_com_event, event_handler_map_list_entry)
                {
                    uia_hwnd_map_remove_hwnd(&event->focus_hwnd_map, hwnd);
                }
            }
        }

        LeaveCriticalSection(&com_event_handlers_cs);
        break;
    }

    default:
        break;
    }

    return S_OK;
}

static HRESULT uia_event_handlers_add_handler_to_event_id_map(struct uia_event_handler_map_entry *event_map)
{
    struct uia_event_handler_event_id_map_entry *event_id_map;
    struct rb_entry *rb_entry;

    if ((rb_entry = rb_get(&com_event_handlers.handler_event_id_map, &event_map->event_id)))
        event_id_map = RB_ENTRY_VALUE(rb_entry, struct uia_event_handler_event_id_map_entry, entry);
    else
    {
        if (!(event_id_map = calloc(1, sizeof(*event_id_map))))
            return E_OUTOFMEMORY;

        event_id_map->event_id = event_map->event_id;
        list_init(&event_id_map->handlers_list);
        rb_put(&com_event_handlers.handler_event_id_map, &event_map->event_id, &event_id_map->entry);
    }

    list_add_tail(&event_id_map->handlers_list, &event_map->handler_event_id_map_list_entry);
    event_map->handler_event_id_map = event_id_map;

    return S_OK;
}

static HRESULT uia_event_handlers_add_handler(IUnknown *handler_iface, SAFEARRAY *runtime_id, int event_id,
        struct uia_com_event *event)
{
    struct uia_event_handler_identifier event_ident = { handler_iface, runtime_id, event_id };
    struct uia_event_handler_map_entry *event_map;
    struct rb_entry *rb_entry;
    HRESULT hr = S_OK;

    EnterCriticalSection(&com_event_handlers_cs);

    if (!com_event_handlers.handler_count)
    {
        rb_init(&com_event_handlers.handler_map, uia_com_event_handler_id_compare);
        rb_init(&com_event_handlers.handler_event_id_map, uia_com_event_handler_event_id_compare);
    }

    if ((rb_entry = rb_get(&com_event_handlers.handler_map, &event_ident)))
        event_map = RB_ENTRY_VALUE(rb_entry, struct uia_event_handler_map_entry, entry);
    else
    {
        if (!(event_map = calloc(1, sizeof(*event_map))))
        {
            hr = E_OUTOFMEMORY;
            goto exit;
        }

        hr = SafeArrayCopy(runtime_id, &event_map->runtime_id);
        if (FAILED(hr))
        {
            free(event_map);
            goto exit;
        }

        event_map->event_id = event_id;
        hr = uia_event_handlers_add_handler_to_event_id_map(event_map);
        if (FAILED(hr))
        {
            SafeArrayDestroy(event_map->runtime_id);
            free(event_map);
            goto exit;
        }

        event_map->handler_iface = handler_iface;
        IUnknown_AddRef(event_map->handler_iface);

        list_init(&event_map->handlers_list);
        rb_put(&com_event_handlers.handler_map, &event_ident, &event_map->entry);
    }

    list_add_tail(&event_map->handlers_list, &event->event_handler_map_list_entry);
    event->handler_map = event_map;
    com_event_handlers.handler_count++;
    if (event_id == UIA_AutomationFocusChangedEventId)
    {
        GUITHREADINFO info = { sizeof(info) };

        if (GetGUIThreadInfo(0, &info) && info.hwndFocus)
        {
            HUIANODE node = NULL;

            if (SUCCEEDED(create_uia_node_from_hwnd(info.hwndFocus, &node, NODE_FLAG_IGNORE_CLIENTSIDE_HWND_PROVS)))
                uia_com_focus_handler_advise_node(event, node, info.hwndFocus);
            UiaNodeRelease(node);
        }
    }

exit:
    LeaveCriticalSection(&com_event_handlers_cs);

    return hr;
}

static void uia_com_event_release(void *context)
{
    struct uia_com_event *event = context;

    if (!InterlockedDecrement(&event->ref))
        free(event);
}

static void uia_event_handler_destroy(struct uia_com_event *event)
{
    list_remove(&event->event_handler_map_list_entry);
    uia_hwnd_map_destroy(&event->focus_hwnd_map);
    if (event->event)
        UiaRemoveEvent(event->event);
    if (event->git_cookie)
        unregister_interface_in_git(event->git_cookie);
    uia_com_event_release(event);
}

static void uia_event_handler_map_entry_destroy(struct uia_event_handler_map_entry *entry)
{
    struct uia_com_event *event, *event2;

    LIST_FOR_EACH_ENTRY_SAFE(event, event2, &entry->handlers_list, struct uia_com_event, event_handler_map_list_entry)
    {
        uia_event_handler_destroy(event);
        com_event_handlers.handler_count--;
    }

    list_remove(&entry->handler_event_id_map_list_entry);
    if (list_empty(&entry->handler_event_id_map->handlers_list))
    {
        rb_remove(&com_event_handlers.handler_event_id_map, &entry->handler_event_id_map->entry);
        free(entry->handler_event_id_map);
    }

    rb_remove(&com_event_handlers.handler_map, &entry->entry);
    IUnknown_Release(entry->handler_iface);
    SafeArrayDestroy(entry->runtime_id);
    free(entry);
}

static void uia_event_handlers_remove_handlers(IUnknown *handler_iface, SAFEARRAY *runtime_id, int event_id)
{
    struct uia_event_handler_identifier event_ident = { handler_iface, runtime_id, event_id };
    struct rb_entry *rb_entry;

    EnterCriticalSection(&com_event_handlers_cs);

    if (com_event_handlers.handler_count && (rb_entry = rb_get(&com_event_handlers.handler_map, &event_ident)))
        uia_event_handler_map_entry_destroy(RB_ENTRY_VALUE(rb_entry, struct uia_event_handler_map_entry, entry));

    LeaveCriticalSection(&com_event_handlers_cs);
}

static HRESULT create_uia_element_from_cache_req(IUIAutomationElement **iface, BOOL from_cui8,
        struct UiaCacheRequest *cache_req, LONG start_idx, SAFEARRAY *req_data, BSTR tree_struct);
static HRESULT uia_com_event_callback(struct uia_event *event, struct uia_event_args *args,
        SAFEARRAY *cache_req, BSTR tree_struct)
{
    struct uia_com_event *com_event = (struct uia_com_event *)event->u.clientside.callback_data;
    IUIAutomationElement *elem;
    BSTR tree_struct2;
    HRESULT hr;

    /* Nothing matches the cache request view condition, do nothing. */
    if (!cache_req)
        return S_OK;
    if (com_event->text_edit_handler && (args->simple_args.Type != EventArgsType_TextEditTextChanged ||
            args->text_edit_args.TextEditChangeType != com_event->text_edit_change_type))
        return S_OK;

    /* create_uia_element_from_cache_req frees the passed in BSTR. */
    tree_struct2 = SysAllocString(tree_struct);
    hr = create_uia_element_from_cache_req(&elem, com_event->from_cui8, &event->u.clientside.cache_req, 0, cache_req,
            tree_struct2);
    if (FAILED(hr))
        return hr;

    if (com_event->text_edit_handler)
    {
        IUIAutomationTextEditTextChangedEventHandler *handler;

        hr = get_interface_in_git(&IID_IUIAutomationTextEditTextChangedEventHandler, com_event->git_cookie,
                (IUnknown **)&handler);
        if (SUCCEEDED(hr))
        {
            hr = IUIAutomationTextEditTextChangedEventHandler_HandleTextEditTextChangedEvent(handler, elem,
                    args->text_edit_args.TextEditChangeType, args->text_edit_args.pTextChange);
            IUIAutomationTextEditTextChangedEventHandler_Release(handler);
        }
    }
    else switch (event->event_id)
    {
    case UIA_AutomationFocusChangedEventId:
    {
        IUIAutomationFocusChangedEventHandler *handler;

        hr = get_interface_in_git(&IID_IUIAutomationFocusChangedEventHandler, com_event->git_cookie, (IUnknown **)&handler);
        if (SUCCEEDED(hr))
        {
            hr = IUIAutomationFocusChangedEventHandler_HandleFocusChangedEvent(handler, elem);
            IUIAutomationFocusChangedEventHandler_Release(handler);
        }
        break;
    }

    default:
    {
        IUIAutomationEventHandler *handler;

        hr = get_interface_in_git(&IID_IUIAutomationEventHandler, com_event->git_cookie, (IUnknown **)&handler);
        if (SUCCEEDED(hr))
        {
            hr = IUIAutomationEventHandler_HandleAutomationEvent(handler, elem, event->event_id);
            IUIAutomationEventHandler_Release(handler);
        }
        break;
    }
    }
    IUIAutomationElement_Release(elem);

    return hr;
}

/*
 * IUIAutomationElementArray interface.
 */
struct uia_element_array {
    IUIAutomationElementArray IUIAutomationElementArray_iface;
    LONG ref;

    IUIAutomationElement **elements;
    int elements_count;
};

static inline struct uia_element_array *impl_from_IUIAutomationElementArray(IUIAutomationElementArray *iface)
{
    return CONTAINING_RECORD(iface, struct uia_element_array, IUIAutomationElementArray_iface);
}

static HRESULT WINAPI uia_element_array_QueryInterface(IUIAutomationElementArray *iface, REFIID riid, void **ppv)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IUIAutomationElementArray))
        *ppv = iface;
    else
        return E_NOINTERFACE;

    IUIAutomationElementArray_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI uia_element_array_AddRef(IUIAutomationElementArray *iface)
{
    struct uia_element_array *element = impl_from_IUIAutomationElementArray(iface);
    ULONG ref = InterlockedIncrement(&element->ref);

    TRACE("%p, refcount %ld\n", element, ref);
    return ref;
}

static ULONG WINAPI uia_element_array_Release(IUIAutomationElementArray *iface)
{
    struct uia_element_array *element_arr = impl_from_IUIAutomationElementArray(iface);
    ULONG ref = InterlockedDecrement(&element_arr->ref);

    TRACE("%p, refcount %ld\n", element_arr, ref);
    if (!ref)
    {
        if (element_arr->elements_count)
        {
            int i;

            for (i = 0; i < element_arr->elements_count; i++)
            {
                if (element_arr->elements[i])
                    IUIAutomationElement_Release(element_arr->elements[i]);
            }
        }
        free(element_arr->elements);
        free(element_arr);
    }

    return ref;
}

static HRESULT WINAPI uia_element_array_get_Length(IUIAutomationElementArray *iface, int *out_length)
{
    struct uia_element_array *element_arr = impl_from_IUIAutomationElementArray(iface);

    TRACE("%p, %p\n", iface, out_length);

    if (!out_length)
        return E_POINTER;

    *out_length = element_arr->elements_count;

    return S_OK;
}

static HRESULT WINAPI uia_element_array_GetElement(IUIAutomationElementArray *iface, int idx,
        IUIAutomationElement **out_elem)
{
    struct uia_element_array *element_arr = impl_from_IUIAutomationElementArray(iface);

    TRACE("%p, %p\n", iface, out_elem);

    if (!out_elem)
        return E_POINTER;

    if ((idx < 0) || (idx >= element_arr->elements_count))
        return E_INVALIDARG;

    *out_elem = element_arr->elements[idx];
    IUIAutomationElement_AddRef(element_arr->elements[idx]);

    return S_OK;
}

static const IUIAutomationElementArrayVtbl uia_element_array_vtbl = {
    uia_element_array_QueryInterface,
    uia_element_array_AddRef,
    uia_element_array_Release,
    uia_element_array_get_Length,
    uia_element_array_GetElement,
};

static HRESULT create_uia_element_array_iface(IUIAutomationElementArray **iface, int elements_count)
{
    struct uia_element_array *element_arr = calloc(1, sizeof(*element_arr));

    *iface = NULL;
    if (!element_arr)
        return E_OUTOFMEMORY;

    element_arr->IUIAutomationElementArray_iface.lpVtbl = &uia_element_array_vtbl;
    element_arr->ref = 1;
    element_arr->elements_count = elements_count;
    if (elements_count && !(element_arr->elements = calloc(elements_count, sizeof(*element_arr->elements))))
    {
        free(element_arr);
        return E_OUTOFMEMORY;
    }

    *iface = &element_arr->IUIAutomationElementArray_iface;
    return S_OK;
}

struct uia_cache_property {
    int prop_id;
    VARIANT prop_val;
};

/*
 * IUIAutomationElement interface.
 */
struct uia_cached_pattern
{
    PATTERNID id;
    IUnknown *object;
};
#ifdef __LIBERNT__
struct uia_msaa_identity {
    LONG ref;
    DWORD git_cookie;
    int child_id;
};
#endif

struct uia_element {
    IUIAutomationElement9 IUIAutomationElement9_iface;
    LONG ref;

    BOOL from_cui8;
    HUIANODE node, cached_pattern_node;

    struct uia_cache_property *cached_props;
    int cached_props_count;
    struct uia_cached_pattern *cached_patterns;
    int cached_patterns_count;
#ifdef __LIBERNT__
    IUIAutomationElement **cached_children;
    int cached_children_count;
    IUIAutomationElement *cached_parent;
    struct uia_element *cache_root;
    struct uia_msaa_identity *msaa_identity;
    BOOL cache_only_msaa;
#endif

    IUnknown *marshal;
};

static inline struct uia_element *impl_from_IUIAutomationElement9(IUIAutomationElement9 *iface)
{
    return CONTAINING_RECORD(iface, struct uia_element, IUIAutomationElement9_iface);
}

static HRESULT WINAPI uia_element_QueryInterface(IUIAutomationElement9 *iface, REFIID riid, void **ppv)
{
    struct uia_element *element = impl_from_IUIAutomationElement9(iface);

    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IUIAutomationElement) ||
            IsEqualIID(riid, &IID_IUIAutomationElement2) || IsEqualIID(riid, &IID_IUIAutomationElement3) ||
            IsEqualIID(riid, &IID_IUIAutomationElement4) || IsEqualIID(riid, &IID_IUIAutomationElement5) ||
            IsEqualIID(riid, &IID_IUIAutomationElement6) || IsEqualIID(riid, &IID_IUIAutomationElement7) ||
            IsEqualIID(riid, &IID_IUIAutomationElement8) || IsEqualIID(riid, &IID_IUIAutomationElement9))
        *ppv = iface;
    else if (IsEqualIID(riid, &IID_IMarshal))
        return IUnknown_QueryInterface(element->marshal, riid, ppv);
    else
    {
        *ppv = NULL;
        return E_NOINTERFACE;
    }

    IUIAutomationElement9_AddRef(iface);
    return S_OK;
}

static void free_uia_element(struct uia_element *element)
{
    int i;

    for (i = 0; i < element->cached_props_count; i++)
        VariantClear(&element->cached_props[i].prop_val);

#ifdef __LIBERNT__
    for (i = 0; i < element->cached_children_count; i++)
    {
        IUIAutomationElement *child = element->cached_children[i];

        if (element->cache_root)
            free_uia_element(impl_from_IUIAutomationElement9((IUIAutomationElement9 *)child));
        else
            IUIAutomationElement_Release(child);
    }
    free(element->cached_children);
    if (element->msaa_identity && !InterlockedDecrement(&element->msaa_identity->ref))
    {
        unregister_interface_in_git(element->msaa_identity->git_cookie);
        free(element->msaa_identity);
    }
#endif
    for (i = 0; i < element->cached_patterns_count; i++)
        if (element->cached_patterns[i].object)
            IUnknown_Release(element->cached_patterns[i].object);
    IUnknown_Release(element->marshal);
    free(element->cached_props);
    free(element->cached_patterns);
    UiaNodeRelease(element->node);
    UiaNodeRelease(element->cached_pattern_node);
    free(element);
}

static struct uia_element *uia_element_ref_owner(struct uia_element *element)
{
#ifdef __LIBERNT__
    if (element->cache_root)
        return element->cache_root;
#endif
    return element;
}

static ULONG WINAPI uia_element_AddRef(IUIAutomationElement9 *iface)
{
    struct uia_element *element = impl_from_IUIAutomationElement9(iface);
    ULONG ref = InterlockedIncrement(&uia_element_ref_owner(element)->ref);

    TRACE("%p, refcount %ld\n", element, ref);
    return ref;
}

static ULONG WINAPI uia_element_Release(IUIAutomationElement9 *iface)
{
    struct uia_element *element = impl_from_IUIAutomationElement9(iface);
    struct uia_element *owner = uia_element_ref_owner(element);
    ULONG ref = InterlockedDecrement(&owner->ref);

    TRACE("%p, refcount %ld\n", element, ref);
    if (!ref)
        free_uia_element(owner);

    return ref;
}

static HRESULT WINAPI uia_element_SetFocus(IUIAutomationElement9 *iface)
{
#ifdef __LIBERNT__
    struct uia_element *element = impl_from_IUIAutomationElement9(iface);
    HRESULT hr;

    TRACE("%p\n", iface);

    if (!element->node)
        return E_FAIL;
    hr = UiaSetFocus(element->node);
    return SUCCEEDED(hr) ? S_OK : hr;
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

#ifdef __LIBERNT__
static int __cdecl uia_cached_property_id_compare(const void *a, const void *b);
#endif

static HRESULT WINAPI uia_element_GetRuntimeId(IUIAutomationElement9 *iface, SAFEARRAY **runtime_id)
{
#ifdef __LIBERNT__
    struct uia_element *element = impl_from_IUIAutomationElement9(iface);
    const PROPERTYID property = UIA_RuntimeIdPropertyId;
    const struct uia_cache_property *cached;
    HRESULT hr;

    TRACE("%p, %p\n", iface, runtime_id);

    if (!runtime_id)
        return E_POINTER;

    *runtime_id = NULL;
    if (element->node)
    {
        hr = UiaGetRuntimeId(element->node, runtime_id);
        if (SUCCEEDED(hr) && !*runtime_id && element->msaa_identity)
        {
            *runtime_id = SafeArrayCreateVector(VT_I4, 0, 0);
            if (!*runtime_id)
                return E_OUTOFMEMORY;
        }
        return hr;
    }

    if (element->cache_only_msaa)
        return E_FAIL;

    if (!element->cached_props)
        return UIA_E_ELEMENTNOTAVAILABLE;

    cached = bsearch(&property, element->cached_props, element->cached_props_count,
            sizeof(*cached), uia_cached_property_id_compare);
    if (!cached || V_VT(&cached->prop_val) != (VT_I4 | VT_ARRAY) || !V_ARRAY(&cached->prop_val))
        return UIA_E_ELEMENTNOTAVAILABLE;

    return SafeArrayCopy(V_ARRAY(&cached->prop_val), runtime_id);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_FindFirst(IUIAutomationElement9 *iface, enum TreeScope scope,
        IUIAutomationCondition *condition, IUIAutomationElement **found)
{
    IUIAutomationCacheRequest *cache_req;
    HRESULT hr;

    TRACE("%p, %#x, %p, %p\n", iface, scope, condition, found);

    if (!found)
        return E_POINTER;

    *found = NULL;
    hr = create_uia_cache_request_iface(&cache_req);
    if (FAILED(hr))
        return hr;

    hr = IUIAutomationElement9_FindFirstBuildCache(iface, scope, condition, cache_req, found);
    IUIAutomationCacheRequest_Release(cache_req);

    return hr;
}

static HRESULT WINAPI uia_element_FindAll(IUIAutomationElement9 *iface, enum TreeScope scope,
        IUIAutomationCondition *condition, IUIAutomationElementArray **found)
{
    IUIAutomationCacheRequest *cache_req;
    HRESULT hr;

    TRACE("%p, %#x, %p, %p\n", iface, scope, condition, found);

    if (!found)
        return E_POINTER;

    *found = NULL;
    hr = create_uia_cache_request_iface(&cache_req);
    if (FAILED(hr))
        return hr;

    hr = IUIAutomationElement9_FindAllBuildCache(iface, scope, condition, cache_req, found);
    IUIAutomationCacheRequest_Release(cache_req);

    return hr;
}

static HRESULT set_find_params_struct(struct UiaFindParams *params, IUIAutomationCondition *cond, int scope,
        BOOL find_first, const struct uia_search_options *options)
{
    HRESULT hr;

    hr = get_uia_condition_struct_from_iface(cond, &params->pFindCondition);
    if (FAILED(hr))
        return hr;

    if (!options && (!scope || (scope & ~TreeScope_Subtree)))
        return E_INVALIDARG;

    params->FindFirst = find_first;

    if (scope & TreeScope_Element)
        params->ExcludeRoot = FALSE;
    else
        params->ExcludeRoot = TRUE;

    if (scope & TreeScope_Descendants)
        params->MaxDepth = -1;
    else if (scope & TreeScope_Children)
        params->MaxDepth = 1;
    else
        params->MaxDepth = 0;

    return S_OK;
}

static HRESULT find_first_with_cache(IUIAutomationElement9 *iface, enum TreeScope scope,
        IUIAutomationCondition *condition, IUIAutomationCacheRequest *cache_req,
        const struct uia_search_options *options, IUIAutomationElement **found)
{
    struct uia_element *element = impl_from_IUIAutomationElement9(iface);
    LONG lbound_offsets, lbound_tree_structs, elems_count, offset_idx;
    struct UiaFindParams find_params = { 0 };
    struct UiaCacheRequest *cache_req_struct;
    SAFEARRAY *sa, *tree_structs, *offsets;
    IUIAutomationElement *elem;
    BSTR tree_struct_str;
    HRESULT hr;

    TRACE("%p, %#x, %p, %p, %p\n", iface, scope, condition, cache_req, found);

    if (!found)
        return E_POINTER;

    *found = elem = NULL;
    hr = get_uia_cache_request_struct_from_iface(cache_req, &cache_req_struct);
    if (FAILED(hr))
        return hr;

    hr = set_find_params_struct(&find_params, condition, scope, TRUE, options);
    if (FAILED(hr))
        return hr;

    sa = offsets = tree_structs = NULL;
    hr = uia_find(element->node, &find_params, cache_req_struct, options, &sa, &offsets, &tree_structs);
    if (FAILED(hr) || !sa)
        goto exit;

    hr = get_safearray_bounds(tree_structs, &lbound_tree_structs, &elems_count);
    if (FAILED(hr))
        goto exit;

    hr = SafeArrayGetElement(tree_structs, &lbound_tree_structs, &tree_struct_str);
    if (FAILED(hr))
        goto exit;

    hr = get_safearray_bounds(offsets, &lbound_offsets, &elems_count);
    if (FAILED(hr))
        goto exit;

    hr = SafeArrayGetElement(offsets, &lbound_offsets, &offset_idx);
    if (FAILED(hr))
        goto exit;

    hr = create_uia_element_from_cache_req(&elem, element->from_cui8, cache_req_struct, offset_idx, sa, tree_struct_str);
    if (SUCCEEDED(hr))
        *found = elem;

exit:
    SafeArrayDestroy(tree_structs);
    SafeArrayDestroy(offsets);
    SafeArrayDestroy(sa);

    return hr;
}

static HRESULT WINAPI uia_element_FindFirstBuildCache(IUIAutomationElement9 *iface, enum TreeScope scope,
        IUIAutomationCondition *condition, IUIAutomationCacheRequest *cache_req, IUIAutomationElement **found)
{
    return find_first_with_cache(iface, scope, condition, cache_req, NULL, found);
}

static HRESULT find_all_with_cache(IUIAutomationElement9 *iface, enum TreeScope scope,
        IUIAutomationCondition *condition, IUIAutomationCacheRequest *cache_req,
        const struct uia_search_options *options, IUIAutomationElementArray **found)
{
    struct uia_element *element = impl_from_IUIAutomationElement9(iface);
    LONG lbound_offsets, lbound_tree_structs, elems_count;
    struct uia_element_array *element_array_data;
    struct UiaFindParams find_params = { 0 };
    struct UiaCacheRequest *cache_req_struct;
    SAFEARRAY *sa, *tree_structs, *offsets;
    IUIAutomationElementArray *array;
    HRESULT hr;
    int i;

    TRACE("%p, %#x, %p, %p, %p\n", iface, scope, condition, cache_req, found);

    if (!found)
        return E_POINTER;

    *found = array = NULL;
    hr = get_uia_cache_request_struct_from_iface(cache_req, &cache_req_struct);
    if (FAILED(hr))
        return hr;

    hr = set_find_params_struct(&find_params, condition, scope, FALSE, options);
    if (FAILED(hr))
        return hr;

    sa = offsets = tree_structs = NULL;
    hr = uia_find(element->node, &find_params, cache_req_struct, options, &sa, &offsets, &tree_structs);
#ifdef __LIBERNT__
    if (FAILED(hr))
        goto exit;

    if (!sa)
    {
        hr = create_uia_element_array_iface(found, 0);
        goto exit;
    }
#else
    if (FAILED(hr) || !sa)
        goto exit;
#endif

    hr = get_safearray_bounds(tree_structs, &lbound_tree_structs, &elems_count);
    if (FAILED(hr))
        goto exit;

    hr = get_safearray_bounds(offsets, &lbound_offsets, &elems_count);
    if (FAILED(hr))
        goto exit;

    hr = create_uia_element_array_iface(&array, elems_count);
    if (FAILED(hr))
        goto exit;

    element_array_data = impl_from_IUIAutomationElementArray(array);
    for (i = 0; i < elems_count; i++)
    {
        BSTR tree_struct_str;
        LONG offset_idx, idx;

        idx = lbound_offsets + i;
        hr = SafeArrayGetElement(offsets, &idx, &offset_idx);
        if (FAILED(hr))
            goto exit;

        idx = lbound_tree_structs + i;
        hr = SafeArrayGetElement(tree_structs, &idx, &tree_struct_str);
        if (FAILED(hr))
            goto exit;

        hr = create_uia_element_from_cache_req(&element_array_data->elements[i], element->from_cui8,
                cache_req_struct, offset_idx, sa, tree_struct_str);
        if (FAILED(hr))
            goto exit;
    }

    *found = array;

exit:
    if (FAILED(hr) && array)
        IUIAutomationElementArray_Release(array);

    SafeArrayDestroy(tree_structs);
    SafeArrayDestroy(offsets);
    SafeArrayDestroy(sa);

    return hr;
}

static HRESULT WINAPI uia_element_FindAllBuildCache(IUIAutomationElement9 *iface, enum TreeScope scope,
        IUIAutomationCondition *condition, IUIAutomationCacheRequest *cache_req, IUIAutomationElementArray **found)
{
    return find_all_with_cache(iface, scope, condition, cache_req, NULL, found);
}

static HRESULT WINAPI uia_element_BuildUpdatedCache(IUIAutomationElement9 *iface, IUIAutomationCacheRequest *cache_req,
        IUIAutomationElement **updated_elem)
{
    struct uia_element *element = impl_from_IUIAutomationElement9(iface);
    struct UiaCacheRequest *cache_req_struct;
    IUIAutomationElement *cache_elem;
    BSTR tree_struct;
    SAFEARRAY *sa;
    HRESULT hr;

    TRACE("%p, %p, %p\n", iface, cache_req, updated_elem);

    if (!updated_elem)
        return E_POINTER;

    *updated_elem = NULL;
    hr = get_uia_cache_request_struct_from_iface(cache_req, &cache_req_struct);
    if (FAILED(hr))
        return hr;

#ifdef __LIBERNT__
    /* An element built without a live reference cannot be updated. */
    if (!element->node)
        return E_FAIL;
#endif

    hr = uia_get_updated_cache(element->node, cache_req_struct, NormalizeState_None, NULL, &sa, &tree_struct);
    if (FAILED(hr))
        return hr;

    hr = create_uia_element_from_cache_req(&cache_elem, element->from_cui8, cache_req_struct, 0, sa, tree_struct);
    if (SUCCEEDED(hr))
    {
#ifdef __LIBERNT__
        struct uia_element *updated = impl_from_IUIAutomationElement9((IUIAutomationElement9 *)cache_elem);

        if (element->msaa_identity)
        {
            if (updated->node)
            {
                updated->msaa_identity = element->msaa_identity;
                InterlockedIncrement(&updated->msaa_identity->ref);
            }
            else
                updated->cache_only_msaa = TRUE;
        }
#endif
        *updated_elem = cache_elem;
    }

    SafeArrayDestroy(sa);
#ifdef __LIBERNT__
    return hr;
#else
    return S_OK;
#endif
}

static HRESULT WINAPI uia_element_GetCurrentPropertyValue(IUIAutomationElement9 *iface, PROPERTYID prop_id,
        VARIANT *ret_val)
{
#ifdef __LIBERNT__
    return IUIAutomationElement9_GetCurrentPropertyValueEx(iface, prop_id, FALSE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT create_uia_element(IUIAutomationElement **iface, BOOL from_cui8, HUIANODE node);
static HRESULT get_element_variant_from_node_variant(VARIANT *var, BOOL from_cui8, int prop_type)
{
    HUIANODE node;
    HRESULT hr;

    /* ReservedNotSupported interface, just return it. */
    if (V_VT(var) == VT_UNKNOWN)
        return S_OK;

    if (prop_type & UIAutomationType_Array)
    {
        struct uia_element_array *elem_arr_data;
        IUIAutomationElementArray *elem_arr;
        LONG idx, lbound, elems, i;

        hr = get_safearray_bounds(V_ARRAY(var), &lbound, &elems);
        if (FAILED(hr))
        {
            VariantClear(var);
            return hr;
        }

        hr = create_uia_element_array_iface(&elem_arr, elems);
        if (FAILED(hr))
        {
            VariantClear(var);
            return hr;
        }

        elem_arr_data = impl_from_IUIAutomationElementArray(elem_arr);
        for (i = 0; i < elems; i++)
        {
            idx = lbound + i;
            hr = SafeArrayGetElement(V_ARRAY(var), &idx, &node);
            if (FAILED(hr))
                break;

            hr = create_uia_element(&elem_arr_data->elements[i], from_cui8, node);
            if (FAILED(hr))
            {
                UiaNodeRelease(node);
                break;
            }
        }

        VariantClear(var);
        if (SUCCEEDED(hr))
        {
            V_VT(var) = VT_UNKNOWN;
            V_UNKNOWN(var) = (IUnknown *)elem_arr;
        }
        else
            IUIAutomationElementArray_Release(elem_arr);
    }
    else
    {
        IUIAutomationElement *out_elem;

        hr = UiaHUiaNodeFromVariant(var, &node);
        VariantClear(var);
        if (FAILED(hr))
            return hr;

        hr = create_uia_element(&out_elem, from_cui8, node);
        if (SUCCEEDED(hr))
        {
            V_VT(var) = VT_UNKNOWN;
            V_UNKNOWN(var) = (IUnknown *)out_elem;
        }
        else
            UiaNodeRelease(node);
    }

    return hr;
}

#ifdef __LIBERNT__
static HRESULT uia_apply_element_default(HRESULT status, const struct uia_prop_info *property,
        BOOL ignore_default, VARIANT *value)
{
    IUnknown *not_supported;
    VARIANT_BOOL bool_value;
    BSTR empty;

    if (FAILED(status) || ignore_default || V_VT(value) != VT_UNKNOWN)
        return status;

    UiaGetReservedNotSupportedValue(&not_supported);
    if (V_UNKNOWN(value) != not_supported)
        return status;

    if (property->prop_type == PROP_TYPE_PATTERN_AVAILABILITY)
    {
        VariantClear(value);
        variant_init_bool(value, FALSE);
        return status;
    }

    if (property->type == UIAutomationType_String)
    {
        empty = SysAllocString(L"");
        if (!empty)
            return E_OUTOFMEMORY;

        VariantClear(value);
        V_VT(value) = VT_BSTR;
        V_BSTR(value) = empty;
        return status;
    }

    switch (property->prop_id)
    {
    case UIA_ProcessIdPropertyId:
    case UIA_CulturePropertyId:
    case UIA_OrientationPropertyId:
    case UIA_NativeWindowHandlePropertyId:
    case UIA_LiveSettingPropertyId:
    case UIA_PositionInSetPropertyId:
    case UIA_SizeOfSetPropertyId:
    case UIA_LevelPropertyId:
    case UIA_LandmarkTypePropertyId:
    case UIA_GridRowCountPropertyId:
    case UIA_GridColumnCountPropertyId:
    case UIA_GridItemRowPropertyId:
    case UIA_GridItemColumnPropertyId:
    case UIA_MultipleViewCurrentViewPropertyId:
    case UIA_Selection2ItemCountPropertyId:
        VariantClear(value);
        variant_init_i4(value, 0);
        return status;

    case UIA_HeadingLevelPropertyId:
        VariantClear(value);
        variant_init_i4(value, HeadingLevel_None);
        return status;

    case UIA_AnnotationAnnotationTypeIdPropertyId:
        VariantClear(value);
        variant_init_i4(value, AnnotationType_Unknown);
        return status;

    case UIA_DockDockPositionPropertyId:
        VariantClear(value);
        variant_init_i4(value, DockPosition_None);
        return status;

    case UIA_ExpandCollapseExpandCollapseStatePropertyId:
        VariantClear(value);
        variant_init_i4(value, ExpandCollapseState_LeafNode);
        return status;

    case UIA_GridItemRowSpanPropertyId:
    case UIA_GridItemColumnSpanPropertyId:
        VariantClear(value);
        variant_init_i4(value, 1);
        return status;

    case UIA_TableRowOrColumnMajorPropertyId:
        VariantClear(value);
        variant_init_i4(value, RowOrColumnMajor_Indeterminate);
        return status;

    case UIA_RangeValueValuePropertyId:
    case UIA_RangeValueMaximumPropertyId:
    case UIA_RangeValueMinimumPropertyId:
    case UIA_RangeValueLargeChangePropertyId:
    case UIA_RangeValueSmallChangePropertyId:
        VariantClear(value);
        V_VT(value) = VT_R8;
        V_R8(value) = 0.0;
        return status;

    case UIA_TransformCanMovePropertyId:
    case UIA_TransformCanResizePropertyId:
    case UIA_TransformCanRotatePropertyId:
        bool_value = VARIANT_FALSE;
        break;

    case UIA_WindowCanMaximizePropertyId:
    case UIA_WindowCanMinimizePropertyId:
    case UIA_WindowIsModalPropertyId:
    case UIA_WindowIsTopmostPropertyId:
        bool_value = VARIANT_FALSE;
        break;

    case UIA_WindowWindowVisualStatePropertyId:
        VariantClear(value);
        variant_init_i4(value, WindowVisualState_Normal);
        return status;

    case UIA_WindowWindowInteractionStatePropertyId:
        VariantClear(value);
        variant_init_i4(value, WindowInteractionState_Running);
        return status;

    case UIA_RangeValueIsReadOnlyPropertyId:
        bool_value = VARIANT_TRUE;
        break;

    case UIA_LabeledByPropertyId:
    case UIA_GridItemContainingGridPropertyId:
    case UIA_AnnotationTargetPropertyId:
    case UIA_Selection2FirstSelectedItemPropertyId:
    case UIA_Selection2LastSelectedItemPropertyId:
    case UIA_Selection2CurrentSelectedItemPropertyId:
        VariantClear(value);
        V_VT(value) = VT_UNKNOWN;
        V_UNKNOWN(value) = NULL;
        return status;

    case UIA_AnnotationTypesPropertyId:
    case UIA_MultipleViewSupportedViewsPropertyId:
    {
        SAFEARRAY *array = SafeArrayCreateVector(VT_I4, 0, 0);

        if (!array)
            return E_OUTOFMEMORY;

        VariantClear(value);
        V_VT(value) = VT_I4 | VT_ARRAY;
        V_ARRAY(value) = array;
        return status;
    }

    case UIA_AnnotationObjectsPropertyId:
    case UIA_ControllerForPropertyId:
    case UIA_DescribedByPropertyId:
    case UIA_FlowsToPropertyId:
    case UIA_FlowsFromPropertyId:
    case UIA_SelectionSelectionPropertyId:
    case UIA_TableRowHeadersPropertyId:
    case UIA_TableColumnHeadersPropertyId:
    case UIA_TableItemRowHeaderItemsPropertyId:
    case UIA_TableItemColumnHeaderItemsPropertyId:
    {
        IUIAutomationElementArray *array;
        HRESULT hr;

        hr = create_uia_element_array_iface(&array, 0);
        if (FAILED(hr))
            return hr;

        VariantClear(value);
        V_VT(value) = VT_UNKNOWN;
        V_UNKNOWN(value) = (IUnknown *)array;
        return status;
    }

    case UIA_IsControlElementPropertyId:
    case UIA_IsContentElementPropertyId:
        bool_value = VARIANT_TRUE;
        break;

    case UIA_HasKeyboardFocusPropertyId:
    case UIA_IsKeyboardFocusablePropertyId:
    case UIA_IsEnabledPropertyId:
    case UIA_IsPasswordPropertyId:
    case UIA_IsOffscreenPropertyId:
    case UIA_IsRequiredForFormPropertyId:
    case UIA_IsDataValidForFormPropertyId:
    case UIA_OptimizeForVisualContentPropertyId:
    case UIA_IsPeripheralPropertyId:
    case UIA_IsDialogPropertyId:
    case UIA_SelectionCanSelectMultiplePropertyId:
    case UIA_SelectionIsSelectionRequiredPropertyId:
        bool_value = VARIANT_FALSE;
        break;

    default:
        return status;
    }

    VariantClear(value);
    V_VT(value) = VT_BOOL;
    V_BOOL(value) = bool_value;
    return status;
}
#endif

static HRESULT WINAPI uia_element_GetCurrentPropertyValueEx(IUIAutomationElement9 *iface, PROPERTYID prop_id,
        BOOL ignore_default, VARIANT *ret_val)
{
    const struct uia_prop_info *prop_info = uia_prop_info_from_id(prop_id);
    struct uia_element *element = impl_from_IUIAutomationElement9(iface);
    HRESULT hr;

    TRACE("%p, %d, %d, %p\n", iface, prop_id, ignore_default, ret_val);

    if (!ret_val)
        return E_POINTER;

    VariantInit(ret_val);
    if (!prop_info)
        return E_INVALIDARG;

#ifdef __LIBERNT__
    if (!element->node)
        return E_FAIL;
#else
    if (!ignore_default)
        FIXME("Default values currently unimplemented\n");
#endif

    hr = UiaGetPropertyValue(element->node, prop_id, ret_val);
#ifdef __LIBERNT__
    if (FAILED(hr) && prop_info->prop_type == PROP_TYPE_PATTERN_PROP &&
            (prop_info->pattern_id == UIA_ExpandCollapsePatternId || prop_info->pattern_id == UIA_RangeValuePatternId ||
            prop_info->pattern_id == UIA_GridPatternId || prop_info->pattern_id == UIA_GridItemPatternId ||
            prop_info->pattern_id == UIA_TablePatternId || prop_info->pattern_id == UIA_TableItemPatternId ||
            prop_info->pattern_id == UIA_MultipleViewPatternId || prop_info->pattern_id == UIA_DockPatternId ||
            prop_info->pattern_id == UIA_TransformPatternId || prop_info->pattern_id == UIA_WindowPatternId ||
            prop_info->pattern_id == UIA_AnnotationPatternId))
        VariantClear(ret_val);
    hr = uia_apply_element_default(hr, prop_info, ignore_default, ret_val);
#endif
    if (FAILED(hr))
        return hr;

    if ((prop_info->type == UIAutomationType_Element) || (prop_info->type == UIAutomationType_ElementArray))
        hr = get_element_variant_from_node_variant(ret_val, element->from_cui8, prop_info->type);

    return hr;
}

static HRESULT WINAPI uia_element_GetCachedPropertyValue(IUIAutomationElement9 *iface, PROPERTYID prop_id,
        VARIANT *ret_val)
{
#ifdef __LIBERNT__
    return IUIAutomationElement9_GetCachedPropertyValueEx(iface, prop_id, FALSE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static int __cdecl uia_cached_property_id_compare(const void *a, const void *b)
{
    const PROPERTYID *prop_id = a;
    const struct uia_cache_property *cache_prop = b;

    return ((*prop_id) > cache_prop->prop_id) - ((*prop_id) < cache_prop->prop_id);
}

static HRESULT WINAPI uia_element_GetCachedPropertyValueEx(IUIAutomationElement9 *iface, PROPERTYID prop_id,
        BOOL ignore_default, VARIANT *ret_val)
{
    const struct uia_prop_info *prop_info = uia_prop_info_from_id(prop_id);
    struct uia_element *element = impl_from_IUIAutomationElement9(iface);
    struct uia_cache_property *cache_prop;
    HRESULT hr;

    TRACE("%p, %d, %d, %p\n", iface, prop_id, ignore_default, ret_val);

    if (!ret_val)
        return E_POINTER;

    VariantInit(ret_val);
    if (!prop_info || !element->cached_props)
        return E_INVALIDARG;
#ifndef __LIBERNT__
    if (!ignore_default)
        FIXME("Default values currently unimplemented\n");
#endif

    if (!(cache_prop = bsearch(&prop_id, element->cached_props, element->cached_props_count, sizeof(*cache_prop),
            uia_cached_property_id_compare)))
        return E_INVALIDARG;

    hr = VariantCopy(ret_val, &cache_prop->prop_val);
#ifdef __LIBERNT__
    hr = uia_apply_element_default(hr, prop_info, ignore_default, ret_val);
#endif
    return hr;
}

#ifdef __LIBERNT__
static HRESULT uia_element_get_interface_property(IUIAutomationElement9 *iface, PROPERTYID prop_id, BOOL cached,
        REFIID iid, void **ret_val)
{
    VARIANT value;
    void *result = NULL;
    HRESULT hr;

    if (!ret_val)
        return E_POINTER;

    VariantInit(&value);
    if (cached)
        hr = IUIAutomationElement9_GetCachedPropertyValue(iface, prop_id, &value);
    else
        hr = IUIAutomationElement9_GetCurrentPropertyValue(iface, prop_id, &value);
    if (SUCCEEDED(hr))
    {
        if (V_VT(&value) != VT_UNKNOWN)
            hr = E_FAIL;
        else if (V_UNKNOWN(&value))
            hr = IUnknown_QueryInterface(V_UNKNOWN(&value), iid, &result);
        if (SUCCEEDED(hr))
            *ret_val = result;
    }
    VariantClear(&value);
    return hr;
}

static HRESULT uia_element_get_integer_array_property(IUIAutomationElement9 *iface, PROPERTYID prop_id,
        BOOL cached, SAFEARRAY **ret_val)
{
    VARIANT value;
    HRESULT hr;

    if (!ret_val)
        return E_POINTER;

    VariantInit(&value);
    if (cached)
        hr = IUIAutomationElement9_GetCachedPropertyValue(iface, prop_id, &value);
    else
        hr = IUIAutomationElement9_GetCurrentPropertyValue(iface, prop_id, &value);
    if (SUCCEEDED(hr))
    {
        if (V_VT(&value) == (VT_I4 | VT_ARRAY))
        {
            *ret_val = V_ARRAY(&value);
            V_VT(&value) = VT_EMPTY;
        }
        else
            hr = E_FAIL;
    }
    VariantClear(&value);
    return hr;
}

static HRESULT uia_element_get_string_property(IUIAutomationElement9 *iface, PROPERTYID prop_id, BOOL cached,
        BSTR *ret_val)
{
    VARIANT value;
    HRESULT hr;

    if (!ret_val)
        return E_POINTER;

    VariantInit(&value);
    if (cached)
        hr = uia_element_GetCachedPropertyValueEx(iface, prop_id, FALSE, &value);
    else
        hr = uia_element_GetCurrentPropertyValueEx(iface, prop_id, FALSE, &value);

    if (SUCCEEDED(hr) && V_VT(&value) == VT_BSTR)
    {
        *ret_val = V_BSTR(&value);
        return hr;
    }

    VariantClear(&value);
    return FAILED(hr) ? hr : E_UNEXPECTED;
}

static HRESULT uia_element_get_boolean_property(IUIAutomationElement9 *iface, PROPERTYID prop_id, BOOL cached,
        BOOL *ret_val)
{
    VARIANT value;
    HRESULT hr;

    if (!ret_val)
        return E_POINTER;

    VariantInit(&value);
    if (cached)
        hr = uia_element_GetCachedPropertyValueEx(iface, prop_id, FALSE, &value);
    else
        hr = uia_element_GetCurrentPropertyValueEx(iface, prop_id, FALSE, &value);

    if (SUCCEEDED(hr) && V_VT(&value) == VT_BOOL)
        *ret_val = V_BOOL(&value) == VARIANT_TRUE;
    else if (SUCCEEDED(hr))
        hr = E_UNEXPECTED;

    VariantClear(&value);
    return hr;
}

static HRESULT uia_element_get_integer_property(IUIAutomationElement9 *iface, PROPERTYID prop_id, BOOL cached,
        int *ret_val)
{
    VARIANT value;
    HRESULT hr;

    if (!ret_val)
        return E_POINTER;

    if (cached)
        hr = uia_element_GetCachedPropertyValueEx(iface, prop_id, FALSE, &value);
    else
        hr = uia_element_GetCurrentPropertyValueEx(iface, prop_id, FALSE, &value);

    if (SUCCEEDED(hr) && V_VT(&value) == VT_I4)
        *ret_val = V_I4(&value);
    else if (SUCCEEDED(hr))
        hr = E_UNEXPECTED;

    VariantClear(&value);
    return hr;
}
#endif

struct uia_invoke_pattern
{
    IUIAutomationInvokePattern IUIAutomationInvokePattern_iface;
    LONG ref;
    IInvokeProvider *provider;
};

static struct uia_invoke_pattern *impl_from_IUIAutomationInvokePattern(IUIAutomationInvokePattern *iface)
{
    return CONTAINING_RECORD(iface, struct uia_invoke_pattern, IUIAutomationInvokePattern_iface);
}

static HRESULT WINAPI uia_invoke_pattern_QueryInterface(IUIAutomationInvokePattern *iface, REFIID riid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(riid, &IID_IUnknown) && !IsEqualIID(riid, &IID_IUIAutomationInvokePattern))
        return E_NOINTERFACE;

    *out = iface;
    IUIAutomationInvokePattern_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI uia_invoke_pattern_AddRef(IUIAutomationInvokePattern *iface)
{
    struct uia_invoke_pattern *pattern = impl_from_IUIAutomationInvokePattern(iface);

    return InterlockedIncrement(&pattern->ref);
}

static ULONG WINAPI uia_invoke_pattern_Release(IUIAutomationInvokePattern *iface)
{
    struct uia_invoke_pattern *pattern = impl_from_IUIAutomationInvokePattern(iface);
    ULONG ref = InterlockedDecrement(&pattern->ref);

    if (!ref)
    {
        IInvokeProvider_Release(pattern->provider);
        free(pattern);
    }

    return ref;
}

static HRESULT WINAPI uia_invoke_pattern_Invoke(IUIAutomationInvokePattern *iface)
{
    struct uia_invoke_pattern *pattern = impl_from_IUIAutomationInvokePattern(iface);
    HRESULT hr = IInvokeProvider_Invoke(pattern->provider);

    return SUCCEEDED(hr) ? S_OK : hr;
}

static const IUIAutomationInvokePatternVtbl uia_invoke_pattern_vtbl =
{
    uia_invoke_pattern_QueryInterface,
    uia_invoke_pattern_AddRef,
    uia_invoke_pattern_Release,
    uia_invoke_pattern_Invoke,
};

static HRESULT create_uia_invoke_pattern(IUnknown *provider, IUnknown **out)
{
    struct uia_invoke_pattern *pattern;
    HRESULT hr;

    if (!(pattern = calloc(1, sizeof(*pattern))))
        return E_OUTOFMEMORY;

    hr = IUnknown_QueryInterface(provider, &IID_IInvokeProvider, (void **)&pattern->provider);
    if (FAILED(hr))
    {
        free(pattern);
        return hr;
    }

    pattern->IUIAutomationInvokePattern_iface.lpVtbl = &uia_invoke_pattern_vtbl;
    pattern->ref = 1;
    *out = (IUnknown *)pattern;
    return S_OK;
}

struct uia_toggle_pattern
{
    IUIAutomationTogglePattern IUIAutomationTogglePattern_iface;
    LONG ref;
    IToggleProvider *provider;
    IUIAutomationElement9 *element;
    BOOL cached_provider;
};

static struct uia_toggle_pattern *impl_from_IUIAutomationTogglePattern(IUIAutomationTogglePattern *iface)
{
    return CONTAINING_RECORD(iface, struct uia_toggle_pattern, IUIAutomationTogglePattern_iface);
}

static HRESULT WINAPI uia_toggle_pattern_QueryInterface(IUIAutomationTogglePattern *iface, REFIID riid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(riid, &IID_IUnknown) && !IsEqualIID(riid, &IID_IUIAutomationTogglePattern))
        return E_NOINTERFACE;

    *out = iface;
    IUIAutomationTogglePattern_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI uia_toggle_pattern_AddRef(IUIAutomationTogglePattern *iface)
{
    struct uia_toggle_pattern *pattern = impl_from_IUIAutomationTogglePattern(iface);

    return InterlockedIncrement(&pattern->ref);
}

static ULONG WINAPI uia_toggle_pattern_Release(IUIAutomationTogglePattern *iface)
{
    struct uia_toggle_pattern *pattern = impl_from_IUIAutomationTogglePattern(iface);
    ULONG ref = InterlockedDecrement(&pattern->ref);

    if (!ref)
    {
        IUIAutomationElement9_Release(pattern->element);
        IToggleProvider_Release(pattern->provider);
        free(pattern);
    }

    return ref;
}

static HRESULT WINAPI uia_toggle_pattern_Toggle(IUIAutomationTogglePattern *iface)
{
    struct uia_toggle_pattern *pattern = impl_from_IUIAutomationTogglePattern(iface);
    HRESULT hr = IToggleProvider_Toggle(pattern->provider);

    return SUCCEEDED(hr) ? S_OK : hr;
}

static HRESULT uia_cached_pattern_get_live_provider(IUIAutomationElement9 *iface, PATTERNID id, IUnknown **provider)
{
    const struct uia_pattern_info *info = uia_pattern_info_from_id(id);
    struct uia_element *element = impl_from_IUIAutomationElement9(iface);
    HUIANODE node = element->node ? element->node : element->cached_pattern_node;
    IUnknown *unknown = NULL;
    HRESULT hr;

    *provider = NULL;
    if (!info)
        return E_INVALIDARG;
    if (!node)
        return E_FAIL;

    hr = IWineUiaNode_get_pattern_provider((IWineUiaNode *)node, id, &unknown);
    if (FAILED(hr) || !unknown)
        return hr;

    hr = IUnknown_QueryInterface(unknown, info->pattern_iid, (void **)provider);
    IUnknown_Release(unknown);
    if (FAILED(hr))
        *provider = NULL;
    return hr;
}

static HRESULT WINAPI uia_toggle_pattern_get_CurrentToggleState(IUIAutomationTogglePattern *iface,
        enum ToggleState *out)
{
    struct uia_toggle_pattern *pattern = impl_from_IUIAutomationTogglePattern(iface);

    if (!out)
        return E_POINTER;

    if (pattern->cached_provider)
    {
        IUnknown *provider;

        if (SUCCEEDED(uia_cached_pattern_get_live_provider(pattern->element, UIA_TogglePatternId, &provider)) && provider)
            IToggleProvider_get_ToggleState((IToggleProvider *)provider, out);
        if (provider)
            IUnknown_Release(provider);
    }
    else
        IToggleProvider_get_ToggleState(pattern->provider, out);
    return S_OK;
}

static HRESULT WINAPI uia_toggle_pattern_get_CachedToggleState(IUIAutomationTogglePattern *iface,
        enum ToggleState *out)
{
    struct uia_toggle_pattern *pattern = impl_from_IUIAutomationTogglePattern(iface);
    VARIANT value;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    hr = IUIAutomationElement9_GetCachedPropertyValueEx(pattern->element, UIA_ToggleToggleStatePropertyId,
            TRUE, &value);
    if (SUCCEEDED(hr) && V_VT(&value) == VT_I4)
        *out = V_I4(&value);
    VariantClear(&value);
    return hr;
}

static const IUIAutomationTogglePatternVtbl uia_toggle_pattern_vtbl =
{
    uia_toggle_pattern_QueryInterface,
    uia_toggle_pattern_AddRef,
    uia_toggle_pattern_Release,
    uia_toggle_pattern_Toggle,
    uia_toggle_pattern_get_CurrentToggleState,
    uia_toggle_pattern_get_CachedToggleState,
};

static HRESULT create_uia_toggle_pattern(IUnknown *provider, IUIAutomationElement9 *element,
        BOOL cached_provider, IUnknown **out)
{
    struct uia_toggle_pattern *pattern;
    HRESULT hr;

    if (!(pattern = calloc(1, sizeof(*pattern))))
        return E_OUTOFMEMORY;

    hr = IUnknown_QueryInterface(provider, &IID_IToggleProvider, (void **)&pattern->provider);
    if (FAILED(hr))
    {
        free(pattern);
        return hr;
    }

    pattern->IUIAutomationTogglePattern_iface.lpVtbl = &uia_toggle_pattern_vtbl;
    pattern->ref = 1;
    pattern->element = element;
    pattern->cached_provider = cached_provider;
    IUIAutomationElement9_AddRef(element);
    *out = (IUnknown *)pattern;
    return S_OK;
}

struct uia_dock_pattern
{
    IUIAutomationDockPattern IUIAutomationDockPattern_iface;
    LONG ref;
    IDockProvider *provider;
    IUIAutomationElement9 *element;
    BOOL cached_provider;
};

static struct uia_dock_pattern *impl_from_IUIAutomationDockPattern(
        IUIAutomationDockPattern *iface)
{
    return CONTAINING_RECORD(iface, struct uia_dock_pattern, IUIAutomationDockPattern_iface);
}

static HRESULT WINAPI uia_dock_pattern_QueryInterface(IUIAutomationDockPattern *iface,
        REFIID riid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(riid, &IID_IUnknown) && !IsEqualIID(riid, &IID_IUIAutomationDockPattern))
        return E_NOINTERFACE;

    *out = iface;
    IUIAutomationDockPattern_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI uia_dock_pattern_AddRef(IUIAutomationDockPattern *iface)
{
    struct uia_dock_pattern *pattern = impl_from_IUIAutomationDockPattern(iface);

    return InterlockedIncrement(&pattern->ref);
}

static ULONG WINAPI uia_dock_pattern_Release(IUIAutomationDockPattern *iface)
{
    struct uia_dock_pattern *pattern = impl_from_IUIAutomationDockPattern(iface);
    ULONG ref = InterlockedDecrement(&pattern->ref);

    if (!ref)
    {
        IUIAutomationElement9_Release(pattern->element);
        IDockProvider_Release(pattern->provider);
        free(pattern);
    }
    return ref;
}

static HRESULT WINAPI uia_dock_pattern_SetDockPosition(IUIAutomationDockPattern *iface, enum DockPosition position)
{
    struct uia_dock_pattern *pattern = impl_from_IUIAutomationDockPattern(iface);
    HRESULT hr = IDockProvider_SetDockPosition(pattern->provider, position);

    return SUCCEEDED(hr) ? S_OK : hr;
}

static HRESULT WINAPI uia_dock_pattern_get_CurrentDockPosition(
        IUIAutomationDockPattern *iface, enum DockPosition *out)
{
    struct uia_dock_pattern *pattern = impl_from_IUIAutomationDockPattern(iface);
    enum DockPosition position = DockPosition_None;
    IUnknown *live_provider;
    HRESULT hr;

    if (!out)
        return E_POINTER;

    if (pattern->cached_provider)
    {
        hr = uia_cached_pattern_get_live_provider(pattern->element, UIA_DockPatternId, &live_provider);
        if (SUCCEEDED(hr) && live_provider)
            hr = IDockProvider_get_DockPosition((IDockProvider *)live_provider, &position);
        if (live_provider)
            IUnknown_Release(live_provider);
    }
    else
        hr = IDockProvider_get_DockPosition(pattern->provider, &position);

    if (uia_is_pattern_property_error(hr))
        return hr;
    *out = FAILED(hr) ? DockPosition_None : position;
    return S_OK;
}

static HRESULT WINAPI uia_dock_pattern_get_CachedDockPosition(
        IUIAutomationDockPattern *iface, enum DockPosition *out)
{
    struct uia_dock_pattern *pattern = impl_from_IUIAutomationDockPattern(iface);
    VARIANT value;
    HRESULT hr;

    if (!out)
        return E_POINTER;

    hr = IUIAutomationElement9_GetCachedPropertyValue(pattern->element, UIA_DockDockPositionPropertyId,
            &value);
    if (SUCCEEDED(hr) && V_VT(&value) == VT_I4)
        *out = V_I4(&value);
    VariantClear(&value);
    return hr;
}

static const IUIAutomationDockPatternVtbl uia_dock_pattern_vtbl =
{
    uia_dock_pattern_QueryInterface,
    uia_dock_pattern_AddRef,
    uia_dock_pattern_Release,
    uia_dock_pattern_SetDockPosition,
    uia_dock_pattern_get_CurrentDockPosition,
    uia_dock_pattern_get_CachedDockPosition,
};

static HRESULT create_uia_dock_pattern(IUnknown *provider, IUIAutomationElement9 *element,
        BOOL cached_provider, IUnknown **out)
{
    struct uia_dock_pattern *pattern;
    HRESULT hr;

    if (!(pattern = calloc(1, sizeof(*pattern))))
        return E_OUTOFMEMORY;

    hr = IUnknown_QueryInterface(provider, &IID_IDockProvider, (void **)&pattern->provider);
    if (FAILED(hr))
    {
        free(pattern);
        return hr;
    }

    pattern->IUIAutomationDockPattern_iface.lpVtbl = &uia_dock_pattern_vtbl;
    pattern->ref = 1;
    pattern->element = element;
    pattern->cached_provider = cached_provider;
    IUIAutomationElement9_AddRef(element);
    *out = (IUnknown *)pattern;
    return S_OK;
}

struct uia_transform_pattern
{
    IUIAutomationTransformPattern IUIAutomationTransformPattern_iface;
    LONG ref;
    ITransformProvider *provider;
    IUIAutomationElement9 *element;
    BOOL cached_provider;
};

static struct uia_transform_pattern *impl_from_IUIAutomationTransformPattern(IUIAutomationTransformPattern *iface)
{
    return CONTAINING_RECORD(iface, struct uia_transform_pattern, IUIAutomationTransformPattern_iface);
}

static HRESULT WINAPI uia_transform_pattern_QueryInterface(IUIAutomationTransformPattern *iface, REFIID riid,
        void **out)
{
    *out = NULL;
    if (!IsEqualIID(riid, &IID_IUnknown) && !IsEqualIID(riid, &IID_IUIAutomationTransformPattern))
        return E_NOINTERFACE;

    *out = iface;
    IUIAutomationTransformPattern_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI uia_transform_pattern_AddRef(IUIAutomationTransformPattern *iface)
{
    struct uia_transform_pattern *pattern = impl_from_IUIAutomationTransformPattern(iface);

    return InterlockedIncrement(&pattern->ref);
}

static ULONG WINAPI uia_transform_pattern_Release(IUIAutomationTransformPattern *iface)
{
    struct uia_transform_pattern *pattern = impl_from_IUIAutomationTransformPattern(iface);
    ULONG ref = InterlockedDecrement(&pattern->ref);

    if (!ref)
    {
        IUIAutomationElement9_Release(pattern->element);
        ITransformProvider_Release(pattern->provider);
        free(pattern);
    }
    return ref;
}

static HRESULT WINAPI uia_transform_pattern_Move(IUIAutomationTransformPattern *iface, double x, double y)
{
    struct uia_transform_pattern *pattern = impl_from_IUIAutomationTransformPattern(iface);
    HRESULT hr = ITransformProvider_Move(pattern->provider, x, y);

    return SUCCEEDED(hr) ? S_OK : hr;
}

static HRESULT WINAPI uia_transform_pattern_Resize(IUIAutomationTransformPattern *iface, double width, double height)
{
    struct uia_transform_pattern *pattern = impl_from_IUIAutomationTransformPattern(iface);
    HRESULT hr = ITransformProvider_Resize(pattern->provider, width, height);

    return SUCCEEDED(hr) ? S_OK : hr;
}

static HRESULT WINAPI uia_transform_pattern_Rotate(IUIAutomationTransformPattern *iface, double degrees)
{
    struct uia_transform_pattern *pattern = impl_from_IUIAutomationTransformPattern(iface);
    HRESULT hr = ITransformProvider_Rotate(pattern->provider, degrees);

    return SUCCEEDED(hr) ? S_OK : hr;
}

static HRESULT uia_transform_pattern_get_capability(IUIAutomationTransformPattern *iface, PROPERTYID id,
        BOOL cached, BOOL *out)
{
    struct uia_transform_pattern *pattern = impl_from_IUIAutomationTransformPattern(iface);
    IUnknown *live_provider;
    VARIANT value;
    HRESULT hr;

    if (!out)
        return E_POINTER;

    VariantInit(&value);
    if (cached)
        hr = IUIAutomationElement9_GetCachedPropertyValue(pattern->element, id, &value);
    else if (pattern->cached_provider)
    {
        hr = uia_cached_pattern_get_live_provider(pattern->element, UIA_TransformPatternId, &live_provider);
        if (SUCCEEDED(hr) && live_provider)
            hr = uia_get_transform_property((ITransformProvider *)live_provider, id, &value);
        if (live_provider)
            IUnknown_Release(live_provider);
    }
    else
        hr = uia_get_transform_property(pattern->provider, id, &value);

    if (!cached && !uia_is_pattern_property_error(hr))
        hr = S_OK;
    if (SUCCEEDED(hr))
        *out = V_VT(&value) == VT_BOOL && V_BOOL(&value) != VARIANT_FALSE;
    VariantClear(&value);
    return hr;
}

#define TRANSFORM_GETTER(name) \
    static HRESULT WINAPI uia_transform_pattern_get_Current##name(IUIAutomationTransformPattern *iface, BOOL *out) \
    { \
        return uia_transform_pattern_get_capability(iface, UIA_Transform##name##PropertyId, FALSE, out); \
    } \
    static HRESULT WINAPI uia_transform_pattern_get_Cached##name(IUIAutomationTransformPattern *iface, BOOL *out) \
    { \
        return uia_transform_pattern_get_capability(iface, UIA_Transform##name##PropertyId, TRUE, out); \
    }

TRANSFORM_GETTER(CanMove)
TRANSFORM_GETTER(CanResize)
TRANSFORM_GETTER(CanRotate)

#undef TRANSFORM_GETTER

static const IUIAutomationTransformPatternVtbl uia_transform_pattern_vtbl =
{
    uia_transform_pattern_QueryInterface,
    uia_transform_pattern_AddRef,
    uia_transform_pattern_Release,
    uia_transform_pattern_Move,
    uia_transform_pattern_Resize,
    uia_transform_pattern_Rotate,
    uia_transform_pattern_get_CurrentCanMove,
    uia_transform_pattern_get_CurrentCanResize,
    uia_transform_pattern_get_CurrentCanRotate,
    uia_transform_pattern_get_CachedCanMove,
    uia_transform_pattern_get_CachedCanResize,
    uia_transform_pattern_get_CachedCanRotate,
};

static HRESULT create_uia_transform_pattern(IUnknown *provider, IUIAutomationElement9 *element,
        BOOL cached_provider, IUnknown **out)
{
    struct uia_transform_pattern *pattern;
    HRESULT hr;

    if (!(pattern = calloc(1, sizeof(*pattern))))
        return E_OUTOFMEMORY;

    hr = IUnknown_QueryInterface(provider, &IID_ITransformProvider, (void **)&pattern->provider);
    if (FAILED(hr))
    {
        free(pattern);
        return hr;
    }

    pattern->IUIAutomationTransformPattern_iface.lpVtbl = &uia_transform_pattern_vtbl;
    pattern->ref = 1;
    pattern->element = element;
    pattern->cached_provider = cached_provider;
    IUIAutomationElement9_AddRef(element);
    *out = (IUnknown *)pattern;
    return S_OK;
}

struct uia_window_pattern
{
    IUIAutomationWindowPattern IUIAutomationWindowPattern_iface;
    LONG ref;
    IWindowProvider *provider;
    IUIAutomationElement9 *element;
    BOOL cached_provider;
};

static struct uia_window_pattern *impl_from_IUIAutomationWindowPattern(IUIAutomationWindowPattern *iface)
{
    return CONTAINING_RECORD(iface, struct uia_window_pattern, IUIAutomationWindowPattern_iface);
}

static HRESULT WINAPI uia_window_pattern_QueryInterface(IUIAutomationWindowPattern *iface, REFIID riid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(riid, &IID_IUnknown) && !IsEqualIID(riid, &IID_IUIAutomationWindowPattern))
        return E_NOINTERFACE;

    *out = iface;
    IUIAutomationWindowPattern_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI uia_window_pattern_AddRef(IUIAutomationWindowPattern *iface)
{
    struct uia_window_pattern *pattern = impl_from_IUIAutomationWindowPattern(iface);

    return InterlockedIncrement(&pattern->ref);
}

static ULONG WINAPI uia_window_pattern_Release(IUIAutomationWindowPattern *iface)
{
    struct uia_window_pattern *pattern = impl_from_IUIAutomationWindowPattern(iface);
    ULONG ref = InterlockedDecrement(&pattern->ref);

    if (!ref)
    {
        IUIAutomationElement9_Release(pattern->element);
        IWindowProvider_Release(pattern->provider);
        free(pattern);
    }
    return ref;
}

static HRESULT WINAPI uia_window_pattern_Close(IUIAutomationWindowPattern *iface)
{
    struct uia_window_pattern *pattern = impl_from_IUIAutomationWindowPattern(iface);
    HRESULT hr = IWindowProvider_Close(pattern->provider);

    return SUCCEEDED(hr) ? S_OK : hr;
}

static HRESULT WINAPI uia_window_pattern_WaitForInputIdle(IUIAutomationWindowPattern *iface, int milliseconds,
        BOOL *out)
{
    struct uia_window_pattern *pattern = impl_from_IUIAutomationWindowPattern(iface);
    HRESULT hr;

    if (!out)
        return E_POINTER;
    *out = FALSE;
    hr = IWindowProvider_WaitForInputIdle(pattern->provider, milliseconds, out);
    return SUCCEEDED(hr) ? S_OK : hr;
}

static HRESULT WINAPI uia_window_pattern_SetWindowVisualState(IUIAutomationWindowPattern *iface,
        enum WindowVisualState state)
{
    struct uia_window_pattern *pattern = impl_from_IUIAutomationWindowPattern(iface);
    HRESULT hr = IWindowProvider_SetVisualState(pattern->provider, state);

    return SUCCEEDED(hr) ? S_OK : hr;
}

static HRESULT uia_window_pattern_get_property(IUIAutomationWindowPattern *iface, PROPERTYID id, BOOL cached,
        VARIANT *value)
{
    struct uia_window_pattern *pattern = impl_from_IUIAutomationWindowPattern(iface);
    IUnknown *live_provider;
    HRESULT hr;

    VariantInit(value);
    if (cached)
        return IUIAutomationElement9_GetCachedPropertyValue(pattern->element, id, value);

    if (pattern->cached_provider)
    {
        hr = uia_cached_pattern_get_live_provider(pattern->element, UIA_WindowPatternId, &live_provider);
        if (SUCCEEDED(hr) && live_provider)
            hr = uia_get_window_property((IWindowProvider *)live_provider, id, value);
        if (live_provider)
            IUnknown_Release(live_provider);
    }
    else
        hr = uia_get_window_property(pattern->provider, id, value);

    return uia_is_pattern_property_error(hr) ? hr : S_OK;
}

#define WINDOW_GETTER(name, type, variant_type, variant_value, default_value) \
    static HRESULT uia_window_pattern_get_##name(IUIAutomationWindowPattern *iface, BOOL cached, type *out) \
    { \
        VARIANT value; \
        HRESULT hr; \
        if (!out) \
            return E_POINTER; \
        hr = uia_window_pattern_get_property(iface, UIA_Window##name##PropertyId, cached, &value); \
        if (SUCCEEDED(hr)) \
            *out = V_VT(&value) == variant_type ? variant_value(&value) : default_value; \
        VariantClear(&value); \
        return hr; \
    } \
    static HRESULT WINAPI uia_window_pattern_get_Current##name(IUIAutomationWindowPattern *iface, type *out) \
    { \
        return uia_window_pattern_get_##name(iface, FALSE, out); \
    } \
    static HRESULT WINAPI uia_window_pattern_get_Cached##name(IUIAutomationWindowPattern *iface, type *out) \
    { \
        return uia_window_pattern_get_##name(iface, TRUE, out); \
    }

static BOOL variant_as_bool(VARIANT *value)
{
    return V_BOOL(value) != VARIANT_FALSE;
}

WINDOW_GETTER(CanMaximize, BOOL, VT_BOOL, variant_as_bool, FALSE)
WINDOW_GETTER(CanMinimize, BOOL, VT_BOOL, variant_as_bool, FALSE)
WINDOW_GETTER(IsModal, BOOL, VT_BOOL, variant_as_bool, FALSE)
WINDOW_GETTER(IsTopmost, BOOL, VT_BOOL, variant_as_bool, FALSE)
WINDOW_GETTER(WindowVisualState, enum WindowVisualState, VT_I4, V_I4, WindowVisualState_Normal)
WINDOW_GETTER(WindowInteractionState, enum WindowInteractionState, VT_I4, V_I4, WindowInteractionState_Running)

#undef WINDOW_GETTER

static const IUIAutomationWindowPatternVtbl uia_window_pattern_vtbl =
{
    uia_window_pattern_QueryInterface,
    uia_window_pattern_AddRef,
    uia_window_pattern_Release,
    uia_window_pattern_Close,
    uia_window_pattern_WaitForInputIdle,
    uia_window_pattern_SetWindowVisualState,
    uia_window_pattern_get_CurrentCanMaximize,
    uia_window_pattern_get_CurrentCanMinimize,
    uia_window_pattern_get_CurrentIsModal,
    uia_window_pattern_get_CurrentIsTopmost,
    uia_window_pattern_get_CurrentWindowVisualState,
    uia_window_pattern_get_CurrentWindowInteractionState,
    uia_window_pattern_get_CachedCanMaximize,
    uia_window_pattern_get_CachedCanMinimize,
    uia_window_pattern_get_CachedIsModal,
    uia_window_pattern_get_CachedIsTopmost,
    uia_window_pattern_get_CachedWindowVisualState,
    uia_window_pattern_get_CachedWindowInteractionState,
};

static HRESULT create_uia_window_pattern(IUnknown *provider, IUIAutomationElement9 *element,
        BOOL cached_provider, IUnknown **out)
{
    struct uia_window_pattern *pattern;
    HRESULT hr;

    if (!(pattern = calloc(1, sizeof(*pattern))))
        return E_OUTOFMEMORY;

    hr = IUnknown_QueryInterface(provider, &IID_IWindowProvider, (void **)&pattern->provider);
    if (FAILED(hr))
    {
        free(pattern);
        return hr;
    }

    pattern->IUIAutomationWindowPattern_iface.lpVtbl = &uia_window_pattern_vtbl;
    pattern->ref = 1;
    pattern->element = element;
    pattern->cached_provider = cached_provider;
    IUIAutomationElement9_AddRef(element);
    *out = (IUnknown *)pattern;
    return S_OK;
}

struct uia_expand_collapse_pattern
{
    IUIAutomationExpandCollapsePattern IUIAutomationExpandCollapsePattern_iface;
    LONG ref;
    IExpandCollapseProvider *provider;
    IUIAutomationElement9 *element;
    BOOL cached_provider;
};

static struct uia_expand_collapse_pattern *impl_from_IUIAutomationExpandCollapsePattern(
        IUIAutomationExpandCollapsePattern *iface)
{
    return CONTAINING_RECORD(iface, struct uia_expand_collapse_pattern, IUIAutomationExpandCollapsePattern_iface);
}

static HRESULT WINAPI uia_expand_collapse_pattern_QueryInterface(IUIAutomationExpandCollapsePattern *iface,
        REFIID riid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(riid, &IID_IUnknown) && !IsEqualIID(riid, &IID_IUIAutomationExpandCollapsePattern))
        return E_NOINTERFACE;

    *out = iface;
    IUIAutomationExpandCollapsePattern_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI uia_expand_collapse_pattern_AddRef(IUIAutomationExpandCollapsePattern *iface)
{
    struct uia_expand_collapse_pattern *pattern = impl_from_IUIAutomationExpandCollapsePattern(iface);

    return InterlockedIncrement(&pattern->ref);
}

static ULONG WINAPI uia_expand_collapse_pattern_Release(IUIAutomationExpandCollapsePattern *iface)
{
    struct uia_expand_collapse_pattern *pattern = impl_from_IUIAutomationExpandCollapsePattern(iface);
    ULONG ref = InterlockedDecrement(&pattern->ref);

    if (!ref)
    {
        IUIAutomationElement9_Release(pattern->element);
        IExpandCollapseProvider_Release(pattern->provider);
        free(pattern);
    }
    return ref;
}

static HRESULT WINAPI uia_expand_collapse_pattern_Expand(IUIAutomationExpandCollapsePattern *iface)
{
    struct uia_expand_collapse_pattern *pattern = impl_from_IUIAutomationExpandCollapsePattern(iface);
    HRESULT hr = IExpandCollapseProvider_Expand(pattern->provider);

    return SUCCEEDED(hr) ? S_OK : hr;
}

static HRESULT WINAPI uia_expand_collapse_pattern_Collapse(IUIAutomationExpandCollapsePattern *iface)
{
    struct uia_expand_collapse_pattern *pattern = impl_from_IUIAutomationExpandCollapsePattern(iface);
    HRESULT hr = IExpandCollapseProvider_Collapse(pattern->provider);

    return SUCCEEDED(hr) ? S_OK : hr;
}

static HRESULT WINAPI uia_expand_collapse_pattern_get_CurrentExpandCollapseState(
        IUIAutomationExpandCollapsePattern *iface, enum ExpandCollapseState *out)
{
    struct uia_expand_collapse_pattern *pattern = impl_from_IUIAutomationExpandCollapsePattern(iface);
    enum ExpandCollapseState state = ExpandCollapseState_LeafNode;
    IUnknown *live_provider;
    HRESULT hr;

    if (!out)
        return E_POINTER;

    if (pattern->cached_provider)
    {
        hr = uia_cached_pattern_get_live_provider(pattern->element, UIA_ExpandCollapsePatternId, &live_provider);
        if (SUCCEEDED(hr) && live_provider)
            hr = IExpandCollapseProvider_get_ExpandCollapseState((IExpandCollapseProvider *)live_provider, &state);
        if (live_provider)
            IUnknown_Release(live_provider);
    }
    else
        hr = IExpandCollapseProvider_get_ExpandCollapseState(pattern->provider, &state);

    if (uia_is_pattern_property_error(hr))
        return hr;
    *out = FAILED(hr) ? ExpandCollapseState_LeafNode : state;
    return S_OK;
}

static HRESULT WINAPI uia_expand_collapse_pattern_get_CachedExpandCollapseState(
        IUIAutomationExpandCollapsePattern *iface, enum ExpandCollapseState *out)
{
    struct uia_expand_collapse_pattern *pattern = impl_from_IUIAutomationExpandCollapsePattern(iface);
    VARIANT value;
    HRESULT hr;

    if (!out)
        return E_POINTER;

    hr = IUIAutomationElement9_GetCachedPropertyValue(pattern->element, UIA_ExpandCollapseExpandCollapseStatePropertyId,
            &value);
    if (SUCCEEDED(hr) && V_VT(&value) == VT_I4)
        *out = V_I4(&value);
    VariantClear(&value);
    return hr;
}

static const IUIAutomationExpandCollapsePatternVtbl uia_expand_collapse_pattern_vtbl =
{
    uia_expand_collapse_pattern_QueryInterface,
    uia_expand_collapse_pattern_AddRef,
    uia_expand_collapse_pattern_Release,
    uia_expand_collapse_pattern_Expand,
    uia_expand_collapse_pattern_Collapse,
    uia_expand_collapse_pattern_get_CurrentExpandCollapseState,
    uia_expand_collapse_pattern_get_CachedExpandCollapseState,
};

static HRESULT create_uia_expand_collapse_pattern(IUnknown *provider, IUIAutomationElement9 *element,
        BOOL cached_provider, IUnknown **out)
{
    struct uia_expand_collapse_pattern *pattern;
    HRESULT hr;

    if (!(pattern = calloc(1, sizeof(*pattern))))
        return E_OUTOFMEMORY;

    hr = IUnknown_QueryInterface(provider, &IID_IExpandCollapseProvider, (void **)&pattern->provider);
    if (FAILED(hr))
    {
        free(pattern);
        return hr;
    }

    pattern->IUIAutomationExpandCollapsePattern_iface.lpVtbl = &uia_expand_collapse_pattern_vtbl;
    pattern->ref = 1;
    pattern->element = element;
    pattern->cached_provider = cached_provider;
    IUIAutomationElement9_AddRef(element);
    *out = (IUnknown *)pattern;
    return S_OK;
}

struct uia_value_pattern
{
    IUIAutomationValuePattern IUIAutomationValuePattern_iface;
    LONG ref;
    IValueProvider *provider;
    IUIAutomationElement9 *element;
    BOOL cached_provider;
};

static struct uia_value_pattern *impl_from_IUIAutomationValuePattern(IUIAutomationValuePattern *iface)
{
    return CONTAINING_RECORD(iface, struct uia_value_pattern, IUIAutomationValuePattern_iface);
}

static HRESULT WINAPI uia_value_pattern_QueryInterface(IUIAutomationValuePattern *iface, REFIID riid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(riid, &IID_IUnknown) && !IsEqualIID(riid, &IID_IUIAutomationValuePattern))
        return E_NOINTERFACE;

    *out = iface;
    IUIAutomationValuePattern_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI uia_value_pattern_AddRef(IUIAutomationValuePattern *iface)
{
    struct uia_value_pattern *pattern = impl_from_IUIAutomationValuePattern(iface);

    return InterlockedIncrement(&pattern->ref);
}

static ULONG WINAPI uia_value_pattern_Release(IUIAutomationValuePattern *iface)
{
    struct uia_value_pattern *pattern = impl_from_IUIAutomationValuePattern(iface);
    ULONG ref = InterlockedDecrement(&pattern->ref);

    if (!ref)
    {
        IUIAutomationElement9_Release(pattern->element);
        IValueProvider_Release(pattern->provider);
        free(pattern);
    }
    return ref;
}

static HRESULT uia_value_pattern_get_property(IUIAutomationValuePattern *iface, PROPERTYID id,
        BOOL cached, VARIANT *value)
{
    struct uia_value_pattern *pattern = impl_from_IUIAutomationValuePattern(iface);
    struct uia_element *element = impl_from_IUIAutomationElement9(pattern->element);
    HUIANODE node = element->node ? element->node : element->cached_pattern_node;

    if (cached)
        return IUIAutomationElement9_GetCachedPropertyValue(pattern->element, id, value);
    if (!node)
        return E_FAIL;

    return UiaGetPropertyValue(node, id, value);
}

static HRESULT uia_value_pattern_get_bstr_property(IUIAutomationValuePattern *iface, BOOL cached, BSTR *out)
{
    BOOL has_bstr;
    VARIANT value;
    HRESULT hr;

    VariantInit(&value);
    if (!out)
        return E_POINTER;

    *out = NULL;
    hr = uia_value_pattern_get_property(iface, UIA_ValueValuePropertyId, cached, &value);
    has_bstr = SUCCEEDED(hr) && V_VT(&value) == VT_BSTR;
    if (has_bstr)
    {
        *out = V_BSTR(&value);
        V_VT(&value) = VT_EMPTY;
    }
    VariantClear(&value);
    if (SUCCEEDED(hr) && !*out && !has_bstr)
    {
        *out = SysAllocString(L"");
        if (!*out)
            return E_OUTOFMEMORY;
    }
    return hr;
}

static HRESULT uia_value_pattern_get_read_only(IUIAutomationValuePattern *iface, BOOL cached, BOOL *out)
{
    VARIANT value;
    HRESULT hr;

    VariantInit(&value);
    if (!out)
        return E_POINTER;

    *out = TRUE;
    hr = uia_value_pattern_get_property(iface, UIA_ValueIsReadOnlyPropertyId, cached, &value);
    if (SUCCEEDED(hr) && V_VT(&value) == VT_BOOL)
        *out = V_BOOL(&value) == VARIANT_TRUE;
    VariantClear(&value);
    return hr;
}

static HRESULT WINAPI uia_value_pattern_SetValue(IUIAutomationValuePattern *iface, BSTR val)
{
    struct uia_value_pattern *pattern = impl_from_IUIAutomationValuePattern(iface);
    BOOL read_only;
    HRESULT hr;

    TRACE("%p, %s\n", iface, debugstr_w(val));

    hr = uia_value_pattern_get_read_only(iface, FALSE, &read_only);
    if (FAILED(hr))
        return hr;
    if (read_only)
        return UIA_E_INVALIDOPERATION;

    hr = IValueProvider_SetValue(pattern->provider, val);
    return SUCCEEDED(hr) ? S_OK : hr;
}

static HRESULT WINAPI uia_value_pattern_get_CurrentValue(IUIAutomationValuePattern *iface, BSTR *out)
{
    return uia_value_pattern_get_bstr_property(iface, FALSE, out);
}

static HRESULT WINAPI uia_value_pattern_get_CurrentIsReadOnly(IUIAutomationValuePattern *iface, BOOL *out)
{
    return uia_value_pattern_get_read_only(iface, FALSE, out);
}

static HRESULT WINAPI uia_value_pattern_get_CachedValue(IUIAutomationValuePattern *iface, BSTR *out)
{
    return uia_value_pattern_get_bstr_property(iface, TRUE, out);
}

static HRESULT WINAPI uia_value_pattern_get_CachedIsReadOnly(IUIAutomationValuePattern *iface, BOOL *out)
{
    return uia_value_pattern_get_read_only(iface, TRUE, out);
}

static const IUIAutomationValuePatternVtbl uia_value_pattern_vtbl =
{
    uia_value_pattern_QueryInterface,
    uia_value_pattern_AddRef,
    uia_value_pattern_Release,
    uia_value_pattern_SetValue,
    uia_value_pattern_get_CurrentValue,
    uia_value_pattern_get_CurrentIsReadOnly,
    uia_value_pattern_get_CachedValue,
    uia_value_pattern_get_CachedIsReadOnly,
};

static HRESULT create_uia_value_pattern(IUnknown *provider, IUIAutomationElement9 *element,
        BOOL cached_provider, IUnknown **out)
{
    struct uia_value_pattern *pattern;
    HRESULT hr;

    if (!(pattern = calloc(1, sizeof(*pattern))))
        return E_OUTOFMEMORY;

    hr = IUnknown_QueryInterface(provider, &IID_IValueProvider, (void **)&pattern->provider);
    if (FAILED(hr))
    {
        free(pattern);
        return hr;
    }

    pattern->IUIAutomationValuePattern_iface.lpVtbl = &uia_value_pattern_vtbl;
    pattern->ref = 1;
    pattern->element = element;
    pattern->cached_provider = cached_provider;
    IUIAutomationElement9_AddRef(element);
    *out = (IUnknown *)pattern;
    return S_OK;
}

struct uia_range_value_pattern
{
    IUIAutomationRangeValuePattern IUIAutomationRangeValuePattern_iface;
    LONG ref;
    IRangeValueProvider *provider;
    IUIAutomationElement9 *element;
    BOOL cached_provider;
};

static struct uia_range_value_pattern *impl_from_IUIAutomationRangeValuePattern(IUIAutomationRangeValuePattern *iface)
{
    return CONTAINING_RECORD(iface, struct uia_range_value_pattern, IUIAutomationRangeValuePattern_iface);
}

static HRESULT WINAPI uia_range_value_pattern_QueryInterface(IUIAutomationRangeValuePattern *iface,
        REFIID riid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(riid, &IID_IUnknown) && !IsEqualIID(riid, &IID_IUIAutomationRangeValuePattern))
        return E_NOINTERFACE;

    *out = iface;
    IUIAutomationRangeValuePattern_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI uia_range_value_pattern_AddRef(IUIAutomationRangeValuePattern *iface)
{
    struct uia_range_value_pattern *pattern = impl_from_IUIAutomationRangeValuePattern(iface);

    return InterlockedIncrement(&pattern->ref);
}

static ULONG WINAPI uia_range_value_pattern_Release(IUIAutomationRangeValuePattern *iface)
{
    struct uia_range_value_pattern *pattern = impl_from_IUIAutomationRangeValuePattern(iface);
    ULONG ref = InterlockedDecrement(&pattern->ref);

    if (!ref)
    {
        IUIAutomationElement9_Release(pattern->element);
        IRangeValueProvider_Release(pattern->provider);
        free(pattern);
    }
    return ref;
}

static HRESULT uia_range_value_pattern_get_property(IUIAutomationRangeValuePattern *iface, PROPERTYID id,
        BOOL cached, VARIANT *value)
{
    struct uia_range_value_pattern *pattern = impl_from_IUIAutomationRangeValuePattern(iface);
    IUnknown *live_provider;
    HRESULT hr;

    if (cached)
        return IUIAutomationElement9_GetCachedPropertyValue(pattern->element, id, value);

    VariantInit(value);
    if (pattern->cached_provider)
    {
        hr = uia_cached_pattern_get_live_provider(pattern->element, UIA_RangeValuePatternId, &live_provider);
        if (SUCCEEDED(hr) && live_provider)
            hr = uia_get_range_value_property((IRangeValueProvider *)live_provider, id, value);
        if (live_provider)
            IUnknown_Release(live_provider);
    }
    else
        hr = uia_get_range_value_property(pattern->provider, id, value);

    return uia_is_pattern_property_error(hr) ? hr : S_OK;
}

#define RANGE_VALUE_GETTER(name, type, variant_type, variant_value, default_value) \
    static HRESULT WINAPI uia_range_value_pattern_get_Current##name(IUIAutomationRangeValuePattern *iface, type *out) \
    { \
        VARIANT value; \
        HRESULT hr; \
        if (!out) \
            return E_POINTER; \
        hr = uia_range_value_pattern_get_property(iface, UIA_RangeValue##name##PropertyId, FALSE, &value); \
        if (SUCCEEDED(hr)) \
            *out = V_VT(&value) == variant_type ? variant_value(&value) : default_value; \
        VariantClear(&value); \
        return hr; \
    } \
    static HRESULT WINAPI uia_range_value_pattern_get_Cached##name(IUIAutomationRangeValuePattern *iface, type *out) \
    { \
        VARIANT value; \
        HRESULT hr; \
        if (!out) \
            return E_POINTER; \
        hr = uia_range_value_pattern_get_property(iface, UIA_RangeValue##name##PropertyId, TRUE, &value); \
        if (SUCCEEDED(hr)) \
            *out = V_VT(&value) == variant_type ? variant_value(&value) : default_value; \
        VariantClear(&value); \
        return hr; \
    }

RANGE_VALUE_GETTER(Value, double, VT_R8, V_R8, 0.0)
RANGE_VALUE_GETTER(IsReadOnly, BOOL, VT_BOOL, variant_as_bool, TRUE)
RANGE_VALUE_GETTER(Maximum, double, VT_R8, V_R8, 0.0)
RANGE_VALUE_GETTER(Minimum, double, VT_R8, V_R8, 0.0)
RANGE_VALUE_GETTER(LargeChange, double, VT_R8, V_R8, 0.0)
RANGE_VALUE_GETTER(SmallChange, double, VT_R8, V_R8, 0.0)

#undef RANGE_VALUE_GETTER

static HRESULT WINAPI uia_range_value_pattern_SetValue(IUIAutomationRangeValuePattern *iface, double value)
{
    struct uia_range_value_pattern *pattern = impl_from_IUIAutomationRangeValuePattern(iface);
    BOOL read_only;
    HRESULT hr;

    hr = uia_range_value_pattern_get_CurrentIsReadOnly(iface, &read_only);
    if (FAILED(hr))
        return hr;
    if (read_only)
        return UIA_E_INVALIDOPERATION;
    hr = IRangeValueProvider_SetValue(pattern->provider, value);
    return SUCCEEDED(hr) ? S_OK : hr;
}

static const IUIAutomationRangeValuePatternVtbl uia_range_value_pattern_vtbl =
{
    uia_range_value_pattern_QueryInterface,
    uia_range_value_pattern_AddRef,
    uia_range_value_pattern_Release,
    uia_range_value_pattern_SetValue,
    uia_range_value_pattern_get_CurrentValue,
    uia_range_value_pattern_get_CurrentIsReadOnly,
    uia_range_value_pattern_get_CurrentMaximum,
    uia_range_value_pattern_get_CurrentMinimum,
    uia_range_value_pattern_get_CurrentLargeChange,
    uia_range_value_pattern_get_CurrentSmallChange,
    uia_range_value_pattern_get_CachedValue,
    uia_range_value_pattern_get_CachedIsReadOnly,
    uia_range_value_pattern_get_CachedMaximum,
    uia_range_value_pattern_get_CachedMinimum,
    uia_range_value_pattern_get_CachedLargeChange,
    uia_range_value_pattern_get_CachedSmallChange,
};

static HRESULT create_uia_range_value_pattern(IUnknown *provider, IUIAutomationElement9 *element,
        BOOL cached_provider, IUnknown **out)
{
    struct uia_range_value_pattern *pattern;
    HRESULT hr;

    if (!(pattern = calloc(1, sizeof(*pattern))))
        return E_OUTOFMEMORY;

    hr = IUnknown_QueryInterface(provider, &IID_IRangeValueProvider, (void **)&pattern->provider);
    if (FAILED(hr))
    {
        free(pattern);
        return hr;
    }

    pattern->IUIAutomationRangeValuePattern_iface.lpVtbl = &uia_range_value_pattern_vtbl;
    pattern->ref = 1;
    pattern->element = element;
    pattern->cached_provider = cached_provider;
    IUIAutomationElement9_AddRef(element);
    *out = (IUnknown *)pattern;
    return S_OK;
}

struct uia_scroll_pattern
{
    IUIAutomationScrollPattern IUIAutomationScrollPattern_iface;
    LONG ref;
    IScrollProvider *provider;
    IUIAutomationElement9 *element;
    BOOL cached_provider;
};

static struct uia_scroll_pattern *impl_from_IUIAutomationScrollPattern(IUIAutomationScrollPattern *iface)
{
    return CONTAINING_RECORD(iface, struct uia_scroll_pattern, IUIAutomationScrollPattern_iface);
}

static HRESULT WINAPI uia_scroll_pattern_QueryInterface(IUIAutomationScrollPattern *iface, REFIID riid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(riid, &IID_IUnknown) && !IsEqualIID(riid, &IID_IUIAutomationScrollPattern))
        return E_NOINTERFACE;

    *out = iface;
    IUIAutomationScrollPattern_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI uia_scroll_pattern_AddRef(IUIAutomationScrollPattern *iface)
{
    struct uia_scroll_pattern *pattern = impl_from_IUIAutomationScrollPattern(iface);

    return InterlockedIncrement(&pattern->ref);
}

static ULONG WINAPI uia_scroll_pattern_Release(IUIAutomationScrollPattern *iface)
{
    struct uia_scroll_pattern *pattern = impl_from_IUIAutomationScrollPattern(iface);
    ULONG ref = InterlockedDecrement(&pattern->ref);

    if (!ref)
    {
        IUIAutomationElement9_Release(pattern->element);
        IScrollProvider_Release(pattern->provider);
        free(pattern);
    }
    return ref;
}

static HRESULT uia_scroll_pattern_get_property(IUIAutomationScrollPattern *iface, PROPERTYID id,
        BOOL cached, VARIANT *value)
{
    struct uia_scroll_pattern *pattern = impl_from_IUIAutomationScrollPattern(iface);
    IUnknown *live_provider;
    HRESULT hr;

    if (cached)
        return IUIAutomationElement9_GetCachedPropertyValue(pattern->element, id, value);

    VariantInit(value);
    if (pattern->cached_provider)
    {
        hr = uia_cached_pattern_get_live_provider(pattern->element, UIA_ScrollPatternId, &live_provider);
        if (SUCCEEDED(hr) && live_provider)
            hr = uia_get_scroll_property((IScrollProvider *)live_provider, id, value);
        if (live_provider)
            IUnknown_Release(live_provider);
    }
    else
        hr = uia_get_scroll_property(pattern->provider, id, value);

    return uia_is_pattern_property_error(hr) ? hr : S_OK;
}

#define SCROLL_GETTER(name, type, variant_type, variant_value, default_value) \
    static HRESULT WINAPI uia_scroll_pattern_get_Current##name(IUIAutomationScrollPattern *iface, type *out) \
    { \
        VARIANT value; \
        HRESULT hr; \
        if (!out) \
            return E_POINTER; \
        hr = uia_scroll_pattern_get_property(iface, UIA_Scroll##name##PropertyId, FALSE, &value); \
        if (SUCCEEDED(hr)) \
            *out = V_VT(&value) == variant_type ? variant_value(&value) : default_value; \
        VariantClear(&value); \
        return hr; \
    } \
    static HRESULT WINAPI uia_scroll_pattern_get_Cached##name(IUIAutomationScrollPattern *iface, type *out) \
    { \
        VARIANT value; \
        HRESULT hr; \
        if (!out) \
            return E_POINTER; \
        hr = uia_scroll_pattern_get_property(iface, UIA_Scroll##name##PropertyId, TRUE, &value); \
        if (SUCCEEDED(hr)) \
            *out = V_VT(&value) == variant_type ? variant_value(&value) : default_value; \
        VariantClear(&value); \
        return hr; \
    }

SCROLL_GETTER(HorizontalScrollPercent, double, VT_R8, V_R8, 0.0)
SCROLL_GETTER(VerticalScrollPercent, double, VT_R8, V_R8, 0.0)
SCROLL_GETTER(HorizontalViewSize, double, VT_R8, V_R8, 0.0)
SCROLL_GETTER(VerticalViewSize, double, VT_R8, V_R8, 0.0)
SCROLL_GETTER(HorizontallyScrollable, BOOL, VT_BOOL, variant_as_bool, FALSE)
SCROLL_GETTER(VerticallyScrollable, BOOL, VT_BOOL, variant_as_bool, FALSE)

#undef SCROLL_GETTER

static HRESULT WINAPI uia_scroll_pattern_Scroll(IUIAutomationScrollPattern *iface,
        enum ScrollAmount horizontal_amount, enum ScrollAmount vertical_amount)
{
    struct uia_scroll_pattern *pattern = impl_from_IUIAutomationScrollPattern(iface);
    HRESULT hr = IScrollProvider_Scroll(pattern->provider, horizontal_amount, vertical_amount);

    return SUCCEEDED(hr) ? S_OK : hr;
}

static HRESULT WINAPI uia_scroll_pattern_SetScrollPercent(IUIAutomationScrollPattern *iface,
        double horizontal_percent, double vertical_percent)
{
    struct uia_scroll_pattern *pattern = impl_from_IUIAutomationScrollPattern(iface);
    HRESULT hr = IScrollProvider_SetScrollPercent(pattern->provider, horizontal_percent, vertical_percent);

    return SUCCEEDED(hr) ? S_OK : hr;
}

static const IUIAutomationScrollPatternVtbl uia_scroll_pattern_vtbl =
{
    uia_scroll_pattern_QueryInterface,
    uia_scroll_pattern_AddRef,
    uia_scroll_pattern_Release,
    uia_scroll_pattern_Scroll,
    uia_scroll_pattern_SetScrollPercent,
    uia_scroll_pattern_get_CurrentHorizontalScrollPercent,
    uia_scroll_pattern_get_CurrentVerticalScrollPercent,
    uia_scroll_pattern_get_CurrentHorizontalViewSize,
    uia_scroll_pattern_get_CurrentVerticalViewSize,
    uia_scroll_pattern_get_CurrentHorizontallyScrollable,
    uia_scroll_pattern_get_CurrentVerticallyScrollable,
    uia_scroll_pattern_get_CachedHorizontalScrollPercent,
    uia_scroll_pattern_get_CachedVerticalScrollPercent,
    uia_scroll_pattern_get_CachedHorizontalViewSize,
    uia_scroll_pattern_get_CachedVerticalViewSize,
    uia_scroll_pattern_get_CachedHorizontallyScrollable,
    uia_scroll_pattern_get_CachedVerticallyScrollable,
};

static HRESULT create_uia_scroll_pattern(IUnknown *provider, IUIAutomationElement9 *element,
        BOOL cached_provider, IUnknown **out)
{
    struct uia_scroll_pattern *pattern;
    HRESULT hr;

    if (!(pattern = calloc(1, sizeof(*pattern))))
        return E_OUTOFMEMORY;

    hr = IUnknown_QueryInterface(provider, &IID_IScrollProvider, (void **)&pattern->provider);
    if (FAILED(hr))
    {
        free(pattern);
        return hr;
    }

    pattern->IUIAutomationScrollPattern_iface.lpVtbl = &uia_scroll_pattern_vtbl;
    pattern->ref = 1;
    pattern->element = element;
    pattern->cached_provider = cached_provider;
    IUIAutomationElement9_AddRef(element);
    *out = (IUnknown *)pattern;
    return S_OK;
}

struct uia_scroll_item_pattern
{
    IUIAutomationScrollItemPattern IUIAutomationScrollItemPattern_iface;
    LONG ref;
    IScrollItemProvider *provider;
};

static struct uia_scroll_item_pattern *impl_from_IUIAutomationScrollItemPattern(IUIAutomationScrollItemPattern *iface)
{
    return CONTAINING_RECORD(iface, struct uia_scroll_item_pattern, IUIAutomationScrollItemPattern_iface);
}

static HRESULT WINAPI uia_scroll_item_pattern_QueryInterface(IUIAutomationScrollItemPattern *iface, REFIID riid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(riid, &IID_IUnknown) && !IsEqualIID(riid, &IID_IUIAutomationScrollItemPattern))
        return E_NOINTERFACE;

    *out = iface;
    IUIAutomationScrollItemPattern_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI uia_scroll_item_pattern_AddRef(IUIAutomationScrollItemPattern *iface)
{
    struct uia_scroll_item_pattern *pattern = impl_from_IUIAutomationScrollItemPattern(iface);

    return InterlockedIncrement(&pattern->ref);
}

static ULONG WINAPI uia_scroll_item_pattern_Release(IUIAutomationScrollItemPattern *iface)
{
    struct uia_scroll_item_pattern *pattern = impl_from_IUIAutomationScrollItemPattern(iface);
    ULONG ref = InterlockedDecrement(&pattern->ref);

    if (!ref)
    {
        IScrollItemProvider_Release(pattern->provider);
        free(pattern);
    }
    return ref;
}

static HRESULT WINAPI uia_scroll_item_pattern_ScrollIntoView(IUIAutomationScrollItemPattern *iface)
{
    struct uia_scroll_item_pattern *pattern = impl_from_IUIAutomationScrollItemPattern(iface);
    HRESULT hr = IScrollItemProvider_ScrollIntoView(pattern->provider);

    return SUCCEEDED(hr) ? S_OK : hr;
}

static const IUIAutomationScrollItemPatternVtbl uia_scroll_item_pattern_vtbl =
{
    uia_scroll_item_pattern_QueryInterface,
    uia_scroll_item_pattern_AddRef,
    uia_scroll_item_pattern_Release,
    uia_scroll_item_pattern_ScrollIntoView,
};

static HRESULT create_uia_scroll_item_pattern(IUnknown *provider, IUnknown **out)
{
    struct uia_scroll_item_pattern *pattern;
    HRESULT hr;

    if (!(pattern = calloc(1, sizeof(*pattern))))
        return E_OUTOFMEMORY;

    hr = IUnknown_QueryInterface(provider, &IID_IScrollItemProvider, (void **)&pattern->provider);
    if (FAILED(hr))
    {
        free(pattern);
        return hr;
    }

    pattern->IUIAutomationScrollItemPattern_iface.lpVtbl = &uia_scroll_item_pattern_vtbl;
    pattern->ref = 1;
    *out = (IUnknown *)pattern;
    return S_OK;
}

struct uia_virtualized_item_pattern
{
    IUIAutomationVirtualizedItemPattern IUIAutomationVirtualizedItemPattern_iface;
    LONG ref;
    IVirtualizedItemProvider *provider;
};

static struct uia_virtualized_item_pattern *impl_from_IUIAutomationVirtualizedItemPattern(IUIAutomationVirtualizedItemPattern *iface)
{
    return CONTAINING_RECORD(iface, struct uia_virtualized_item_pattern, IUIAutomationVirtualizedItemPattern_iface);
}

static HRESULT WINAPI uia_virtualized_item_pattern_QueryInterface(IUIAutomationVirtualizedItemPattern *iface, REFIID riid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(riid, &IID_IUnknown) && !IsEqualIID(riid, &IID_IUIAutomationVirtualizedItemPattern))
        return E_NOINTERFACE;

    *out = iface;
    IUIAutomationVirtualizedItemPattern_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI uia_virtualized_item_pattern_AddRef(IUIAutomationVirtualizedItemPattern *iface)
{
    struct uia_virtualized_item_pattern *pattern = impl_from_IUIAutomationVirtualizedItemPattern(iface);

    return InterlockedIncrement(&pattern->ref);
}

static ULONG WINAPI uia_virtualized_item_pattern_Release(IUIAutomationVirtualizedItemPattern *iface)
{
    struct uia_virtualized_item_pattern *pattern = impl_from_IUIAutomationVirtualizedItemPattern(iface);
    ULONG ref = InterlockedDecrement(&pattern->ref);

    if (!ref)
    {
        IVirtualizedItemProvider_Release(pattern->provider);
        free(pattern);
    }
    return ref;
}

static HRESULT WINAPI uia_virtualized_item_pattern_Realize(IUIAutomationVirtualizedItemPattern *iface)
{
    struct uia_virtualized_item_pattern *pattern = impl_from_IUIAutomationVirtualizedItemPattern(iface);

    return IVirtualizedItemProvider_Realize(pattern->provider);
}

static const IUIAutomationVirtualizedItemPatternVtbl uia_virtualized_item_pattern_vtbl =
{
    uia_virtualized_item_pattern_QueryInterface,
    uia_virtualized_item_pattern_AddRef,
    uia_virtualized_item_pattern_Release,
    uia_virtualized_item_pattern_Realize,
};

static HRESULT create_uia_virtualized_item_pattern(IUnknown *provider, IUnknown **out)
{
    struct uia_virtualized_item_pattern *pattern;
    HRESULT hr;

    if (!(pattern = calloc(1, sizeof(*pattern))))
        return E_OUTOFMEMORY;

    hr = IUnknown_QueryInterface(provider, &IID_IVirtualizedItemProvider, (void **)&pattern->provider);
    if (FAILED(hr))
    {
        free(pattern);
        return hr;
    }

    pattern->IUIAutomationVirtualizedItemPattern_iface.lpVtbl = &uia_virtualized_item_pattern_vtbl;
    pattern->ref = 1;
    *out = (IUnknown *)pattern;
    return S_OK;
}

struct uia_grid_pattern
{
    IUIAutomationGridPattern IUIAutomationGridPattern_iface;
    LONG ref;
    IGridProvider *provider;
    IUIAutomationElement9 *element;
    BOOL cached_provider;
};

static struct uia_grid_pattern *impl_from_IUIAutomationGridPattern(IUIAutomationGridPattern *iface)
{
    return CONTAINING_RECORD(iface, struct uia_grid_pattern, IUIAutomationGridPattern_iface);
}

static HRESULT WINAPI uia_grid_pattern_QueryInterface(IUIAutomationGridPattern *iface, REFIID riid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(riid, &IID_IUnknown) && !IsEqualIID(riid, &IID_IUIAutomationGridPattern))
        return E_NOINTERFACE;

    *out = iface;
    IUIAutomationGridPattern_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI uia_grid_pattern_AddRef(IUIAutomationGridPattern *iface)
{
    struct uia_grid_pattern *pattern = impl_from_IUIAutomationGridPattern(iface);

    return InterlockedIncrement(&pattern->ref);
}

static ULONG WINAPI uia_grid_pattern_Release(IUIAutomationGridPattern *iface)
{
    struct uia_grid_pattern *pattern = impl_from_IUIAutomationGridPattern(iface);
    ULONG ref = InterlockedDecrement(&pattern->ref);

    if (!ref)
    {
        IUIAutomationElement9_Release(pattern->element);
        IGridProvider_Release(pattern->provider);
        free(pattern);
    }
    return ref;
}

static HRESULT WINAPI uia_grid_pattern_GetItem(IUIAutomationGridPattern *iface, int row, int column,
        IUIAutomationElement **out)
{
    struct uia_grid_pattern *pattern = impl_from_IUIAutomationGridPattern(iface);
    HUIANODE node;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    *out = NULL;
    hr = uia_grid_get_item(pattern->provider, row, column, &node);
    if (FAILED(hr) || !node)
        return hr;

    hr = create_uia_element(out, impl_from_IUIAutomationElement9(pattern->element)->from_cui8, node);
    if (FAILED(hr))
        UiaNodeRelease(node);
    return hr;
}

static HRESULT uia_grid_pattern_get_count(IUIAutomationGridPattern *iface, BOOL cached, BOOL rows, int *out)
{
    struct uia_grid_pattern *pattern = impl_from_IUIAutomationGridPattern(iface);
    IUnknown *live_provider;
    VARIANT value;
    int count = 0;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    if (cached)
    {
        hr = IUIAutomationElement9_GetCachedPropertyValue(pattern->element,
                rows ? UIA_GridRowCountPropertyId : UIA_GridColumnCountPropertyId, &value);
        if (SUCCEEDED(hr))
            *out = V_VT(&value) == VT_I4 ? V_I4(&value) : 0;
        VariantClear(&value);
        return hr;
    }

    if (pattern->cached_provider)
    {
        hr = uia_cached_pattern_get_live_provider(pattern->element, UIA_GridPatternId, &live_provider);
        if (SUCCEEDED(hr) && live_provider)
            hr = uia_grid_get_count((IGridProvider *)live_provider, rows, &count);
        if (live_provider)
            IUnknown_Release(live_provider);
    }
    else
        hr = uia_grid_get_count(pattern->provider, rows, &count);

    if (uia_is_pattern_property_error(hr))
        return hr;
    *out = SUCCEEDED(hr) ? count : 0;
    return S_OK;
}

static HRESULT WINAPI uia_grid_pattern_get_CurrentRowCount(IUIAutomationGridPattern *iface, int *out)
{
    return uia_grid_pattern_get_count(iface, FALSE, TRUE, out);
}

static HRESULT WINAPI uia_grid_pattern_get_CurrentColumnCount(IUIAutomationGridPattern *iface, int *out)
{
    return uia_grid_pattern_get_count(iface, FALSE, FALSE, out);
}

static HRESULT WINAPI uia_grid_pattern_get_CachedRowCount(IUIAutomationGridPattern *iface, int *out)
{
    return uia_grid_pattern_get_count(iface, TRUE, TRUE, out);
}

static HRESULT WINAPI uia_grid_pattern_get_CachedColumnCount(IUIAutomationGridPattern *iface, int *out)
{
    return uia_grid_pattern_get_count(iface, TRUE, FALSE, out);
}

static const IUIAutomationGridPatternVtbl uia_grid_pattern_vtbl =
{
    uia_grid_pattern_QueryInterface,
    uia_grid_pattern_AddRef,
    uia_grid_pattern_Release,
    uia_grid_pattern_GetItem,
    uia_grid_pattern_get_CurrentRowCount,
    uia_grid_pattern_get_CurrentColumnCount,
    uia_grid_pattern_get_CachedRowCount,
    uia_grid_pattern_get_CachedColumnCount,
};

static HRESULT create_uia_grid_pattern(IUnknown *provider, IUIAutomationElement9 *element, BOOL cached_provider, IUnknown **out)
{
    struct uia_grid_pattern *pattern;
    HRESULT hr;

    if (!(pattern = calloc(1, sizeof(*pattern))))
        return E_OUTOFMEMORY;

    hr = IUnknown_QueryInterface(provider, &IID_IGridProvider, (void **)&pattern->provider);
    if (FAILED(hr))
    {
        free(pattern);
        return hr;
    }

    pattern->IUIAutomationGridPattern_iface.lpVtbl = &uia_grid_pattern_vtbl;
    pattern->ref = 1;
    pattern->element = element;
    pattern->cached_provider = cached_provider;
    IUIAutomationElement9_AddRef(element);
    *out = (IUnknown *)pattern;
    return S_OK;
}

struct uia_grid_item_pattern
{
    IUIAutomationGridItemPattern IUIAutomationGridItemPattern_iface;
    LONG ref;
    IGridItemProvider *provider;
    IUIAutomationElement9 *element;
    BOOL cached_provider;
};

static struct uia_grid_item_pattern *impl_from_IUIAutomationGridItemPattern(IUIAutomationGridItemPattern *iface)
{
    return CONTAINING_RECORD(iface, struct uia_grid_item_pattern, IUIAutomationGridItemPattern_iface);
}

static HRESULT WINAPI uia_grid_item_pattern_QueryInterface(IUIAutomationGridItemPattern *iface,
        REFIID riid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(riid, &IID_IUnknown) && !IsEqualIID(riid, &IID_IUIAutomationGridItemPattern))
        return E_NOINTERFACE;

    *out = iface;
    IUIAutomationGridItemPattern_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI uia_grid_item_pattern_AddRef(IUIAutomationGridItemPattern *iface)
{
    struct uia_grid_item_pattern *pattern = impl_from_IUIAutomationGridItemPattern(iface);

    return InterlockedIncrement(&pattern->ref);
}

static ULONG WINAPI uia_grid_item_pattern_Release(IUIAutomationGridItemPattern *iface)
{
    struct uia_grid_item_pattern *pattern = impl_from_IUIAutomationGridItemPattern(iface);
    ULONG ref = InterlockedDecrement(&pattern->ref);

    if (!ref)
    {
        IUIAutomationElement9_Release(pattern->element);
        IGridItemProvider_Release(pattern->provider);
        free(pattern);
    }
    return ref;
}

static HRESULT uia_grid_item_pattern_get_property(IUIAutomationGridItemPattern *iface, PROPERTYID id,
        BOOL cached, VARIANT *value)
{
    struct uia_grid_item_pattern *pattern = impl_from_IUIAutomationGridItemPattern(iface);
    IUnknown *live_provider;
    HRESULT hr;

    if (cached)
        return IUIAutomationElement9_GetCachedPropertyValue(pattern->element, id, value);

    VariantInit(value);
    if (pattern->cached_provider)
    {
        hr = uia_cached_pattern_get_live_provider(pattern->element, UIA_GridItemPatternId, &live_provider);
        if (SUCCEEDED(hr) && live_provider)
            hr = uia_get_grid_item_property((IGridItemProvider *)live_provider, id, FALSE, FALSE, value);
        if (live_provider)
            IUnknown_Release(live_provider);
    }
    else
        hr = uia_get_grid_item_property(pattern->provider, id, FALSE, FALSE, value);

    if (uia_is_pattern_property_error(hr))
        return hr;
    if (SUCCEEDED(hr) && id == UIA_GridItemContainingGridPropertyId && V_VT(value) != VT_EMPTY)
        return get_element_variant_from_node_variant(value,
                impl_from_IUIAutomationElement9(pattern->element)->from_cui8, UIAutomationType_Element);
    return S_OK;
}

static HRESULT uia_grid_item_pattern_get_integer(IUIAutomationGridItemPattern *iface, PROPERTYID id, BOOL cached,
        int default_value, int *out)
{
    VARIANT value;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    hr = uia_grid_item_pattern_get_property(iface, id, cached, &value);
    if (SUCCEEDED(hr))
        *out = V_VT(&value) == VT_I4 ? V_I4(&value) : default_value;
    VariantClear(&value);
    return hr;
}

#define GRID_ITEM_GETTER(name, default_value) \
    static HRESULT WINAPI uia_grid_item_pattern_get_Current##name(IUIAutomationGridItemPattern *iface, int *out) \
    { \
        return uia_grid_item_pattern_get_integer(iface, UIA_GridItem##name##PropertyId, FALSE, default_value, out); \
    } \
    static HRESULT WINAPI uia_grid_item_pattern_get_Cached##name(IUIAutomationGridItemPattern *iface, int *out) \
    { \
        return uia_grid_item_pattern_get_integer(iface, UIA_GridItem##name##PropertyId, TRUE, default_value, out); \
    }

GRID_ITEM_GETTER(Row, 0)
GRID_ITEM_GETTER(Column, 0)
GRID_ITEM_GETTER(RowSpan, 1)
GRID_ITEM_GETTER(ColumnSpan, 1)

#undef GRID_ITEM_GETTER

static HRESULT uia_grid_item_pattern_get_containing_grid(IUIAutomationGridItemPattern *iface, BOOL cached,
        IUIAutomationElement **out)
{
    VARIANT value;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    *out = NULL;
    hr = uia_grid_item_pattern_get_property(iface, UIA_GridItemContainingGridPropertyId, cached, &value);
    if (SUCCEEDED(hr) && V_VT(&value) == VT_UNKNOWN && V_UNKNOWN(&value))
        hr = IUnknown_QueryInterface(V_UNKNOWN(&value), &IID_IUIAutomationElement, (void **)out);
    VariantClear(&value);
    return hr;
}

static HRESULT WINAPI uia_grid_item_pattern_get_CurrentContainingGrid(IUIAutomationGridItemPattern *iface,
        IUIAutomationElement **out)
{
    return uia_grid_item_pattern_get_containing_grid(iface, FALSE, out);
}

static HRESULT WINAPI uia_grid_item_pattern_get_CachedContainingGrid(IUIAutomationGridItemPattern *iface,
        IUIAutomationElement **out)
{
    return uia_grid_item_pattern_get_containing_grid(iface, TRUE, out);
}

static const IUIAutomationGridItemPatternVtbl uia_grid_item_pattern_vtbl =
{
    uia_grid_item_pattern_QueryInterface,
    uia_grid_item_pattern_AddRef,
    uia_grid_item_pattern_Release,
    uia_grid_item_pattern_get_CurrentContainingGrid,
    uia_grid_item_pattern_get_CurrentRow,
    uia_grid_item_pattern_get_CurrentColumn,
    uia_grid_item_pattern_get_CurrentRowSpan,
    uia_grid_item_pattern_get_CurrentColumnSpan,
    uia_grid_item_pattern_get_CachedContainingGrid,
    uia_grid_item_pattern_get_CachedRow,
    uia_grid_item_pattern_get_CachedColumn,
    uia_grid_item_pattern_get_CachedRowSpan,
    uia_grid_item_pattern_get_CachedColumnSpan,
};

static HRESULT create_uia_grid_item_pattern(IUnknown *provider, IUIAutomationElement9 *element,
        BOOL cached_provider, IUnknown **out)
{
    struct uia_grid_item_pattern *pattern;
    HRESULT hr;

    if (!(pattern = calloc(1, sizeof(*pattern))))
        return E_OUTOFMEMORY;

    hr = IUnknown_QueryInterface(provider, &IID_IGridItemProvider, (void **)&pattern->provider);
    if (FAILED(hr))
    {
        free(pattern);
        return hr;
    }

    pattern->IUIAutomationGridItemPattern_iface.lpVtbl = &uia_grid_item_pattern_vtbl;
    pattern->ref = 1;
    pattern->element = element;
    pattern->cached_provider = cached_provider;
    IUIAutomationElement9_AddRef(element);
    *out = (IUnknown *)pattern;
    return S_OK;
}

struct uia_annotation_pattern
{
    IUIAutomationAnnotationPattern IUIAutomationAnnotationPattern_iface;
    LONG ref;
    IAnnotationProvider *provider;
    IUIAutomationElement9 *element;
    BOOL cached_provider;
};

static struct uia_annotation_pattern *impl_from_IUIAutomationAnnotationPattern(IUIAutomationAnnotationPattern *iface)
{
    return CONTAINING_RECORD(iface, struct uia_annotation_pattern, IUIAutomationAnnotationPattern_iface);
}

static HRESULT WINAPI uia_annotation_pattern_QueryInterface(IUIAutomationAnnotationPattern *iface,
        REFIID riid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(riid, &IID_IUnknown) && !IsEqualIID(riid, &IID_IUIAutomationAnnotationPattern))
        return E_NOINTERFACE;

    *out = iface;
    IUIAutomationAnnotationPattern_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI uia_annotation_pattern_AddRef(IUIAutomationAnnotationPattern *iface)
{
    struct uia_annotation_pattern *pattern = impl_from_IUIAutomationAnnotationPattern(iface);

    return InterlockedIncrement(&pattern->ref);
}

static ULONG WINAPI uia_annotation_pattern_Release(IUIAutomationAnnotationPattern *iface)
{
    struct uia_annotation_pattern *pattern = impl_from_IUIAutomationAnnotationPattern(iface);
    ULONG ref = InterlockedDecrement(&pattern->ref);

    if (!ref)
    {
        IUIAutomationElement9_Release(pattern->element);
        IAnnotationProvider_Release(pattern->provider);
        free(pattern);
    }
    return ref;
}

static HRESULT uia_annotation_pattern_get_property(IUIAutomationAnnotationPattern *iface, PROPERTYID id,
        BOOL cached, VARIANT *value)
{
    struct uia_annotation_pattern *pattern = impl_from_IUIAutomationAnnotationPattern(iface);
    IUnknown *live_provider;
    HRESULT hr;

    VariantInit(value);
    if (cached)
        return IUIAutomationElement9_GetCachedPropertyValue(pattern->element, id, value);

    if (pattern->cached_provider)
    {
        hr = uia_cached_pattern_get_live_provider(pattern->element, UIA_AnnotationPatternId, &live_provider);
        if (SUCCEEDED(hr) && live_provider)
            hr = uia_get_annotation_property((IAnnotationProvider *)live_provider, id, FALSE, FALSE, value);
        if (live_provider)
            IUnknown_Release(live_provider);
    }
    else
        hr = uia_get_annotation_property(pattern->provider, id, FALSE, FALSE, value);

    if (uia_is_pattern_property_error(hr))
        return hr;
    if (SUCCEEDED(hr) && id == UIA_AnnotationTargetPropertyId && V_VT(value) != VT_EMPTY)
        return get_element_variant_from_node_variant(value,
                impl_from_IUIAutomationElement9(pattern->element)->from_cui8, UIAutomationType_Element);
    return S_OK;
}

static HRESULT uia_annotation_pattern_get_type(IUIAutomationAnnotationPattern *iface, BOOL cached, int *out)
{
    VARIANT value;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    hr = uia_annotation_pattern_get_property(iface, UIA_AnnotationAnnotationTypeIdPropertyId, cached, &value);
    if (SUCCEEDED(hr))
        *out = V_VT(&value) == VT_I4 ? V_I4(&value) : AnnotationType_Unknown;
    VariantClear(&value);
    return hr;
}

static HRESULT uia_annotation_pattern_get_string(IUIAutomationAnnotationPattern *iface, PROPERTYID id,
        BOOL cached, BSTR *out)
{
    VARIANT value;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    hr = uia_annotation_pattern_get_property(iface, id, cached, &value);
    if (SUCCEEDED(hr))
    {
        if (V_VT(&value) == VT_BSTR)
        {
            *out = V_BSTR(&value);
            V_VT(&value) = VT_EMPTY;
        }
        else
        {
            BSTR empty = SysAllocString(L"");

            if (empty)
                *out = empty;
            else
                hr = E_OUTOFMEMORY;
        }
    }
    VariantClear(&value);
    return hr;
}

static HRESULT uia_annotation_pattern_get_target(IUIAutomationAnnotationPattern *iface, BOOL cached,
        IUIAutomationElement **out)
{
    IUIAutomationElement *target = NULL;
    VARIANT value;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    hr = uia_annotation_pattern_get_property(iface, UIA_AnnotationTargetPropertyId, cached, &value);
    if (SUCCEEDED(hr) && V_VT(&value) == VT_UNKNOWN && V_UNKNOWN(&value))
        hr = IUnknown_QueryInterface(V_UNKNOWN(&value), &IID_IUIAutomationElement, (void **)&target);
    if (SUCCEEDED(hr))
        *out = target;
    VariantClear(&value);
    return hr;
}

static HRESULT WINAPI uia_annotation_pattern_get_CurrentAnnotationTypeId(IUIAutomationAnnotationPattern *iface, int *out)
{
    return uia_annotation_pattern_get_type(iface, FALSE, out);
}

static HRESULT WINAPI uia_annotation_pattern_get_CachedAnnotationTypeId(IUIAutomationAnnotationPattern *iface, int *out)
{
    return uia_annotation_pattern_get_type(iface, TRUE, out);
}

#define ANNOTATION_STRING_GETTERS(name) \
    static HRESULT WINAPI uia_annotation_pattern_get_Current##name(IUIAutomationAnnotationPattern *iface, BSTR *out) \
    { \
        return uia_annotation_pattern_get_string(iface, UIA_Annotation##name##PropertyId, FALSE, out); \
    } \
    static HRESULT WINAPI uia_annotation_pattern_get_Cached##name(IUIAutomationAnnotationPattern *iface, BSTR *out) \
    { \
        return uia_annotation_pattern_get_string(iface, UIA_Annotation##name##PropertyId, TRUE, out); \
    }

ANNOTATION_STRING_GETTERS(AnnotationTypeName)
ANNOTATION_STRING_GETTERS(Author)
ANNOTATION_STRING_GETTERS(DateTime)

#undef ANNOTATION_STRING_GETTERS

static HRESULT WINAPI uia_annotation_pattern_get_CurrentTarget(IUIAutomationAnnotationPattern *iface,
        IUIAutomationElement **out)
{
    return uia_annotation_pattern_get_target(iface, FALSE, out);
}

static HRESULT WINAPI uia_annotation_pattern_get_CachedTarget(IUIAutomationAnnotationPattern *iface,
        IUIAutomationElement **out)
{
    return uia_annotation_pattern_get_target(iface, TRUE, out);
}

static const IUIAutomationAnnotationPatternVtbl uia_annotation_pattern_vtbl =
{
    uia_annotation_pattern_QueryInterface,
    uia_annotation_pattern_AddRef,
    uia_annotation_pattern_Release,
    uia_annotation_pattern_get_CurrentAnnotationTypeId,
    uia_annotation_pattern_get_CurrentAnnotationTypeName,
    uia_annotation_pattern_get_CurrentAuthor,
    uia_annotation_pattern_get_CurrentDateTime,
    uia_annotation_pattern_get_CurrentTarget,
    uia_annotation_pattern_get_CachedAnnotationTypeId,
    uia_annotation_pattern_get_CachedAnnotationTypeName,
    uia_annotation_pattern_get_CachedAuthor,
    uia_annotation_pattern_get_CachedDateTime,
    uia_annotation_pattern_get_CachedTarget,
};

static HRESULT create_uia_annotation_pattern(IUnknown *provider, IUIAutomationElement9 *element,
        BOOL cached_provider, IUnknown **out)
{
    struct uia_annotation_pattern *pattern;
    HRESULT hr;

    if (!(pattern = calloc(1, sizeof(*pattern))))
        return E_OUTOFMEMORY;

    hr = IUnknown_QueryInterface(provider, &IID_IAnnotationProvider, (void **)&pattern->provider);
    if (FAILED(hr))
    {
        free(pattern);
        return hr;
    }

    pattern->IUIAutomationAnnotationPattern_iface.lpVtbl = &uia_annotation_pattern_vtbl;
    pattern->ref = 1;
    pattern->element = element;
    pattern->cached_provider = cached_provider;
    IUIAutomationElement9_AddRef(element);
    *out = (IUnknown *)pattern;
    return S_OK;
}

struct uia_styles_pattern
{
    IUIAutomationStylesPattern IUIAutomationStylesPattern_iface;
    LONG ref;
    IStylesProvider *provider;
    IUIAutomationElement9 *element;
    BOOL cached_provider;
};

static struct uia_styles_pattern *impl_from_IUIAutomationStylesPattern(IUIAutomationStylesPattern *iface)
{
    return CONTAINING_RECORD(iface, struct uia_styles_pattern, IUIAutomationStylesPattern_iface);
}

static HRESULT WINAPI uia_styles_pattern_QueryInterface(IUIAutomationStylesPattern *iface, REFIID riid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(riid, &IID_IUnknown) && !IsEqualIID(riid, &IID_IUIAutomationStylesPattern))
        return E_NOINTERFACE;

    *out = iface;
    IUIAutomationStylesPattern_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI uia_styles_pattern_AddRef(IUIAutomationStylesPattern *iface)
{
    return InterlockedIncrement(&impl_from_IUIAutomationStylesPattern(iface)->ref);
}

static ULONG WINAPI uia_styles_pattern_Release(IUIAutomationStylesPattern *iface)
{
    struct uia_styles_pattern *pattern = impl_from_IUIAutomationStylesPattern(iface);
    ULONG ref = InterlockedDecrement(&pattern->ref);

    if (!ref)
    {
        IUIAutomationElement9_Release(pattern->element);
        IStylesProvider_Release(pattern->provider);
        free(pattern);
    }
    return ref;
}

static HRESULT uia_styles_pattern_get_property(IUIAutomationStylesPattern *iface, PROPERTYID id,
        BOOL cached, VARIANT *value)
{
    struct uia_styles_pattern *pattern = impl_from_IUIAutomationStylesPattern(iface);
    IUnknown *provider;
    HRESULT hr;

    VariantInit(value);
    if (cached)
        return IUIAutomationElement9_GetCachedPropertyValue(pattern->element, id, value);

    if (pattern->cached_provider)
    {
        hr = uia_cached_pattern_get_live_provider(pattern->element, UIA_StylesPatternId, &provider);
        if (SUCCEEDED(hr) && provider)
            hr = uia_get_styles_property((IStylesProvider *)provider, id, value);
        if (provider)
            IUnknown_Release(provider);
    }
    else
        hr = uia_get_styles_property(pattern->provider, id, value);
    return uia_is_pattern_property_error(hr) ? hr : S_OK;
}

static HRESULT uia_styles_pattern_get_int(IUIAutomationStylesPattern *iface, PROPERTYID id,
        BOOL cached, int *out)
{
    VARIANT value;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    hr = uia_styles_pattern_get_property(iface, id, cached, &value);
    if (SUCCEEDED(hr))
        *out = V_VT(&value) == VT_I4 ? V_I4(&value) : 0;
    VariantClear(&value);
    return hr;
}

static HRESULT uia_styles_pattern_get_string(IUIAutomationStylesPattern *iface, PROPERTYID id,
        BOOL cached, BSTR *out)
{
    VARIANT value;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    hr = uia_styles_pattern_get_property(iface, id, cached, &value);
    if (SUCCEEDED(hr))
    {
        if (V_VT(&value) == VT_BSTR)
        {
            *out = V_BSTR(&value);
            V_VT(&value) = VT_EMPTY;
        }
        else
        {
            BSTR empty = SysAllocString(L"");

            if (empty)
                *out = empty;
            else
                hr = E_OUTOFMEMORY;
        }
    }
    VariantClear(&value);
    return hr;
}

#define STYLES_GETTERS(type, name, getter) \
    static HRESULT WINAPI uia_styles_pattern_get_Current##name(IUIAutomationStylesPattern *iface, type *out) \
    { \
        return uia_styles_pattern_get_##getter(iface, UIA_Styles##name##PropertyId, FALSE, out); \
    } \
    static HRESULT WINAPI uia_styles_pattern_get_Cached##name(IUIAutomationStylesPattern *iface, type *out) \
    { \
        return uia_styles_pattern_get_##getter(iface, UIA_Styles##name##PropertyId, TRUE, out); \
    }

STYLES_GETTERS(int, StyleId, int)
STYLES_GETTERS(BSTR, StyleName, string)
STYLES_GETTERS(int, FillColor, int)
STYLES_GETTERS(BSTR, FillPatternStyle, string)
STYLES_GETTERS(BSTR, Shape, string)
STYLES_GETTERS(int, FillPatternColor, int)
STYLES_GETTERS(BSTR, ExtendedProperties, string)

#undef STYLES_GETTERS

static WCHAR *styles_find_delimiter(WCHAR *field, WCHAR delimiter)
{
    while (*field && *field != delimiter)
    {
        if (*field == '\\' && field[1])
            ++field;
        ++field;
    }
    return field;
}

static BSTR styles_copy_field(WCHAR *field, const WCHAR *end)
{
    WCHAR *read = field, *write = field;

    while (read < end)
    {
        if (*read == '\\' && ++read == end)
            break;
        *write++ = *read++;
    }
    return SysAllocStringLen(field, write - field);
}

static HRESULT styles_parse_extended_properties(BSTR text, struct ExtendedProperty **out, int *count)
{
    struct ExtendedProperty *properties = NULL;
    WCHAR *field, *name_end, *value, *value_end;
    size_t property_count = 0, i;

    if (!text)
        return E_INVALIDARG;

    for (field = text; *field; field = *value_end ? value_end + 1 : value_end)
    {
        name_end = styles_find_delimiter(field, '=');
        value = *name_end ? name_end + 1 : name_end;
        value_end = styles_find_delimiter(value, ';');
        ++property_count;
    }
    if (property_count > INT_MAX || property_count > SIZE_MAX / sizeof(*properties))
        return E_OUTOFMEMORY;
    if (property_count && !(properties = CoTaskMemAlloc(property_count * sizeof(*properties))))
        return E_OUTOFMEMORY;

    field = text;
    for (i = 0; i < property_count; ++i)
    {
        name_end = styles_find_delimiter(field, '=');
        value = *name_end ? name_end + 1 : name_end;
        value_end = styles_find_delimiter(value, ';');
        properties[i].PropertyName = styles_copy_field(field, name_end);
        properties[i].PropertyValue = styles_copy_field(value, value_end);
        if (!properties[i].PropertyName || !properties[i].PropertyValue)
        {
            for (size_t allocated = i + 1; allocated; --allocated)
            {
                SysFreeString(properties[allocated - 1].PropertyName);
                SysFreeString(properties[allocated - 1].PropertyValue);
            }
            CoTaskMemFree(properties);
            return E_OUTOFMEMORY;
        }
        field = *value_end ? value_end + 1 : value_end;
    }

    *out = properties;
    *count = (int)property_count;
    return S_OK;
}

static HRESULT uia_styles_pattern_get_extended_array(IUIAutomationStylesPattern *iface, BOOL cached,
        struct ExtendedProperty **out, int *count)
{
    BSTR text;
    HRESULT hr;

    if (!out || !count)
        return E_POINTER;
    hr = uia_styles_pattern_get_string(iface, UIA_StylesExtendedPropertiesPropertyId, cached, &text);
    if (FAILED(hr))
        return hr;
    hr = styles_parse_extended_properties(text, out, count);
    SysFreeString(text);
    return hr;
}

static HRESULT WINAPI uia_styles_pattern_GetCurrentExtendedPropertiesAsArray(IUIAutomationStylesPattern *iface,
        struct ExtendedProperty **out, int *count)
{
    return uia_styles_pattern_get_extended_array(iface, FALSE, out, count);
}

static HRESULT WINAPI uia_styles_pattern_GetCachedExtendedPropertiesAsArray(IUIAutomationStylesPattern *iface,
        struct ExtendedProperty **out, int *count)
{
    return uia_styles_pattern_get_extended_array(iface, TRUE, out, count);
}

static const IUIAutomationStylesPatternVtbl uia_styles_pattern_vtbl =
{
    uia_styles_pattern_QueryInterface,
    uia_styles_pattern_AddRef,
    uia_styles_pattern_Release,
    uia_styles_pattern_get_CurrentStyleId,
    uia_styles_pattern_get_CurrentStyleName,
    uia_styles_pattern_get_CurrentFillColor,
    uia_styles_pattern_get_CurrentFillPatternStyle,
    uia_styles_pattern_get_CurrentShape,
    uia_styles_pattern_get_CurrentFillPatternColor,
    uia_styles_pattern_get_CurrentExtendedProperties,
    uia_styles_pattern_GetCurrentExtendedPropertiesAsArray,
    uia_styles_pattern_get_CachedStyleId,
    uia_styles_pattern_get_CachedStyleName,
    uia_styles_pattern_get_CachedFillColor,
    uia_styles_pattern_get_CachedFillPatternStyle,
    uia_styles_pattern_get_CachedShape,
    uia_styles_pattern_get_CachedFillPatternColor,
    uia_styles_pattern_get_CachedExtendedProperties,
    uia_styles_pattern_GetCachedExtendedPropertiesAsArray,
};

static HRESULT create_uia_styles_pattern(IUnknown *provider, IUIAutomationElement9 *element,
        BOOL cached_provider, IUnknown **out)
{
    struct uia_styles_pattern *pattern;
    HRESULT hr;

    if (!(pattern = calloc(1, sizeof(*pattern))))
        return E_OUTOFMEMORY;

    hr = IUnknown_QueryInterface(provider, &IID_IStylesProvider, (void **)&pattern->provider);
    if (FAILED(hr))
    {
        free(pattern);
        return hr;
    }

    pattern->IUIAutomationStylesPattern_iface.lpVtbl = &uia_styles_pattern_vtbl;
    pattern->ref = 1;
    pattern->element = element;
    pattern->cached_provider = cached_provider;
    IUIAutomationElement9_AddRef(element);
    *out = (IUnknown *)pattern;
    return S_OK;
}

struct uia_legacy_pattern
{
    IUIAutomationLegacyIAccessiblePattern IUIAutomationLegacyIAccessiblePattern_iface;
    LONG ref;
    ILegacyIAccessibleProvider *provider;
    IUIAutomationElement9 *element;
    BOOL from_cui8;
};

static struct uia_legacy_pattern *impl_from_IUIAutomationLegacyIAccessiblePattern(
        IUIAutomationLegacyIAccessiblePattern *iface)
{
    return CONTAINING_RECORD(iface, struct uia_legacy_pattern, IUIAutomationLegacyIAccessiblePattern_iface);
}

static HRESULT WINAPI uia_legacy_pattern_QueryInterface(IUIAutomationLegacyIAccessiblePattern *iface,
        REFIID riid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(riid, &IID_IUnknown) && !IsEqualIID(riid, &IID_IUIAutomationLegacyIAccessiblePattern))
        return E_NOINTERFACE;

    *out = iface;
    IUIAutomationLegacyIAccessiblePattern_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI uia_legacy_pattern_AddRef(IUIAutomationLegacyIAccessiblePattern *iface)
{
    struct uia_legacy_pattern *pattern = impl_from_IUIAutomationLegacyIAccessiblePattern(iface);

    return InterlockedIncrement(&pattern->ref);
}

static ULONG WINAPI uia_legacy_pattern_Release(IUIAutomationLegacyIAccessiblePattern *iface)
{
    struct uia_legacy_pattern *pattern = impl_from_IUIAutomationLegacyIAccessiblePattern(iface);
    ULONG ref = InterlockedDecrement(&pattern->ref);

    if (!ref)
    {
        IUIAutomationElement9_Release(pattern->element);
        ILegacyIAccessibleProvider_Release(pattern->provider);
        free(pattern);
    }

    return ref;
}

static HRESULT WINAPI uia_legacy_pattern_Select(IUIAutomationLegacyIAccessiblePattern *iface, LONG flags)
{
    struct uia_legacy_pattern *pattern = impl_from_IUIAutomationLegacyIAccessiblePattern(iface);

    return ILegacyIAccessibleProvider_Select(pattern->provider, flags);
}

static HRESULT WINAPI uia_legacy_pattern_DoDefaultAction(IUIAutomationLegacyIAccessiblePattern *iface)
{
    struct uia_legacy_pattern *pattern = impl_from_IUIAutomationLegacyIAccessiblePattern(iface);

    return ILegacyIAccessibleProvider_DoDefaultAction(pattern->provider);
}

static HRESULT WINAPI uia_legacy_pattern_SetValue(IUIAutomationLegacyIAccessiblePattern *iface, LPCWSTR value)
{
    struct uia_legacy_pattern *pattern = impl_from_IUIAutomationLegacyIAccessiblePattern(iface);

    return ILegacyIAccessibleProvider_SetValue(pattern->provider, value);
}

#define LEGACY_GETTER(name, type, variant_type, variant_value) \
    static HRESULT WINAPI uia_legacy_pattern_get_Current##name(IUIAutomationLegacyIAccessiblePattern *iface, \
            type *out) \
    { \
        struct uia_legacy_pattern *pattern = impl_from_IUIAutomationLegacyIAccessiblePattern(iface); \
        HRESULT hr; \
        if (!out) \
            return E_POINTER; \
        *out = 0; \
        hr = ILegacyIAccessibleProvider_get_##name(pattern->provider, out); \
        return SUCCEEDED(hr) ? S_OK : hr; \
    } \
    static HRESULT WINAPI uia_legacy_pattern_get_Cached##name(IUIAutomationLegacyIAccessiblePattern *iface, \
            type *out) \
    { \
        struct uia_legacy_pattern *pattern = impl_from_IUIAutomationLegacyIAccessiblePattern(iface); \
        VARIANT value; \
        HRESULT hr; \
        if (!out) \
            return E_POINTER; \
        hr = IUIAutomationElement9_GetCachedPropertyValueEx(pattern->element, UIA_LegacyIAccessible##name##PropertyId, \
                FALSE, &value); \
        if (SUCCEEDED(hr) && V_VT(&value) == variant_type) \
        { \
            *out = variant_value(&value); \
            return hr; \
        } \
        VariantClear(&value); \
        return FAILED(hr) ? hr : E_FAIL; \
    }

LEGACY_GETTER(ChildId, int, VT_I4, V_I4)
LEGACY_GETTER(Name, BSTR, VT_BSTR, V_BSTR)
LEGACY_GETTER(Value, BSTR, VT_BSTR, V_BSTR)
LEGACY_GETTER(Description, BSTR, VT_BSTR, V_BSTR)
LEGACY_GETTER(Role, DWORD, VT_I4, V_I4)
LEGACY_GETTER(State, DWORD, VT_I4, V_I4)
LEGACY_GETTER(Help, BSTR, VT_BSTR, V_BSTR)
LEGACY_GETTER(KeyboardShortcut, BSTR, VT_BSTR, V_BSTR)
LEGACY_GETTER(DefaultAction, BSTR, VT_BSTR, V_BSTR)

#undef LEGACY_GETTER

static HRESULT create_uia_element_array_from_providers(SAFEARRAY *providers, BOOL from_cui8,
        IUIAutomationElementArray **out)
{
    IUIAutomationElementArray *array;
    struct uia_element_array *elements;
    LONG lower, count, i;
    VARTYPE type;
    HRESULT hr;

    if (!providers)
        return create_uia_element_array_iface(out, 0);

    hr = SafeArrayGetVartype(providers, &type);
    if (FAILED(hr))
        return hr;
    if (type != VT_UNKNOWN && type != VT_DISPATCH && type != VT_VARIANT)
        return E_INVALIDARG;

    hr = get_safearray_bounds(providers, &lower, &count);
    if (FAILED(hr))
        return hr;
    hr = create_uia_element_array_iface(&array, count);
    if (FAILED(hr))
        return hr;

    elements = impl_from_IUIAutomationElementArray(array);
    for (i = 0; i < count; i++)
    {
        HUIANODE node;

        hr = uia_node_from_provider_array_element(providers, lower + i, type, &node);
        if (FAILED(hr))
            break;
        hr = create_uia_element(&elements->elements[i], from_cui8, node);
        if (FAILED(hr))
        {
            UiaNodeRelease(node);
            break;
        }
    }
    if (FAILED(hr))
        IUIAutomationElementArray_Release(array);
    else
        *out = array;
    return hr;
}

static HRESULT WINAPI uia_legacy_pattern_GetCurrentSelection(IUIAutomationLegacyIAccessiblePattern *iface,
        IUIAutomationElementArray **out)
{
    struct uia_legacy_pattern *pattern = impl_from_IUIAutomationLegacyIAccessiblePattern(iface);
    SAFEARRAY *selection = NULL;
    HRESULT hr;

    if (!out)
        return E_POINTER;

    *out = NULL;
    hr = ILegacyIAccessibleProvider_GetSelection(pattern->provider, &selection);
    if (SUCCEEDED(hr))
        hr = create_uia_element_array_from_providers(selection, pattern->from_cui8, out);
    SafeArrayDestroy(selection);
    return hr;
}

static HRESULT get_cached_pattern_element_array(IUIAutomationElement9 *element, PROPERTYID id,
        IUIAutomationElementArray **out)
{
    VARIANT value;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    *out = NULL;

    hr = IUIAutomationElement9_GetCachedPropertyValueEx(element, id, TRUE, &value);
    if (SUCCEEDED(hr))
    {
        hr = E_NOINTERFACE;
        if (V_VT(&value) == VT_UNKNOWN && V_UNKNOWN(&value))
            hr = IUnknown_QueryInterface(V_UNKNOWN(&value), &IID_IUIAutomationElementArray, (void **)out);
        if (hr == E_NOINTERFACE)
            hr = create_uia_element_array_iface(out, 0);
    }

    VariantClear(&value);
    return hr;
}

struct uia_selection_item_pattern
{
    IUIAutomationSelectionItemPattern IUIAutomationSelectionItemPattern_iface;
    LONG ref;
    IUnknown *provider;
    IUIAutomationElement9 *element;
    BOOL cached_provider;
};

static struct uia_selection_item_pattern *impl_from_IUIAutomationSelectionItemPattern(IUIAutomationSelectionItemPattern *iface)
{
    return CONTAINING_RECORD(iface, struct uia_selection_item_pattern, IUIAutomationSelectionItemPattern_iface);
}

static HRESULT WINAPI uia_selection_item_pattern_QueryInterface(IUIAutomationSelectionItemPattern *iface,
        REFIID iid, void **out)
{
    if (!out)
        return E_POINTER;
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IUIAutomationSelectionItemPattern))
        return E_NOINTERFACE;
    *out = iface;
    IUIAutomationSelectionItemPattern_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI uia_selection_item_pattern_AddRef(IUIAutomationSelectionItemPattern *iface)
{
    return InterlockedIncrement(&impl_from_IUIAutomationSelectionItemPattern(iface)->ref);
}

static ULONG WINAPI uia_selection_item_pattern_Release(IUIAutomationSelectionItemPattern *iface)
{
    struct uia_selection_item_pattern *pattern = impl_from_IUIAutomationSelectionItemPattern(iface);
    ULONG ref = InterlockedDecrement(&pattern->ref);

    if (!ref)
    {
        IUnknown_Release(pattern->provider);
        IUIAutomationElement9_Release(pattern->element);
        free(pattern);
    }
    return ref;
}

static HRESULT uia_selection_item_pattern_get_provider(struct uia_selection_item_pattern *pattern, IUnknown **out)
{
    if (pattern->cached_provider)
        return uia_cached_pattern_get_live_provider(pattern->element, UIA_SelectionItemPatternId, out);
    IUnknown_AddRef(pattern->provider);
    *out = pattern->provider;
    return S_OK;
}

enum selection_item_action
{
    selection_item_select,
    selection_item_add,
    selection_item_remove,
};

static HRESULT uia_selection_item_pattern_action(IUIAutomationSelectionItemPattern *iface,
        enum selection_item_action action)
{
    struct uia_selection_item_pattern *pattern = impl_from_IUIAutomationSelectionItemPattern(iface);
    IUnknown *provider = NULL;
    HRESULT hr;

    hr = uia_selection_item_pattern_get_provider(pattern, &provider);
    if (FAILED(hr))
        return hr;
    if (!provider)
        return E_FAIL;
    switch (action)
    {
    case selection_item_select:
        hr = ISelectionItemProvider_Select((ISelectionItemProvider *)provider);
        break;
    case selection_item_add:
        hr = ISelectionItemProvider_AddToSelection((ISelectionItemProvider *)provider);
        break;
    default:
        hr = ISelectionItemProvider_RemoveFromSelection((ISelectionItemProvider *)provider);
        break;
    }
    IUnknown_Release(provider);
    return hr;
}

static HRESULT WINAPI uia_selection_item_pattern_Select(IUIAutomationSelectionItemPattern *iface)
{
    return uia_selection_item_pattern_action(iface, selection_item_select);
}

static HRESULT WINAPI uia_selection_item_pattern_AddToSelection(IUIAutomationSelectionItemPattern *iface)
{
    return uia_selection_item_pattern_action(iface, selection_item_add);
}

static HRESULT WINAPI uia_selection_item_pattern_RemoveFromSelection(IUIAutomationSelectionItemPattern *iface)
{
    return uia_selection_item_pattern_action(iface, selection_item_remove);
}

static HRESULT uia_selection_item_pattern_get_is_selected(IUIAutomationSelectionItemPattern *iface,
        BOOL cached, BOOL *out)
{
    struct uia_selection_item_pattern *pattern = impl_from_IUIAutomationSelectionItemPattern(iface);
    IUnknown *provider = NULL;
    VARIANT property;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    if (cached)
    {
        VariantInit(&property);
        hr = IUIAutomationElement9_GetCachedPropertyValueEx(pattern->element,
                UIA_SelectionItemIsSelectedPropertyId, FALSE, &property);
        if (SUCCEEDED(hr))
            *out = V_VT(&property) == VT_BOOL && V_BOOL(&property) != VARIANT_FALSE;
        VariantClear(&property);
        return hr;
    }

    hr = uia_selection_item_pattern_get_provider(pattern, &provider);
    if (SUCCEEDED(hr) && provider)
        hr = ISelectionItemProvider_get_IsSelected((ISelectionItemProvider *)provider, out);
    if (provider)
        IUnknown_Release(provider);
    return hr;
}

static HRESULT WINAPI uia_selection_item_pattern_get_CurrentIsSelected(IUIAutomationSelectionItemPattern *iface,
        BOOL *out)
{
    return uia_selection_item_pattern_get_is_selected(iface, FALSE, out);
}

static HRESULT WINAPI uia_selection_item_pattern_get_CachedIsSelected(IUIAutomationSelectionItemPattern *iface,
        BOOL *out)
{
    return uia_selection_item_pattern_get_is_selected(iface, TRUE, out);
}

static HRESULT uia_selection_item_pattern_get_container(IUIAutomationSelectionItemPattern *iface,
        BOOL cached, IUIAutomationElement **out)
{
    struct uia_selection_item_pattern *pattern = impl_from_IUIAutomationSelectionItemPattern(iface);
    IRawElementProviderSimple *container = NULL;
    IUnknown *provider = NULL;
    HUIANODE node;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    *out = NULL;
    if (cached)
    {
        VARIANT value;

        VariantInit(&value);
        hr = IUIAutomationElement9_GetCachedPropertyValue(pattern->element,
                UIA_SelectionItemSelectionContainerPropertyId, &value);
        if (SUCCEEDED(hr) && V_VT(&value) == VT_UNKNOWN && V_UNKNOWN(&value))
            hr = IUnknown_QueryInterface(V_UNKNOWN(&value), &IID_IUIAutomationElement, (void **)out);
        VariantClear(&value);
        return hr;
    }

    hr = uia_selection_item_pattern_get_provider(pattern, &provider);
    if (SUCCEEDED(hr) && provider)
        hr = ISelectionItemProvider_get_SelectionContainer((ISelectionItemProvider *)provider, &container);
    if (provider)
        IUnknown_Release(provider);
    if (FAILED(hr) || !container)
        return hr;

    hr = UiaNodeFromProvider(container, &node);
    if (SUCCEEDED(hr))
    {
        hr = create_uia_element(out, impl_from_IUIAutomationElement9(pattern->element)->from_cui8, node);
        if (FAILED(hr))
            UiaNodeRelease(node);
    }
    IRawElementProviderSimple_Release(container);
    return hr;
}

static HRESULT WINAPI uia_selection_item_pattern_get_CurrentSelectionContainer(
        IUIAutomationSelectionItemPattern *iface, IUIAutomationElement **out)
{
    return uia_selection_item_pattern_get_container(iface, FALSE, out);
}

static HRESULT WINAPI uia_selection_item_pattern_get_CachedSelectionContainer(
        IUIAutomationSelectionItemPattern *iface, IUIAutomationElement **out)
{
    return uia_selection_item_pattern_get_container(iface, TRUE, out);
}

static const IUIAutomationSelectionItemPatternVtbl uia_selection_item_pattern_vtbl =
{
    uia_selection_item_pattern_QueryInterface,
    uia_selection_item_pattern_AddRef,
    uia_selection_item_pattern_Release,
    uia_selection_item_pattern_Select,
    uia_selection_item_pattern_AddToSelection,
    uia_selection_item_pattern_RemoveFromSelection,
    uia_selection_item_pattern_get_CurrentIsSelected,
    uia_selection_item_pattern_get_CurrentSelectionContainer,
    uia_selection_item_pattern_get_CachedIsSelected,
    uia_selection_item_pattern_get_CachedSelectionContainer,
};

static HRESULT create_uia_selection_item_pattern(IUnknown *provider, IUIAutomationElement9 *element,
        BOOL cached_provider, IUnknown **out)
{
    struct uia_selection_item_pattern *pattern;
    HRESULT hr;

    if (!(pattern = calloc(1, sizeof(*pattern))))
        return E_OUTOFMEMORY;
    hr = IUnknown_QueryInterface(provider, &IID_ISelectionItemProvider, (void **)&pattern->provider);
    if (FAILED(hr))
    {
        free(pattern);
        return hr;
    }

    pattern->IUIAutomationSelectionItemPattern_iface.lpVtbl = &uia_selection_item_pattern_vtbl;
    pattern->ref = 1;
    pattern->element = element;
    pattern->cached_provider = cached_provider;
    IUIAutomationElement9_AddRef(element);
    *out = (IUnknown *)pattern;
    return S_OK;
}

struct uia_selection_pattern
{
    IUIAutomationSelectionPattern2 IUIAutomationSelectionPattern2_iface;
    LONG ref;
    IUnknown *provider;
    PATTERNID id;
    IUIAutomationElement9 *element;
    BOOL cached_provider;
};

static struct uia_selection_pattern *impl_from_IUIAutomationSelectionPattern2(IUIAutomationSelectionPattern2 *iface)
{
    return CONTAINING_RECORD(iface, struct uia_selection_pattern, IUIAutomationSelectionPattern2_iface);
}

static HRESULT WINAPI uia_selection_pattern_QueryInterface(IUIAutomationSelectionPattern2 *iface,
        REFIID iid, void **out)
{
    struct uia_selection_pattern *pattern = impl_from_IUIAutomationSelectionPattern2(iface);

    if (!out)
        return E_POINTER;
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IUIAutomationSelectionPattern) &&
            !(pattern->id == UIA_SelectionPattern2Id && IsEqualIID(iid, &IID_IUIAutomationSelectionPattern2)))
        return E_NOINTERFACE;
    *out = iface;
    IUIAutomationSelectionPattern2_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI uia_selection_pattern_AddRef(IUIAutomationSelectionPattern2 *iface)
{
    return InterlockedIncrement(&impl_from_IUIAutomationSelectionPattern2(iface)->ref);
}

static ULONG WINAPI uia_selection_pattern_Release(IUIAutomationSelectionPattern2 *iface)
{
    struct uia_selection_pattern *pattern = impl_from_IUIAutomationSelectionPattern2(iface);
    ULONG ref = InterlockedDecrement(&pattern->ref);

    if (!ref)
    {
        IUnknown_Release(pattern->provider);
        IUIAutomationElement9_Release(pattern->element);
        free(pattern);
    }
    return ref;
}

static HRESULT uia_selection_pattern_get_provider(struct uia_selection_pattern *pattern, IUnknown **out)
{
    if (pattern->cached_provider)
        return uia_cached_pattern_get_live_provider(pattern->element, pattern->id, out);
    IUnknown_AddRef(pattern->provider);
    *out = pattern->provider;
    return S_OK;
}

static HRESULT WINAPI uia_selection_pattern_GetCurrentSelection(IUIAutomationSelectionPattern2 *iface,
        IUIAutomationElementArray **out)
{
    struct uia_selection_pattern *pattern = impl_from_IUIAutomationSelectionPattern2(iface);
    struct uia_element *element = impl_from_IUIAutomationElement9(pattern->element);
    IUnknown *provider = NULL;
    SAFEARRAY *selection = NULL;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    *out = NULL;
    hr = uia_selection_pattern_get_provider(pattern, &provider);
    if (SUCCEEDED(hr) && provider)
        hr = ISelectionProvider_GetSelection((ISelectionProvider *)provider, &selection);
    if (provider)
        IUnknown_Release(provider);
    if (!uia_is_pattern_property_error(hr))
        hr = create_uia_element_array_from_providers(SUCCEEDED(hr) ? selection : NULL, element->from_cui8, out);
    SafeArrayDestroy(selection);
    return hr;
}

static HRESULT WINAPI uia_selection_pattern_GetCachedSelection(IUIAutomationSelectionPattern2 *iface,
        IUIAutomationElementArray **out)
{
    return get_cached_pattern_element_array(impl_from_IUIAutomationSelectionPattern2(iface)->element,
            UIA_SelectionSelectionPropertyId, out);
}

static HRESULT uia_selection_pattern_get_bool(IUIAutomationSelectionPattern2 *iface, PROPERTYID id,
        BOOL cached, BOOL *out)
{
    struct uia_selection_pattern *pattern = impl_from_IUIAutomationSelectionPattern2(iface);
    IUnknown *provider = NULL;
    BOOL value = FALSE;
    VARIANT property;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    if (cached)
    {
        VariantInit(&property);
        hr = IUIAutomationElement9_GetCachedPropertyValueEx(pattern->element, id, FALSE, &property);
        if (SUCCEEDED(hr))
            *out = V_VT(&property) == VT_BOOL && V_BOOL(&property) != VARIANT_FALSE;
        VariantClear(&property);
        return hr;
    }

    hr = uia_selection_pattern_get_provider(pattern, &provider);
    if (SUCCEEDED(hr) && provider)
        hr = uia_selection_get_bool((ISelectionProvider *)provider, id, &value);
    if (provider)
        IUnknown_Release(provider);
    if (uia_is_pattern_property_error(hr))
        return hr;
    *out = SUCCEEDED(hr) && value;
    return S_OK;
}

static HRESULT WINAPI uia_selection_pattern_get_CurrentCanSelectMultiple(IUIAutomationSelectionPattern2 *iface, BOOL *out)
{
    return uia_selection_pattern_get_bool(iface, UIA_SelectionCanSelectMultiplePropertyId, FALSE, out);
}

static HRESULT WINAPI uia_selection_pattern_get_CurrentIsSelectionRequired(IUIAutomationSelectionPattern2 *iface, BOOL *out)
{
    return uia_selection_pattern_get_bool(iface, UIA_SelectionIsSelectionRequiredPropertyId, FALSE, out);
}

static HRESULT WINAPI uia_selection_pattern_get_CachedCanSelectMultiple(IUIAutomationSelectionPattern2 *iface, BOOL *out)
{
    return uia_selection_pattern_get_bool(iface, UIA_SelectionCanSelectMultiplePropertyId, TRUE, out);
}

static HRESULT WINAPI uia_selection_pattern_get_CachedIsSelectionRequired(IUIAutomationSelectionPattern2 *iface, BOOL *out)
{
    return uia_selection_pattern_get_bool(iface, UIA_SelectionIsSelectionRequiredPropertyId, TRUE, out);
}

static HRESULT uia_selection_pattern_get_property(IUIAutomationSelectionPattern2 *iface, PROPERTYID id,
        BOOL cached, VARIANT *value)
{
    struct uia_selection_pattern *pattern = impl_from_IUIAutomationSelectionPattern2(iface);
    IUnknown *provider = NULL;
    HRESULT hr;

    VariantInit(value);
    if (cached)
        return IUIAutomationElement9_GetCachedPropertyValue(pattern->element, id, value);

    hr = uia_selection_pattern_get_provider(pattern, &provider);
    if (SUCCEEDED(hr) && provider)
        hr = uia_get_selection2_property((ISelectionProvider2 *)provider, id, FALSE, FALSE, value);
    if (provider)
        IUnknown_Release(provider);
    if (uia_is_pattern_property_error(hr))
        return hr;
    if (SUCCEEDED(hr) && id != UIA_Selection2ItemCountPropertyId && V_VT(value) != VT_EMPTY)
        return get_element_variant_from_node_variant(value,
                impl_from_IUIAutomationElement9(pattern->element)->from_cui8, UIAutomationType_Element);
    return S_OK;
}

static HRESULT uia_selection_pattern_get_item(IUIAutomationSelectionPattern2 *iface, PROPERTYID id,
        BOOL cached, IUIAutomationElement **out)
{
    VARIANT value;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    *out = NULL;
    hr = uia_selection_pattern_get_property(iface, id, cached, &value);
    if (SUCCEEDED(hr) && V_VT(&value) == VT_UNKNOWN && V_UNKNOWN(&value))
        hr = IUnknown_QueryInterface(V_UNKNOWN(&value), &IID_IUIAutomationElement, (void **)out);
    VariantClear(&value);
    return hr;
}

#define SELECTION2_ITEM_GETTERS(name) \
    static HRESULT WINAPI uia_selection_pattern_get_Current##name(IUIAutomationSelectionPattern2 *iface, \
            IUIAutomationElement **out) \
    { \
        return uia_selection_pattern_get_item(iface, UIA_Selection2##name##PropertyId, FALSE, out); \
    } \
    static HRESULT WINAPI uia_selection_pattern_get_Cached##name(IUIAutomationSelectionPattern2 *iface, \
            IUIAutomationElement **out) \
    { \
        return uia_selection_pattern_get_item(iface, UIA_Selection2##name##PropertyId, TRUE, out); \
    }

SELECTION2_ITEM_GETTERS(FirstSelectedItem)
SELECTION2_ITEM_GETTERS(LastSelectedItem)
SELECTION2_ITEM_GETTERS(CurrentSelectedItem)

#undef SELECTION2_ITEM_GETTERS

static HRESULT uia_selection_pattern_get_count(IUIAutomationSelectionPattern2 *iface, BOOL cached, int *out)
{
    VARIANT value;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    hr = uia_selection_pattern_get_property(iface, UIA_Selection2ItemCountPropertyId, cached, &value);
    if (SUCCEEDED(hr))
        *out = V_VT(&value) == VT_I4 ? V_I4(&value) : 0;
    VariantClear(&value);
    return hr;
}

static HRESULT WINAPI uia_selection_pattern_get_CurrentItemCount(IUIAutomationSelectionPattern2 *iface, int *out)
{
    return uia_selection_pattern_get_count(iface, FALSE, out);
}

static HRESULT WINAPI uia_selection_pattern_get_CachedItemCount(IUIAutomationSelectionPattern2 *iface, int *out)
{
    return uia_selection_pattern_get_count(iface, TRUE, out);
}

static const IUIAutomationSelectionPattern2Vtbl uia_selection_pattern_vtbl =
{
    uia_selection_pattern_QueryInterface,
    uia_selection_pattern_AddRef,
    uia_selection_pattern_Release,
    uia_selection_pattern_GetCurrentSelection,
    uia_selection_pattern_get_CurrentCanSelectMultiple,
    uia_selection_pattern_get_CurrentIsSelectionRequired,
    uia_selection_pattern_GetCachedSelection,
    uia_selection_pattern_get_CachedCanSelectMultiple,
    uia_selection_pattern_get_CachedIsSelectionRequired,
    uia_selection_pattern_get_CurrentFirstSelectedItem,
    uia_selection_pattern_get_CurrentLastSelectedItem,
    uia_selection_pattern_get_CurrentCurrentSelectedItem,
    uia_selection_pattern_get_CurrentItemCount,
    uia_selection_pattern_get_CachedFirstSelectedItem,
    uia_selection_pattern_get_CachedLastSelectedItem,
    uia_selection_pattern_get_CachedCurrentSelectedItem,
    uia_selection_pattern_get_CachedItemCount,
};

static HRESULT create_uia_selection_pattern(PATTERNID id, IUnknown *provider, IUIAutomationElement9 *element,
        BOOL cached_provider, IUnknown **out)
{
    REFIID iid = id == UIA_SelectionPattern2Id ? &IID_ISelectionProvider2 : &IID_ISelectionProvider;
    struct uia_selection_pattern *pattern;
    HRESULT hr;

    if (!(pattern = calloc(1, sizeof(*pattern))))
        return E_OUTOFMEMORY;
    hr = IUnknown_QueryInterface(provider, iid, (void **)&pattern->provider);
    if (FAILED(hr))
    {
        free(pattern);
        return hr;
    }

    pattern->IUIAutomationSelectionPattern2_iface.lpVtbl = &uia_selection_pattern_vtbl;
    pattern->ref = 1;
    pattern->id = id;
    pattern->element = element;
    pattern->cached_provider = cached_provider;
    IUIAutomationElement9_AddRef(element);
    *out = (IUnknown *)pattern;
    return S_OK;
}

static HRESULT WINAPI uia_legacy_pattern_GetCachedSelection(IUIAutomationLegacyIAccessiblePattern *iface,
        IUIAutomationElementArray **out)
{
    struct uia_legacy_pattern *pattern = impl_from_IUIAutomationLegacyIAccessiblePattern(iface);

    return get_cached_pattern_element_array(pattern->element, UIA_LegacyIAccessibleSelectionPropertyId, out);
}

static HRESULT WINAPI uia_legacy_pattern_GetIAccessible(IUIAutomationLegacyIAccessiblePattern *iface,
        IAccessible **out)
{
    struct uia_legacy_pattern *pattern = impl_from_IUIAutomationLegacyIAccessiblePattern(iface);

    if (!out)
        return E_POINTER;

    *out = NULL;
    return ILegacyIAccessibleProvider_GetIAccessible(pattern->provider, out);
}

static const IUIAutomationLegacyIAccessiblePatternVtbl uia_legacy_pattern_vtbl =
{
    uia_legacy_pattern_QueryInterface,
    uia_legacy_pattern_AddRef,
    uia_legacy_pattern_Release,
    uia_legacy_pattern_Select,
    uia_legacy_pattern_DoDefaultAction,
    uia_legacy_pattern_SetValue,
    uia_legacy_pattern_get_CurrentChildId,
    uia_legacy_pattern_get_CurrentName,
    uia_legacy_pattern_get_CurrentValue,
    uia_legacy_pattern_get_CurrentDescription,
    uia_legacy_pattern_get_CurrentRole,
    uia_legacy_pattern_get_CurrentState,
    uia_legacy_pattern_get_CurrentHelp,
    uia_legacy_pattern_get_CurrentKeyboardShortcut,
    uia_legacy_pattern_GetCurrentSelection,
    uia_legacy_pattern_get_CurrentDefaultAction,
    uia_legacy_pattern_get_CachedChildId,
    uia_legacy_pattern_get_CachedName,
    uia_legacy_pattern_get_CachedValue,
    uia_legacy_pattern_get_CachedDescription,
    uia_legacy_pattern_get_CachedRole,
    uia_legacy_pattern_get_CachedState,
    uia_legacy_pattern_get_CachedHelp,
    uia_legacy_pattern_get_CachedKeyboardShortcut,
    uia_legacy_pattern_GetCachedSelection,
    uia_legacy_pattern_get_CachedDefaultAction,
    uia_legacy_pattern_GetIAccessible,
};

static HRESULT create_uia_legacy_pattern(IUnknown *provider, IUIAutomationElement9 *element,
        IUnknown **out)
{
    struct uia_legacy_pattern *pattern;
    HRESULT hr;

    if (!(pattern = calloc(1, sizeof(*pattern))))
        return E_OUTOFMEMORY;

    hr = IUnknown_QueryInterface(provider, &IID_ILegacyIAccessibleProvider, (void **)&pattern->provider);
    if (FAILED(hr))
    {
        free(pattern);
        return hr;
    }

    pattern->IUIAutomationLegacyIAccessiblePattern_iface.lpVtbl = &uia_legacy_pattern_vtbl;
    pattern->ref = 1;
    pattern->from_cui8 = impl_from_IUIAutomationElement9(element)->from_cui8;
    pattern->element = element;
    IUIAutomationElement9_AddRef(element);
    *out = (IUnknown *)pattern;
    return S_OK;
}

struct uia_spreadsheet_pattern
{
    IUIAutomationSpreadsheetPattern IUIAutomationSpreadsheetPattern_iface;
    LONG ref;
    ISpreadsheetProvider *provider;
    IUIAutomationElement9 *element;
    BOOL cached_provider;
};

static struct uia_spreadsheet_pattern *impl_from_IUIAutomationSpreadsheetPattern(IUIAutomationSpreadsheetPattern *iface)
{
    return CONTAINING_RECORD(iface, struct uia_spreadsheet_pattern, IUIAutomationSpreadsheetPattern_iface);
}

static HRESULT WINAPI uia_spreadsheet_pattern_QueryInterface(IUIAutomationSpreadsheetPattern *iface,
        REFIID riid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(riid, &IID_IUnknown) && !IsEqualIID(riid, &IID_IUIAutomationSpreadsheetPattern))
        return E_NOINTERFACE;

    *out = iface;
    IUIAutomationSpreadsheetPattern_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI uia_spreadsheet_pattern_AddRef(IUIAutomationSpreadsheetPattern *iface)
{
    return InterlockedIncrement(&impl_from_IUIAutomationSpreadsheetPattern(iface)->ref);
}

static ULONG WINAPI uia_spreadsheet_pattern_Release(IUIAutomationSpreadsheetPattern *iface)
{
    struct uia_spreadsheet_pattern *pattern = impl_from_IUIAutomationSpreadsheetPattern(iface);
    ULONG ref = InterlockedDecrement(&pattern->ref);

    if (!ref)
    {
        IUIAutomationElement9_Release(pattern->element);
        ISpreadsheetProvider_Release(pattern->provider);
        free(pattern);
    }
    return ref;
}

static HRESULT WINAPI uia_spreadsheet_pattern_GetItemByName(IUIAutomationSpreadsheetPattern *iface,
        BSTR name, IUIAutomationElement **out)
{
    struct uia_spreadsheet_pattern *pattern = impl_from_IUIAutomationSpreadsheetPattern(iface);
    IRawElementProviderSimple *item = NULL;
    IUnknown *provider;
    HUIANODE node;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    *out = NULL;

    if (pattern->cached_provider)
    {
        hr = uia_cached_pattern_get_live_provider(pattern->element, UIA_SpreadsheetPatternId, &provider);
        if (FAILED(hr) || !provider)
            return hr;
        hr = ISpreadsheetProvider_GetItemByName((ISpreadsheetProvider *)provider, name, &item);
        IUnknown_Release(provider);
    }
    else
        hr = ISpreadsheetProvider_GetItemByName(pattern->provider, name, &item);

    if (SUCCEEDED(hr))
    {
        hr = item ? UiaNodeFromProvider(item, &node) : S_OK;
        if (SUCCEEDED(hr) && item)
        {
            hr = create_uia_element(out, impl_from_IUIAutomationElement9(pattern->element)->from_cui8, node);
            if (FAILED(hr))
                UiaNodeRelease(node);
        }
    }
    if (item)
        IRawElementProviderSimple_Release(item);
    return hr;
}

static const IUIAutomationSpreadsheetPatternVtbl uia_spreadsheet_pattern_vtbl =
{
    uia_spreadsheet_pattern_QueryInterface,
    uia_spreadsheet_pattern_AddRef,
    uia_spreadsheet_pattern_Release,
    uia_spreadsheet_pattern_GetItemByName,
};

static HRESULT create_uia_spreadsheet_pattern(IUnknown *provider, IUIAutomationElement9 *element,
        BOOL cached_provider, IUnknown **out)
{
    struct uia_spreadsheet_pattern *pattern;
    HRESULT hr;

    if (!(pattern = calloc(1, sizeof(*pattern))))
        return E_OUTOFMEMORY;

    hr = IUnknown_QueryInterface(provider, &IID_ISpreadsheetProvider, (void **)&pattern->provider);
    if (FAILED(hr))
    {
        free(pattern);
        return hr;
    }

    pattern->IUIAutomationSpreadsheetPattern_iface.lpVtbl = &uia_spreadsheet_pattern_vtbl;
    pattern->ref = 1;
    pattern->element = element;
    pattern->cached_provider = cached_provider;
    IUIAutomationElement9_AddRef(element);
    *out = (IUnknown *)pattern;
    return S_OK;
}

struct uia_dragdrop_pattern
{
    union
    {
        IUIAutomationDragPattern drag;
        IUIAutomationDropTargetPattern target;
    } iface;
    LONG ref;
    IUIAutomationElement9 *element;
};

#define DRAGDROP_INTERFACE(type, name, member) \
static struct uia_dragdrop_pattern *impl_from_##type(type *iface) \
{ \
    return CONTAINING_RECORD(iface, struct uia_dragdrop_pattern, iface.member); \
} \
static HRESULT WINAPI name##_QueryInterface(type *iface, REFIID riid, void **out) \
{ \
    *out = NULL; \
    if (!IsEqualIID(riid, &IID_IUnknown) && !IsEqualIID(riid, &IID_##type)) \
        return E_NOINTERFACE; \
    *out = iface; \
    InterlockedIncrement(&impl_from_##type(iface)->ref); \
    return S_OK; \
} \
static ULONG WINAPI name##_AddRef(type *iface) \
{ \
    return InterlockedIncrement(&impl_from_##type(iface)->ref); \
} \
static ULONG WINAPI name##_Release(type *iface) \
{ \
    struct uia_dragdrop_pattern *pattern = impl_from_##type(iface); \
    ULONG ref = InterlockedDecrement(&pattern->ref); \
    if (!ref) \
    { \
        IUIAutomationElement9_Release(pattern->element); \
        free(pattern); \
    } \
    return ref; \
}

DRAGDROP_INTERFACE(IUIAutomationDragPattern, uia_drag_pattern, drag)
DRAGDROP_INTERFACE(IUIAutomationDropTargetPattern, uia_drop_target_pattern, target)

#undef DRAGDROP_INTERFACE

static HRESULT uia_dragdrop_get_property(struct uia_dragdrop_pattern *pattern, PROPERTYID id, BOOL cached,
        VARIANT *out)
{
    VariantInit(out);
    if (cached)
        return IUIAutomationElement9_GetCachedPropertyValue(pattern->element, id, out);
    return IUIAutomationElement9_GetCurrentPropertyValue(pattern->element, id, out);
}

static HRESULT uia_dragdrop_get_string(struct uia_dragdrop_pattern *pattern, PROPERTYID id, BOOL cached, BSTR *out)
{
    VARIANT value;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    hr = uia_dragdrop_get_property(pattern, id, cached, &value);
    if (SUCCEEDED(hr))
    {
        if (V_VT(&value) == VT_BSTR && V_BSTR(&value))
        {
            *out = V_BSTR(&value);
            V_VT(&value) = VT_EMPTY;
        }
        else if (!(*out = SysAllocString(L"")))
            hr = E_OUTOFMEMORY;
    }
    VariantClear(&value);
    return hr;
}

static HRESULT uia_dragdrop_get_strings(struct uia_dragdrop_pattern *pattern, PROPERTYID id, BOOL cached,
        SAFEARRAY **out)
{
    VARIANT value;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    hr = uia_dragdrop_get_property(pattern, id, cached, &value);
    if (SUCCEEDED(hr))
    {
        if (V_VT(&value) == (VT_BSTR | VT_ARRAY) && V_ARRAY(&value))
        {
            *out = V_ARRAY(&value);
            V_VT(&value) = VT_EMPTY;
        }
        else if (!(*out = SafeArrayCreateVector(VT_BSTR, 0, 0)))
            hr = E_OUTOFMEMORY;
    }
    VariantClear(&value);
    return hr;
}

static HRESULT uia_drag_get_grabbed(IUIAutomationDragPattern *iface, BOOL cached, BOOL *out)
{
    VARIANT value;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    hr = uia_dragdrop_get_property(impl_from_IUIAutomationDragPattern(iface), UIA_DragIsGrabbedPropertyId,
            cached, &value);
    if (SUCCEEDED(hr))
        *out = V_VT(&value) == VT_BOOL && V_BOOL(&value) != VARIANT_FALSE;
    VariantClear(&value);
    return hr;
}

static HRESULT WINAPI uia_drag_pattern_get_CurrentIsGrabbed(IUIAutomationDragPattern *iface, BOOL *out)
{
    return uia_drag_get_grabbed(iface, FALSE, out);
}

static HRESULT WINAPI uia_drag_pattern_get_CachedIsGrabbed(IUIAutomationDragPattern *iface, BOOL *out)
{
    return uia_drag_get_grabbed(iface, TRUE, out);
}

#define DRAGDROP_GETTERS(type, prefix, name, property, helper, output) \
static HRESULT WINAPI prefix##_get_Current##name(type *iface, output *out) \
{ \
    return helper(impl_from_##type(iface), property, FALSE, out); \
} \
static HRESULT WINAPI prefix##_get_Cached##name(type *iface, output *out) \
{ \
    return helper(impl_from_##type(iface), property, TRUE, out); \
}

DRAGDROP_GETTERS(IUIAutomationDragPattern, uia_drag_pattern, DropEffect,
        UIA_DragDropEffectPropertyId, uia_dragdrop_get_string, BSTR)
DRAGDROP_GETTERS(IUIAutomationDragPattern, uia_drag_pattern, DropEffects,
        UIA_DragDropEffectsPropertyId, uia_dragdrop_get_strings, SAFEARRAY *)
DRAGDROP_GETTERS(IUIAutomationDropTargetPattern, uia_drop_target_pattern, DropTargetEffect,
        UIA_DropTargetDropTargetEffectPropertyId, uia_dragdrop_get_string, BSTR)
DRAGDROP_GETTERS(IUIAutomationDropTargetPattern, uia_drop_target_pattern, DropTargetEffects,
        UIA_DropTargetDropTargetEffectsPropertyId, uia_dragdrop_get_strings, SAFEARRAY *)

#undef DRAGDROP_GETTERS

static HRESULT WINAPI uia_drag_pattern_GetCurrentGrabbedItems(IUIAutomationDragPattern *iface,
        IUIAutomationElementArray **out)
{
    struct uia_dragdrop_pattern *pattern = impl_from_IUIAutomationDragPattern(iface);
    VARIANT value;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    hr = uia_dragdrop_get_property(pattern, UIA_DragGrabbedItemsPropertyId, FALSE, &value);
    if (SUCCEEDED(hr))
    {
        hr = E_NOINTERFACE;
        if (V_VT(&value) == VT_UNKNOWN && V_UNKNOWN(&value))
            hr = IUnknown_QueryInterface(V_UNKNOWN(&value), &IID_IUIAutomationElementArray, (void **)out);
        if (hr == E_NOINTERFACE)
            hr = create_uia_element_array_iface(out, 0);
    }
    VariantClear(&value);
    return hr;
}

static HRESULT WINAPI uia_drag_pattern_GetCachedGrabbedItems(IUIAutomationDragPattern *iface,
        IUIAutomationElementArray **out)
{
    return get_cached_pattern_element_array(impl_from_IUIAutomationDragPattern(iface)->element,
            UIA_DragGrabbedItemsPropertyId, out);
}

static const IUIAutomationDragPatternVtbl uia_drag_pattern_vtbl =
{
    uia_drag_pattern_QueryInterface,
    uia_drag_pattern_AddRef,
    uia_drag_pattern_Release,
    uia_drag_pattern_get_CurrentIsGrabbed,
    uia_drag_pattern_get_CachedIsGrabbed,
    uia_drag_pattern_get_CurrentDropEffect,
    uia_drag_pattern_get_CachedDropEffect,
    uia_drag_pattern_get_CurrentDropEffects,
    uia_drag_pattern_get_CachedDropEffects,
    uia_drag_pattern_GetCurrentGrabbedItems,
    uia_drag_pattern_GetCachedGrabbedItems,
};

static const IUIAutomationDropTargetPatternVtbl uia_drop_target_pattern_vtbl =
{
    uia_drop_target_pattern_QueryInterface,
    uia_drop_target_pattern_AddRef,
    uia_drop_target_pattern_Release,
    uia_drop_target_pattern_get_CurrentDropTargetEffect,
    uia_drop_target_pattern_get_CachedDropTargetEffect,
    uia_drop_target_pattern_get_CurrentDropTargetEffects,
    uia_drop_target_pattern_get_CachedDropTargetEffects,
};

static HRESULT create_uia_dragdrop_pattern(PATTERNID id, IUIAutomationElement9 *element, IUnknown **out)
{
    struct uia_dragdrop_pattern *pattern;

    if (!(pattern = calloc(1, sizeof(*pattern))))
        return E_OUTOFMEMORY;

    if (id == UIA_DragPatternId)
        pattern->iface.drag.lpVtbl = &uia_drag_pattern_vtbl;
    else
        pattern->iface.target.lpVtbl = &uia_drop_target_pattern_vtbl;
    pattern->ref = 1;
    pattern->element = element;
    IUIAutomationElement9_AddRef(element);
    *out = (IUnknown *)pattern;
    return S_OK;
}

struct uia_spreadsheet_item_pattern
{
    IUIAutomationSpreadsheetItemPattern IUIAutomationSpreadsheetItemPattern_iface;
    LONG ref;
    ISpreadsheetItemProvider *provider;
    IUIAutomationElement9 *element;
    BOOL cached_provider;
};

static struct uia_spreadsheet_item_pattern *impl_from_IUIAutomationSpreadsheetItemPattern(
        IUIAutomationSpreadsheetItemPattern *iface)
{
    return CONTAINING_RECORD(iface, struct uia_spreadsheet_item_pattern, IUIAutomationSpreadsheetItemPattern_iface);
}

static HRESULT WINAPI uia_spreadsheet_item_pattern_QueryInterface(IUIAutomationSpreadsheetItemPattern *iface,
        REFIID riid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(riid, &IID_IUnknown) && !IsEqualIID(riid, &IID_IUIAutomationSpreadsheetItemPattern))
        return E_NOINTERFACE;

    *out = iface;
    IUIAutomationSpreadsheetItemPattern_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI uia_spreadsheet_item_pattern_AddRef(IUIAutomationSpreadsheetItemPattern *iface)
{
    return InterlockedIncrement(&impl_from_IUIAutomationSpreadsheetItemPattern(iface)->ref);
}

static ULONG WINAPI uia_spreadsheet_item_pattern_Release(IUIAutomationSpreadsheetItemPattern *iface)
{
    struct uia_spreadsheet_item_pattern *pattern = impl_from_IUIAutomationSpreadsheetItemPattern(iface);
    ULONG ref = InterlockedDecrement(&pattern->ref);

    if (!ref)
    {
        IUIAutomationElement9_Release(pattern->element);
        ISpreadsheetItemProvider_Release(pattern->provider);
        free(pattern);
    }
    return ref;
}

static HRESULT uia_spreadsheet_item_get_live_provider(struct uia_spreadsheet_item_pattern *pattern, IUnknown **out)
{
    if (pattern->cached_provider)
        return uia_cached_pattern_get_live_provider(pattern->element, UIA_SpreadsheetItemPatternId, out);

    ISpreadsheetItemProvider_AddRef(pattern->provider);
    *out = (IUnknown *)pattern->provider;
    return S_OK;
}

static HRESULT uia_spreadsheet_item_get_property(IUIAutomationSpreadsheetItemPattern *iface,
        PROPERTYID id, BOOL cached, VARIANT *out)
{
    struct uia_spreadsheet_item_pattern *pattern = impl_from_IUIAutomationSpreadsheetItemPattern(iface);
    IUnknown *provider;
    HRESULT hr;

    VariantInit(out);
    if (cached)
        return IUIAutomationElement9_GetCachedPropertyValue(pattern->element, id, out);

    hr = uia_spreadsheet_item_get_live_provider(pattern, &provider);
    if (SUCCEEDED(hr) && provider)
        hr = uia_get_spreadsheet_item_property((ISpreadsheetItemProvider *)provider, id, out);
    if (provider)
        IUnknown_Release(provider);
    return uia_is_pattern_property_error(hr) ? hr : S_OK;
}

static HRESULT uia_spreadsheet_item_get_formula(IUIAutomationSpreadsheetItemPattern *iface, BOOL cached, BSTR *out)
{
    VARIANT value;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    hr = uia_spreadsheet_item_get_property(iface, UIA_SpreadsheetItemFormulaPropertyId, cached, &value);
    if (SUCCEEDED(hr))
    {
        if (V_VT(&value) == VT_BSTR)
        {
            *out = V_BSTR(&value);
            V_VT(&value) = VT_EMPTY;
        }
        else
        {
            BSTR empty = SysAllocString(L"");

            if (empty)
                *out = empty;
            else
                hr = E_OUTOFMEMORY;
        }
    }
    VariantClear(&value);
    return hr;
}

static HRESULT uia_spreadsheet_item_get_types(IUIAutomationSpreadsheetItemPattern *iface, BOOL cached, SAFEARRAY **out)
{
    SAFEARRAY *array;
    VARIANT value;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    hr = uia_spreadsheet_item_get_property(iface, UIA_SpreadsheetItemAnnotationTypesPropertyId, cached, &value);
    if (SUCCEEDED(hr))
    {
        if (V_VT(&value) == (VT_I4 | VT_ARRAY))
        {
            *out = V_ARRAY(&value);
            V_VT(&value) = VT_EMPTY;
        }
        else if ((array = SafeArrayCreateVector(VT_I4, 0, 0)))
            *out = array;
        else
            hr = E_OUTOFMEMORY;
    }
    VariantClear(&value);
    return hr;
}

static HRESULT uia_spreadsheet_item_get_objects(IUIAutomationSpreadsheetItemPattern *iface, BOOL cached,
        IUIAutomationElementArray **out)
{
    struct uia_spreadsheet_item_pattern *pattern = impl_from_IUIAutomationSpreadsheetItemPattern(iface);
    IUIAutomationElementArray *result = NULL;
    SAFEARRAY *objects = NULL;
    IUnknown *provider;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    if (cached)
        hr = get_cached_pattern_element_array(pattern->element, UIA_SpreadsheetItemAnnotationObjectsPropertyId, &result);
    else
    {
        hr = uia_spreadsheet_item_get_live_provider(pattern, &provider);
        if (SUCCEEDED(hr) && provider)
            hr = ISpreadsheetItemProvider_GetAnnotationObjects((ISpreadsheetItemProvider *)provider, &objects);
        if (provider)
            IUnknown_Release(provider);
        if (!uia_is_pattern_property_error(hr))
            hr = create_uia_element_array_from_providers(SUCCEEDED(hr) ? objects : NULL,
                    impl_from_IUIAutomationElement9(pattern->element)->from_cui8, &result);
        SafeArrayDestroy(objects);
    }
    if (SUCCEEDED(hr))
        *out = result;
    return hr;
}

static HRESULT WINAPI uia_spreadsheet_item_get_CurrentFormula(IUIAutomationSpreadsheetItemPattern *iface, BSTR *out)
{
    return uia_spreadsheet_item_get_formula(iface, FALSE, out);
}

static HRESULT WINAPI uia_spreadsheet_item_get_CachedFormula(IUIAutomationSpreadsheetItemPattern *iface, BSTR *out)
{
    return uia_spreadsheet_item_get_formula(iface, TRUE, out);
}

static HRESULT WINAPI uia_spreadsheet_item_GetCurrentAnnotationTypes(IUIAutomationSpreadsheetItemPattern *iface,
        SAFEARRAY **out)
{
    return uia_spreadsheet_item_get_types(iface, FALSE, out);
}

static HRESULT WINAPI uia_spreadsheet_item_GetCachedAnnotationTypes(IUIAutomationSpreadsheetItemPattern *iface,
        SAFEARRAY **out)
{
    return uia_spreadsheet_item_get_types(iface, TRUE, out);
}

static HRESULT WINAPI uia_spreadsheet_item_GetCurrentAnnotationObjects(IUIAutomationSpreadsheetItemPattern *iface,
        IUIAutomationElementArray **out)
{
    return uia_spreadsheet_item_get_objects(iface, FALSE, out);
}

static HRESULT WINAPI uia_spreadsheet_item_GetCachedAnnotationObjects(IUIAutomationSpreadsheetItemPattern *iface,
        IUIAutomationElementArray **out)
{
    return uia_spreadsheet_item_get_objects(iface, TRUE, out);
}

static const IUIAutomationSpreadsheetItemPatternVtbl uia_spreadsheet_item_pattern_vtbl =
{
    uia_spreadsheet_item_pattern_QueryInterface,
    uia_spreadsheet_item_pattern_AddRef,
    uia_spreadsheet_item_pattern_Release,
    uia_spreadsheet_item_get_CurrentFormula,
    uia_spreadsheet_item_GetCurrentAnnotationObjects,
    uia_spreadsheet_item_GetCurrentAnnotationTypes,
    uia_spreadsheet_item_get_CachedFormula,
    uia_spreadsheet_item_GetCachedAnnotationObjects,
    uia_spreadsheet_item_GetCachedAnnotationTypes,
};

static HRESULT create_uia_spreadsheet_item_pattern(IUnknown *provider, IUIAutomationElement9 *element,
        BOOL cached_provider, IUnknown **out)
{
    struct uia_spreadsheet_item_pattern *pattern;
    HRESULT hr;

    if (!(pattern = calloc(1, sizeof(*pattern))))
        return E_OUTOFMEMORY;

    hr = IUnknown_QueryInterface(provider, &IID_ISpreadsheetItemProvider, (void **)&pattern->provider);
    if (FAILED(hr))
    {
        free(pattern);
        return hr;
    }

    pattern->IUIAutomationSpreadsheetItemPattern_iface.lpVtbl = &uia_spreadsheet_item_pattern_vtbl;
    pattern->ref = 1;
    pattern->element = element;
    pattern->cached_provider = cached_provider;
    IUIAutomationElement9_AddRef(element);
    *out = (IUnknown *)pattern;
    return S_OK;
}

struct uia_table_pattern
{
    union
    {
        IUIAutomationTablePattern table;
        IUIAutomationTableItemPattern item;
    } iface;
    LONG ref;
    IUnknown *provider;
    IUIAutomationElement9 *element;
    PATTERNID id;
    BOOL cached_provider;
};

static struct uia_table_pattern *impl_from_IUIAutomationTablePattern(IUIAutomationTablePattern *iface)
{
    return CONTAINING_RECORD(iface, struct uia_table_pattern, iface.table);
}

static struct uia_table_pattern *impl_from_IUIAutomationTableItemPattern(IUIAutomationTableItemPattern *iface)
{
    return CONTAINING_RECORD(iface, struct uia_table_pattern, iface.item);
}

static HRESULT WINAPI uia_table_pattern_QueryInterface(IUIAutomationTablePattern *iface, REFIID iid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IUIAutomationTablePattern))
        return E_NOINTERFACE;

    *out = iface;
    IUIAutomationTablePattern_AddRef(iface);
    return S_OK;
}

static HRESULT WINAPI uia_table_item_pattern_QueryInterface(IUIAutomationTableItemPattern *iface, REFIID iid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IUIAutomationTableItemPattern))
        return E_NOINTERFACE;

    *out = iface;
    IUIAutomationTableItemPattern_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI uia_table_pattern_AddRef(IUIAutomationTablePattern *iface)
{
    return InterlockedIncrement(&impl_from_IUIAutomationTablePattern(iface)->ref);
}

static ULONG WINAPI uia_table_item_pattern_AddRef(IUIAutomationTableItemPattern *iface)
{
    return InterlockedIncrement(&impl_from_IUIAutomationTableItemPattern(iface)->ref);
}

static ULONG uia_table_pattern_release(struct uia_table_pattern *pattern)
{
    ULONG ref = InterlockedDecrement(&pattern->ref);

    if (!ref)
    {
        IUIAutomationElement9_Release(pattern->element);
        IUnknown_Release(pattern->provider);
        free(pattern);
    }
    return ref;
}

static ULONG WINAPI uia_table_pattern_Release(IUIAutomationTablePattern *iface)
{
    return uia_table_pattern_release(impl_from_IUIAutomationTablePattern(iface));
}

static ULONG WINAPI uia_table_item_pattern_Release(IUIAutomationTableItemPattern *iface)
{
    return uia_table_pattern_release(impl_from_IUIAutomationTableItemPattern(iface));
}

static HRESULT uia_table_pattern_get_live_provider(struct uia_table_pattern *pattern, IUnknown **provider)
{
    if (pattern->cached_provider)
        return uia_cached_pattern_get_live_provider(pattern->element, pattern->id, provider);

    *provider = pattern->provider;
    IUnknown_AddRef(*provider);
    return S_OK;
}

static HRESULT uia_table_pattern_get_headers(struct uia_table_pattern *pattern, PROPERTYID id, BOOL cached,
        IUIAutomationElementArray **out)
{
    SAFEARRAY *headers = NULL;
    IUnknown *provider;
    HRESULT hr;

    if (cached)
        return get_cached_pattern_element_array(pattern->element, id, out);
    if (!out)
        return E_POINTER;
    *out = NULL;

    hr = uia_table_pattern_get_live_provider(pattern, &provider);
    if (SUCCEEDED(hr) && provider)
        hr = uia_get_table_headers(provider, id, &headers);
    if (provider)
        IUnknown_Release(provider);
    if (!uia_is_pattern_property_error(hr))
        hr = create_uia_element_array_from_providers(SUCCEEDED(hr) ? headers : NULL,
                impl_from_IUIAutomationElement9(pattern->element)->from_cui8, out);
    SafeArrayDestroy(headers);
    return hr;
}

static HRESULT uia_table_pattern_get_major(struct uia_table_pattern *pattern, BOOL cached, enum RowOrColumnMajor *out)
{
    enum RowOrColumnMajor major = RowOrColumnMajor_Indeterminate;
    IUnknown *provider;
    VARIANT value;
    HRESULT hr;

    if (!out)
        return E_POINTER;

    if (cached)
    {
        hr = IUIAutomationElement9_GetCachedPropertyValue(pattern->element, UIA_TableRowOrColumnMajorPropertyId, &value);
        if (SUCCEEDED(hr))
            *out = V_VT(&value) == VT_I4 ? V_I4(&value) : major;
        VariantClear(&value);
        return hr;
    }

    hr = uia_table_pattern_get_live_provider(pattern, &provider);
    if (SUCCEEDED(hr) && provider)
        hr = ITableProvider_get_RowOrColumnMajor((ITableProvider *)provider, &major);
    if (provider)
        IUnknown_Release(provider);
    if (uia_is_pattern_property_error(hr))
        return hr;
    *out = SUCCEEDED(hr) ? major : RowOrColumnMajor_Indeterminate;
    return S_OK;
}

static HRESULT WINAPI uia_table_pattern_GetCurrentRowHeaders(IUIAutomationTablePattern *iface,
        IUIAutomationElementArray **out)
{
    return uia_table_pattern_get_headers(impl_from_IUIAutomationTablePattern(iface), UIA_TableRowHeadersPropertyId,
            FALSE, out);
}

static HRESULT WINAPI uia_table_pattern_GetCurrentColumnHeaders(IUIAutomationTablePattern *iface,
        IUIAutomationElementArray **out)
{
    return uia_table_pattern_get_headers(impl_from_IUIAutomationTablePattern(iface), UIA_TableColumnHeadersPropertyId,
            FALSE, out);
}

static HRESULT WINAPI uia_table_pattern_get_CurrentRowOrColumnMajor(IUIAutomationTablePattern *iface,
        enum RowOrColumnMajor *out)
{
    return uia_table_pattern_get_major(impl_from_IUIAutomationTablePattern(iface), FALSE, out);
}

static HRESULT WINAPI uia_table_pattern_GetCachedRowHeaders(IUIAutomationTablePattern *iface,
        IUIAutomationElementArray **out)
{
    return uia_table_pattern_get_headers(impl_from_IUIAutomationTablePattern(iface), UIA_TableRowHeadersPropertyId,
            TRUE, out);
}

static HRESULT WINAPI uia_table_pattern_GetCachedColumnHeaders(IUIAutomationTablePattern *iface,
        IUIAutomationElementArray **out)
{
    return uia_table_pattern_get_headers(impl_from_IUIAutomationTablePattern(iface), UIA_TableColumnHeadersPropertyId,
            TRUE, out);
}

static HRESULT WINAPI uia_table_pattern_get_CachedRowOrColumnMajor(IUIAutomationTablePattern *iface,
        enum RowOrColumnMajor *out)
{
    return uia_table_pattern_get_major(impl_from_IUIAutomationTablePattern(iface), TRUE, out);
}

static HRESULT WINAPI uia_table_item_pattern_GetCurrentRowHeaderItems(IUIAutomationTableItemPattern *iface,
        IUIAutomationElementArray **out)
{
    return uia_table_pattern_get_headers(impl_from_IUIAutomationTableItemPattern(iface),
            UIA_TableItemRowHeaderItemsPropertyId, FALSE, out);
}

static HRESULT WINAPI uia_table_item_pattern_GetCurrentColumnHeaderItems(IUIAutomationTableItemPattern *iface,
        IUIAutomationElementArray **out)
{
    return uia_table_pattern_get_headers(impl_from_IUIAutomationTableItemPattern(iface),
            UIA_TableItemColumnHeaderItemsPropertyId, FALSE, out);
}

static HRESULT WINAPI uia_table_item_pattern_GetCachedRowHeaderItems(IUIAutomationTableItemPattern *iface,
        IUIAutomationElementArray **out)
{
    return uia_table_pattern_get_headers(impl_from_IUIAutomationTableItemPattern(iface),
            UIA_TableItemRowHeaderItemsPropertyId, TRUE, out);
}

static HRESULT WINAPI uia_table_item_pattern_GetCachedColumnHeaderItems(IUIAutomationTableItemPattern *iface,
        IUIAutomationElementArray **out)
{
    return uia_table_pattern_get_headers(impl_from_IUIAutomationTableItemPattern(iface),
            UIA_TableItemColumnHeaderItemsPropertyId, TRUE, out);
}

static const IUIAutomationTablePatternVtbl uia_table_pattern_vtbl =
{
    uia_table_pattern_QueryInterface,
    uia_table_pattern_AddRef,
    uia_table_pattern_Release,
    uia_table_pattern_GetCurrentRowHeaders,
    uia_table_pattern_GetCurrentColumnHeaders,
    uia_table_pattern_get_CurrentRowOrColumnMajor,
    uia_table_pattern_GetCachedRowHeaders,
    uia_table_pattern_GetCachedColumnHeaders,
    uia_table_pattern_get_CachedRowOrColumnMajor,
};

static const IUIAutomationTableItemPatternVtbl uia_table_item_pattern_vtbl =
{
    uia_table_item_pattern_QueryInterface,
    uia_table_item_pattern_AddRef,
    uia_table_item_pattern_Release,
    uia_table_item_pattern_GetCurrentRowHeaderItems,
    uia_table_item_pattern_GetCurrentColumnHeaderItems,
    uia_table_item_pattern_GetCachedRowHeaderItems,
    uia_table_item_pattern_GetCachedColumnHeaderItems,
};

static HRESULT create_uia_table_pattern(PATTERNID id, IUnknown *provider, IUIAutomationElement9 *element,
        BOOL cached_provider, IUnknown **out)
{
    const IID *provider_iid = id == UIA_TablePatternId ? &IID_ITableProvider : &IID_ITableItemProvider;
    struct uia_table_pattern *pattern;
    HRESULT hr;

    if (!(pattern = calloc(1, sizeof(*pattern))))
        return E_OUTOFMEMORY;

    hr = IUnknown_QueryInterface(provider, provider_iid, (void **)&pattern->provider);
    if (FAILED(hr))
    {
        free(pattern);
        return hr;
    }

    pattern->ref = 1;
    pattern->element = element;
    pattern->id = id;
    pattern->cached_provider = cached_provider;
    IUIAutomationElement9_AddRef(element);
    if (id == UIA_TablePatternId)
        pattern->iface.table.lpVtbl = &uia_table_pattern_vtbl;
    else
        pattern->iface.item.lpVtbl = &uia_table_item_pattern_vtbl;
    *out = (IUnknown *)pattern;
    return S_OK;
}

static const IUIAutomationElement9Vtbl uia_element_vtbl;

struct uia_item_container_pattern
{
    IUIAutomationItemContainerPattern IUIAutomationItemContainerPattern_iface;
    LONG ref;
    IItemContainerProvider *provider;
    BOOL from_cui8;
};

static struct uia_item_container_pattern *impl_from_IUIAutomationItemContainerPattern(IUIAutomationItemContainerPattern *iface)
{
    return CONTAINING_RECORD(iface, struct uia_item_container_pattern, IUIAutomationItemContainerPattern_iface);
}

static HRESULT WINAPI uia_item_container_pattern_QueryInterface(IUIAutomationItemContainerPattern *iface, REFIID iid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IUIAutomationItemContainerPattern))
        return E_NOINTERFACE;

    *out = iface;
    IUIAutomationItemContainerPattern_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI uia_item_container_pattern_AddRef(IUIAutomationItemContainerPattern *iface)
{
    return InterlockedIncrement(&impl_from_IUIAutomationItemContainerPattern(iface)->ref);
}

static ULONG WINAPI uia_item_container_pattern_Release(IUIAutomationItemContainerPattern *iface)
{
    struct uia_item_container_pattern *pattern = impl_from_IUIAutomationItemContainerPattern(iface);
    ULONG ref = InterlockedDecrement(&pattern->ref);

    if (!ref)
    {
        IItemContainerProvider_Release(pattern->provider);
        free(pattern);
    }
    return ref;
}

static HRESULT WINAPI uia_item_container_pattern_FindItemByProperty(IUIAutomationItemContainerPattern *iface,
        IUIAutomationElement *start_after, PROPERTYID id, VARIANT value, IUIAutomationElement **out)
{
    struct uia_item_container_pattern *pattern = impl_from_IUIAutomationItemContainerPattern(iface);
    HUIANODE start_node = NULL, found;
    struct uia_element *start;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    *out = NULL;

    if (start_after)
    {
        if (start_after->lpVtbl != (const IUIAutomationElementVtbl *)&uia_element_vtbl)
            return E_POINTER;
        start = impl_from_IUIAutomationElement9((IUIAutomationElement9 *)start_after);
        if (!(start_node = start->node))
            return E_POINTER;
    }

    hr = uia_item_container_find_item(pattern->provider, start_node, id, value, &found);
    if (SUCCEEDED(hr) && found)
    {
        hr = create_uia_element(out, pattern->from_cui8, found);
        if (FAILED(hr))
            UiaNodeRelease(found);
    }
    return hr;
}

static const IUIAutomationItemContainerPatternVtbl uia_item_container_pattern_vtbl =
{
    uia_item_container_pattern_QueryInterface,
    uia_item_container_pattern_AddRef,
    uia_item_container_pattern_Release,
    uia_item_container_pattern_FindItemByProperty,
};

static HRESULT create_uia_item_container_pattern(IUnknown *provider, BOOL from_cui8, IUnknown **out)
{
    struct uia_item_container_pattern *pattern;
    HRESULT hr;

    if (!(pattern = calloc(1, sizeof(*pattern))))
        return E_OUTOFMEMORY;
    hr = IUnknown_QueryInterface(provider, &IID_IItemContainerProvider, (void **)&pattern->provider);
    if (FAILED(hr))
    {
        free(pattern);
        return hr;
    }

    pattern->IUIAutomationItemContainerPattern_iface.lpVtbl = &uia_item_container_pattern_vtbl;
    pattern->ref = 1;
    pattern->from_cui8 = from_cui8;
    *out = (IUnknown *)pattern;
    return S_OK;
}

struct uia_multiple_view_pattern
{
    IUIAutomationMultipleViewPattern IUIAutomationMultipleViewPattern_iface;
    LONG ref;
    IMultipleViewProvider *provider;
    IUIAutomationElement9 *element;
    BOOL cached_provider;
};

static struct uia_multiple_view_pattern *impl_from_IUIAutomationMultipleViewPattern(IUIAutomationMultipleViewPattern *iface)
{
    return CONTAINING_RECORD(iface, struct uia_multiple_view_pattern, IUIAutomationMultipleViewPattern_iface);
}

static HRESULT WINAPI uia_multiple_view_pattern_QueryInterface(IUIAutomationMultipleViewPattern *iface,
        REFIID iid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IUIAutomationMultipleViewPattern))
        return E_NOINTERFACE;

    *out = iface;
    IUIAutomationMultipleViewPattern_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI uia_multiple_view_pattern_AddRef(IUIAutomationMultipleViewPattern *iface)
{
    return InterlockedIncrement(&impl_from_IUIAutomationMultipleViewPattern(iface)->ref);
}

static ULONG WINAPI uia_multiple_view_pattern_Release(IUIAutomationMultipleViewPattern *iface)
{
    struct uia_multiple_view_pattern *pattern = impl_from_IUIAutomationMultipleViewPattern(iface);
    ULONG ref = InterlockedDecrement(&pattern->ref);

    if (!ref)
    {
        IUIAutomationElement9_Release(pattern->element);
        IMultipleViewProvider_Release(pattern->provider);
        free(pattern);
    }
    return ref;
}

static HRESULT WINAPI uia_multiple_view_pattern_GetViewName(IUIAutomationMultipleViewPattern *iface, int id, BSTR *out)
{
    struct uia_multiple_view_pattern *pattern = impl_from_IUIAutomationMultipleViewPattern(iface);
    BSTR name = NULL;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    *out = NULL;

    hr = IMultipleViewProvider_GetViewName(pattern->provider, id, &name);
    if (FAILED(hr))
    {
        SysFreeString(name);
        return hr;
    }

    *out = name;
    return S_OK;
}

static HRESULT WINAPI uia_multiple_view_pattern_SetCurrentView(IUIAutomationMultipleViewPattern *iface, int id)
{
    struct uia_multiple_view_pattern *pattern = impl_from_IUIAutomationMultipleViewPattern(iface);
    HRESULT hr = IMultipleViewProvider_SetCurrentView(pattern->provider, id);

    return SUCCEEDED(hr) ? S_OK : hr;
}

static HRESULT uia_multiple_view_pattern_get_property(IUIAutomationMultipleViewPattern *iface,
        PROPERTYID id, BOOL cached, VARIANT *out)
{
    struct uia_multiple_view_pattern *pattern = impl_from_IUIAutomationMultipleViewPattern(iface);
    IUnknown *provider;
    HRESULT hr;

    if (cached)
        return IUIAutomationElement9_GetCachedPropertyValue(pattern->element, id, out);

    VariantInit(out);
    if (pattern->cached_provider)
    {
        hr = uia_cached_pattern_get_live_provider(pattern->element, UIA_MultipleViewPatternId, &provider);
        if (SUCCEEDED(hr) && provider)
            hr = uia_get_multiple_view_property((IMultipleViewProvider *)provider, id, out);
        if (provider)
            IUnknown_Release(provider);
    }
    else
        hr = uia_get_multiple_view_property(pattern->provider, id, out);
    return uia_is_pattern_property_error(hr) ? hr : S_OK;
}

static HRESULT uia_multiple_view_pattern_get_view(IUIAutomationMultipleViewPattern *iface, BOOL cached, int *out)
{
    VARIANT value;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    hr = uia_multiple_view_pattern_get_property(iface, UIA_MultipleViewCurrentViewPropertyId, cached, &value);
    if (SUCCEEDED(hr))
        *out = V_VT(&value) == VT_I4 ? V_I4(&value) : 0;
    VariantClear(&value);
    return hr;
}

static HRESULT uia_multiple_view_pattern_get_views(IUIAutomationMultipleViewPattern *iface, BOOL cached, SAFEARRAY **out)
{
    VARIANT value;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    *out = NULL;
    hr = uia_multiple_view_pattern_get_property(iface, UIA_MultipleViewSupportedViewsPropertyId, cached, &value);
    if (SUCCEEDED(hr))
    {
        if (V_VT(&value) == (VT_I4 | VT_ARRAY))
        {
            *out = V_ARRAY(&value);
            VariantInit(&value);
        }
        else if (!(*out = SafeArrayCreateVector(VT_I4, 0, 0)))
            hr = E_OUTOFMEMORY;
    }
    VariantClear(&value);
    return hr;
}

static HRESULT WINAPI uia_multiple_view_pattern_get_CurrentCurrentView(IUIAutomationMultipleViewPattern *iface, int *out)
{
    return uia_multiple_view_pattern_get_view(iface, FALSE, out);
}

static HRESULT WINAPI uia_multiple_view_pattern_GetCurrentSupportedViews(IUIAutomationMultipleViewPattern *iface,
        SAFEARRAY **out)
{
    return uia_multiple_view_pattern_get_views(iface, FALSE, out);
}

static HRESULT WINAPI uia_multiple_view_pattern_get_CachedCurrentView(IUIAutomationMultipleViewPattern *iface, int *out)
{
    return uia_multiple_view_pattern_get_view(iface, TRUE, out);
}

static HRESULT WINAPI uia_multiple_view_pattern_GetCachedSupportedViews(IUIAutomationMultipleViewPattern *iface,
        SAFEARRAY **out)
{
    return uia_multiple_view_pattern_get_views(iface, TRUE, out);
}

static const IUIAutomationMultipleViewPatternVtbl uia_multiple_view_pattern_vtbl =
{
    uia_multiple_view_pattern_QueryInterface,
    uia_multiple_view_pattern_AddRef,
    uia_multiple_view_pattern_Release,
    uia_multiple_view_pattern_GetViewName,
    uia_multiple_view_pattern_SetCurrentView,
    uia_multiple_view_pattern_get_CurrentCurrentView,
    uia_multiple_view_pattern_GetCurrentSupportedViews,
    uia_multiple_view_pattern_get_CachedCurrentView,
    uia_multiple_view_pattern_GetCachedSupportedViews,
};

static HRESULT create_uia_multiple_view_pattern(IUnknown *provider, IUIAutomationElement9 *element,
        BOOL cached_provider, IUnknown **out)
{
    struct uia_multiple_view_pattern *pattern;
    HRESULT hr;

    if (!(pattern = calloc(1, sizeof(*pattern))))
        return E_OUTOFMEMORY;

    hr = IUnknown_QueryInterface(provider, &IID_IMultipleViewProvider, (void **)&pattern->provider);
    if (FAILED(hr))
    {
        free(pattern);
        return hr;
    }

    pattern->IUIAutomationMultipleViewPattern_iface.lpVtbl = &uia_multiple_view_pattern_vtbl;
    pattern->ref = 1;
    pattern->element = element;
    pattern->cached_provider = cached_provider;
    IUIAutomationElement9_AddRef(element);
    *out = (IUnknown *)pattern;
    return S_OK;
}

#ifdef __LIBERNT__
struct uia_com_text_range
{
    IUIAutomationTextRange IUIAutomationTextRange_iface;
    LONG ref;
    HUIATEXTRANGE handle;
    BOOL from_cui8;
};

static const IUIAutomationTextRangeVtbl uia_com_text_range_vtbl;

static struct uia_com_text_range *impl_from_IUIAutomationTextRange(IUIAutomationTextRange *iface)
{
    return CONTAINING_RECORD(iface, struct uia_com_text_range, IUIAutomationTextRange_iface);
}

static HUIATEXTRANGE uia_com_text_range_get_handle(IUIAutomationTextRange *iface)
{
    if (!iface || iface->lpVtbl != &uia_com_text_range_vtbl)
        return NULL;
    return impl_from_IUIAutomationTextRange(iface)->handle;
}

static HRESULT create_uia_com_text_range(HRESULT hr, HUIATEXTRANGE handle, BOOL from_cui8,
        IUIAutomationTextRange **out)
{
    struct uia_com_text_range *range;

    *out = NULL;
    if (!handle)
        return hr;
    if (!(range = calloc(1, sizeof(*range))))
    {
        UiaTextRangeRelease(handle);
        return E_OUTOFMEMORY;
    }
    range->IUIAutomationTextRange_iface.lpVtbl = &uia_com_text_range_vtbl;
    range->ref = 1;
    range->handle = handle;
    range->from_cui8 = from_cui8;
    *out = &range->IUIAutomationTextRange_iface;
    return hr;
}

static HRESULT uia_text_provider_node_to_element(HRESULT hr, HUIANODE node, BOOL from_cui8,
        IUIAutomationElement **out)
{
    *out = NULL;
    if (node)
    {
        if (SUCCEEDED(hr))
            hr = create_uia_element(out, from_cui8, node);
        if (FAILED(hr))
            UiaNodeRelease(node);
    }
    return hr;
}

static HRESULT WINAPI uia_com_text_range_QueryInterface(IUIAutomationTextRange *iface, REFIID iid, void **out)
{
    if (!out)
        return E_POINTER;
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IUIAutomationTextRange))
        return E_NOINTERFACE;
    *out = iface;
    IUIAutomationTextRange_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI uia_com_text_range_AddRef(IUIAutomationTextRange *iface)
{
    return InterlockedIncrement(&impl_from_IUIAutomationTextRange(iface)->ref);
}

static ULONG WINAPI uia_com_text_range_Release(IUIAutomationTextRange *iface)
{
    struct uia_com_text_range *range = impl_from_IUIAutomationTextRange(iface);
    ULONG ref = InterlockedDecrement(&range->ref);

    if (!ref)
    {
        UiaTextRangeRelease(range->handle);
        free(range);
    }
    return ref;
}

static HRESULT WINAPI uia_com_text_range_Clone(IUIAutomationTextRange *iface, IUIAutomationTextRange **out)
{
    struct uia_com_text_range *range = impl_from_IUIAutomationTextRange(iface);
    HUIATEXTRANGE copy;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    hr = TextRange_Clone(range->handle, &copy);
    return create_uia_com_text_range(hr, copy, range->from_cui8, out);
}

static HRESULT WINAPI uia_com_text_range_Compare(IUIAutomationTextRange *iface, IUIAutomationTextRange *other,
        BOOL *out)
{
    if (!out)
        return E_POINTER;
    return TextRange_Compare(impl_from_IUIAutomationTextRange(iface)->handle, uia_com_text_range_get_handle(other), out);
}

static HRESULT WINAPI uia_com_text_range_CompareEndpoints(IUIAutomationTextRange *iface,
        enum TextPatternRangeEndpoint endpoint, IUIAutomationTextRange *other,
        enum TextPatternRangeEndpoint other_endpoint, int *out)
{
    if (!out)
        return E_POINTER;
    return TextRange_CompareEndpoints(impl_from_IUIAutomationTextRange(iface)->handle, endpoint,
            uia_com_text_range_get_handle(other), other_endpoint, out);
}

static HRESULT WINAPI uia_com_text_range_ExpandToEnclosingUnit(IUIAutomationTextRange *iface, enum TextUnit unit)
{
    return TextRange_ExpandToEnclosingUnit(impl_from_IUIAutomationTextRange(iface)->handle, unit);
}

static HRESULT WINAPI uia_com_text_range_FindAttribute(IUIAutomationTextRange *iface, TEXTATTRIBUTEID id,
        VARIANT value, BOOL backward, IUIAutomationTextRange **out)
{
    struct uia_com_text_range *range = impl_from_IUIAutomationTextRange(iface);
    HUIATEXTRANGE match;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    hr = TextRange_FindAttribute(range->handle, id, value, backward, &match);
    return create_uia_com_text_range(hr, match, range->from_cui8, out);
}

static HRESULT WINAPI uia_com_text_range_FindText(IUIAutomationTextRange *iface, BSTR text, BOOL backward,
        BOOL ignore_case, IUIAutomationTextRange **out)
{
    struct uia_com_text_range *range = impl_from_IUIAutomationTextRange(iface);
    HUIATEXTRANGE match;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    hr = TextRange_FindText(range->handle, text, backward, ignore_case, &match);
    return create_uia_com_text_range(hr, match, range->from_cui8, out);
}

static HRESULT WINAPI uia_com_text_range_GetAttributeValue(IUIAutomationTextRange *iface, TEXTATTRIBUTEID id,
        VARIANT *out)
{
    if (!out)
        return E_POINTER;
    return TextRange_GetAttributeValue(impl_from_IUIAutomationTextRange(iface)->handle, id, out);
}

static HRESULT WINAPI uia_com_text_range_GetBoundingRectangles(IUIAutomationTextRange *iface, SAFEARRAY **out)
{
    if (!out)
        return E_POINTER;
    return TextRange_GetBoundingRectangles(impl_from_IUIAutomationTextRange(iface)->handle, out);
}

static HRESULT WINAPI uia_com_text_range_GetEnclosingElement(IUIAutomationTextRange *iface,
        IUIAutomationElement **out)
{
    struct uia_com_text_range *range = impl_from_IUIAutomationTextRange(iface);
    HUIANODE node;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    hr = TextRange_GetEnclosingElement(range->handle, &node);
    return uia_text_provider_node_to_element(hr, node, range->from_cui8, out);
}

static HRESULT WINAPI uia_com_text_range_GetText(IUIAutomationTextRange *iface, int max_length, BSTR *out)
{
    BSTR text;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    *out = NULL;
    hr = TextRange_GetText(impl_from_IUIAutomationTextRange(iface)->handle, max_length, &text);
    if (SUCCEEDED(hr))
        *out = text;
    else
        SysFreeString(text);
    return hr;
}

static HRESULT WINAPI uia_com_text_range_Move(IUIAutomationTextRange *iface, enum TextUnit unit, int count, int *out)
{
    if (!out)
        return E_POINTER;
    return TextRange_Move(impl_from_IUIAutomationTextRange(iface)->handle, unit, count, out);
}

static HRESULT WINAPI uia_com_text_range_MoveEndpointByUnit(IUIAutomationTextRange *iface,
        enum TextPatternRangeEndpoint endpoint, enum TextUnit unit, int count, int *out)
{
    if (!out)
        return E_POINTER;
    return TextRange_MoveEndpointByUnit(impl_from_IUIAutomationTextRange(iface)->handle, endpoint, unit, count, out);
}

static HRESULT WINAPI uia_com_text_range_MoveEndpointByRange(IUIAutomationTextRange *iface,
        enum TextPatternRangeEndpoint endpoint, IUIAutomationTextRange *other,
        enum TextPatternRangeEndpoint other_endpoint)
{
    return TextRange_MoveEndpointByRange(impl_from_IUIAutomationTextRange(iface)->handle, endpoint,
            uia_com_text_range_get_handle(other), other_endpoint);
}

static HRESULT WINAPI uia_com_text_range_Select(IUIAutomationTextRange *iface)
{
    return TextRange_Select(impl_from_IUIAutomationTextRange(iface)->handle);
}

static HRESULT WINAPI uia_com_text_range_AddToSelection(IUIAutomationTextRange *iface)
{
    return TextRange_AddToSelection(impl_from_IUIAutomationTextRange(iface)->handle);
}

static HRESULT WINAPI uia_com_text_range_RemoveFromSelection(IUIAutomationTextRange *iface)
{
    return TextRange_RemoveFromSelection(impl_from_IUIAutomationTextRange(iface)->handle);
}

static HRESULT WINAPI uia_com_text_range_ScrollIntoView(IUIAutomationTextRange *iface, BOOL align_top)
{
    return TextRange_ScrollIntoView(impl_from_IUIAutomationTextRange(iface)->handle, align_top);
}

static HRESULT WINAPI uia_com_text_range_GetChildren(IUIAutomationTextRange *iface, IUIAutomationElementArray **out)
{
    struct uia_com_text_range *range = impl_from_IUIAutomationTextRange(iface);
    SAFEARRAY *nodes;
    VARIANT value;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    *out = NULL;
    hr = TextRange_GetChildren(range->handle, &nodes);
    if (FAILED(hr))
        return hr;
    if (!nodes)
        return create_uia_element_array_iface(out, 0);

    V_VT(&value) = VT_ARRAY | VT_UNKNOWN;
    V_ARRAY(&value) = nodes;
    hr = get_element_variant_from_node_variant(&value, range->from_cui8, UIAutomationType_ElementArray);
    if (SUCCEEDED(hr))
        *out = (IUIAutomationElementArray *)V_UNKNOWN(&value);
    return hr;
}

static const IUIAutomationTextRangeVtbl uia_com_text_range_vtbl =
{
    uia_com_text_range_QueryInterface,
    uia_com_text_range_AddRef,
    uia_com_text_range_Release,
    uia_com_text_range_Clone,
    uia_com_text_range_Compare,
    uia_com_text_range_CompareEndpoints,
    uia_com_text_range_ExpandToEnclosingUnit,
    uia_com_text_range_FindAttribute,
    uia_com_text_range_FindText,
    uia_com_text_range_GetAttributeValue,
    uia_com_text_range_GetBoundingRectangles,
    uia_com_text_range_GetEnclosingElement,
    uia_com_text_range_GetText,
    uia_com_text_range_Move,
    uia_com_text_range_MoveEndpointByUnit,
    uia_com_text_range_MoveEndpointByRange,
    uia_com_text_range_Select,
    uia_com_text_range_AddToSelection,
    uia_com_text_range_RemoveFromSelection,
    uia_com_text_range_ScrollIntoView,
    uia_com_text_range_GetChildren,
};

struct uia_text_child_pattern
{
    IUIAutomationTextChildPattern IUIAutomationTextChildPattern_iface;
    LONG ref;
    ITextChildProvider *provider;
    BOOL from_cui8;
};

static struct uia_text_child_pattern *impl_from_IUIAutomationTextChildPattern(IUIAutomationTextChildPattern *iface)
{
    return CONTAINING_RECORD(iface, struct uia_text_child_pattern, IUIAutomationTextChildPattern_iface);
}

static HRESULT WINAPI uia_text_child_pattern_QueryInterface(IUIAutomationTextChildPattern *iface, REFIID iid,
        void **out)
{
    if (!out)
        return E_POINTER;
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IUIAutomationTextChildPattern))
        return E_NOINTERFACE;
    *out = iface;
    IUIAutomationTextChildPattern_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI uia_text_child_pattern_AddRef(IUIAutomationTextChildPattern *iface)
{
    return InterlockedIncrement(&impl_from_IUIAutomationTextChildPattern(iface)->ref);
}

static ULONG WINAPI uia_text_child_pattern_Release(IUIAutomationTextChildPattern *iface)
{
    struct uia_text_child_pattern *pattern = impl_from_IUIAutomationTextChildPattern(iface);
    ULONG ref = InterlockedDecrement(&pattern->ref);

    if (!ref)
    {
        ITextChildProvider_Release(pattern->provider);
        free(pattern);
    }
    return ref;
}

static HRESULT WINAPI uia_text_child_pattern_get_TextContainer(IUIAutomationTextChildPattern *iface,
        IUIAutomationElement **out)
{
    struct uia_text_child_pattern *pattern = impl_from_IUIAutomationTextChildPattern(iface);
    IRawElementProviderSimple *container = NULL;
    HUIANODE node = NULL;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    hr = ITextChildProvider_get_TextContainer(pattern->provider, &container);
    if (SUCCEEDED(hr))
        hr = S_OK;
    if (container)
    {
        if (SUCCEEDED(hr))
            hr = UiaNodeFromProvider(container, &node);
        IRawElementProviderSimple_Release(container);
    }
    return uia_text_provider_node_to_element(hr, node, pattern->from_cui8, out);
}

static HRESULT WINAPI uia_text_child_pattern_get_TextRange(IUIAutomationTextChildPattern *iface,
        IUIAutomationTextRange **out)
{
    struct uia_text_child_pattern *pattern = impl_from_IUIAutomationTextChildPattern(iface);
    ITextRangeProvider *range = NULL;
    HUIATEXTRANGE handle = NULL;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    hr = ITextChildProvider_get_TextRange(pattern->provider, &range);
    hr = uia_export_text_range(SUCCEEDED(hr) ? S_OK : hr, range, &handle);
    return create_uia_com_text_range(hr, handle, pattern->from_cui8, out);
}

static const IUIAutomationTextChildPatternVtbl uia_text_child_pattern_vtbl =
{
    uia_text_child_pattern_QueryInterface,
    uia_text_child_pattern_AddRef,
    uia_text_child_pattern_Release,
    uia_text_child_pattern_get_TextContainer,
    uia_text_child_pattern_get_TextRange,
};

static HRESULT create_uia_text_child_pattern(IUnknown *provider, BOOL from_cui8, IUnknown **out)
{
    struct uia_text_child_pattern *pattern;
    HRESULT hr;

    if (!(pattern = calloc(1, sizeof(*pattern))))
        return E_OUTOFMEMORY;

    hr = IUnknown_QueryInterface(provider, &IID_ITextChildProvider, (void **)&pattern->provider);
    if (FAILED(hr))
    {
        free(pattern);
        return hr;
    }

    pattern->IUIAutomationTextChildPattern_iface.lpVtbl = &uia_text_child_pattern_vtbl;
    pattern->ref = 1;
    pattern->from_cui8 = from_cui8;
    *out = (IUnknown *)pattern;
    return S_OK;
}

struct uia_com_text_range_array
{
    IUIAutomationTextRangeArray IUIAutomationTextRangeArray_iface;
    LONG ref;
    LONG count;
    IUIAutomationTextRange **ranges;
};

static struct uia_com_text_range_array *impl_from_IUIAutomationTextRangeArray(IUIAutomationTextRangeArray *iface)
{
    return CONTAINING_RECORD(iface, struct uia_com_text_range_array, IUIAutomationTextRangeArray_iface);
}

static HRESULT WINAPI uia_com_text_range_array_QueryInterface(IUIAutomationTextRangeArray *iface, REFIID iid, void **out)
{
    if (!out)
        return E_POINTER;
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IUIAutomationTextRangeArray))
        return E_NOINTERFACE;
    *out = iface;
    IUIAutomationTextRangeArray_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI uia_com_text_range_array_AddRef(IUIAutomationTextRangeArray *iface)
{
    return InterlockedIncrement(&impl_from_IUIAutomationTextRangeArray(iface)->ref);
}

static ULONG WINAPI uia_com_text_range_array_Release(IUIAutomationTextRangeArray *iface)
{
    struct uia_com_text_range_array *array = impl_from_IUIAutomationTextRangeArray(iface);
    ULONG ref = InterlockedDecrement(&array->ref);
    LONG i;

    if (!ref)
    {
        for (i = 0; i < array->count; ++i)
            IUIAutomationTextRange_Release(array->ranges[i]);
        free(array->ranges);
        free(array);
    }
    return ref;
}

static HRESULT WINAPI uia_com_text_range_array_get_Length(IUIAutomationTextRangeArray *iface, int *out)
{
    if (!out)
        return E_POINTER;
    *out = impl_from_IUIAutomationTextRangeArray(iface)->count;
    return S_OK;
}

static HRESULT WINAPI uia_com_text_range_array_GetElement(IUIAutomationTextRangeArray *iface, int index,
        IUIAutomationTextRange **out)
{
    struct uia_com_text_range_array *array = impl_from_IUIAutomationTextRangeArray(iface);

    if (!out)
        return E_POINTER;
    *out = NULL;
    if (index < 0 || index >= array->count)
        return E_INVALIDARG;
    *out = array->ranges[index];
    IUIAutomationTextRange_AddRef(*out);
    return S_OK;
}

static const IUIAutomationTextRangeArrayVtbl uia_com_text_range_array_vtbl =
{
    uia_com_text_range_array_QueryInterface,
    uia_com_text_range_array_AddRef,
    uia_com_text_range_array_Release,
    uia_com_text_range_array_get_Length,
    uia_com_text_range_array_GetElement,
};

static HRESULT uia_com_text_range_from_provider(HRESULT hr, ITextRangeProvider *provider, BOOL from_cui8,
        IUIAutomationTextRange **out)
{
    HUIATEXTRANGE range = NULL;

    hr = uia_export_text_range(hr, provider, &range);
    return create_uia_com_text_range(hr, range, from_cui8, out);
}

static HRESULT create_uia_com_text_range_array(SAFEARRAY *ranges, BOOL from_cui8, IUIAutomationTextRangeArray **out)
{
    struct uia_com_text_range_array *array;
    ITextRangeProvider *provider;
    LONG lower, count, i;
    HRESULT hr;
    VARTYPE type;

    hr = SafeArrayGetVartype(ranges, &type);
    if (FAILED(hr) || (type != VT_UNKNOWN && type != VT_DISPATCH && type != VT_VARIANT))
        return E_INVALIDARG;
    hr = get_safearray_bounds(ranges, &lower, &count);
    if (FAILED(hr))
        return hr;
    if (!(array = calloc(1, sizeof(*array))))
        return E_OUTOFMEMORY;
    array->IUIAutomationTextRangeArray_iface.lpVtbl = &uia_com_text_range_array_vtbl;
    array->ref = 1;
    if (count && !(array->ranges = calloc(count, sizeof(*array->ranges))))
    {
        free(array);
        return E_OUTOFMEMORY;
    }
    for (i = 0; i < count; ++i)
    {
        hr = uia_get_text_range_provider(ranges, lower + i, type, &provider);
        if (SUCCEEDED(hr) && !provider)
            hr = E_NOINTERFACE;
        hr = uia_com_text_range_from_provider(hr, provider, from_cui8, &array->ranges[i]);
        if (FAILED(hr))
        {
            IUIAutomationTextRangeArray_Release(&array->IUIAutomationTextRangeArray_iface);
            return hr;
        }
        ++array->count;
    }

    *out = (IUIAutomationTextRangeArray *)array;
    return S_OK;
}

struct uia_com_text_pattern
{
    union
    {
        IUIAutomationTextPattern2 IUIAutomationTextPattern2_iface;
        IUIAutomationTextEditPattern IUIAutomationTextEditPattern_iface;
    };
    LONG ref;
    ITextProvider *provider;
    PATTERNID id;
    BOOL from_cui8;
};

static struct uia_com_text_pattern *impl_from_IUIAutomationTextPattern2(IUIAutomationTextPattern2 *iface)
{
    return CONTAINING_RECORD(iface, struct uia_com_text_pattern, IUIAutomationTextPattern2_iface);
}

static HRESULT WINAPI uia_com_text_pattern_QueryInterface(IUIAutomationTextPattern2 *iface, REFIID iid, void **out)
{
    struct uia_com_text_pattern *pattern = impl_from_IUIAutomationTextPattern2(iface);

    if (!out)
        return E_POINTER;
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IUIAutomationTextPattern) &&
            !(pattern->id == UIA_TextPattern2Id && IsEqualIID(iid, &IID_IUIAutomationTextPattern2)) &&
            !(pattern->id == UIA_TextEditPatternId && IsEqualIID(iid, &IID_IUIAutomationTextEditPattern)))
        return E_NOINTERFACE;
    *out = iface;
    InterlockedIncrement(&pattern->ref);
    return S_OK;
}

static ULONG WINAPI uia_com_text_pattern_AddRef(IUIAutomationTextPattern2 *iface)
{
    return InterlockedIncrement(&impl_from_IUIAutomationTextPattern2(iface)->ref);
}

static ULONG WINAPI uia_com_text_pattern_Release(IUIAutomationTextPattern2 *iface)
{
    struct uia_com_text_pattern *pattern = impl_from_IUIAutomationTextPattern2(iface);
    ULONG ref = InterlockedDecrement(&pattern->ref);

    if (!ref)
    {
        ITextProvider_Release(pattern->provider);
        free(pattern);
    }
    return ref;
}

static HRESULT WINAPI uia_com_text_pattern_RangeFromPoint(IUIAutomationTextPattern2 *iface, POINT point,
        IUIAutomationTextRange **out)
{
    struct uia_com_text_pattern *pattern = impl_from_IUIAutomationTextPattern2(iface);
    const struct UiaPoint location = {point.x, point.y};
    ITextRangeProvider *range = NULL;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    hr = ITextProvider_RangeFromPoint(pattern->provider, location, &range);
    return uia_com_text_range_from_provider(hr, range, pattern->from_cui8, out);
}

static HUIANODE uia_com_text_pattern_element_node(IUIAutomationElement *elem)
{
    if (!elem || elem->lpVtbl != (const IUIAutomationElementVtbl *)&uia_element_vtbl)
        return NULL;
    return impl_from_IUIAutomationElement9((IUIAutomationElement9 *)elem)->node;
}

static HRESULT WINAPI uia_com_text_pattern_RangeFromChild(IUIAutomationTextPattern2 *iface,
        IUIAutomationElement *child, IUIAutomationTextRange **out)
{
    struct uia_com_text_pattern *pattern = impl_from_IUIAutomationTextPattern2(iface);
    HUIATEXTRANGE range;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    hr = uia_text_pattern_range_from_child(pattern->provider, uia_com_text_pattern_element_node(child), &range);
    return create_uia_com_text_range(hr, range, pattern->from_cui8, out);
}

static HRESULT uia_com_text_pattern_get_ranges(IUIAutomationTextPattern2 *iface, BOOL visible,
        IUIAutomationTextRangeArray **out)
{
    struct uia_com_text_pattern *pattern = impl_from_IUIAutomationTextPattern2(iface);
    SAFEARRAY *ranges = NULL;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    *out = NULL;
    hr = visible ? ITextProvider_GetVisibleRanges(pattern->provider, &ranges)
                 : ITextProvider_GetSelection(pattern->provider, &ranges);
    if (SUCCEEDED(hr) && !ranges)
        return E_INVALIDARG;
    if (ranges)
    {
        if (SUCCEEDED(hr))
            hr = create_uia_com_text_range_array(ranges, pattern->from_cui8, out);
        SafeArrayDestroy(ranges);
    }
    return hr;
}

static HRESULT WINAPI uia_com_text_pattern_GetSelection(IUIAutomationTextPattern2 *iface,
        IUIAutomationTextRangeArray **out)
{
    return uia_com_text_pattern_get_ranges(iface, FALSE, out);
}

static HRESULT WINAPI uia_com_text_pattern_GetVisibleRanges(IUIAutomationTextPattern2 *iface,
        IUIAutomationTextRangeArray **out)
{
    return uia_com_text_pattern_get_ranges(iface, TRUE, out);
}

static HRESULT WINAPI uia_com_text_pattern_get_DocumentRange(IUIAutomationTextPattern2 *iface,
        IUIAutomationTextRange **out)
{
    struct uia_com_text_pattern *pattern = impl_from_IUIAutomationTextPattern2(iface);
    ITextRangeProvider *range = NULL;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    hr = ITextProvider_get_DocumentRange(pattern->provider, &range);
    return uia_com_text_range_from_provider(hr, range, pattern->from_cui8, out);
}

static HRESULT WINAPI uia_com_text_pattern_get_SupportedTextSelection(IUIAutomationTextPattern2 *iface,
        enum SupportedTextSelection *out)
{
    struct uia_com_text_pattern *pattern = impl_from_IUIAutomationTextPattern2(iface);
    enum SupportedTextSelection selection = SupportedTextSelection_None;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    *out = SupportedTextSelection_None;
    hr = ITextProvider_get_SupportedTextSelection(pattern->provider, &selection);
    if (SUCCEEDED(hr))
        *out = selection;
    return hr;
}

static HRESULT WINAPI uia_com_text_pattern_RangeFromAnnotation(IUIAutomationTextPattern2 *iface,
        IUIAutomationElement *annotation, IUIAutomationTextRange **out)
{
    struct uia_com_text_pattern *pattern = impl_from_IUIAutomationTextPattern2(iface);
    IRawElementProviderSimple *provider = NULL;
    ITextRangeProvider *range = NULL;
    HUIANODE node;
    HRESULT hr;

    if (!annotation || !out)
        return E_POINTER;
    *out = NULL;
    if (!(node = uia_com_text_pattern_element_node(annotation)))
        return E_INVALIDARG;

    hr = IWineUiaNode_get_raw_provider((IWineUiaNode *)node, &provider);
    if (SUCCEEDED(hr))
    {
        if (provider)
            hr = ITextProvider2_RangeFromAnnotation((ITextProvider2 *)pattern->provider, provider, &range);
        else
            hr = UIA_E_ELEMENTNOTAVAILABLE;
    }
    if (provider)
        IRawElementProviderSimple_Release(provider);
    return uia_com_text_range_from_provider(hr, range, pattern->from_cui8, out);
}

static HRESULT WINAPI uia_com_text_pattern_GetCaretRange(IUIAutomationTextPattern2 *iface,
        BOOL *active, IUIAutomationTextRange **out)
{
    struct uia_com_text_pattern *pattern = impl_from_IUIAutomationTextPattern2(iface);
    ITextRangeProvider *range = NULL;
    BOOL is_active = FALSE;
    HRESULT hr;

    if (!active || !out)
        return E_POINTER;
    hr = ITextProvider2_GetCaretRange((ITextProvider2 *)pattern->provider, &is_active, &range);
    *active = is_active;
    return uia_com_text_range_from_provider(hr, range, pattern->from_cui8, out);
}

static const IUIAutomationTextPattern2Vtbl uia_com_text_pattern_vtbl =
{
    uia_com_text_pattern_QueryInterface,
    uia_com_text_pattern_AddRef,
    uia_com_text_pattern_Release,
    uia_com_text_pattern_RangeFromPoint,
    uia_com_text_pattern_RangeFromChild,
    uia_com_text_pattern_GetSelection,
    uia_com_text_pattern_GetVisibleRanges,
    uia_com_text_pattern_get_DocumentRange,
    uia_com_text_pattern_get_SupportedTextSelection,
    uia_com_text_pattern_RangeFromAnnotation,
    uia_com_text_pattern_GetCaretRange,
};

static struct uia_com_text_pattern *impl_from_IUIAutomationTextEditPattern(IUIAutomationTextEditPattern *iface)
{
    return CONTAINING_RECORD(iface, struct uia_com_text_pattern, IUIAutomationTextEditPattern_iface);
}

static HRESULT WINAPI uia_com_text_edit_QueryInterface(IUIAutomationTextEditPattern *iface, REFIID iid, void **out)
{
    struct uia_com_text_pattern *pattern = impl_from_IUIAutomationTextEditPattern(iface);

    return uia_com_text_pattern_QueryInterface(&pattern->IUIAutomationTextPattern2_iface, iid, out);
}

static ULONG WINAPI uia_com_text_edit_AddRef(IUIAutomationTextEditPattern *iface)
{
    struct uia_com_text_pattern *pattern = impl_from_IUIAutomationTextEditPattern(iface);

    return uia_com_text_pattern_AddRef(&pattern->IUIAutomationTextPattern2_iface);
}

static ULONG WINAPI uia_com_text_edit_Release(IUIAutomationTextEditPattern *iface)
{
    struct uia_com_text_pattern *pattern = impl_from_IUIAutomationTextEditPattern(iface);

    return uia_com_text_pattern_Release(&pattern->IUIAutomationTextPattern2_iface);
}

static HRESULT WINAPI uia_com_text_edit_RangeFromPoint(IUIAutomationTextEditPattern *iface, POINT point,
        IUIAutomationTextRange **out)
{
    struct uia_com_text_pattern *pattern = impl_from_IUIAutomationTextEditPattern(iface);

    return uia_com_text_pattern_RangeFromPoint(&pattern->IUIAutomationTextPattern2_iface, point, out);
}

static HRESULT WINAPI uia_com_text_edit_RangeFromChild(IUIAutomationTextEditPattern *iface,
        IUIAutomationElement *child, IUIAutomationTextRange **out)
{
    struct uia_com_text_pattern *pattern = impl_from_IUIAutomationTextEditPattern(iface);

    return uia_com_text_pattern_RangeFromChild(&pattern->IUIAutomationTextPattern2_iface, child, out);
}

static HRESULT WINAPI uia_com_text_edit_GetSelection(IUIAutomationTextEditPattern *iface,
        IUIAutomationTextRangeArray **out)
{
    struct uia_com_text_pattern *pattern = impl_from_IUIAutomationTextEditPattern(iface);

    return uia_com_text_pattern_GetSelection(&pattern->IUIAutomationTextPattern2_iface, out);
}

static HRESULT WINAPI uia_com_text_edit_GetVisibleRanges(IUIAutomationTextEditPattern *iface,
        IUIAutomationTextRangeArray **out)
{
    struct uia_com_text_pattern *pattern = impl_from_IUIAutomationTextEditPattern(iface);

    return uia_com_text_pattern_GetVisibleRanges(&pattern->IUIAutomationTextPattern2_iface, out);
}

static HRESULT WINAPI uia_com_text_edit_get_DocumentRange(IUIAutomationTextEditPattern *iface,
        IUIAutomationTextRange **out)
{
    struct uia_com_text_pattern *pattern = impl_from_IUIAutomationTextEditPattern(iface);

    return uia_com_text_pattern_get_DocumentRange(&pattern->IUIAutomationTextPattern2_iface, out);
}

static HRESULT WINAPI uia_com_text_edit_get_SupportedTextSelection(IUIAutomationTextEditPattern *iface,
        enum SupportedTextSelection *out)
{
    struct uia_com_text_pattern *pattern = impl_from_IUIAutomationTextEditPattern(iface);

    return uia_com_text_pattern_get_SupportedTextSelection(&pattern->IUIAutomationTextPattern2_iface, out);
}

static HRESULT uia_com_text_edit_get_range(IUIAutomationTextEditPattern *iface, BOOL active,
        IUIAutomationTextRange **out)
{
    struct uia_com_text_pattern *pattern = impl_from_IUIAutomationTextEditPattern(iface);
    ITextEditProvider *provider = (ITextEditProvider *)pattern->provider;
    ITextRangeProvider *range = NULL;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    hr = active ? ITextEditProvider_GetActiveComposition(provider, &range)
                : ITextEditProvider_GetConversionTarget(provider, &range);
    return uia_com_text_range_from_provider(SUCCEEDED(hr) ? S_OK : hr, range, pattern->from_cui8, out);
}

static HRESULT WINAPI uia_com_text_edit_GetActiveComposition(IUIAutomationTextEditPattern *iface,
        IUIAutomationTextRange **out)
{
    return uia_com_text_edit_get_range(iface, TRUE, out);
}

static HRESULT WINAPI uia_com_text_edit_GetConversionTarget(IUIAutomationTextEditPattern *iface,
        IUIAutomationTextRange **out)
{
    return uia_com_text_edit_get_range(iface, FALSE, out);
}

static const IUIAutomationTextEditPatternVtbl uia_com_text_edit_vtbl =
{
    uia_com_text_edit_QueryInterface,
    uia_com_text_edit_AddRef,
    uia_com_text_edit_Release,
    uia_com_text_edit_RangeFromPoint,
    uia_com_text_edit_RangeFromChild,
    uia_com_text_edit_GetSelection,
    uia_com_text_edit_GetVisibleRanges,
    uia_com_text_edit_get_DocumentRange,
    uia_com_text_edit_get_SupportedTextSelection,
    uia_com_text_edit_GetActiveComposition,
    uia_com_text_edit_GetConversionTarget,
};

static HRESULT create_uia_com_text_pattern(IUnknown *provider, BOOL from_cui8, PATTERNID id, IUnknown **out)
{
    struct uia_com_text_pattern *pattern;
    const IID *iid = &IID_ITextProvider;
    HRESULT hr;

    if (id == UIA_TextPattern2Id)
        iid = &IID_ITextProvider2;
    else if (id == UIA_TextEditPatternId)
        iid = &IID_ITextEditProvider;
    if (!(pattern = calloc(1, sizeof(*pattern))))
        return E_OUTOFMEMORY;
    hr = IUnknown_QueryInterface(provider, iid, (void **)&pattern->provider);
    if (FAILED(hr))
    {
        free(pattern);
        return hr;
    }
    if (id == UIA_TextEditPatternId)
        pattern->IUIAutomationTextEditPattern_iface.lpVtbl = &uia_com_text_edit_vtbl;
    else
        pattern->IUIAutomationTextPattern2_iface.lpVtbl = &uia_com_text_pattern_vtbl;
    pattern->ref = 1;
    pattern->from_cui8 = from_cui8;
    pattern->id = id;
    *out = (IUnknown *)pattern;
    return S_OK;
}

#endif

#ifdef __LIBERNT__
struct uia_synchronized_input_pattern
{
    IUIAutomationSynchronizedInputPattern IUIAutomationSynchronizedInputPattern_iface;
    LONG ref;
    ISynchronizedInputProvider *provider;
};

static struct uia_synchronized_input_pattern *impl_from_IUIAutomationSynchronizedInputPattern(
        IUIAutomationSynchronizedInputPattern *iface)
{
    return CONTAINING_RECORD(iface, struct uia_synchronized_input_pattern, IUIAutomationSynchronizedInputPattern_iface);
}

static HRESULT WINAPI uia_synchronized_input_pattern_QueryInterface(IUIAutomationSynchronizedInputPattern *iface,
        REFIID iid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IUIAutomationSynchronizedInputPattern))
        return E_NOINTERFACE;

    *out = iface;
    IUIAutomationSynchronizedInputPattern_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI uia_synchronized_input_pattern_AddRef(IUIAutomationSynchronizedInputPattern *iface)
{
    struct uia_synchronized_input_pattern *pattern = impl_from_IUIAutomationSynchronizedInputPattern(iface);

    return InterlockedIncrement(&pattern->ref);
}

static ULONG WINAPI uia_synchronized_input_pattern_Release(IUIAutomationSynchronizedInputPattern *iface)
{
    struct uia_synchronized_input_pattern *pattern = impl_from_IUIAutomationSynchronizedInputPattern(iface);
    ULONG ref = InterlockedDecrement(&pattern->ref);

    if (!ref)
    {
        ISynchronizedInputProvider_Release(pattern->provider);
        free(pattern);
    }
    return ref;
}

static HRESULT WINAPI uia_synchronized_input_pattern_StartListening(IUIAutomationSynchronizedInputPattern *iface,
        enum SynchronizedInputType input_type)
{
    struct uia_synchronized_input_pattern *pattern = impl_from_IUIAutomationSynchronizedInputPattern(iface);

    return ISynchronizedInputProvider_StartListening(pattern->provider, input_type);
}

static HRESULT WINAPI uia_synchronized_input_pattern_Cancel(IUIAutomationSynchronizedInputPattern *iface)
{
    struct uia_synchronized_input_pattern *pattern = impl_from_IUIAutomationSynchronizedInputPattern(iface);

    return ISynchronizedInputProvider_Cancel(pattern->provider);
}

static const IUIAutomationSynchronizedInputPatternVtbl uia_synchronized_input_pattern_vtbl =
{
    uia_synchronized_input_pattern_QueryInterface,
    uia_synchronized_input_pattern_AddRef,
    uia_synchronized_input_pattern_Release,
    uia_synchronized_input_pattern_StartListening,
    uia_synchronized_input_pattern_Cancel,
};

static HRESULT create_uia_synchronized_input_pattern(IUnknown *provider, IUnknown **out)
{
    struct uia_synchronized_input_pattern *pattern;
    HRESULT hr;

    if (!(pattern = calloc(1, sizeof(*pattern))))
        return E_OUTOFMEMORY;

    hr = IUnknown_QueryInterface(provider, &IID_ISynchronizedInputProvider, (void **)&pattern->provider);
    if (FAILED(hr))
    {
        free(pattern);
        return hr;
    }

    pattern->IUIAutomationSynchronizedInputPattern_iface.lpVtbl = &uia_synchronized_input_pattern_vtbl;
    pattern->ref = 1;
    *out = (IUnknown *)pattern;
    return S_OK;
}
#endif

static HRESULT uia_element_create_pattern(IUIAutomationElement9 *iface, PATTERNID pattern_id,
        IUnknown *provider, BOOL cached_provider, IUnknown **out)
{
    switch (pattern_id)
    {
    case UIA_InvokePatternId:
        return create_uia_invoke_pattern(provider, out);
    case UIA_TogglePatternId:
        return create_uia_toggle_pattern(provider, iface, cached_provider, out);
    case UIA_DockPatternId:
        return create_uia_dock_pattern(provider, iface, cached_provider, out);
    case UIA_WindowPatternId:
        return create_uia_window_pattern(provider, iface, cached_provider, out);
    case UIA_TransformPatternId:
        return create_uia_transform_pattern(provider, iface, cached_provider, out);
    case UIA_ExpandCollapsePatternId:
        return create_uia_expand_collapse_pattern(provider, iface, cached_provider, out);
    case UIA_ValuePatternId:
        return create_uia_value_pattern(provider, iface, cached_provider, out);
    case UIA_RangeValuePatternId:
        return create_uia_range_value_pattern(provider, iface, cached_provider, out);
    case UIA_ScrollPatternId:
        return create_uia_scroll_pattern(provider, iface, cached_provider, out);
    case UIA_GridPatternId:
        return create_uia_grid_pattern(provider, iface, cached_provider, out);
    case UIA_GridItemPatternId:
        return create_uia_grid_item_pattern(provider, iface, cached_provider, out);
    case UIA_AnnotationPatternId:
        return create_uia_annotation_pattern(provider, iface, cached_provider, out);
    case UIA_StylesPatternId:
        return create_uia_styles_pattern(provider, iface, cached_provider, out);
    case UIA_DragPatternId:
    case UIA_DropTargetPatternId:
        return create_uia_dragdrop_pattern(pattern_id, iface, out);
#ifdef __LIBERNT__
    case UIA_SynchronizedInputPatternId:
        return create_uia_synchronized_input_pattern(provider, out);
    case UIA_TextPatternId:
    case UIA_TextPattern2Id:
    case UIA_TextEditPatternId:
        return create_uia_com_text_pattern(provider,
                impl_from_IUIAutomationElement9(iface)->from_cui8, pattern_id, out);
    case UIA_TextChildPatternId:
        return create_uia_text_child_pattern(provider,
                impl_from_IUIAutomationElement9(iface)->from_cui8, out);
#endif
    case UIA_SpreadsheetPatternId:
        return create_uia_spreadsheet_pattern(provider, iface, cached_provider, out);
    case UIA_SpreadsheetItemPatternId:
        return create_uia_spreadsheet_item_pattern(provider, iface, cached_provider, out);
    case UIA_TablePatternId:
    case UIA_TableItemPatternId:
        return create_uia_table_pattern(pattern_id, provider, iface, cached_provider, out);
    case UIA_SelectionPatternId:
    case UIA_SelectionPattern2Id:
        return create_uia_selection_pattern(pattern_id, provider, iface, cached_provider, out);
    case UIA_SelectionItemPatternId:
        return create_uia_selection_item_pattern(provider, iface, cached_provider, out);
    case UIA_MultipleViewPatternId:
        return create_uia_multiple_view_pattern(provider, iface, cached_provider, out);
    case UIA_ItemContainerPatternId:
        return create_uia_item_container_pattern(provider, impl_from_IUIAutomationElement9(iface)->from_cui8, out);
    case UIA_ScrollItemPatternId:
        return create_uia_scroll_item_pattern(provider, out);
    case UIA_VirtualizedItemPatternId:
        return create_uia_virtualized_item_pattern(provider, out);
    case UIA_LegacyIAccessiblePatternId:
        return create_uia_legacy_pattern(provider, iface, out);
    default:
        FIXME("%p: pattern %d stub\n", iface, pattern_id);
        return E_NOTIMPL;
    }
}

static HRESULT WINAPI uia_element_GetCachedPattern(IUIAutomationElement9 *iface, PATTERNID pattern_id,
        IUnknown **out_pattern)
{
    struct uia_element *element = impl_from_IUIAutomationElement9(iface);
    int i;

    TRACE("%p, %d, %p\n", iface, pattern_id, out_pattern);

    if (!out_pattern)
        return E_POINTER;
    *out_pattern = NULL;

    for (i = 0; i < element->cached_patterns_count; i++)
    {
        struct uia_cached_pattern *pattern = &element->cached_patterns[i];
        IUnknown *provider;

        if (pattern->id != pattern_id)
            continue;
        provider = uia_pattern_object_provider((HUIAPATTERNOBJECT)pattern->object, pattern_id);
        if (provider)
            return uia_element_create_pattern(iface, pattern_id, provider, TRUE, out_pattern);
        break;
    }

    if (!element->node && !element->cached_pattern_node)
        return E_FAIL;
    return i < element->cached_patterns_count ? S_OK : E_INVALIDARG;
}

static HRESULT WINAPI uia_element_GetCurrentPattern(IUIAutomationElement9 *iface, PATTERNID pattern_id,
        IUnknown **out_pattern)
{
    struct uia_element *element = impl_from_IUIAutomationElement9(iface);
    HUIANODE node = element->node ? element->node : element->cached_pattern_node;
    IUnknown *provider = NULL;
    HRESULT hr;

    TRACE("%p, %d, %p\n", iface, pattern_id, out_pattern);

    if (!uia_pattern_info_from_id(pattern_id))
        return E_INVALIDARG;
    if (!out_pattern)
        return E_POINTER;
    *out_pattern = NULL;

    if (!node)
        return E_FAIL;

    hr = IWineUiaNode_get_pattern_provider((IWineUiaNode *)node, pattern_id, &provider);
    if (SUCCEEDED(hr) && provider)
        hr = uia_element_create_pattern(iface, pattern_id, provider, FALSE, out_pattern);
    if (provider)
        IUnknown_Release(provider);
    return hr;
}

static HRESULT uia_element_get_pattern_as(IUIAutomationElement9 *iface, PATTERNID pattern_id, REFIID riid,
        void **out_pattern, BOOL cached)
{
    IUnknown *pattern = NULL;
    HRESULT hr;

    if (!out_pattern || !riid)
        return E_POINTER;
    *out_pattern = NULL;

    hr = cached ? uia_element_GetCachedPattern(iface, pattern_id, &pattern) :
            uia_element_GetCurrentPattern(iface, pattern_id, &pattern);
    if (FAILED(hr) || !pattern)
        return hr;

    hr = IUnknown_QueryInterface(pattern, riid, out_pattern);
    IUnknown_Release(pattern);
    return hr;
}

static HRESULT WINAPI uia_element_GetCurrentPatternAs(IUIAutomationElement9 *iface, PATTERNID pattern_id,
        REFIID riid, void **out_pattern)
{
    return uia_element_get_pattern_as(iface, pattern_id, riid, out_pattern, FALSE);
}

static HRESULT WINAPI uia_element_GetCachedPatternAs(IUIAutomationElement9 *iface, PATTERNID pattern_id,
        REFIID riid, void **out_pattern)
{
    return uia_element_get_pattern_as(iface, pattern_id, riid, out_pattern, TRUE);
}

static HRESULT WINAPI uia_element_GetCachedParent(IUIAutomationElement9 *iface, IUIAutomationElement **parent)
{
#ifdef __LIBERNT__
    struct uia_element *element = impl_from_IUIAutomationElement9(iface);

    if (!parent)
        return E_POINTER;

    *parent = element->cached_parent;
    if (*parent)
        IUIAutomationElement_AddRef(*parent);
    return S_OK;
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

#ifdef __LIBERNT__
static HRESULT WINAPI uia_element_GetCachedChildren(IUIAutomationElement9 *iface,
        IUIAutomationElementArray **children)
{
    struct uia_element *element = impl_from_IUIAutomationElement9(iface);
    struct uia_element_array *array_data;
    IUIAutomationElementArray *array;
    HRESULT hr;
    int i;

    TRACE("%p, %p\n", iface, children);

    if (!children)
        return E_POINTER;

    *children = NULL;
    if (!element->cached_children_count)
        return S_OK;

    hr = create_uia_element_array_iface(&array, element->cached_children_count);
    if (FAILED(hr))
        return hr;

    array_data = impl_from_IUIAutomationElementArray(array);
    for (i = 0; i < element->cached_children_count; i++)
    {
        IUIAutomationElement_AddRef(element->cached_children[i]);
        array_data->elements[i] = element->cached_children[i];
    }

    *children = array;
    return S_OK;
}
#else
static HRESULT WINAPI uia_element_GetCachedChildren(IUIAutomationElement9 *iface,
        IUIAutomationElementArray **children)
{
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
}
#endif

static HRESULT WINAPI uia_element_get_CurrentProcessId(IUIAutomationElement9 *iface, int *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_integer_property(iface, UIA_ProcessIdPropertyId, FALSE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static void uia_elem_get_control_type(VARIANT *v, CONTROLTYPEID *ret_val)
{
    const struct uia_control_type_info *info = NULL;

    *ret_val = UIA_CustomControlTypeId;
    if (V_VT(v) != VT_I4)
        return;

    if ((info = uia_control_type_info_from_id(V_I4(v))))
        *ret_val = info->control_type_id;
    else
        WARN("Provider returned invalid control type ID %ld\n", V_I4(v));
}

static HRESULT WINAPI uia_element_get_CurrentControlType(IUIAutomationElement9 *iface, CONTROLTYPEID *ret_val)
{
    struct uia_element *element = impl_from_IUIAutomationElement9(iface);
    HRESULT hr;
    VARIANT v;

    TRACE("%p, %p\n", iface, ret_val);

#ifdef __LIBERNT__
    if (!element->node)
        return E_FAIL;
#endif

    VariantInit(&v);
    hr = UiaGetPropertyValue(element->node, UIA_ControlTypePropertyId, &v);
    uia_elem_get_control_type(&v, ret_val);
    VariantClear(&v);

    return hr;
}

static HRESULT WINAPI uia_element_get_CurrentLocalizedControlType(IUIAutomationElement9 *iface, BSTR *ret_val)
{
#ifdef __LIBERNT__
    TRACE("%p, %p\n", iface, ret_val);
    return uia_element_get_string_property(iface, UIA_LocalizedControlTypePropertyId, FALSE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CurrentName(IUIAutomationElement9 *iface, BSTR *ret_val)
{
    struct uia_element *element = impl_from_IUIAutomationElement9(iface);
    HRESULT hr;
    VARIANT v;

    TRACE("%p, %p\n", iface, ret_val);

#ifdef __LIBERNT__
    if (!element->node)
        return E_FAIL;
#endif

    VariantInit(&v);
    hr = UiaGetPropertyValue(element->node, UIA_NamePropertyId, &v);
    if (SUCCEEDED(hr) && V_VT(&v) == VT_BSTR && V_BSTR(&v))
        *ret_val = SysAllocString(V_BSTR(&v));
    else
        *ret_val = SysAllocString(L"");

    VariantClear(&v);
    return hr;
}

static HRESULT WINAPI uia_element_get_CurrentAcceleratorKey(IUIAutomationElement9 *iface, BSTR *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_string_property(iface, UIA_AcceleratorKeyPropertyId, FALSE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CurrentAccessKey(IUIAutomationElement9 *iface, BSTR *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_string_property(iface, UIA_AccessKeyPropertyId, FALSE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CurrentHasKeyboardFocus(IUIAutomationElement9 *iface, BOOL *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_boolean_property(iface, UIA_HasKeyboardFocusPropertyId, FALSE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CurrentIsKeyboardFocusable(IUIAutomationElement9 *iface, BOOL *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_boolean_property(iface, UIA_IsKeyboardFocusablePropertyId, FALSE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CurrentIsEnabled(IUIAutomationElement9 *iface, BOOL *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_boolean_property(iface, UIA_IsEnabledPropertyId, FALSE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CurrentAutomationId(IUIAutomationElement9 *iface, BSTR *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_string_property(iface, UIA_AutomationIdPropertyId, FALSE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CurrentClassName(IUIAutomationElement9 *iface, BSTR *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_string_property(iface, UIA_ClassNamePropertyId, FALSE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CurrentHelpText(IUIAutomationElement9 *iface, BSTR *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_string_property(iface, UIA_HelpTextPropertyId, FALSE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CurrentCulture(IUIAutomationElement9 *iface, int *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_integer_property(iface, UIA_CulturePropertyId, FALSE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CurrentIsControlElement(IUIAutomationElement9 *iface, BOOL *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_boolean_property(iface, UIA_IsControlElementPropertyId, FALSE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CurrentIsContentElement(IUIAutomationElement9 *iface, BOOL *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_boolean_property(iface, UIA_IsContentElementPropertyId, FALSE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CurrentIsPassword(IUIAutomationElement9 *iface, BOOL *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_boolean_property(iface, UIA_IsPasswordPropertyId, FALSE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CurrentNativeWindowHandle(IUIAutomationElement9 *iface, UIA_HWND *ret_val)
{
#ifdef __LIBERNT__
    int value;
    HRESULT hr;

    if (!ret_val)
        return E_POINTER;

    *ret_val = NULL;
    hr = uia_element_get_integer_property(iface, UIA_NativeWindowHandlePropertyId, FALSE, &value);
    if (SUCCEEDED(hr))
        *ret_val = UlongToHandle(value);
    return hr;
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CurrentItemType(IUIAutomationElement9 *iface, BSTR *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_string_property(iface, UIA_ItemTypePropertyId, FALSE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CurrentIsOffscreen(IUIAutomationElement9 *iface, BOOL *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_boolean_property(iface, UIA_IsOffscreenPropertyId, FALSE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CurrentOrientation(IUIAutomationElement9 *iface, enum OrientationType *ret_val)
{
#ifdef __LIBERNT__
    int value;
    HRESULT hr;

    if (!ret_val)
        return E_POINTER;

    hr = uia_element_get_integer_property(iface, UIA_OrientationPropertyId, FALSE, &value);
    if (SUCCEEDED(hr))
        *ret_val = (enum OrientationType)value;
    return hr;
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CurrentFrameworkId(IUIAutomationElement9 *iface, BSTR *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_string_property(iface, UIA_FrameworkIdPropertyId, FALSE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CurrentIsRequiredForForm(IUIAutomationElement9 *iface, BOOL *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_boolean_property(iface, UIA_IsRequiredForFormPropertyId, FALSE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CurrentItemStatus(IUIAutomationElement9 *iface, BSTR *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_string_property(iface, UIA_ItemStatusPropertyId, FALSE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static void uia_variant_rect_to_rect(VARIANT *v, RECT *ret_val)
{
    double *vals;
    HRESULT hr;

    memset(ret_val, 0, sizeof(*ret_val));
    if (V_VT(v) != (VT_R8 | VT_ARRAY))
        return;

    hr = SafeArrayAccessData(V_ARRAY(v), (void **)&vals);
    if (FAILED(hr))
    {
        WARN("SafeArrayAccessData failed with hr %#lx\n", hr);
        return;
    }

    ret_val->left = vals[0];
    ret_val->top = vals[1];
    ret_val->right = ret_val->left + vals[2];
    ret_val->bottom = ret_val->top + vals[3];

    hr = SafeArrayUnaccessData(V_ARRAY(v));
    if (FAILED(hr))
        WARN("SafeArrayUnaccessData failed with hr %#lx\n", hr);
}

static HRESULT WINAPI uia_element_get_CurrentBoundingRectangle(IUIAutomationElement9 *iface, RECT *ret_val)
{
    struct uia_element *element = impl_from_IUIAutomationElement9(iface);
    HRESULT hr;
    VARIANT v;

    TRACE("%p, %p\n", element, ret_val);

#ifdef __LIBERNT__
    if (!element->node)
        return E_FAIL;
#endif

    VariantInit(&v);
    hr = UiaGetPropertyValue(element->node, UIA_BoundingRectanglePropertyId, &v);
    uia_variant_rect_to_rect(&v, ret_val);

    VariantClear(&v);
    return hr;
}

static HRESULT WINAPI uia_element_get_CurrentLabeledBy(IUIAutomationElement9 *iface, IUIAutomationElement **ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_interface_property(iface, UIA_LabeledByPropertyId, FALSE,
            &IID_IUIAutomationElement, (void **)ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CurrentAriaRole(IUIAutomationElement9 *iface, BSTR *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_string_property(iface, UIA_AriaRolePropertyId, FALSE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CurrentAriaProperties(IUIAutomationElement9 *iface, BSTR *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_string_property(iface, UIA_AriaPropertiesPropertyId, FALSE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CurrentIsDataValidForForm(IUIAutomationElement9 *iface, BOOL *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_boolean_property(iface, UIA_IsDataValidForFormPropertyId, FALSE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CurrentControllerFor(IUIAutomationElement9 *iface,
        IUIAutomationElementArray **ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_interface_property(iface, UIA_ControllerForPropertyId, FALSE,
            &IID_IUIAutomationElementArray, (void **)ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CurrentDescribedBy(IUIAutomationElement9 *iface,
        IUIAutomationElementArray **ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_interface_property(iface, UIA_DescribedByPropertyId, FALSE,
            &IID_IUIAutomationElementArray, (void **)ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CurrentFlowsTo(IUIAutomationElement9 *iface, IUIAutomationElementArray **ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_interface_property(iface, UIA_FlowsToPropertyId, FALSE,
            &IID_IUIAutomationElementArray, (void **)ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CurrentProviderDescription(IUIAutomationElement9 *iface, BSTR *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_string_property(iface, UIA_ProviderDescriptionPropertyId, FALSE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CachedProcessId(IUIAutomationElement9 *iface, int *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_integer_property(iface, UIA_ProcessIdPropertyId, TRUE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CachedControlType(IUIAutomationElement9 *iface, CONTROLTYPEID *ret_val)
{
    struct uia_element *element = impl_from_IUIAutomationElement9(iface);
    const int prop_id = UIA_ControlTypePropertyId;
    struct uia_cache_property *cache_prop = NULL;

    TRACE("%p, %p\n", iface, ret_val);

    if (!ret_val)
        return E_POINTER;

    if (!(cache_prop = bsearch(&prop_id, element->cached_props, element->cached_props_count, sizeof(*cache_prop),
            uia_cached_property_id_compare)))
        return E_INVALIDARG;

    uia_elem_get_control_type(&cache_prop->prop_val, ret_val);
    return S_OK;
}

static HRESULT WINAPI uia_element_get_CachedLocalizedControlType(IUIAutomationElement9 *iface, BSTR *ret_val)
{
#ifdef __LIBERNT__
    TRACE("%p, %p\n", iface, ret_val);
    return uia_element_get_string_property(iface, UIA_LocalizedControlTypePropertyId, TRUE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CachedName(IUIAutomationElement9 *iface, BSTR *ret_val)
{
    struct uia_element *element = impl_from_IUIAutomationElement9(iface);
    struct uia_cache_property *cache_prop = NULL;
    const int prop_id = UIA_NamePropertyId;

    TRACE("%p, %p\n", iface, ret_val);

    if (!ret_val)
        return E_POINTER;

    if (!(cache_prop = bsearch(&prop_id, element->cached_props, element->cached_props_count, sizeof(*cache_prop),
            uia_cached_property_id_compare)))
        return E_INVALIDARG;

    if ((V_VT(&cache_prop->prop_val) == VT_BSTR) && V_BSTR(&cache_prop->prop_val))
        *ret_val = SysAllocString(V_BSTR(&cache_prop->prop_val));
    else
        *ret_val = SysAllocString(L"");

    return S_OK;
}

static HRESULT WINAPI uia_element_get_CachedAcceleratorKey(IUIAutomationElement9 *iface, BSTR *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_string_property(iface, UIA_AcceleratorKeyPropertyId, TRUE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CachedAccessKey(IUIAutomationElement9 *iface, BSTR *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_string_property(iface, UIA_AccessKeyPropertyId, TRUE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CachedHasKeyboardFocus(IUIAutomationElement9 *iface, BOOL *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_boolean_property(iface, UIA_HasKeyboardFocusPropertyId, TRUE, ret_val);
#else
    struct uia_element *element = impl_from_IUIAutomationElement9(iface);
    const int prop_id = UIA_HasKeyboardFocusPropertyId;
    struct uia_cache_property *cache_prop = NULL;

    TRACE("%p, %p\n", iface, ret_val);

    if (!ret_val)
        return E_POINTER;

    if (!(cache_prop = bsearch(&prop_id, element->cached_props, element->cached_props_count, sizeof(*cache_prop),
            uia_cached_property_id_compare)))
        return E_INVALIDARG;

    *ret_val = ((V_VT(&cache_prop->prop_val) == VT_BOOL) && (V_BOOL(&cache_prop->prop_val) == VARIANT_TRUE));
    return S_OK;
#endif
}

static HRESULT WINAPI uia_element_get_CachedIsKeyboardFocusable(IUIAutomationElement9 *iface, BOOL *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_boolean_property(iface, UIA_IsKeyboardFocusablePropertyId, TRUE, ret_val);
#else
    struct uia_element *element = impl_from_IUIAutomationElement9(iface);
    const int prop_id = UIA_IsKeyboardFocusablePropertyId;
    struct uia_cache_property *cache_prop = NULL;

    TRACE("%p, %p\n", iface, ret_val);

    if (!ret_val)
        return E_POINTER;

    if (!(cache_prop = bsearch(&prop_id, element->cached_props, element->cached_props_count, sizeof(*cache_prop),
            uia_cached_property_id_compare)))
        return E_INVALIDARG;

    *ret_val = ((V_VT(&cache_prop->prop_val) == VT_BOOL) && (V_BOOL(&cache_prop->prop_val) == VARIANT_TRUE));
    return S_OK;
#endif
}

static HRESULT WINAPI uia_element_get_CachedIsEnabled(IUIAutomationElement9 *iface, BOOL *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_boolean_property(iface, UIA_IsEnabledPropertyId, TRUE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CachedAutomationId(IUIAutomationElement9 *iface, BSTR *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_string_property(iface, UIA_AutomationIdPropertyId, TRUE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CachedClassName(IUIAutomationElement9 *iface, BSTR *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_string_property(iface, UIA_ClassNamePropertyId, TRUE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CachedHelpText(IUIAutomationElement9 *iface, BSTR *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_string_property(iface, UIA_HelpTextPropertyId, TRUE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CachedCulture(IUIAutomationElement9 *iface, int *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_integer_property(iface, UIA_CulturePropertyId, TRUE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CachedIsControlElement(IUIAutomationElement9 *iface, BOOL *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_boolean_property(iface, UIA_IsControlElementPropertyId, TRUE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CachedIsContentElement(IUIAutomationElement9 *iface, BOOL *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_boolean_property(iface, UIA_IsContentElementPropertyId, TRUE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CachedIsPassword(IUIAutomationElement9 *iface, BOOL *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_boolean_property(iface, UIA_IsPasswordPropertyId, TRUE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CachedNativeWindowHandle(IUIAutomationElement9 *iface, UIA_HWND *ret_val)
{
#ifdef __LIBERNT__
    int value;
    HRESULT hr;

    if (!ret_val)
        return E_POINTER;

    *ret_val = NULL;
    hr = uia_element_get_integer_property(iface, UIA_NativeWindowHandlePropertyId, TRUE, &value);
    if (SUCCEEDED(hr))
        *ret_val = UlongToHandle(value);
    return hr;
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CachedItemType(IUIAutomationElement9 *iface, BSTR *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_string_property(iface, UIA_ItemTypePropertyId, TRUE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CachedIsOffscreen(IUIAutomationElement9 *iface, BOOL *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_boolean_property(iface, UIA_IsOffscreenPropertyId, TRUE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CachedOrientation(IUIAutomationElement9 *iface,
        enum OrientationType *ret_val)
{
#ifdef __LIBERNT__
    int value;
    HRESULT hr;

    if (!ret_val)
        return E_POINTER;

    hr = uia_element_get_integer_property(iface, UIA_OrientationPropertyId, TRUE, &value);
    if (SUCCEEDED(hr))
        *ret_val = (enum OrientationType)value;
    return hr;
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CachedFrameworkId(IUIAutomationElement9 *iface, BSTR *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_string_property(iface, UIA_FrameworkIdPropertyId, TRUE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CachedIsRequiredForForm(IUIAutomationElement9 *iface, BOOL *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_boolean_property(iface, UIA_IsRequiredForFormPropertyId, TRUE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CachedItemStatus(IUIAutomationElement9 *iface, BSTR *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_string_property(iface, UIA_ItemStatusPropertyId, TRUE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CachedBoundingRectangle(IUIAutomationElement9 *iface, RECT *ret_val)
{
    struct uia_element *element = impl_from_IUIAutomationElement9(iface);
    const int prop_id = UIA_BoundingRectanglePropertyId;
    struct uia_cache_property *cache_prop = NULL;

    TRACE("%p, %p\n", iface, ret_val);

    if (!ret_val)
        return E_POINTER;

    if (!(cache_prop = bsearch(&prop_id, element->cached_props, element->cached_props_count, sizeof(*cache_prop),
            uia_cached_property_id_compare)))
        return E_INVALIDARG;

    uia_variant_rect_to_rect(&cache_prop->prop_val, ret_val);
    return S_OK;
}

static HRESULT WINAPI uia_element_get_CachedLabeledBy(IUIAutomationElement9 *iface, IUIAutomationElement **ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_interface_property(iface, UIA_LabeledByPropertyId, TRUE,
            &IID_IUIAutomationElement, (void **)ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CachedAriaRole(IUIAutomationElement9 *iface, BSTR *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_string_property(iface, UIA_AriaRolePropertyId, TRUE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CachedAriaProperties(IUIAutomationElement9 *iface, BSTR *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_string_property(iface, UIA_AriaPropertiesPropertyId, TRUE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CachedIsDataValidForForm(IUIAutomationElement9 *iface, BOOL *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_boolean_property(iface, UIA_IsDataValidForFormPropertyId, TRUE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CachedControllerFor(IUIAutomationElement9 *iface,
        IUIAutomationElementArray **ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_interface_property(iface, UIA_ControllerForPropertyId, TRUE,
            &IID_IUIAutomationElementArray, (void **)ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CachedDescribedBy(IUIAutomationElement9 *iface,
        IUIAutomationElementArray **ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_interface_property(iface, UIA_DescribedByPropertyId, TRUE,
            &IID_IUIAutomationElementArray, (void **)ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CachedFlowsTo(IUIAutomationElement9 *iface, IUIAutomationElementArray **ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_interface_property(iface, UIA_FlowsToPropertyId, TRUE,
            &IID_IUIAutomationElementArray, (void **)ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CachedProviderDescription(IUIAutomationElement9 *iface, BSTR *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_string_property(iface, UIA_ProviderDescriptionPropertyId, TRUE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

#ifdef __LIBERNT__
static HRESULT uia_point_matches_element(POINT point, SAFEARRAY *runtime_id, BOOL *match)
{
    HUIANODE target;
    SAFEARRAY *target_id = NULL;
    HRESULT hr;

    *match = FALSE;
    hr = uia_node_from_point(point, &target);
    if (FAILED(hr))
        return hr;
    hr = UiaGetRuntimeId(target, &target_id);
    UiaNodeRelease(target);
    if (SUCCEEDED(hr) && target_id)
        *match = !uia_compare_safearrays(runtime_id, target_id, UIAutomationType_IntArray);
    SafeArrayDestroy(target_id);
    return hr;
}
#endif

static HRESULT WINAPI uia_element_GetClickablePoint(IUIAutomationElement9 *iface, POINT *clickable, BOOL *got_clickable)
{
#ifdef __LIBERNT__
    struct uia_element *element = impl_from_IUIAutomationElement9(iface);
    SAFEARRAY *runtime_id = NULL;
    POINT point = {0};
    LONGLONG width, height;
    LONG x[3], y[3], first = 0, second = 1;
    double coordinates[2];
    RECT bounds;
    VARIANT value;
    HRESULT hr;
    unsigned int i, j;

    TRACE("%p, %p, %p\n", iface, clickable, got_clickable);

    if (!got_clickable)
        return E_POINTER;
    *got_clickable = FALSE;
    if (!clickable)
        return E_POINTER;
    *clickable = point;
    if (!element->node)
        return E_FAIL;

    hr = UiaGetRuntimeId(element->node, &runtime_id);
    if (FAILED(hr) || !runtime_id)
        goto done;

    VariantInit(&value);
    hr = UiaGetPropertyValue(element->node, UIA_ClickablePointPropertyId, &value);
    if (SUCCEEDED(hr) && V_VT(&value) == (VT_R8 | VT_ARRAY) &&
        SUCCEEDED(SafeArrayGetElement(V_ARRAY(&value), &first, &coordinates[0])) &&
        SUCCEEDED(SafeArrayGetElement(V_ARRAY(&value), &second, &coordinates[1])))
    {
        point.x = coordinates[0];
        point.y = coordinates[1];
        hr = uia_point_matches_element(point, runtime_id, got_clickable);
    }
    VariantClear(&value);
    if (FAILED(hr) || *got_clickable)
        goto done;

    hr = uia_element_get_CurrentBoundingRectangle(iface, &bounds);
    if (FAILED(hr) || IsRectEmpty(&bounds))
        goto done;

    width = (LONGLONG)bounds.right - bounds.left;
    height = (LONGLONG)bounds.bottom - bounds.top;
    x[0] = bounds.left + width / 2;
    x[1] = bounds.left + (width > 2);
    x[2] = bounds.right - 1 - (width > 2);
    y[0] = bounds.top + height / 2;
    y[1] = bounds.top + (height > 2);
    y[2] = bounds.bottom - 1 - (height > 2);
    for (i = 0; i < ARRAY_SIZE(y); i++)
    {
        for (j = 0; j < ARRAY_SIZE(x); j++)
        {
            point.x = x[j];
            point.y = y[i];
            hr = uia_point_matches_element(point, runtime_id, got_clickable);
            if (FAILED(hr) || *got_clickable)
                goto done;
        }
    }

done:
    if (*got_clickable)
        *clickable = point;
    SafeArrayDestroy(runtime_id);
    return hr;
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CurrentOptimizeForVisualContent(IUIAutomationElement9 *iface, BOOL *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_boolean_property(iface, UIA_OptimizeForVisualContentPropertyId, FALSE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CachedOptimizeForVisualContent(IUIAutomationElement9 *iface, BOOL *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_boolean_property(iface, UIA_OptimizeForVisualContentPropertyId, TRUE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CurrentLiveSetting(IUIAutomationElement9 *iface, enum LiveSetting *ret_val)
{
#ifdef __LIBERNT__
    int value;
    HRESULT hr;

    if (!ret_val)
        return E_POINTER;

    hr = uia_element_get_integer_property(iface, UIA_LiveSettingPropertyId, FALSE, &value);
    if (SUCCEEDED(hr))
        *ret_val = (enum LiveSetting)value;
    return hr;
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CachedLiveSetting(IUIAutomationElement9 *iface, enum LiveSetting *ret_val)
{
#ifdef __LIBERNT__
    int value;
    HRESULT hr;

    if (!ret_val)
        return E_POINTER;

    hr = uia_element_get_integer_property(iface, UIA_LiveSettingPropertyId, TRUE, &value);
    if (SUCCEEDED(hr))
        *ret_val = (enum LiveSetting)value;
    return hr;
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CurrentFlowsFrom(IUIAutomationElement9 *iface,
        IUIAutomationElementArray **ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_interface_property(iface, UIA_FlowsFromPropertyId, FALSE,
            &IID_IUIAutomationElementArray, (void **)ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CachedFlowsFrom(IUIAutomationElement9 *iface, IUIAutomationElementArray **ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_interface_property(iface, UIA_FlowsFromPropertyId, TRUE,
            &IID_IUIAutomationElementArray, (void **)ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_ShowContextMenu(IUIAutomationElement9 *iface)
{
#ifdef __LIBERNT__
    struct uia_element *element = impl_from_IUIAutomationElement9(iface);
    HRESULT hr;

    TRACE("%p\n", iface);

    if (!element->node)
        return E_FAIL;

    hr = uia_show_context_menu((IWineUiaNode *)element->node);
    return hr == S_FALSE ? S_OK : hr;
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CurrentIsPeripheral(IUIAutomationElement9 *iface, BOOL *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_boolean_property(iface, UIA_IsPeripheralPropertyId, FALSE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CachedIsPeripheral(IUIAutomationElement9 *iface, BOOL *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_boolean_property(iface, UIA_IsPeripheralPropertyId, TRUE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CurrentPositionInSet(IUIAutomationElement9 *iface, int *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_integer_property(iface, UIA_PositionInSetPropertyId, FALSE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CurrentSizeOfSet(IUIAutomationElement9 *iface, int *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_integer_property(iface, UIA_SizeOfSetPropertyId, FALSE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CurrentLevel(IUIAutomationElement9 *iface, int *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_integer_property(iface, UIA_LevelPropertyId, FALSE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CurrentAnnotationTypes(IUIAutomationElement9 *iface, SAFEARRAY **ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_integer_array_property(iface, UIA_AnnotationTypesPropertyId, FALSE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CurrentAnnotationObjects(IUIAutomationElement9 *iface,
        IUIAutomationElementArray **ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_interface_property(iface, UIA_AnnotationObjectsPropertyId, FALSE,
            &IID_IUIAutomationElementArray, (void **)ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CachedPositionInSet(IUIAutomationElement9 *iface, int *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_integer_property(iface, UIA_PositionInSetPropertyId, TRUE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CachedSizeOfSet(IUIAutomationElement9 *iface, int *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_integer_property(iface, UIA_SizeOfSetPropertyId, TRUE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CachedLevel(IUIAutomationElement9 *iface, int *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_integer_property(iface, UIA_LevelPropertyId, TRUE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CachedAnnotationTypes(IUIAutomationElement9 *iface, SAFEARRAY **ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_integer_array_property(iface, UIA_AnnotationTypesPropertyId, TRUE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CachedAnnotationObjects(IUIAutomationElement9 *iface,
        IUIAutomationElementArray **ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_interface_property(iface, UIA_AnnotationObjectsPropertyId, TRUE,
            &IID_IUIAutomationElementArray, (void **)ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CurrentLandmarkType(IUIAutomationElement9 *iface, LANDMARKTYPEID *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_integer_property(iface, UIA_LandmarkTypePropertyId, FALSE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CurrentLocalizedLandmarkType(IUIAutomationElement9 *iface, BSTR *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_string_property(iface, UIA_LocalizedLandmarkTypePropertyId, FALSE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CachedLandmarkType(IUIAutomationElement9 *iface, LANDMARKTYPEID *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_integer_property(iface, UIA_LandmarkTypePropertyId, TRUE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CachedLocalizedLandmarkType(IUIAutomationElement9 *iface, BSTR *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_string_property(iface, UIA_LocalizedLandmarkTypePropertyId, TRUE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CurrentFullDescription(IUIAutomationElement9 *iface, BSTR *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_string_property(iface, UIA_FullDescriptionPropertyId, FALSE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CachedFullDescription(IUIAutomationElement9 *iface, BSTR *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_string_property(iface, UIA_FullDescriptionPropertyId, TRUE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static const IUIAutomationElement9Vtbl uia_element_vtbl;

static HRESULT init_search_options(IUIAutomationElement9 *iface, enum TreeTraversalOptions order,
        IUIAutomationElement *root, struct uia_search_options *options)
{
    struct uia_element *element = impl_from_IUIAutomationElement9(iface);

    if (!element->node)
        return E_FAIL;

    options->boundary = NULL;
    options->order = order;
    if (root)
    {
        if (root->lpVtbl != (IUIAutomationElementVtbl *)&uia_element_vtbl)
            return E_INVALIDARG;
        options->boundary = impl_from_IUIAutomationElement9((IUIAutomationElement9 *)root)->node;
        if (!options->boundary)
            return E_POINTER;
    }
    return S_OK;
}

static HRESULT WINAPI uia_element_FindFirstWithOptions(IUIAutomationElement9 *iface, enum TreeScope scope,
        IUIAutomationCondition *condition, enum TreeTraversalOptions traversal_opts, IUIAutomationElement *root,
        IUIAutomationElement **found)
{
    IUIAutomationCacheRequest *cache_req;
    HRESULT hr;

    if (!found)
        return E_POINTER;
    *found = NULL;
    hr = create_uia_cache_request_iface(&cache_req);
    if (FAILED(hr))
        return hr;

    hr = IUIAutomationElement9_FindFirstWithOptionsBuildCache(iface, scope, condition, cache_req, traversal_opts, root, found);
    IUIAutomationCacheRequest_Release(cache_req);
    return hr;
}

static HRESULT WINAPI uia_element_FindAllWithOptions(IUIAutomationElement9 *iface, enum TreeScope scope,
        IUIAutomationCondition *condition, enum TreeTraversalOptions traversal_opts, IUIAutomationElement *root,
        IUIAutomationElementArray **found)
{
    IUIAutomationCacheRequest *cache_req;
    HRESULT hr;

    if (!found)
        return E_POINTER;
    *found = NULL;
    hr = create_uia_cache_request_iface(&cache_req);
    if (FAILED(hr))
        return hr;

    hr = IUIAutomationElement9_FindAllWithOptionsBuildCache(iface, scope, condition, cache_req, traversal_opts, root, found);
    IUIAutomationCacheRequest_Release(cache_req);
    return hr;
}

static HRESULT WINAPI uia_element_FindFirstWithOptionsBuildCache(IUIAutomationElement9 *iface, enum TreeScope scope,
        IUIAutomationCondition *condition, IUIAutomationCacheRequest *cache_req,
        enum TreeTraversalOptions traversal_opts, IUIAutomationElement *root, IUIAutomationElement **found)
{
    struct uia_search_options options;
    HRESULT hr;

    TRACE("%p, %#x, %p, %p, %#x, %p, %p\n", iface, scope, condition, cache_req, traversal_opts, root, found);

    if (!found)
        return E_POINTER;
    *found = NULL;
    hr = init_search_options(iface, traversal_opts, root, &options);
    if (FAILED(hr))
        return hr;

    return find_first_with_cache(iface, scope, condition, cache_req, &options, found);
}

static HRESULT WINAPI uia_element_FindAllWithOptionsBuildCache(IUIAutomationElement9 *iface, enum TreeScope scope,
        IUIAutomationCondition *condition, IUIAutomationCacheRequest *cache_req,
        enum TreeTraversalOptions traversal_opts, IUIAutomationElement *root, IUIAutomationElementArray **found)
{
    struct uia_search_options options;
    HRESULT hr;

    TRACE("%p, %#x, %p, %p, %#x, %p, %p\n", iface, scope, condition, cache_req, traversal_opts, root, found);

    if (!found)
        return E_POINTER;
    *found = NULL;
    hr = init_search_options(iface, traversal_opts, root, &options);
    if (FAILED(hr))
        return hr;

    return find_all_with_cache(iface, scope, condition, cache_req, &options, found);
}

static HRESULT WINAPI uia_element_GetCurrentMetadataValue(IUIAutomationElement9 *iface, int target_id,
        METADATAID metadata_id, VARIANT *ret_val)
{
#ifdef __LIBERNT__
    struct uia_element *element = impl_from_IUIAutomationElement9(iface);
    static const PROPERTYID last_standard_property = 30175;

    TRACE("%p, %d, %d, %p\n", iface, target_id, metadata_id, ret_val);

    if (!ret_val)
        return E_POINTER;
    VariantInit(ret_val);
    if (!element->node)
        return E_FAIL;
    if (target_id < UIA_RuntimeIdPropertyId || target_id > last_standard_property ||
            metadata_id != UIA_SayAsInterpretAsMetadataId)
        return E_INVALIDARG;

    return uia_get_metadata_value((IWineUiaNode *)element->node, target_id, metadata_id, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CurrentHeadingLevel(IUIAutomationElement9 *iface, HEADINGLEVELID *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_integer_property(iface, UIA_HeadingLevelPropertyId, FALSE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CachedHeadingLevel(IUIAutomationElement9 *iface, HEADINGLEVELID *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_integer_property(iface, UIA_HeadingLevelPropertyId, TRUE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CurrentIsDialog(IUIAutomationElement9 *iface, BOOL *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_boolean_property(iface, UIA_IsDialogPropertyId, FALSE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_element_get_CachedIsDialog(IUIAutomationElement9 *iface, BOOL *ret_val)
{
#ifdef __LIBERNT__
    return uia_element_get_boolean_property(iface, UIA_IsDialogPropertyId, TRUE, ret_val);
#else
    FIXME("%p: stub\n", iface);
    return E_NOTIMPL;
#endif
}

static const IUIAutomationElement9Vtbl uia_element_vtbl = {
    uia_element_QueryInterface,
    uia_element_AddRef,
    uia_element_Release,
    uia_element_SetFocus,
    uia_element_GetRuntimeId,
    uia_element_FindFirst,
    uia_element_FindAll,
    uia_element_FindFirstBuildCache,
    uia_element_FindAllBuildCache,
    uia_element_BuildUpdatedCache,
    uia_element_GetCurrentPropertyValue,
    uia_element_GetCurrentPropertyValueEx,
    uia_element_GetCachedPropertyValue,
    uia_element_GetCachedPropertyValueEx,
    uia_element_GetCurrentPatternAs,
    uia_element_GetCachedPatternAs,
    uia_element_GetCurrentPattern,
    uia_element_GetCachedPattern,
    uia_element_GetCachedParent,
    uia_element_GetCachedChildren,
    uia_element_get_CurrentProcessId,
    uia_element_get_CurrentControlType,
    uia_element_get_CurrentLocalizedControlType,
    uia_element_get_CurrentName,
    uia_element_get_CurrentAcceleratorKey,
    uia_element_get_CurrentAccessKey,
    uia_element_get_CurrentHasKeyboardFocus,
    uia_element_get_CurrentIsKeyboardFocusable,
    uia_element_get_CurrentIsEnabled,
    uia_element_get_CurrentAutomationId,
    uia_element_get_CurrentClassName,
    uia_element_get_CurrentHelpText,
    uia_element_get_CurrentCulture,
    uia_element_get_CurrentIsControlElement,
    uia_element_get_CurrentIsContentElement,
    uia_element_get_CurrentIsPassword,
    uia_element_get_CurrentNativeWindowHandle,
    uia_element_get_CurrentItemType,
    uia_element_get_CurrentIsOffscreen,
    uia_element_get_CurrentOrientation,
    uia_element_get_CurrentFrameworkId,
    uia_element_get_CurrentIsRequiredForForm,
    uia_element_get_CurrentItemStatus,
    uia_element_get_CurrentBoundingRectangle,
    uia_element_get_CurrentLabeledBy,
    uia_element_get_CurrentAriaRole,
    uia_element_get_CurrentAriaProperties,
    uia_element_get_CurrentIsDataValidForForm,
    uia_element_get_CurrentControllerFor,
    uia_element_get_CurrentDescribedBy,
    uia_element_get_CurrentFlowsTo,
    uia_element_get_CurrentProviderDescription,
    uia_element_get_CachedProcessId,
    uia_element_get_CachedControlType,
    uia_element_get_CachedLocalizedControlType,
    uia_element_get_CachedName,
    uia_element_get_CachedAcceleratorKey,
    uia_element_get_CachedAccessKey,
    uia_element_get_CachedHasKeyboardFocus,
    uia_element_get_CachedIsKeyboardFocusable,
    uia_element_get_CachedIsEnabled,
    uia_element_get_CachedAutomationId,
    uia_element_get_CachedClassName,
    uia_element_get_CachedHelpText,
    uia_element_get_CachedCulture,
    uia_element_get_CachedIsControlElement,
    uia_element_get_CachedIsContentElement,
    uia_element_get_CachedIsPassword,
    uia_element_get_CachedNativeWindowHandle,
    uia_element_get_CachedItemType,
    uia_element_get_CachedIsOffscreen,
    uia_element_get_CachedOrientation,
    uia_element_get_CachedFrameworkId,
    uia_element_get_CachedIsRequiredForForm,
    uia_element_get_CachedItemStatus,
    uia_element_get_CachedBoundingRectangle,
    uia_element_get_CachedLabeledBy,
    uia_element_get_CachedAriaRole,
    uia_element_get_CachedAriaProperties,
    uia_element_get_CachedIsDataValidForForm,
    uia_element_get_CachedControllerFor,
    uia_element_get_CachedDescribedBy,
    uia_element_get_CachedFlowsTo,
    uia_element_get_CachedProviderDescription,
    uia_element_GetClickablePoint,
    uia_element_get_CurrentOptimizeForVisualContent,
    uia_element_get_CachedOptimizeForVisualContent,
    uia_element_get_CurrentLiveSetting,
    uia_element_get_CachedLiveSetting,
    uia_element_get_CurrentFlowsFrom,
    uia_element_get_CachedFlowsFrom,
    uia_element_ShowContextMenu,
    uia_element_get_CurrentIsPeripheral,
    uia_element_get_CachedIsPeripheral,
    uia_element_get_CurrentPositionInSet,
    uia_element_get_CurrentSizeOfSet,
    uia_element_get_CurrentLevel,
    uia_element_get_CurrentAnnotationTypes,
    uia_element_get_CurrentAnnotationObjects,
    uia_element_get_CachedPositionInSet,
    uia_element_get_CachedSizeOfSet,
    uia_element_get_CachedLevel,
    uia_element_get_CachedAnnotationTypes,
    uia_element_get_CachedAnnotationObjects,
    uia_element_get_CurrentLandmarkType,
    uia_element_get_CurrentLocalizedLandmarkType,
    uia_element_get_CachedLandmarkType,
    uia_element_get_CachedLocalizedLandmarkType,
    uia_element_get_CurrentFullDescription,
    uia_element_get_CachedFullDescription,
    uia_element_FindFirstWithOptions,
    uia_element_FindAllWithOptions,
    uia_element_FindFirstWithOptionsBuildCache,
    uia_element_FindAllWithOptionsBuildCache,
    uia_element_GetCurrentMetadataValue,
    uia_element_get_CurrentHeadingLevel,
    uia_element_get_CachedHeadingLevel,
    uia_element_get_CurrentIsDialog,
    uia_element_get_CachedIsDialog,
};

static HRESULT create_uia_element(IUIAutomationElement **iface, BOOL from_cui8, HUIANODE node)
{
    struct uia_element *element = calloc(1, sizeof(*element));
    HRESULT hr;

    *iface = NULL;
    if (!element)
        return E_OUTOFMEMORY;

    element->IUIAutomationElement9_iface.lpVtbl = &uia_element_vtbl;
    element->ref = 1;
    element->from_cui8 = from_cui8;
    element->node = node;

    hr = CoCreateFreeThreadedMarshaler((IUnknown *)&element->IUIAutomationElement9_iface, &element->marshal);
    if (FAILED(hr))
    {
        free(element);
        return hr;
    }

    *iface = (IUIAutomationElement *)&element->IUIAutomationElement9_iface;
    return S_OK;
}

static int __cdecl uia_compare_cache_props(const void *a, const void *b)
{
    struct uia_cache_property *prop1 = (struct uia_cache_property *)a;
    struct uia_cache_property *prop2 = (struct uia_cache_property *)b;

    return (prop1->prop_id > prop2->prop_id) - (prop1->prop_id < prop2->prop_id);
}

static HRESULT create_uia_element_from_cache_row(IUIAutomationElement **iface, BOOL from_cui8,
        struct UiaCacheRequest *cache_req, LONG start_idx, SAFEARRAY *req_data)
{
    IUIAutomationElement *element = NULL;
    struct uia_element *elem_data;
    HUIANODE node = NULL;
    BOOL full = cache_req->automationElementMode == AutomationElementMode_Full;
    int i;
    LONG idx[2];
    HRESULT hr;
    VARIANT v;

    *iface = NULL;

    VariantInit(&v);
    idx[0] = start_idx;
    idx[1] = 0;
    hr = SafeArrayGetElement(req_data, idx, &v);
    if (FAILED(hr))
        goto exit;
    if (V_VT(&v) != VT_EMPTY)
    {
        hr = UiaHUiaNodeFromVariant(&v, &node);
        VariantClear(&v);
        if (FAILED(hr))
            goto exit;
    }

    hr = create_uia_element(&element, from_cui8, full ? node : NULL);
    if (FAILED(hr))
        goto exit;

    elem_data = impl_from_IUIAutomationElement9((IUIAutomationElement9 *)element);
    if (!full)
        elem_data->cached_pattern_node = node;
    node = NULL;
    if (cache_req->cPatterns)
    {
        elem_data->cached_patterns = calloc(cache_req->cPatterns, sizeof(*elem_data->cached_patterns));
        if (!elem_data->cached_patterns)
        {
            hr = E_OUTOFMEMORY;
            goto exit;
        }

        elem_data->cached_patterns_count = cache_req->cPatterns;
        for (i = 0; i < cache_req->cPatterns; i++)
        {
            idx[1] = 1 + cache_req->cProperties + i;
            hr = SafeArrayGetElement(req_data, idx, &v);
            if (FAILED(hr))
                goto exit;
            if (V_VT(&v) != VT_EMPTY && V_VT(&v) != VT_UNKNOWN)
            {
                VariantClear(&v);
                hr = E_UNEXPECTED;
                goto exit;
            }

            elem_data->cached_patterns[i].id = cache_req->pPatterns[i];
            if (V_VT(&v) == VT_UNKNOWN)
                elem_data->cached_patterns[i].object = V_UNKNOWN(&v);
            VariantInit(&v);
        }
    }

    if (cache_req->cProperties)
    {
        elem_data->cached_props = calloc(cache_req->cProperties, sizeof(*elem_data->cached_props));
        if (!elem_data->cached_props)
        {
            hr = E_OUTOFMEMORY;
            goto exit;
        }

        elem_data->cached_props_count = cache_req->cProperties;
        for (i = 0; i < cache_req->cProperties; i++)
        {
            const struct uia_prop_info *prop_info = uia_prop_info_from_id(cache_req->pProperties[i]);

            elem_data->cached_props[i].prop_id = prop_info->prop_id;

            idx[0] = start_idx;
            idx[1] = 1 + i;
            hr = SafeArrayGetElement(req_data, idx, &elem_data->cached_props[i].prop_val);
            if (FAILED(hr))
                goto exit;

            if ((prop_info->type == UIAutomationType_Element) || (prop_info->type == UIAutomationType_ElementArray))
            {
                hr = get_element_variant_from_node_variant(&elem_data->cached_props[i].prop_val,
                        from_cui8, prop_info->type);
                if (FAILED(hr))
                    goto exit;
            }
        }

        /*
         * Sort the array of cached properties by property ID so that we can
         * access the values with bsearch.
         */
        qsort(elem_data->cached_props, elem_data->cached_props_count, sizeof(*elem_data->cached_props),
                uia_compare_cache_props);
    }

    *iface = element;

exit:
    UiaNodeRelease(node);
    if (FAILED(hr))
    {
        WARN("Failed to create element from cache request, hr %#lx\n", hr);
        if (element)
            IUIAutomationElement_Release(element);
    }

    return hr;
}

#ifdef __LIBERNT__
static HRESULT append_cached_child(struct uia_element *elem_data, IUIAutomationElement *child)
{
    IUIAutomationElement **children;

    children = realloc(elem_data->cached_children, (elem_data->cached_children_count + 1) * sizeof(*children));
    if (!children)
        return E_OUTOFMEMORY;

    children[elem_data->cached_children_count++] = child;
    elem_data->cached_children = children;
    return S_OK;
}

/*
 * A cached row begins with 'P'. A root with no row begins with '('.
 * The child entries precede the closing ')'.
 */
static HRESULT create_uia_element_from_cache_tree(IUIAutomationElement **iface, BOOL from_cui8,
        struct UiaCacheRequest *cache_req, SAFEARRAY *req_data, const WCHAR *tree_struct, int *pos, LONG *row)
{
    IUIAutomationElement *element = NULL;
    struct uia_element *elem_data;
    HRESULT hr;

    *iface = NULL;
    if (tree_struct[*pos] == 'P')
    {
        hr = create_uia_element_from_cache_row(&element, from_cui8, cache_req, *row, req_data);
        (*pos)++;
        (*row)++;
    }
    else
        hr = create_uia_element(&element, from_cui8, NULL);
    if (FAILED(hr))
        return hr;

    elem_data = impl_from_IUIAutomationElement9((IUIAutomationElement9 *)element);
    if (tree_struct[*pos] == '(')
        (*pos)++;
    if (tree_struct[*pos] == 'P')
    {
        while (SUCCEEDED(hr) && tree_struct[*pos] == 'P')
        {
            IUIAutomationElement *child;

            hr = create_uia_element_from_cache_tree(&child, from_cui8, cache_req, req_data, tree_struct, pos, row);
            if (SUCCEEDED(hr))
            {
                hr = append_cached_child(elem_data, child);
                if (FAILED(hr))
                    IUIAutomationElement_Release(child);
            }
        }
    }

    if (SUCCEEDED(hr) && tree_struct[*pos] == ')')
        (*pos)++;
    else if (SUCCEEDED(hr) && tree_struct[*pos])
    {
        WARN("Unexpected tree structure %s at %d\n", debugstr_w(tree_struct), *pos);
        hr = E_FAIL;
    }

    if (FAILED(hr))
    {
        IUIAutomationElement_Release(element);
        return hr;
    }

    *iface = element;
    return S_OK;
}

static void attach_uia_cache_tree(IUIAutomationElement *iface, IUIAutomationElement *parent,
        struct uia_element *root)
{
    struct uia_element *element = impl_from_IUIAutomationElement9((IUIAutomationElement9 *)iface);
    int i;

    /* References to any member keep the whole snapshot alive. Links within it are borrowed. */
    element->cache_root = root;
    element->cached_parent = parent;
    for (i = 0; i < element->cached_children_count; i++)
        attach_uia_cache_tree(element->cached_children[i], iface, root);
}

static HRESULT create_uia_element_from_cache_req(IUIAutomationElement **iface, BOOL from_cui8,
        struct UiaCacheRequest *cache_req, LONG start_idx, SAFEARRAY *req_data, BSTR tree_struct)
{
    struct uia_element *root;
    LONG row = start_idx;
    int pos = 0;
    HRESULT hr;

    *iface = NULL;
    if (!tree_struct)
        hr = create_uia_element_from_cache_row(iface, from_cui8, cache_req, start_idx, req_data);
    else
        hr = create_uia_element_from_cache_tree(iface, from_cui8, cache_req, req_data, tree_struct, &pos, &row);

    SysFreeString(tree_struct);
    if (SUCCEEDED(hr))
    {
        root = impl_from_IUIAutomationElement9((IUIAutomationElement9 *)*iface);
        if (root->cached_children_count)
            attach_uia_cache_tree(*iface, NULL, root);
    }
    return hr;
}
#else
static HRESULT create_uia_element_from_cache_req(IUIAutomationElement **iface, BOOL from_cui8,
        struct UiaCacheRequest *cache_req, LONG start_idx, SAFEARRAY *req_data, BSTR tree_struct)
{
    SysFreeString(tree_struct);
    return create_uia_element_from_cache_row(iface, from_cui8, cache_req, start_idx, req_data);
}
#endif

/*
 * IUIAutomationTreeWalker interface.
 */
struct uia_tree_walker {
    IUIAutomationTreeWalker IUIAutomationTreeWalker_iface;
    LONG ref;

    IUIAutomationCacheRequest *default_cache_req;
    IUIAutomationCondition *nav_cond;
    struct UiaCondition *cond_struct;
};

static inline struct uia_tree_walker *impl_from_IUIAutomationTreeWalker(IUIAutomationTreeWalker *iface)
{
    return CONTAINING_RECORD(iface, struct uia_tree_walker, IUIAutomationTreeWalker_iface);
}

static HRESULT WINAPI uia_tree_walker_QueryInterface(IUIAutomationTreeWalker *iface, REFIID riid, void **ppv)
{
    if (IsEqualIID(riid, &IID_IUIAutomationTreeWalker) || IsEqualIID(riid, &IID_IUnknown))
        *ppv = iface;
    else
        return E_NOINTERFACE;

    IUIAutomationTreeWalker_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI uia_tree_walker_AddRef(IUIAutomationTreeWalker *iface)
{
    struct uia_tree_walker *tree_walker = impl_from_IUIAutomationTreeWalker(iface);
    ULONG ref = InterlockedIncrement(&tree_walker->ref);

    TRACE("%p, refcount %ld\n", tree_walker, ref);
    return ref;
}

static ULONG WINAPI uia_tree_walker_Release(IUIAutomationTreeWalker *iface)
{
    struct uia_tree_walker *tree_walker = impl_from_IUIAutomationTreeWalker(iface);
    ULONG ref = InterlockedDecrement(&tree_walker->ref);

    TRACE("%p, refcount %ld\n", tree_walker, ref);
    if (!ref)
    {
        if (tree_walker->default_cache_req)
            IUIAutomationCacheRequest_Release(tree_walker->default_cache_req);
        IUIAutomationCondition_Release(tree_walker->nav_cond);
        free(tree_walker);
    }

    return ref;
}

static HRESULT WINAPI uia_tree_walker_GetParentElement(IUIAutomationTreeWalker *iface, IUIAutomationElement *elem,
        IUIAutomationElement **parent)
{
    struct uia_tree_walker *tree_walker = impl_from_IUIAutomationTreeWalker(iface);

    TRACE("%p, %p, %p\n", iface, elem, parent);

    return IUIAutomationTreeWalker_GetParentElementBuildCache(iface, elem, tree_walker->default_cache_req, parent);
}

static HRESULT WINAPI uia_tree_walker_GetFirstChildElement(IUIAutomationTreeWalker *iface, IUIAutomationElement *elem,
        IUIAutomationElement **first)
{
    struct uia_tree_walker *tree_walker = impl_from_IUIAutomationTreeWalker(iface);

    TRACE("%p, %p, %p\n", iface, elem, first);

    return IUIAutomationTreeWalker_GetFirstChildElementBuildCache(iface, elem, tree_walker->default_cache_req, first);
}

static HRESULT WINAPI uia_tree_walker_GetLastChildElement(IUIAutomationTreeWalker *iface, IUIAutomationElement *elem,
        IUIAutomationElement **last)
{
    struct uia_tree_walker *tree_walker = impl_from_IUIAutomationTreeWalker(iface);

    TRACE("%p, %p, %p\n", iface, elem, last);

    return IUIAutomationTreeWalker_GetLastChildElementBuildCache(iface, elem, tree_walker->default_cache_req, last);
}

static HRESULT WINAPI uia_tree_walker_GetNextSiblingElement(IUIAutomationTreeWalker *iface, IUIAutomationElement *elem,
        IUIAutomationElement **next)
{
    struct uia_tree_walker *tree_walker = impl_from_IUIAutomationTreeWalker(iface);

    TRACE("%p, %p, %p\n", iface, elem, next);

    return IUIAutomationTreeWalker_GetNextSiblingElementBuildCache(iface, elem, tree_walker->default_cache_req, next);
}

static HRESULT WINAPI uia_tree_walker_GetPreviousSiblingElement(IUIAutomationTreeWalker *iface,
        IUIAutomationElement *elem, IUIAutomationElement **prev)
{
    struct uia_tree_walker *tree_walker = impl_from_IUIAutomationTreeWalker(iface);

    TRACE("%p, %p, %p\n", iface, elem, prev);

    return IUIAutomationTreeWalker_GetPreviousSiblingElementBuildCache(iface, elem, tree_walker->default_cache_req, prev);
}

static HRESULT WINAPI uia_tree_walker_NormalizeElement(IUIAutomationTreeWalker *iface, IUIAutomationElement *elem,
        IUIAutomationElement **normalized)
{
    struct uia_tree_walker *tree_walker = impl_from_IUIAutomationTreeWalker(iface);

    TRACE("%p, %p, %p\n", iface, elem, normalized);

    return IUIAutomationTreeWalker_NormalizeElementBuildCache(iface, elem, tree_walker->default_cache_req, normalized);
}

static HRESULT uia_tree_walker_get_element(IUIAutomationTreeWalker *walker, IUIAutomationCacheRequest *cache_req,
        IUIAutomationElement *start_elem, enum NavigateDirection direction, BOOL normalize,
        IUIAutomationElement **out_elem)
{
    struct uia_tree_walker *tree_walker = impl_from_IUIAutomationTreeWalker(walker);
    struct UiaCacheRequest *cache_req_struct;
    struct uia_element *element;
    BSTR tree_struct = NULL;
    SAFEARRAY *sa = NULL;
    HRESULT hr;

    if (!out_elem)
        return E_POINTER;

    *out_elem = NULL;
    if (!start_elem)
        return E_POINTER;

    hr = get_uia_cache_request_struct_from_iface(cache_req, &cache_req_struct);
    if (FAILED(hr))
        return hr;

    element = impl_from_IUIAutomationElement9((IUIAutomationElement9 *)start_elem);
    if (normalize)
    {
        if (!element->node)
            return E_POINTER;

        hr = uia_get_updated_cache(element->node, cache_req_struct, NormalizeState_Custom, tree_walker->cond_struct,
                &sa, &tree_struct);
        if (SUCCEEDED(hr) && !sa)
            hr = UIA_E_ELEMENTNOTAVAILABLE;
    }
    else
        hr = uia_navigate(element->node, direction, tree_walker->cond_struct, cache_req_struct, &sa, &tree_struct);
    if (SUCCEEDED(hr) && sa)
    {
        hr = create_uia_element_from_cache_req(out_elem, element->from_cui8, cache_req_struct, 0, sa, tree_struct);
        tree_struct = NULL;
    }

    SysFreeString(tree_struct);
    SafeArrayDestroy(sa);
    return hr;
}

static HRESULT uia_tree_walker_navigate(IUIAutomationTreeWalker *walker, IUIAutomationCacheRequest *cache_req,
        IUIAutomationElement *start_elem, enum NavigateDirection direction, IUIAutomationElement **out_elem)
{
    return uia_tree_walker_get_element(walker, cache_req, start_elem, direction, FALSE, out_elem);
}

static HRESULT WINAPI uia_tree_walker_GetParentElementBuildCache(IUIAutomationTreeWalker *iface,
        IUIAutomationElement *elem, IUIAutomationCacheRequest *cache_req, IUIAutomationElement **parent)
{
    TRACE("%p, %p, %p, %p\n", iface, elem, cache_req, parent);

    return uia_tree_walker_navigate(iface, cache_req, elem, NavigateDirection_Parent, parent);
}

static HRESULT WINAPI uia_tree_walker_GetFirstChildElementBuildCache(IUIAutomationTreeWalker *iface,
        IUIAutomationElement *elem, IUIAutomationCacheRequest *cache_req, IUIAutomationElement **first)
{
    TRACE("%p, %p, %p, %p\n", iface, elem, cache_req, first);

    return uia_tree_walker_navigate(iface, cache_req, elem, NavigateDirection_FirstChild, first);
}

static HRESULT WINAPI uia_tree_walker_GetLastChildElementBuildCache(IUIAutomationTreeWalker *iface,
        IUIAutomationElement *elem, IUIAutomationCacheRequest *cache_req, IUIAutomationElement **last)
{
    TRACE("%p, %p, %p, %p\n", iface, elem, cache_req, last);

    return uia_tree_walker_navigate(iface, cache_req, elem, NavigateDirection_LastChild, last);
}

static HRESULT WINAPI uia_tree_walker_GetNextSiblingElementBuildCache(IUIAutomationTreeWalker *iface,
        IUIAutomationElement *elem, IUIAutomationCacheRequest *cache_req, IUIAutomationElement **next)
{
    TRACE("%p, %p, %p, %p\n", iface, elem, cache_req, next);

    return uia_tree_walker_navigate(iface, cache_req, elem, NavigateDirection_NextSibling, next);
}

static HRESULT WINAPI uia_tree_walker_GetPreviousSiblingElementBuildCache(IUIAutomationTreeWalker *iface,
        IUIAutomationElement *elem, IUIAutomationCacheRequest *cache_req, IUIAutomationElement **prev)
{
    TRACE("%p, %p, %p, %p\n", iface, elem, cache_req, prev);

    return uia_tree_walker_navigate(iface, cache_req, elem, NavigateDirection_PreviousSibling, prev);
}

static HRESULT WINAPI uia_tree_walker_NormalizeElementBuildCache(IUIAutomationTreeWalker *iface,
        IUIAutomationElement *elem, IUIAutomationCacheRequest *cache_req, IUIAutomationElement **normalized)
{
    TRACE("%p, %p, %p, %p\n", iface, elem, cache_req, normalized);

    return uia_tree_walker_get_element(iface, cache_req, elem, NavigateDirection_Parent, TRUE, normalized);
}

static HRESULT WINAPI uia_tree_walker_get_Condition(IUIAutomationTreeWalker *iface,
        IUIAutomationCondition **condition)
{
    struct uia_tree_walker *tree_walker = impl_from_IUIAutomationTreeWalker(iface);

    TRACE("%p, %p\n", iface, condition);

    if (!condition)
        return E_POINTER;

    IUIAutomationCondition_AddRef(tree_walker->nav_cond);
    *condition = tree_walker->nav_cond;

    return S_OK;
}

static const IUIAutomationTreeWalkerVtbl uia_tree_walker_vtbl = {
    uia_tree_walker_QueryInterface,
    uia_tree_walker_AddRef,
    uia_tree_walker_Release,
    uia_tree_walker_GetParentElement,
    uia_tree_walker_GetFirstChildElement,
    uia_tree_walker_GetLastChildElement,
    uia_tree_walker_GetNextSiblingElement,
    uia_tree_walker_GetPreviousSiblingElement,
    uia_tree_walker_NormalizeElement,
    uia_tree_walker_GetParentElementBuildCache,
    uia_tree_walker_GetFirstChildElementBuildCache,
    uia_tree_walker_GetLastChildElementBuildCache,
    uia_tree_walker_GetNextSiblingElementBuildCache,
    uia_tree_walker_GetPreviousSiblingElementBuildCache,
    uia_tree_walker_NormalizeElementBuildCache,
    uia_tree_walker_get_Condition,
};

static HRESULT create_uia_tree_walker(IUIAutomationTreeWalker **out_tree_walker, IUIAutomationCondition *nav_cond)
{
    struct uia_tree_walker *tree_walker;
    struct UiaCondition *cond_struct;
    HRESULT hr;

    if (!out_tree_walker)
        return E_POINTER;

    *out_tree_walker = NULL;
    hr = get_uia_condition_struct_from_iface(nav_cond, &cond_struct);
    if (FAILED(hr))
        return hr;

    tree_walker = calloc(1, sizeof(*tree_walker));
    if (!tree_walker)
        return E_OUTOFMEMORY;

    tree_walker->IUIAutomationTreeWalker_iface.lpVtbl = &uia_tree_walker_vtbl;
    tree_walker->ref = 1;
    tree_walker->nav_cond = nav_cond;
    IUIAutomationCondition_AddRef(nav_cond);
    tree_walker->cond_struct = cond_struct;

    hr = create_uia_cache_request_iface(&tree_walker->default_cache_req);
    if (FAILED(hr))
    {
        IUIAutomationTreeWalker_Release(&tree_walker->IUIAutomationTreeWalker_iface);
        return hr;
    }

    *out_tree_walker = &tree_walker->IUIAutomationTreeWalker_iface;
    return S_OK;
}

/*
 * IUIAutomation interface.
 */
enum uia_view
{
    UIA_VIEW_RAW,
    UIA_VIEW_CONTROL,
    UIA_VIEW_CONTENT,
    UIA_VIEW_COUNT
};

struct uia_iface {
    IUIAutomation6 IUIAutomation6_iface;
    LONG ref;

    BOOL is_cui8;
    IUIAutomationCondition *view_conditions[UIA_VIEW_COUNT];
};

static inline struct uia_iface *impl_from_IUIAutomation6(IUIAutomation6 *iface)
{
    return CONTAINING_RECORD(iface, struct uia_iface, IUIAutomation6_iface);
}

static HRESULT WINAPI uia_iface_QueryInterface(IUIAutomation6 *iface, REFIID riid, void **ppv)
{
    struct uia_iface *uia_iface = impl_from_IUIAutomation6(iface);

    *ppv = NULL;
    if (IsEqualIID(riid, &IID_IUIAutomation) || IsEqualIID(riid, &IID_IUnknown))
        *ppv = iface;
    else if (uia_iface->is_cui8 &&
            (IsEqualIID(riid, &IID_IUIAutomation2) ||
            IsEqualIID(riid, &IID_IUIAutomation3) ||
            IsEqualIID(riid, &IID_IUIAutomation4) ||
            IsEqualIID(riid, &IID_IUIAutomation5) ||
            IsEqualIID(riid, &IID_IUIAutomation6)))
        *ppv = iface;
    else
        return E_NOINTERFACE;

    IUIAutomation6_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI uia_iface_AddRef(IUIAutomation6 *iface)
{
    struct uia_iface *uia_iface = impl_from_IUIAutomation6(iface);
    ULONG ref = InterlockedIncrement(&uia_iface->ref);

    TRACE("%p, refcount %ld\n", uia_iface, ref);
    return ref;
}

static ULONG WINAPI uia_iface_Release(IUIAutomation6 *iface)
{
    struct uia_iface *uia_iface = impl_from_IUIAutomation6(iface);
    ULONG ref = InterlockedDecrement(&uia_iface->ref);

    TRACE("%p, refcount %ld\n", uia_iface, ref);
    if (!ref)
    {
        unsigned int i;

        for (i = 0; i < ARRAY_SIZE(uia_iface->view_conditions); i++)
            if (uia_iface->view_conditions[i])
                IUIAutomationCondition_Release(uia_iface->view_conditions[i]);
        free(uia_iface);
    }
    return ref;
}

#ifdef __LIBERNT__
static struct uia_msaa_identity *get_msaa_identity(IUIAutomationElement *iface)
{
    if (iface->lpVtbl != (IUIAutomationElementVtbl *)&uia_element_vtbl)
        return NULL;
    return impl_from_IUIAutomationElement9((IUIAutomationElement9 *)iface)->msaa_identity;
}

static HRESULT compare_msaa_identities(struct uia_msaa_identity *left, struct uia_msaa_identity *right, BOOL *match)
{
    IUnknown *left_object, *right_object;
    HRESULT hr;

    if (!left || !right || left->child_id != right->child_id)
        return S_OK;

    hr = get_interface_in_git(&IID_IUnknown, left->git_cookie, &left_object);
    if (FAILED(hr))
        return hr;
    hr = get_interface_in_git(&IID_IUnknown, right->git_cookie, &right_object);
    if (SUCCEEDED(hr))
    {
        *match = left_object == right_object;
        IUnknown_Release(right_object);
    }
    IUnknown_Release(left_object);
    return hr;
}
#endif

static HRESULT WINAPI uia_iface_CompareElements(IUIAutomation6 *iface, IUIAutomationElement *elem1,
        IUIAutomationElement *elem2, BOOL *match)
{
#ifdef __LIBERNT__
    struct uia_msaa_identity *msaa1, *msaa2;
    SAFEARRAY *id1 = NULL, *id2 = NULL;
    HRESULT hr;

    TRACE("%p, %p, %p, %p\n", iface, elem1, elem2, match);

    if (!elem1 || !elem2 || !match)
        return E_POINTER;

    *match = FALSE;
    hr = IUIAutomationElement_GetRuntimeId(elem1, &id1);
    if (SUCCEEDED(hr))
        hr = IUIAutomationElement_GetRuntimeId(elem2, &id2);
    if (SUCCEEDED(hr))
    {
        msaa1 = get_msaa_identity(elem1);
        msaa2 = get_msaa_identity(elem2);
        if ((msaa1 || msaa2) && id1 && id2 && SafeArrayGetDim(id1) == 1 && SafeArrayGetDim(id2) == 1 &&
                !id1->rgsabound[0].cElements && !id2->rgsabound[0].cElements)
            hr = compare_msaa_identities(msaa1, msaa2, match);
        else
            hr = IUIAutomation6_CompareRuntimeIds(iface, id1, id2, match);
    }
    SafeArrayDestroy(id2);
    SafeArrayDestroy(id1);
    return hr;
#else
    FIXME("%p, %p, %p, %p: stub\n", iface, elem1, elem2, match);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_iface_CompareRuntimeIds(IUIAutomation6 *iface, SAFEARRAY *rt_id1, SAFEARRAY *rt_id2,
        BOOL *match)
{
#ifdef __LIBERNT__
    VARTYPE type1, type2;

    TRACE("%p, %p, %p, %p\n", iface, rt_id1, rt_id2, match);

    if (!rt_id1 || !rt_id2 || !match)
        return E_POINTER;

    *match = FALSE;
    if (FAILED(SafeArrayGetVartype(rt_id1, &type1)) || type1 != VT_I4 ||
        FAILED(SafeArrayGetVartype(rt_id2, &type2)) || type2 != VT_I4 ||
        SafeArrayGetDim(rt_id1) != 1 || SafeArrayGetDim(rt_id2) != 1)
        return E_INVALIDARG;

    *match = !uia_compare_safearrays(rt_id1, rt_id2, UIAutomationType_IntArray);
    return S_OK;
#else
    FIXME("%p, %p, %p, %p: stub\n", iface, rt_id1, rt_id2, match);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_iface_GetRootElement(IUIAutomation6 *iface, IUIAutomationElement **root)
{
    HUIANODE node;
    HRESULT hr;

    TRACE("%p, %p\n", iface, root);

    if (!root)
        return E_POINTER;

    *root = NULL;
    hr = UiaGetRootNode(&node);
    if (FAILED(hr))
        return hr;

    return create_uia_element(root, impl_from_IUIAutomation6(iface)->is_cui8, node);
}

static HRESULT WINAPI uia_iface_ElementFromHandle(IUIAutomation6 *iface, UIA_HWND hwnd, IUIAutomationElement **out_elem)
{
    HUIANODE node;
    HRESULT hr;

    TRACE("%p, %p, %p\n", iface, hwnd, out_elem);

    hr = UiaNodeFromHandle((HWND)hwnd, &node);
    if (FAILED(hr))
        return hr;

    return create_uia_element(out_elem, impl_from_IUIAutomation6(iface)->is_cui8, node);
}

static HRESULT WINAPI uia_iface_ElementFromPoint(IUIAutomation6 *iface, POINT pt, IUIAutomationElement **out_elem)
{
#ifdef __LIBERNT__
    HUIANODE node;
    HRESULT hr;

    TRACE("%p, %s, %p\n", iface, wine_dbgstr_point(&pt), out_elem);

    if (!out_elem)
        return E_POINTER;

    *out_elem = NULL;
    hr = uia_node_from_point(pt, &node);
    if (FAILED(hr))
        return hr;

    hr = create_uia_element(out_elem, impl_from_IUIAutomation6(iface)->is_cui8, node);
    if (FAILED(hr))
        UiaNodeRelease(node);
    return hr;
#else
    FIXME("%p, %s, %p: stub\n", iface, wine_dbgstr_point(&pt), out_elem);
    return E_NOTIMPL;
#endif
}

static HRESULT uia_get_focused_element(IUIAutomationCacheRequest *cache_req, BOOL from_cui8,
        BOOL use_default_cache_req, IUIAutomationElement **out_elem)
{
    struct UiaCacheRequest *cache_req_struct;
    BSTR tree_struct;
    SAFEARRAY *sa;
    HRESULT hr;

    if (!out_elem)
        return E_POINTER;

    *out_elem = NULL;
    if (use_default_cache_req)
    {
        hr = create_uia_cache_request_iface(&cache_req);
        if (FAILED(hr))
            return hr;
    }

    hr = get_uia_cache_request_struct_from_iface(cache_req, &cache_req_struct);
    if (FAILED(hr))
        goto exit;

    hr = uia_node_from_focus(cache_req_struct, &sa, &tree_struct);
    if (SUCCEEDED(hr))
    {
        if (!sa)
        {
            /*
             * Failure to get a focused element returns E_FAIL from the BuildCache
             * method, but UIA_E_ELEMENTNOTAVAILABLE from the default cache
             * request method.
             */
            hr = use_default_cache_req ? UIA_E_ELEMENTNOTAVAILABLE : E_FAIL;
            SysFreeString(tree_struct);
            goto exit;
        }

        hr = create_uia_element_from_cache_req(out_elem, from_cui8, cache_req_struct, 0, sa, tree_struct);
        SafeArrayDestroy(sa);
    }

exit:
    if (use_default_cache_req)
        IUIAutomationCacheRequest_Release(cache_req);

    return hr;
}

static HRESULT WINAPI uia_iface_GetFocusedElement(IUIAutomation6 *iface, IUIAutomationElement **out_elem)
{
    TRACE("%p, %p\n", iface, out_elem);

    return uia_get_focused_element(NULL, impl_from_IUIAutomation6(iface)->is_cui8, TRUE, out_elem);
}

static HRESULT WINAPI uia_iface_GetRootElementBuildCache(IUIAutomation6 *iface, IUIAutomationCacheRequest *cache_req,
        IUIAutomationElement **out_root)
{
    IUIAutomationElement *root;
    HRESULT hr;

    TRACE("%p, %p, %p\n", iface, cache_req, out_root);

    if (!out_root)
        return E_POINTER;

    *out_root = NULL;
    if (!cache_req)
        return E_POINTER;

    hr = uia_iface_GetRootElement(iface, &root);
    if (FAILED(hr))
        return hr;

    hr = IUIAutomationElement_BuildUpdatedCache(root, cache_req, out_root);
    IUIAutomationElement_Release(root);
    return hr;
}

static HRESULT WINAPI uia_iface_ElementFromHandleBuildCache(IUIAutomation6 *iface, UIA_HWND hwnd,
        IUIAutomationCacheRequest *cache_req, IUIAutomationElement **out_elem)
{
#ifdef __LIBERNT__
    IUIAutomationElement *element;
    HRESULT hr;

    TRACE("%p, %p, %p, %p\n", iface, hwnd, cache_req, out_elem);

    if (!out_elem)
        return E_POINTER;

    *out_elem = NULL;
    if (!cache_req)
        return E_POINTER;
    if (!hwnd)
        return UIA_E_ELEMENTNOTAVAILABLE;

    hr = uia_iface_ElementFromHandle(iface, hwnd, &element);
    if (FAILED(hr))
        return hr;

    hr = IUIAutomationElement_BuildUpdatedCache(element, cache_req, out_elem);
    IUIAutomationElement_Release(element);
    return hr;
#else
    FIXME("%p, %p, %p, %p: stub\n", iface, hwnd, cache_req, out_elem);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_iface_ElementFromPointBuildCache(IUIAutomation6 *iface, POINT pt,
        IUIAutomationCacheRequest *cache_req, IUIAutomationElement **out_elem)
{
#ifdef __LIBERNT__
    IUIAutomationElement *element;
    HRESULT hr;

    TRACE("%p, %s, %p, %p\n", iface, wine_dbgstr_point(&pt), cache_req, out_elem);

    if (!out_elem)
        return E_POINTER;

    *out_elem = NULL;
    if (!cache_req)
        return E_POINTER;

    hr = uia_iface_ElementFromPoint(iface, pt, &element);
    if (FAILED(hr))
        return hr;

    hr = IUIAutomationElement_BuildUpdatedCache(element, cache_req, out_elem);
    IUIAutomationElement_Release(element);
    return hr;
#else
    FIXME("%p, %s, %p, %p: stub\n", iface, wine_dbgstr_point(&pt), cache_req, out_elem);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_iface_GetFocusedElementBuildCache(IUIAutomation6 *iface,
        IUIAutomationCacheRequest *cache_req, IUIAutomationElement **out_elem)
{
    TRACE("%p, %p, %p\n", iface, cache_req, out_elem);

    return uia_get_focused_element(cache_req, impl_from_IUIAutomation6(iface)->is_cui8, FALSE, out_elem);
}

static HRESULT WINAPI uia_iface_CreateTreeWalker(IUIAutomation6 *iface, IUIAutomationCondition *cond,
        IUIAutomationTreeWalker **out_walker)
{
    TRACE("%p, %p, %p\n", iface, cond, out_walker);

    return create_uia_tree_walker(out_walker, cond);
}

static HRESULT uia_iface_get_view_condition(IUIAutomation6 *iface, enum uia_view view,
        IUIAutomationCondition **out_condition)
{
    struct uia_iface *uia_iface = impl_from_IUIAutomation6(iface);
    IUIAutomationCondition **slot = &uia_iface->view_conditions[view];
    IUIAutomationCondition *condition, *created;
    HRESULT hr;

    if (!out_condition)
        return E_POINTER;

    *out_condition = NULL;
    condition = InterlockedCompareExchangePointer((void **)slot, NULL, NULL);
    if (!condition)
    {
        switch (view)
        {
        case UIA_VIEW_RAW:
            hr = create_uia_bool_condition_iface(&created, ConditionType_True);
            break;
        case UIA_VIEW_CONTROL:
            hr = create_control_view_condition_iface(&created);
            break;
        default:
            hr = create_content_view_condition_iface(&created);
            break;
        }
        if (FAILED(hr))
            return hr;

        condition = InterlockedCompareExchangePointer((void **)slot, created, NULL);
        if (condition)
            IUIAutomationCondition_Release(created);
        else
            condition = created;
    }

    IUIAutomationCondition_AddRef(condition);
    *out_condition = condition;
    return S_OK;
}

static HRESULT uia_iface_get_view_walker(IUIAutomation6 *iface, enum uia_view view,
        IUIAutomationTreeWalker **out_walker)
{
    IUIAutomationCondition *condition;
    HRESULT hr;

    if (!out_walker)
        return E_POINTER;

    *out_walker = NULL;
    hr = uia_iface_get_view_condition(iface, view, &condition);
    if (FAILED(hr))
        return hr;

    hr = create_uia_tree_walker(out_walker, condition);
    IUIAutomationCondition_Release(condition);
    return hr;
}

static HRESULT WINAPI uia_iface_get_ControlViewWalker(IUIAutomation6 *iface, IUIAutomationTreeWalker **out_walker)
{
    TRACE("%p, %p\n", iface, out_walker);

    return uia_iface_get_view_walker(iface, UIA_VIEW_CONTROL, out_walker);
}

static HRESULT WINAPI uia_iface_get_ContentViewWalker(IUIAutomation6 *iface, IUIAutomationTreeWalker **out_walker)
{
    TRACE("%p, %p\n", iface, out_walker);

    return uia_iface_get_view_walker(iface, UIA_VIEW_CONTENT, out_walker);
}

static HRESULT WINAPI uia_iface_get_RawViewWalker(IUIAutomation6 *iface, IUIAutomationTreeWalker **out_walker)
{
    TRACE("%p, %p\n", iface, out_walker);

    return uia_iface_get_view_walker(iface, UIA_VIEW_RAW, out_walker);
}

static HRESULT WINAPI uia_iface_get_RawViewCondition(IUIAutomation6 *iface, IUIAutomationCondition **out_condition)
{
    TRACE("%p, %p\n", iface, out_condition);

    return uia_iface_get_view_condition(iface, UIA_VIEW_RAW, out_condition);
}

static HRESULT WINAPI uia_iface_get_ControlViewCondition(IUIAutomation6 *iface, IUIAutomationCondition **out_condition)
{
    TRACE("%p, %p\n", iface, out_condition);

    return uia_iface_get_view_condition(iface, UIA_VIEW_CONTROL, out_condition);
}

static HRESULT WINAPI uia_iface_get_ContentViewCondition(IUIAutomation6 *iface, IUIAutomationCondition **out_condition)
{
    TRACE("%p, %p\n", iface, out_condition);

    return uia_iface_get_view_condition(iface, UIA_VIEW_CONTENT, out_condition);
}

static HRESULT WINAPI uia_iface_CreateCacheRequest(IUIAutomation6 *iface, IUIAutomationCacheRequest **out_cache_req)
{
    HRESULT hr;

    TRACE("%p, %p\n", iface, out_cache_req);

    hr = create_uia_cache_request_iface(out_cache_req);
    if (FAILED(hr))
        return hr;

    hr = IUIAutomationCacheRequest_AddProperty(*out_cache_req, UIA_RuntimeIdPropertyId);
    if (FAILED(hr))
    {
        IUIAutomationCacheRequest_Release(*out_cache_req);
        *out_cache_req = NULL;
    }

    return hr;
}

static HRESULT WINAPI uia_iface_CreateTrueCondition(IUIAutomation6 *iface, IUIAutomationCondition **out_condition)
{
    TRACE("%p, %p\n", iface, out_condition);

    return create_uia_bool_condition_iface(out_condition, ConditionType_True);
}

static HRESULT WINAPI uia_iface_CreateFalseCondition(IUIAutomation6 *iface, IUIAutomationCondition **out_condition)
{
    TRACE("%p, %p\n", iface, out_condition);

    return create_uia_bool_condition_iface(out_condition, ConditionType_False);
}

static HRESULT WINAPI uia_iface_CreatePropertyCondition(IUIAutomation6 *iface, PROPERTYID prop_id, VARIANT val,
        IUIAutomationCondition **out_condition)
{
    TRACE("%p, %d, %s, %p\n", iface, prop_id, debugstr_variant(&val), out_condition);

    return create_uia_property_condition_iface(out_condition, prop_id, val, PropertyConditionFlags_None);
}

static HRESULT WINAPI uia_iface_CreatePropertyConditionEx(IUIAutomation6 *iface, PROPERTYID prop_id, VARIANT val,
        enum PropertyConditionFlags flags, IUIAutomationCondition **out_condition)
{
#ifdef __LIBERNT__
    TRACE("%p, %d, %s, %#x, %p\n", iface, prop_id, debugstr_variant(&val), flags, out_condition);
    return create_uia_property_condition_iface(out_condition, prop_id, val, flags);
#else
    FIXME("%p, %d, %s, %#x, %p: stub\n", iface, prop_id, debugstr_variant(&val), flags, out_condition);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_iface_CreateAndCondition(IUIAutomation6 *iface, IUIAutomationCondition *cond1,
        IUIAutomationCondition *cond2, IUIAutomationCondition **out_condition)
{
    IUIAutomationCondition *children[] = {cond1, cond2};

    TRACE("%p, %p, %p, %p\n", iface, cond1, cond2, out_condition);
    return create_uia_and_or_condition(children, ARRAY_SIZE(children), ConditionType_And, out_condition);
}

static HRESULT WINAPI uia_iface_CreateAndConditionFromArray(IUIAutomation6 *iface, SAFEARRAY *conds,
        IUIAutomationCondition **out_condition)
{
    TRACE("%p, %p, %p\n", iface, conds, out_condition);
    return create_uia_and_or_condition_from_array(conds, ConditionType_And, out_condition);
}

static HRESULT WINAPI uia_iface_CreateAndConditionFromNativeArray(IUIAutomation6 *iface, IUIAutomationCondition **conds,
        int conds_count, IUIAutomationCondition **out_condition)
{
    TRACE("%p, %p, %d, %p\n", iface, conds, conds_count, out_condition);
    return create_uia_and_or_condition_from_native_array(conds, conds_count, ConditionType_And, out_condition);
}

static HRESULT WINAPI uia_iface_CreateOrCondition(IUIAutomation6 *iface, IUIAutomationCondition *cond1,
        IUIAutomationCondition *cond2, IUIAutomationCondition **out_condition)
{
    IUIAutomationCondition *cond_arr[2] = { cond1, cond2 };

    TRACE("%p, %p, %p, %p\n", iface, cond1, cond2, out_condition);

    return create_uia_and_or_condition(cond_arr, ARRAY_SIZE(cond_arr), ConditionType_Or, out_condition);
}

static HRESULT WINAPI uia_iface_CreateOrConditionFromArray(IUIAutomation6 *iface, SAFEARRAY *conds,
        IUIAutomationCondition **out_condition)
{
    TRACE("%p, %p, %p\n", iface, conds, out_condition);
    return create_uia_and_or_condition_from_array(conds, ConditionType_Or, out_condition);
}

static HRESULT WINAPI uia_iface_CreateOrConditionFromNativeArray(IUIAutomation6 *iface, IUIAutomationCondition **conds,
        int conds_count, IUIAutomationCondition **out_condition)
{
    TRACE("%p, %p, %d, %p\n", iface, conds, conds_count, out_condition);
    return create_uia_and_or_condition_from_native_array(conds, conds_count, ConditionType_Or, out_condition);
}

static HRESULT WINAPI uia_iface_CreateNotCondition(IUIAutomation6 *iface, IUIAutomationCondition *cond,
        IUIAutomationCondition **out_condition)
{
    TRACE("%p, %p, %p\n", iface, cond, out_condition);

    return create_uia_not_condition_iface(out_condition, cond);
}

static HRESULT uia_add_com_event_handler(IUIAutomation6 *iface, EVENTID event_id, IUIAutomationElement *elem,
        enum TreeScope scope, IUIAutomationCacheRequest *cache_req, REFIID handler_riid, IUnknown *handler_unk,
        enum TextEditChangeType text_edit_change_type)
{
    struct UiaCacheRequest *cache_req_struct;
    struct uia_com_event *com_event = NULL;
    SAFEARRAY *runtime_id = NULL;
    struct uia_element *element;
    IUnknown *handler_iface;
    HRESULT hr;

    element = impl_from_IUIAutomationElement9((IUIAutomationElement9 *)elem);
    hr = UiaGetRuntimeId(element->node, &runtime_id);
    if (FAILED(hr))
        return hr;

    if (!cache_req)
    {
        hr = create_uia_cache_request_iface(&cache_req);
        if (FAILED(hr))
            goto exit;
    }
    else
        IUIAutomationCacheRequest_AddRef(cache_req);

    hr = get_uia_cache_request_struct_from_iface(cache_req, &cache_req_struct);
    if (FAILED(hr))
        goto exit;

    if (!(com_event = calloc(1, sizeof(*com_event))))
    {
        hr = E_OUTOFMEMORY;
        goto exit;
    }

    com_event->ref = 1;
    com_event->from_cui8 = element->from_cui8;
    com_event->text_edit_handler = IsEqualIID(handler_riid, &IID_IUIAutomationTextEditTextChangedEventHandler);
    com_event->text_edit_change_type = text_edit_change_type;
    list_init(&com_event->event_handler_map_list_entry);
    uia_hwnd_map_init(&com_event->focus_hwnd_map);

    hr = IUnknown_QueryInterface(handler_unk, handler_riid, (void **)&handler_iface);
    if (FAILED(hr))
        goto exit;

    hr = register_interface_in_git(handler_iface, handler_riid, &com_event->git_cookie);
    IUnknown_Release(handler_iface);
    if (FAILED(hr))
        goto exit;

    InterlockedIncrement(&com_event->ref);
    hr = uia_add_clientside_event(element->node, event_id, scope, NULL, 0, cache_req_struct, runtime_id,
            uia_com_event_callback, com_event, uia_com_event_release, &com_event->event);
    if (FAILED(hr))
        goto exit;

    if (!uia_clientside_event_start_event_thread((struct uia_event *)com_event->event))
        WARN("Failed to start event thread, WinEvents may not be delivered.\n");

    hr = uia_event_handlers_add_handler(handler_unk, runtime_id, event_id, com_event);

exit:
    if (FAILED(hr) && com_event)
        uia_event_handler_destroy(com_event);
    if (cache_req)
        IUIAutomationCacheRequest_Release(cache_req);
    SafeArrayDestroy(runtime_id);

    return hr;
}

static HRESULT WINAPI uia_iface_AddAutomationEventHandler(IUIAutomation6 *iface, EVENTID event_id,
        IUIAutomationElement *elem, enum TreeScope scope, IUIAutomationCacheRequest *cache_req,
        IUIAutomationEventHandler *handler)
{
    IUnknown *handler_unk;
    HRESULT hr;

    TRACE("%p, %d, %p, %#x, %p, %p\n", iface, event_id, elem, scope, cache_req, handler);

    if (!elem || !handler)
        return E_POINTER;

    if (event_id == UIA_AutomationFocusChangedEventId)
        return E_INVALIDARG;

    hr = IUIAutomationEventHandler_QueryInterface(handler, &IID_IUnknown, (void **)&handler_unk);
    if (FAILED(hr))
        return hr;

    hr = uia_add_com_event_handler(iface, event_id, elem, scope, cache_req, &IID_IUIAutomationEventHandler, handler_unk,
            TextEditChangeType_None);
    IUnknown_Release(handler_unk);

    return hr;
}

static HRESULT uia_remove_com_event_handler(EVENTID event_id, IUIAutomationElement *elem, IUnknown *handler_unk)
{
    struct uia_element *element;
    SAFEARRAY *runtime_id;
    HRESULT hr;

    element = impl_from_IUIAutomationElement9((IUIAutomationElement9 *)elem);
    hr = UiaGetRuntimeId(element->node, &runtime_id);
    if (FAILED(hr) || !runtime_id)
        return hr;

    uia_event_handlers_remove_handlers(handler_unk, runtime_id, event_id);
    SafeArrayDestroy(runtime_id);

    return S_OK;
}

static HRESULT WINAPI uia_iface_RemoveAutomationEventHandler(IUIAutomation6 *iface, EVENTID event_id,
        IUIAutomationElement *elem, IUIAutomationEventHandler *handler)
{
    IUnknown *handler_unk;
    HRESULT hr;

    TRACE("%p, %d, %p, %p\n", iface, event_id, elem, handler);

    if (!elem || !handler)
        return S_OK;

    hr = IUIAutomationEventHandler_QueryInterface(handler, &IID_IUnknown, (void **)&handler_unk);
    if (FAILED(hr))
        return hr;

    hr = uia_remove_com_event_handler(event_id, elem, handler_unk);
    IUnknown_Release(handler_unk);

    return hr;
}

static HRESULT WINAPI uia_iface_AddPropertyChangedEventHandlerNativeArray(IUIAutomation6 *iface,
        IUIAutomationElement *elem, enum TreeScope scope, IUIAutomationCacheRequest *cache_req,
        IUIAutomationPropertyChangedEventHandler *handler, PROPERTYID *props, int props_count)
{
    FIXME("%p, %p, %#x, %p, %p, %p, %d: stub\n", iface, elem, scope, cache_req, handler, props, props_count);
    return E_NOTIMPL;
}

static HRESULT WINAPI uia_iface_AddPropertyChangedEventHandler(IUIAutomation6 *iface,
        IUIAutomationElement *elem, enum TreeScope scope, IUIAutomationCacheRequest *cache_req,
        IUIAutomationPropertyChangedEventHandler *handler, SAFEARRAY *props)
{
    FIXME("%p, %p, %#x, %p, %p, %p: stub\n", iface, elem, scope, cache_req, handler, props);
    return E_NOTIMPL;
}

static HRESULT WINAPI uia_iface_RemovePropertyChangedEventHandler(IUIAutomation6 *iface,
        IUIAutomationElement *elem, IUIAutomationPropertyChangedEventHandler *handler)
{
    FIXME("%p, %p, %p: stub\n", iface, elem, handler);
    return E_NOTIMPL;
}

static HRESULT WINAPI uia_iface_AddStructureChangedEventHandler(IUIAutomation6 *iface,
        IUIAutomationElement *elem, enum TreeScope scope, IUIAutomationCacheRequest *cache_req,
        IUIAutomationStructureChangedEventHandler *handler)
{
    FIXME("%p, %p, %#x, %p, %p: stub\n", iface, elem, scope, cache_req, handler);
    return E_NOTIMPL;
}

static HRESULT WINAPI uia_iface_RemoveStructureChangedEventHandler(IUIAutomation6 *iface,
        IUIAutomationElement *elem, IUIAutomationStructureChangedEventHandler *handler)
{
    FIXME("%p, %p, %p: stub\n", iface, elem, handler);
    return E_NOTIMPL;
}

static HRESULT WINAPI uia_iface_AddFocusChangedEventHandler(IUIAutomation6 *iface,
        IUIAutomationCacheRequest *cache_req, IUIAutomationFocusChangedEventHandler *handler)
{
    IUIAutomationElement *elem;
    IUnknown *handler_unk;
    HRESULT hr;

    TRACE("%p, %p, %p\n", iface, cache_req, handler);

    if (!handler)
        return E_POINTER;

    hr = IUIAutomationFocusChangedEventHandler_QueryInterface(handler, &IID_IUnknown, (void **)&handler_unk);
    if (FAILED(hr))
        return hr;

    hr = IUIAutomation6_GetRootElement(iface, &elem);
    if (FAILED(hr))
    {
        IUnknown_Release(handler_unk);
        return hr;
    }

    hr = uia_add_com_event_handler(iface, UIA_AutomationFocusChangedEventId, elem, TreeScope_Subtree, cache_req,
            &IID_IUIAutomationFocusChangedEventHandler, handler_unk, TextEditChangeType_None);
    IUIAutomationElement_Release(elem);
    IUnknown_Release(handler_unk);

    return hr;
}

static HRESULT WINAPI uia_iface_RemoveFocusChangedEventHandler(IUIAutomation6 *iface,
        IUIAutomationFocusChangedEventHandler *handler)
{
    IUIAutomationElement *elem;
    IUnknown *handler_unk;
    HRESULT hr;

    TRACE("%p, %p\n", iface, handler);

    hr = IUIAutomationFocusChangedEventHandler_QueryInterface(handler, &IID_IUnknown, (void **)&handler_unk);
    if (FAILED(hr))
        return hr;

    hr = IUIAutomation6_GetRootElement(iface, &elem);
    if (FAILED(hr))
    {
        IUnknown_Release(handler_unk);
        return hr;
    }

    hr = uia_remove_com_event_handler(UIA_AutomationFocusChangedEventId, elem, handler_unk);
    IUIAutomationElement_Release(elem);
    IUnknown_Release(handler_unk);

    return hr;
}

static HRESULT WINAPI uia_iface_RemoveAllEventHandlers(IUIAutomation6 *iface)
{
    struct uia_event_handler_map_entry *entry, *cursor;

    TRACE("%p\n", iface);

    EnterCriticalSection(&com_event_handlers_cs);
    if (!com_event_handlers.handler_count)
        goto exit;

    RB_FOR_EACH_ENTRY_DESTRUCTOR(entry, cursor, &com_event_handlers.handler_map, struct uia_event_handler_map_entry, entry)
    {
        uia_event_handler_map_entry_destroy(entry);
    }

exit:
    LeaveCriticalSection(&com_event_handlers_cs);

    return S_OK;
}

static HRESULT WINAPI uia_iface_IntNativeArrayToSafeArray(IUIAutomation6 *iface, int *arr, int arr_count,
        SAFEARRAY **out_sa)
{
    HRESULT hr = S_OK;
    SAFEARRAY *sa;
    int *sa_arr;

    TRACE("%p, %p, %d, %p\n", iface, arr, arr_count, out_sa);

    if (!out_sa || !arr || !arr_count)
        return E_INVALIDARG;

    *out_sa = NULL;
    if (!(sa = SafeArrayCreateVector(VT_I4, 0, arr_count)))
        return E_OUTOFMEMORY;

    hr = SafeArrayAccessData(sa, (void **)&sa_arr);
    if (FAILED(hr))
        goto exit;

    memcpy(sa_arr, arr, sizeof(*arr) * arr_count);
    hr = SafeArrayUnaccessData(sa);
    if (SUCCEEDED(hr))
        *out_sa = sa;

exit:
    if (FAILED(hr))
        SafeArrayDestroy(sa);

    return hr;
}

static HRESULT WINAPI uia_iface_IntSafeArrayToNativeArray(IUIAutomation6 *iface, SAFEARRAY *sa, int **out_arr,
        int *out_arr_count)
{
    LONG lbound, elems;
    int *arr, *sa_arr;
    VARTYPE vt;
    HRESULT hr;

    TRACE("%p, %p, %p, %p\n", iface, sa, out_arr, out_arr_count);

    if (!sa || !out_arr || !out_arr_count)
        return E_INVALIDARG;

    *out_arr = NULL;
    hr = SafeArrayGetVartype(sa, &vt);
    if (FAILED(hr))
        return hr;

    if (vt != VT_I4)
        return E_INVALIDARG;

    hr = get_safearray_bounds(sa, &lbound, &elems);
    if (FAILED(hr))
        return hr;

    if (!(arr = CoTaskMemAlloc(elems * sizeof(*arr))))
        return E_OUTOFMEMORY;

    hr = SafeArrayAccessData(sa, (void **)&sa_arr);
    if (FAILED(hr))
        goto exit;

    memcpy(arr, sa_arr, sizeof(*arr) * elems);
    hr = SafeArrayUnaccessData(sa);
    if (FAILED(hr))
        goto exit;

    *out_arr = arr;
    *out_arr_count = elems;

exit:
    if (FAILED(hr))
        CoTaskMemFree(arr);

    return hr;
}

#ifdef __LIBERNT__
static double uia_rect_extent(LONG start, LONG end)
{
    ULONG extent = (ULONG)end - (ULONG)start;

    return extent <= MAXLONG ? (double)extent : (double)extent - 2 * ((double)MAXLONG + 1);
}

static HRESULT uia_rect_from_coordinates(const double *values, RECT *rect)
{
    const double minimum = -(double)MAXLONG - 2, maximum = (double)MAXLONG + 1;
    double right = values[0] + values[2], bottom = values[1] + values[3];

    if (!(values[0] > minimum && values[0] < maximum && values[1] > minimum && values[1] < maximum &&
            right > minimum && right < maximum && bottom > minimum && bottom < maximum))
        return E_INVALIDARG;

    rect->left = values[0];
    rect->top = values[1];
    rect->right = right;
    rect->bottom = bottom;
    return S_OK;
}

static HRESULT uia_get_rect_count(SAFEARRAY *array, ULONG *count)
{
    VARTYPE type;
    ULONG elements;
    HRESULT hr;

    if (!array || SafeArrayGetDim(array) != 1)
        return E_INVALIDARG;

    hr = SafeArrayGetVartype(array, &type);
    if (FAILED(hr))
        return hr;

    elements = array->rgsabound[0].cElements;
    if (type != VT_R8 || elements % 4)
        return E_INVALIDARG;

    *count = elements / 4;
    return S_OK;
}
#endif

static HRESULT WINAPI uia_iface_RectToVariant(IUIAutomation6 *iface, RECT rect, VARIANT *out_var)
{
#ifdef __LIBERNT__
    SAFEARRAY *array;
    double *values;
    HRESULT hr;

    TRACE("%p, %s, %p\n", iface, wine_dbgstr_rect(&rect), out_var);

    if (!out_var)
        return E_INVALIDARG;
    VariantInit(out_var);

    if (!(array = SafeArrayCreateVector(VT_R8, 0, 4)))
        return E_OUTOFMEMORY;
    hr = SafeArrayAccessData(array, (void **)&values);
    if (SUCCEEDED(hr))
    {
        values[0] = rect.left;
        values[1] = rect.top;
        values[2] = uia_rect_extent(rect.left, rect.right);
        values[3] = uia_rect_extent(rect.top, rect.bottom);
        hr = SafeArrayUnaccessData(array);
    }
    if (FAILED(hr))
    {
        SafeArrayDestroy(array);
        return hr;
    }

    V_VT(out_var) = VT_R8 | VT_ARRAY;
    V_ARRAY(out_var) = array;
    return S_OK;
#else
    FIXME("%p, %s, %p: stub\n", iface, wine_dbgstr_rect(&rect), out_var);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_iface_VariantToRect(IUIAutomation6 *iface, VARIANT var, RECT *out_rect)
{
#ifdef __LIBERNT__
    double *values;
    RECT rect;
    ULONG count;
    HRESULT hr, unlock;

    TRACE("%p, %s, %p\n", iface, debugstr_variant(&var), out_rect);

    if (!out_rect || V_VT(&var) != (VT_R8 | VT_ARRAY))
        return E_INVALIDARG;

    hr = uia_get_rect_count(V_ARRAY(&var), &count);
    if (FAILED(hr))
        return hr;
    if (count != 1)
        return E_INVALIDARG;

    hr = SafeArrayAccessData(V_ARRAY(&var), (void **)&values);
    if (FAILED(hr))
        return hr;
    hr = uia_rect_from_coordinates(values, &rect);
    unlock = SafeArrayUnaccessData(V_ARRAY(&var));
    if (FAILED(hr))
        return hr;
    if (FAILED(unlock))
        return unlock;

    *out_rect = rect;
    return S_OK;
#else
    FIXME("%p, %s, %p: stub\n", iface, debugstr_variant(&var), out_rect);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_iface_SafeArrayToRectNativeArray(IUIAutomation6 *iface, SAFEARRAY *sa, RECT **out_rect_arr,
        int *out_rect_arr_count)
{
#ifdef __LIBERNT__
    double *values;
    RECT *rects;
    ULONG count, i;
    SIZE_T bytes;
    HRESULT hr, unlock;

    TRACE("%p, %p, %p, %p\n", iface, sa, out_rect_arr, out_rect_arr_count);

    if (!out_rect_arr || !out_rect_arr_count)
        return E_INVALIDARG;
    *out_rect_arr = NULL;
    *out_rect_arr_count = 0;

    hr = uia_get_rect_count(sa, &count);
    if (FAILED(hr) || !count)
        return hr;

    bytes = (SIZE_T)count * sizeof(*rects);
    if (bytes / sizeof(*rects) != count || !(rects = CoTaskMemAlloc(bytes)))
        return E_OUTOFMEMORY;

    hr = SafeArrayAccessData(sa, (void **)&values);
    if (SUCCEEDED(hr))
    {
        for (i = 0; i < count; i++)
        {
            hr = uia_rect_from_coordinates(values + 4 * i, &rects[i]);
            if (FAILED(hr))
                break;
        }
        unlock = SafeArrayUnaccessData(sa);
        if (SUCCEEDED(hr))
            hr = unlock;
    }
    if (FAILED(hr))
    {
        CoTaskMemFree(rects);
        return hr;
    }

    *out_rect_arr = rects;
    *out_rect_arr_count = count;
    return S_OK;
#else
    FIXME("%p, %p, %p, %p: stub\n", iface, sa, out_rect_arr, out_rect_arr_count);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_iface_CreateProxyFactoryEntry(IUIAutomation6 *iface, IUIAutomationProxyFactory *factory,
        IUIAutomationProxyFactoryEntry **out_entry)
{
    FIXME("%p, %p, %p: stub\n", iface, factory, out_entry);
    return E_NOTIMPL;
}

static HRESULT WINAPI uia_iface_get_ProxyFactoryMapping(IUIAutomation6 *iface,
        IUIAutomationProxyFactoryMapping **out_factory_map)
{
    FIXME("%p, %p: stub\n", iface, out_factory_map);
    return E_NOTIMPL;
}

#ifdef __LIBERNT__
static HRESULT uia_make_programmatic_name(const WCHAR *value, BSTR *name)
{
    if (!name)
        return E_POINTER;
    *name = NULL;
    if (!value)
        return E_INVALIDARG;
    *name = SysAllocString(value);
    return *name ? S_OK : E_OUTOFMEMORY;
}
#endif

static HRESULT WINAPI uia_iface_GetPropertyProgrammaticName(IUIAutomation6 *iface, PROPERTYID prop_id, BSTR *out_name)
{
#ifdef __LIBERNT__
    TRACE("%p, %d, %p\n", iface, prop_id, out_name);
    return uia_make_programmatic_name(uia_property_programmatic_name(prop_id), out_name);
#else
    FIXME("%p, %d, %p: stub\n", iface, prop_id, out_name);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_iface_GetPatternProgrammaticName(IUIAutomation6 *iface, PATTERNID pattern_id, BSTR *out_name)
{
#ifdef __LIBERNT__
    TRACE("%p, %d, %p\n", iface, pattern_id, out_name);
    return uia_make_programmatic_name(uia_pattern_programmatic_name(pattern_id), out_name);
#else
    FIXME("%p, %d, %p: stub\n", iface, pattern_id, out_name);
    return E_NOTIMPL;
#endif
}

#ifdef __LIBERNT__
static HRESULT uia_poll_supported(IUIAutomationElement *elem, BOOL properties, SAFEARRAY **ids, SAFEARRAY **names)
{
    struct uia_element *element;
    ULONGLONG patterns;
    HRESULT hr;

    if (!ids || !names || ids == names)
        return E_POINTER;
    *ids = *names = NULL;
    if (!elem || elem->lpVtbl != (const IUIAutomationElementVtbl *)&uia_element_vtbl)
        return E_POINTER;

    element = impl_from_IUIAutomationElement9((IUIAutomationElement9 *)elem);
    if (!element->node)
        return E_POINTER;

    hr = uia_get_supported_patterns((IWineUiaNode *)element->node, &patterns);
    if (FAILED(hr))
        return hr;
    return uia_create_poll_result(patterns, properties, ids, names);
}
#endif

static HRESULT WINAPI uia_iface_PollForPotentialSupportedPatterns(IUIAutomation6 *iface, IUIAutomationElement *elem,
        SAFEARRAY **out_pattern_ids, SAFEARRAY **out_pattern_names)
{
#ifdef __LIBERNT__
    TRACE("%p, %p, %p, %p\n", iface, elem, out_pattern_ids, out_pattern_names);
    return uia_poll_supported(elem, FALSE, out_pattern_ids, out_pattern_names);
#else
    FIXME("%p, %p, %p, %p: stub\n", iface, elem, out_pattern_ids, out_pattern_names);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_iface_PollForPotentialSupportedProperties(IUIAutomation6 *iface, IUIAutomationElement *elem,
        SAFEARRAY **out_prop_ids, SAFEARRAY **out_prop_names)
{
#ifdef __LIBERNT__
    TRACE("%p, %p, %p, %p\n", iface, elem, out_prop_ids, out_prop_names);
    return uia_poll_supported(elem, TRUE, out_prop_ids, out_prop_names);
#else
    FIXME("%p, %p, %p, %p: stub\n", iface, elem, out_prop_ids, out_prop_names);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_iface_CheckNotSupported(IUIAutomation6 *iface, VARIANT in_val, BOOL *match)
{
    IUnknown *unk;

    TRACE("%p, %s, %p\n", iface, debugstr_variant(&in_val), match);

    *match = FALSE;
    UiaGetReservedNotSupportedValue(&unk);
    if (V_VT(&in_val) == VT_UNKNOWN && (V_UNKNOWN(&in_val) == unk))
        *match = TRUE;

    return S_OK;
}

static HRESULT WINAPI uia_iface_get_ReservedNotSupportedValue(IUIAutomation6 *iface, IUnknown **out_unk)
{
    TRACE("%p, %p\n", iface, out_unk);

    return UiaGetReservedNotSupportedValue(out_unk);
}

static HRESULT WINAPI uia_iface_get_ReservedMixedAttributeValue(IUIAutomation6 *iface, IUnknown **out_unk)
{
    TRACE("%p, %p\n", iface, out_unk);

    return UiaGetReservedMixedAttributeValue(out_unk);
}

static HRESULT WINAPI uia_iface_ElementFromIAccessible(IUIAutomation6 *iface, IAccessible *acc, int cid,
        IUIAutomationElement **out_elem)
{
#ifdef __LIBERNT__
    struct uia_msaa_identity *identity = NULL;
    IRawElementProviderSimple *provider;
    IUIAutomationElement *element;
    HUIANODE node;
    ULONG hwnd;
    HRESULT hr;

    TRACE("%p, %p, %d, %p\n", iface, acc, cid, out_elem);

    if (!out_elem)
        return E_POINTER;
    *out_elem = NULL;
    if (!acc)
        return E_POINTER;

    hr = UiaProviderFromIAccessible(acc, cid, UIA_PFIA_DEFAULT, &provider);
    if (FAILED(hr))
        return hr;
    hr = UiaNodeFromProvider(provider, &node);
    IRawElementProviderSimple_Release(provider);
    if (FAILED(hr))
        return hr;

    hr = IWineUiaNode_get_hwnd((IWineUiaNode *)node, &hwnd);
    if (FAILED(hr))
        goto failed;

    if (!hwnd)
    {
        IUnknown *object;

        if (!(identity = calloc(1, sizeof(*identity))))
        {
            hr = E_OUTOFMEMORY;
            goto failed;
        }
        identity->ref = 1;
        identity->child_id = cid;
        hr = IAccessible_QueryInterface(acc, &IID_IUnknown, (void **)&object);
        if (FAILED(hr))
            goto failed;
        hr = register_interface_in_git(object, &IID_IUnknown, &identity->git_cookie);
        IUnknown_Release(object);
        if (FAILED(hr))
            goto failed;
    }

    hr = create_uia_element(&element, impl_from_IUIAutomation6(iface)->is_cui8, node);
    if (FAILED(hr))
        goto failed;

    impl_from_IUIAutomationElement9((IUIAutomationElement9 *)element)->msaa_identity = identity;
    *out_elem = element;
    return S_OK;

failed:
    if (identity && identity->git_cookie)
        unregister_interface_in_git(identity->git_cookie);
    free(identity);
    UiaNodeRelease(node);
    return hr;
#else
    FIXME("%p, %p, %d, %p: stub\n", iface, acc, cid, out_elem);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI uia_iface_ElementFromIAccessibleBuildCache(IUIAutomation6 *iface, IAccessible *acc, int cid,
        IUIAutomationCacheRequest *cache_req, IUIAutomationElement **out_elem)
{
#ifdef __LIBERNT__
    IUIAutomationElement *element;
    HRESULT hr;

    TRACE("%p, %p, %d, %p, %p\n", iface, acc, cid, cache_req, out_elem);

    if (!out_elem)
        return E_POINTER;
    *out_elem = NULL;
    if (!cache_req)
        return E_POINTER;

    hr = uia_iface_ElementFromIAccessible(iface, acc, cid, &element);
    if (FAILED(hr))
        return hr;

    hr = IUIAutomationElement_BuildUpdatedCache(element, cache_req, out_elem);
    IUIAutomationElement_Release(element);
    return hr;
#else
    FIXME("%p, %p, %d, %p, %p: stub\n", iface, acc, cid, cache_req, out_elem);
    return E_NOTIMPL;
#endif
}

/* IUIAutomation2 methods */
static HRESULT WINAPI uia_iface_get_AutoSetFocus(IUIAutomation6 *iface, BOOL *out_auto_set_focus)
{
    FIXME("%p, %p: stub\n", iface, out_auto_set_focus);
    return E_NOTIMPL;
}

static HRESULT WINAPI uia_iface_put_AutoSetFocus(IUIAutomation6 *iface, BOOL auto_set_focus)
{
    FIXME("%p, %d: stub\n", iface, auto_set_focus);
    return E_NOTIMPL;
}

static HRESULT WINAPI uia_iface_get_ConnectionTimeout(IUIAutomation6 *iface, DWORD *out_timeout)
{
    FIXME("%p, %p: stub\n", iface, out_timeout);
    return E_NOTIMPL;
}

static HRESULT WINAPI uia_iface_put_ConnectionTimeout(IUIAutomation6 *iface, DWORD timeout)
{
    FIXME("%p, %ld: stub\n", iface, timeout);
    return E_NOTIMPL;
}

static HRESULT WINAPI uia_iface_get_TransactionTimeout(IUIAutomation6 *iface, DWORD *out_timeout)
{
    FIXME("%p, %p: stub\n", iface, out_timeout);
    return E_NOTIMPL;
}

static HRESULT WINAPI uia_iface_put_TransactionTimeout(IUIAutomation6 *iface, DWORD timeout)
{
    FIXME("%p, %ld: stub\n", iface, timeout);
    return E_NOTIMPL;
}

/* IUIAutomation3 methods */
static HRESULT WINAPI uia_iface_AddTextEditTextChangedEventHandler(IUIAutomation6 *iface, IUIAutomationElement *elem,
        enum TreeScope scope, enum TextEditChangeType change_type, IUIAutomationCacheRequest *cache_req,
        IUIAutomationTextEditTextChangedEventHandler *handler)
{
    IUnknown *handler_unk;
    HRESULT hr;

    TRACE("%p, %p, %#x, %d, %p, %p\n", iface, elem, scope, change_type, cache_req, handler);

    if (!elem || !handler)
        return E_POINTER;
    if (elem->lpVtbl != (const IUIAutomationElementVtbl *)&uia_element_vtbl ||
            change_type < TextEditChangeType_None || change_type > TextEditChangeType_AutoComplete)
        return E_INVALIDARG;
    hr = IUIAutomationTextEditTextChangedEventHandler_QueryInterface(handler, &IID_IUnknown,
            (void **)&handler_unk);
    if (FAILED(hr))
        return hr;
    hr = uia_add_com_event_handler(iface, UIA_TextEdit_TextChangedEventId, elem, scope, cache_req,
            &IID_IUIAutomationTextEditTextChangedEventHandler, handler_unk, change_type);
    IUnknown_Release(handler_unk);
    return hr;
}

static HRESULT WINAPI uia_iface_RemoveTextEditTextChangedEventHandler(IUIAutomation6 *iface, IUIAutomationElement *elem,
        IUIAutomationTextEditTextChangedEventHandler *handler)
{
    IUnknown *handler_unk;
    HRESULT hr;

    TRACE("%p, %p, %p\n", iface, elem, handler);

    if (!elem || !handler)
        return S_OK;
    if (elem->lpVtbl != (const IUIAutomationElementVtbl *)&uia_element_vtbl)
        return E_INVALIDARG;
    hr = IUIAutomationTextEditTextChangedEventHandler_QueryInterface(handler, &IID_IUnknown,
            (void **)&handler_unk);
    if (FAILED(hr))
        return hr;
    hr = uia_remove_com_event_handler(UIA_TextEdit_TextChangedEventId, elem, handler_unk);
    IUnknown_Release(handler_unk);
    return hr;
}

/* IUIAutomation4 methods */
static HRESULT WINAPI uia_iface_AddChangesEventHandler(IUIAutomation6 *iface, IUIAutomationElement *elem,
        enum TreeScope scope, int *change_types, int change_types_count, IUIAutomationCacheRequest *cache_req,
        IUIAutomationChangesEventHandler *handler)
{
    FIXME("%p, %p, %#x, %p, %d, %p, %p: stub\n", iface, elem, scope, change_types, change_types_count, cache_req,
            handler);
    return E_NOTIMPL;
}

static HRESULT WINAPI uia_iface_RemoveChangesEventHandler(IUIAutomation6 *iface, IUIAutomationElement *elem,
        IUIAutomationChangesEventHandler *handler)
{
    FIXME("%p, %p, %p: stub\n", iface, elem, handler);
    return E_NOTIMPL;
}

/* IUIAutomation5 methods */
static HRESULT WINAPI uia_iface_AddNotificationEventHandler(IUIAutomation6 *iface, IUIAutomationElement *elem,
        enum TreeScope scope, IUIAutomationCacheRequest *cache_req, IUIAutomationNotificationEventHandler *handler)
{
    FIXME("%p, %p, %#x, %p, %p: stub\n", iface, elem, scope, cache_req, handler);
    return E_NOTIMPL;
}

static HRESULT WINAPI uia_iface_RemoveNotificationEventHandler(IUIAutomation6 *iface, IUIAutomationElement *elem,
        IUIAutomationNotificationEventHandler *handler)
{
    FIXME("%p, %p, %p: stub\n", iface, elem, handler);
    return E_NOTIMPL;
}

/* IUIAutomation6 methods */
static HRESULT WINAPI uia_iface_CreateEventHandlerGroup(IUIAutomation6 *iface,
        IUIAutomationEventHandlerGroup **out_handler_group)
{
    FIXME("%p, %p: stub\n", iface, out_handler_group);
    return E_NOTIMPL;
}

static HRESULT WINAPI uia_iface_AddEventHandlerGroup(IUIAutomation6 *iface, IUIAutomationElement *elem,
        IUIAutomationEventHandlerGroup *handler_group)
{
    FIXME("%p, %p, %p: stub\n", iface, elem, handler_group);
    return E_NOTIMPL;
}

static HRESULT WINAPI uia_iface_RemoveEventHandlerGroup(IUIAutomation6 *iface, IUIAutomationElement *elem,
        IUIAutomationEventHandlerGroup *handler_group)
{
    FIXME("%p, %p, %p: stub\n", iface, elem, handler_group);
    return E_NOTIMPL;
}

static HRESULT WINAPI uia_iface_get_ConnectionRecoveryBehavior(IUIAutomation6 *iface,
        enum ConnectionRecoveryBehaviorOptions *out_conn_recovery_opts)
{
    FIXME("%p, %p: stub\n", iface, out_conn_recovery_opts);
    return E_NOTIMPL;
}

static HRESULT WINAPI uia_iface_put_ConnectionRecoveryBehavior(IUIAutomation6 *iface,
        enum ConnectionRecoveryBehaviorOptions conn_recovery_opts)
{
    FIXME("%p, %#x: stub\n", iface, conn_recovery_opts);
    return E_NOTIMPL;
}

static HRESULT WINAPI uia_iface_get_CoalesceEvents(IUIAutomation6 *iface,
        enum CoalesceEventsOptions *out_coalesce_events_opts)
{
    FIXME("%p, %p: stub\n", iface, out_coalesce_events_opts);
    return E_NOTIMPL;
}

static HRESULT WINAPI uia_iface_put_CoalesceEvents(IUIAutomation6 *iface,
        enum CoalesceEventsOptions coalesce_events_opts)
{
    FIXME("%p, %#x: stub\n", iface, coalesce_events_opts);
    return E_NOTIMPL;
}

static HRESULT WINAPI uia_iface_AddActiveTextPositionChangedEventHandler(IUIAutomation6 *iface,
        IUIAutomationElement *elem, enum TreeScope scope, IUIAutomationCacheRequest *cache_req,
        IUIAutomationActiveTextPositionChangedEventHandler *handler)
{
    FIXME("%p, %p, %#x, %p, %p: stub\n", iface, elem, scope, cache_req, handler);
    return E_NOTIMPL;
}

static HRESULT WINAPI uia_iface_RemoveActiveTextPositionChangedEventHandler(IUIAutomation6 *iface,
        IUIAutomationElement *elem, IUIAutomationActiveTextPositionChangedEventHandler *handler)
{
    FIXME("%p, %p, %p\n", iface, elem, handler);
    return E_NOTIMPL;
}

static const IUIAutomation6Vtbl uia_iface_vtbl = {
    uia_iface_QueryInterface,
    uia_iface_AddRef,
    uia_iface_Release,
    /* IUIAutomation methods */
    uia_iface_CompareElements,
    uia_iface_CompareRuntimeIds,
    uia_iface_GetRootElement,
    uia_iface_ElementFromHandle,
    uia_iface_ElementFromPoint,
    uia_iface_GetFocusedElement,
    uia_iface_GetRootElementBuildCache,
    uia_iface_ElementFromHandleBuildCache,
    uia_iface_ElementFromPointBuildCache,
    uia_iface_GetFocusedElementBuildCache,
    uia_iface_CreateTreeWalker,
    uia_iface_get_ControlViewWalker,
    uia_iface_get_ContentViewWalker,
    uia_iface_get_RawViewWalker,
    uia_iface_get_RawViewCondition,
    uia_iface_get_ControlViewCondition,
    uia_iface_get_ContentViewCondition,
    uia_iface_CreateCacheRequest,
    uia_iface_CreateTrueCondition,
    uia_iface_CreateFalseCondition,
    uia_iface_CreatePropertyCondition,
    uia_iface_CreatePropertyConditionEx,
    uia_iface_CreateAndCondition,
    uia_iface_CreateAndConditionFromArray,
    uia_iface_CreateAndConditionFromNativeArray,
    uia_iface_CreateOrCondition,
    uia_iface_CreateOrConditionFromArray,
    uia_iface_CreateOrConditionFromNativeArray,
    uia_iface_CreateNotCondition,
    uia_iface_AddAutomationEventHandler,
    uia_iface_RemoveAutomationEventHandler,
    uia_iface_AddPropertyChangedEventHandlerNativeArray,
    uia_iface_AddPropertyChangedEventHandler,
    uia_iface_RemovePropertyChangedEventHandler,
    uia_iface_AddStructureChangedEventHandler,
    uia_iface_RemoveStructureChangedEventHandler,
    uia_iface_AddFocusChangedEventHandler,
    uia_iface_RemoveFocusChangedEventHandler,
    uia_iface_RemoveAllEventHandlers,
    uia_iface_IntNativeArrayToSafeArray,
    uia_iface_IntSafeArrayToNativeArray,
    uia_iface_RectToVariant,
    uia_iface_VariantToRect,
    uia_iface_SafeArrayToRectNativeArray,
    uia_iface_CreateProxyFactoryEntry,
    uia_iface_get_ProxyFactoryMapping,
    uia_iface_GetPropertyProgrammaticName,
    uia_iface_GetPatternProgrammaticName,
    uia_iface_PollForPotentialSupportedPatterns,
    uia_iface_PollForPotentialSupportedProperties,
    uia_iface_CheckNotSupported,
    uia_iface_get_ReservedNotSupportedValue,
    uia_iface_get_ReservedMixedAttributeValue,
    uia_iface_ElementFromIAccessible,
    uia_iface_ElementFromIAccessibleBuildCache,
    /* IUIAutomation2 methods */
    uia_iface_get_AutoSetFocus,
    uia_iface_put_AutoSetFocus,
    uia_iface_get_ConnectionTimeout,
    uia_iface_put_ConnectionTimeout,
    uia_iface_get_TransactionTimeout,
    uia_iface_put_TransactionTimeout,
    /* IUIAutomation3 methods */
    uia_iface_AddTextEditTextChangedEventHandler,
    uia_iface_RemoveTextEditTextChangedEventHandler,
    /* IUIAutomation4 methods */
    uia_iface_AddChangesEventHandler,
    uia_iface_RemoveChangesEventHandler,
    /* IUIAutomation5 methods */
    uia_iface_AddNotificationEventHandler,
    uia_iface_RemoveNotificationEventHandler,
    /* IUIAutomation6 methods */
    uia_iface_CreateEventHandlerGroup,
    uia_iface_AddEventHandlerGroup,
    uia_iface_RemoveEventHandlerGroup,
    uia_iface_get_ConnectionRecoveryBehavior,
    uia_iface_put_ConnectionRecoveryBehavior,
    uia_iface_get_CoalesceEvents,
    uia_iface_put_CoalesceEvents,
    uia_iface_AddActiveTextPositionChangedEventHandler,
    uia_iface_RemoveActiveTextPositionChangedEventHandler,
};

HRESULT create_uia_iface(IUnknown **iface, BOOL is_cui8)
{
    struct uia_iface *uia;

    uia = calloc(1, sizeof(*uia));
    if (!uia)
        return E_OUTOFMEMORY;

    uia->IUIAutomation6_iface.lpVtbl = &uia_iface_vtbl;
    uia->is_cui8 = is_cui8;
    uia->ref = 1;

    *iface = (IUnknown *)&uia->IUIAutomation6_iface;
    return S_OK;
}
