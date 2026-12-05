/*
 * Copyright 2014 Martin Storsjo
 * Copyright 2016 Michael Müller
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
#define COBJMACROS
#include "objbase.h"
#include "ctxtcall.h"
#include "comsvcs.h"
#include "initguid.h"
#include "roapi.h"
#include "roparameterizediid.h"
#include "roerrorapi.h"
#include "winstring.h"
#include "errhandlingapi.h"

#include "combase_private.h"

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(combase);

struct activatable_class_data
{
    ULONG size;
    DWORD unk;
    DWORD module_len;
    DWORD module_offset;
    DWORD threading_model;
};

static HRESULT get_library_for_classid(const WCHAR *classid, WCHAR **out)
{
    ACTCTX_SECTION_KEYED_DATA data;
    HKEY hkey_root, hkey_class;
    DWORD type, size;
    HRESULT hr;
    WCHAR *buf = NULL;

    *out = NULL;

    /* search activation context first */
    data.cbSize = sizeof(data);
    if (FindActCtxSectionStringW(FIND_ACTCTX_SECTION_KEY_RETURN_HACTCTX, NULL,
            ACTIVATION_CONTEXT_SECTION_WINRT_ACTIVATABLE_CLASSES, classid, &data))
    {
        struct activatable_class_data *activatable_class = (struct activatable_class_data *)data.lpData;
        void *ptr = (BYTE *)data.lpSectionBase + activatable_class->module_offset;
        *out = wcsdup(ptr);
        return S_OK;
    }

    /* load class registry key */
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"Software\\Microsoft\\WindowsRuntime\\ActivatableClassId",
                      0, KEY_READ, &hkey_root))
        return REGDB_E_READREGDB;
    if (RegOpenKeyExW(hkey_root, classid, 0, KEY_READ, &hkey_class))
    {
        WARN("Class %s not found in registry\n", debugstr_w(classid));
        RegCloseKey(hkey_root);
        return REGDB_E_CLASSNOTREG;
    }
    RegCloseKey(hkey_root);

    /* load (and expand) DllPath registry value */
    if (RegQueryValueExW(hkey_class, L"DllPath", NULL, &type, NULL, &size))
    {
        hr = REGDB_E_READREGDB;
        goto done;
    }
    if (type != REG_SZ && type != REG_EXPAND_SZ)
    {
        hr = REGDB_E_READREGDB;
        goto done;
    }
    if (!(buf = malloc(size)))
    {
        hr = E_OUTOFMEMORY;
        goto done;
    }
    if (RegQueryValueExW(hkey_class, L"DllPath", NULL, NULL, (BYTE *)buf, &size))
    {
        hr = REGDB_E_READREGDB;
        goto done;
    }
    if (type == REG_EXPAND_SZ)
    {
        WCHAR *expanded;
        DWORD len = ExpandEnvironmentStringsW(buf, NULL, 0);
        if (!(expanded = malloc(len * sizeof(WCHAR))))
        {
            hr = E_OUTOFMEMORY;
            goto done;
        }
        ExpandEnvironmentStringsW(buf, expanded, len);
        free(buf);
        buf = expanded;
    }

    *out = buf;
    return S_OK;

done:
    free(buf);
    RegCloseKey(hkey_class);
    return hr;
}


/***********************************************************************
 *      RoInitialize (combase.@)
 */
HRESULT WINAPI RoInitialize(RO_INIT_TYPE type)
{
    switch (type) {
    case RO_INIT_SINGLETHREADED:
        return CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    default:
        FIXME("type %d\n", type);
    case RO_INIT_MULTITHREADED:
        return CoInitializeEx(NULL, COINIT_MULTITHREADED);
    }
}

/***********************************************************************
 *      RoUninitialize (combase.@)
 */
void WINAPI RoUninitialize(void)
{
    CoUninitialize();
}

/***********************************************************************
 *      RoGetActivationFactory (combase.@)
 */
HRESULT WINAPI DECLSPEC_HOTPATCH RoGetActivationFactory(HSTRING classid, REFIID iid, void **class_factory)
{
    PFNGETACTIVATIONFACTORY pDllGetActivationFactory;
    IActivationFactory *factory;
    WCHAR *library;
    HMODULE module;
    HRESULT hr;
#ifdef __REACTOS__
    BOOL tracked = FALSE;
#endif

    TRACE("(%s, %s, %p)\n", debugstr_hstring(classid), debugstr_guid(iid), class_factory);

    if (!iid || !class_factory)
        return E_INVALIDARG;

    *class_factory = NULL;

    if (FAILED(hr = ensure_mta()))
        return hr;

    hr = get_library_for_classid(WindowsGetStringRawBuffer(classid, NULL), &library);
    if (FAILED(hr))
    {
        ERR("Failed to find library for %s\n", debugstr_hstring(classid));
        return hr;
    }

    if (!(module = LoadLibraryW(library)))
    {
        ERR("Failed to load module %s\n", debugstr_w(library));
        hr = HRESULT_FROM_WIN32(GetLastError());
        goto done;
    }

    if (!(pDllGetActivationFactory = (void *)GetProcAddress(module, "DllGetActivationFactory")))
    {
        ERR("Module %s does not implement DllGetActivationFactory\n", debugstr_w(library));
        hr = E_FAIL;
        goto done;
    }

    TRACE("Found library %s for class %s\n", debugstr_w(library), debugstr_hstring(classid));

#ifdef __REACTOS__
    {
        struct apartment *apt;

        if ((apt = apartment_get_current_or_mta()))
        {
            tracked = SUCCEEDED(apartment_track_dll(apt, library));
            apartment_release(apt);
        }
    }
#endif

    hr = pDllGetActivationFactory(classid, &factory);
#ifdef __REACTOS__
    if (SUCCEEDED(hr))
    {
        ACTCTX_SECTION_KEYED_DATA data;
        TrustLevel trust_level;

        data.cbSize = sizeof(data);
        if (FindActCtxSectionStringW(0, NULL, ACTIVATION_CONTEXT_SECTION_WINRT_ACTIVATABLE_CLASSES,
                                     WindowsGetStringRawBuffer(classid, NULL), &data) &&
            FAILED(hr = IActivationFactory_GetTrustLevel(factory, &trust_level)))
            IActivationFactory_Release(factory);
    }
#endif
    if (SUCCEEDED(hr))
    {
        hr = IActivationFactory_QueryInterface(factory, iid, class_factory);
        if (SUCCEEDED(hr))
        {
            TRACE("Created interface %p\n", *class_factory);
#ifdef __REACTOS__
            if (!tracked)
#endif
            module = NULL;
        }
        IActivationFactory_Release(factory);
    }
    else
    {
        ERR("Class %s not found in %s, hr %#lx.\n", wine_dbgstr_hstring(classid), debugstr_w(library), hr);
    }

done:
    free(library);
    if (module) FreeLibrary(module);
    return hr;
}

/***********************************************************************
 *      RoGetParameterizedTypeInstanceIID (combase.@)
 */
HRESULT WINAPI RoGetParameterizedTypeInstanceIID(UINT32 name_element_count, const WCHAR **name_elements,
                                                 const IRoMetaDataLocator *meta_data_locator, GUID *iid,
                                                 ROPARAMIIDHANDLE *hiid)
{
    FIXME("stub: %d %p %p %p %p\n", name_element_count, name_elements, meta_data_locator, iid, hiid);
    if (iid) *iid = GUID_NULL;
    if (hiid) *hiid = INVALID_HANDLE_VALUE;
    return E_NOTIMPL;
}

/***********************************************************************
 *      RoActivateInstance (combase.@)
 */
HRESULT WINAPI RoActivateInstance(HSTRING classid, IInspectable **instance)
{
    IActivationFactory *factory;
    HRESULT hr;

    FIXME("(%p, %p): semi-stub\n", classid, instance);

    hr = RoGetActivationFactory(classid, &IID_IActivationFactory, (void **)&factory);
    if (SUCCEEDED(hr))
    {
        hr = IActivationFactory_ActivateInstance(factory, instance);
        IActivationFactory_Release(factory);
    }

    return hr;
}

struct agile_reference
{
    IAgileReference IAgileReference_iface;
    enum AgileReferenceOptions option;
    IStream *marshal_stream;
    CRITICAL_SECTION cs;
    IUnknown *obj;
    BOOLEAN is_agile;
    IUnknown *ctx;
    LONG ref;
};

static HRESULT marshal_object_in_agile_reference(struct agile_reference *ref, REFIID riid, IUnknown *obj)
{
    HRESULT hr;

    hr = CreateStreamOnHGlobal(0, TRUE, &ref->marshal_stream);
    if (FAILED(hr))
        return hr;

    hr = CoMarshalInterface(ref->marshal_stream, riid, obj, MSHCTX_INPROC, NULL, MSHLFLAGS_TABLESTRONG);
    if (FAILED(hr))
    {
        IStream_Release(ref->marshal_stream);
        ref->marshal_stream = NULL;
    }
    return hr;
}

static inline struct agile_reference *impl_from_IAgileReference(IAgileReference *iface)
{
    return CONTAINING_RECORD(iface, struct agile_reference, IAgileReference_iface);
}

static HRESULT WINAPI agile_ref_QueryInterface(IAgileReference *iface, REFIID riid, void **obj)
{
    TRACE("(%p, %s, %p)\n", iface, debugstr_guid(riid), obj);

    if (!riid || !obj) return E_INVALIDARG;

    if (IsEqualGUID(riid, &IID_IUnknown)
        || IsEqualGUID(riid, &IID_IAgileObject)
        || IsEqualGUID(riid, &IID_IAgileReference))
    {
        IUnknown_AddRef(iface);
        *obj = iface;
        return S_OK;
    }

    *obj = NULL;
    FIXME("interface %s is not implemented\n", debugstr_guid(riid));
    return E_NOINTERFACE;
}

static ULONG WINAPI agile_ref_AddRef(IAgileReference *iface)
{
    struct agile_reference *impl = impl_from_IAgileReference(iface);
    return InterlockedIncrement(&impl->ref);
}

static ULONG WINAPI agile_ref_Release(IAgileReference *iface)
{
    struct agile_reference *impl = impl_from_IAgileReference(iface);
    LONG ref = InterlockedDecrement(&impl->ref);

    if (!ref)
    {
        TRACE("destroying %p\n", iface);

        if (impl->obj)
            IUnknown_Release(impl->obj);

        if (impl->marshal_stream)
        {
            LARGE_INTEGER zero = {0};

            IStream_Seek(impl->marshal_stream, zero, STREAM_SEEK_SET, NULL);
            CoReleaseMarshalData(impl->marshal_stream);
            IStream_Release(impl->marshal_stream);
        }
        DeleteCriticalSection(&impl->cs);
        free(impl);
    }

    return ref;
}

struct marshal_context_params
{
    struct agile_reference *impl;
    REFIID iid;
};

static HRESULT WINAPI marshal_object_in_context(ComCallData *arg)
{
    struct marshal_context_params *params = (struct marshal_context_params *)arg;
    HRESULT hr;

    hr = marshal_object_in_agile_reference(params->impl, params->iid, params->impl->obj);
#ifndef __REACTOS__
    IUnknown_Release(params->impl->obj);
    params->impl->obj = NULL;
#endif
    return hr;
}

static HRESULT WINAPI agile_ref_Resolve(IAgileReference *iface, REFIID riid, void **obj)
{
    struct agile_reference *impl = impl_from_IAgileReference(iface);
    LARGE_INTEGER zero = {0};
    void *cur_ctx;
    HRESULT hr;

    TRACE("(%p, %s, %p)\n", iface, debugstr_guid(riid), obj);

    if (impl->is_agile)
        return IUnknown_QueryInterface(impl->obj, riid, obj);

    if (FAILED(hr = CoGetContextToken((ULONG_PTR *)&cur_ctx)))
        return hr;
#ifdef __REACTOS__
    if (impl->option == AGILEREFERENCE_DELAYEDMARSHAL && cur_ctx == impl->ctx)
        return IUnknown_QueryInterface(impl->obj, riid, obj);
#endif

    EnterCriticalSection(&impl->cs);
    if (impl->option == AGILEREFERENCE_DELAYEDMARSHAL && impl->marshal_stream == NULL)
    {
        struct marshal_context_params params = { impl, riid };
        IContextCallback *ctx;

        if (FAILED(hr = IUnknown_QueryInterface(impl->ctx, &IID_IContextCallback, (void **)&ctx)))
        {
            LeaveCriticalSection(&impl->cs);
            return hr;
        }

        hr = IContextCallback_ContextCallback(ctx, marshal_object_in_context, (ComCallData *)&params,
                                              &IID_IContextCallback, 5, NULL);
        IContextCallback_Release(ctx);
        if (FAILED(hr))
        {
            LeaveCriticalSection(&impl->cs);
            return hr;
        }
    }

    if (SUCCEEDED(hr = IStream_Seek(impl->marshal_stream, zero, STREAM_SEEK_SET, NULL)))
        hr = CoUnmarshalInterface(impl->marshal_stream, riid, obj);

    LeaveCriticalSection(&impl->cs);
    return hr;
}

static const IAgileReferenceVtbl agile_ref_vtbl =
{
    agile_ref_QueryInterface,
    agile_ref_AddRef,
    agile_ref_Release,
    agile_ref_Resolve,
};

static BOOL object_has_interface(IUnknown *obj, REFIID iid)
{
    IUnknown *unk;
    HRESULT hr;

    hr = IUnknown_QueryInterface(obj, iid, (void **)&unk);
    if (SUCCEEDED(hr))
        IUnknown_Release(unk);
    return SUCCEEDED(hr);
}

/***********************************************************************
 *      RoGetAgileReference (combase.@)
 */
HRESULT WINAPI RoGetAgileReference(enum AgileReferenceOptions option, REFIID riid, IUnknown *obj,
                                   IAgileReference **agile_reference)
{
    struct apartment *apt;
    struct agile_reference *impl;
    HRESULT hr;

    TRACE("(%d, %s, %p, %p).\n", option, debugstr_guid(riid), obj, agile_reference);

    if (option != AGILEREFERENCE_DEFAULT && option != AGILEREFERENCE_DELAYEDMARSHAL)
        return E_INVALIDARG;

    if (!(apt = apartment_get_current_or_mta()))
    {
        ERR("Apartment not initialized\n");
        return CO_E_NOTINITIALIZED;
    }
    rpc_start_remoting(apt);
    apartment_release(apt);

    if (!object_has_interface(obj, riid))
        return E_NOINTERFACE;
    if (object_has_interface(obj, &IID_INoMarshal))
        return CO_E_NOT_SUPPORTED;

    impl = calloc(1, sizeof(*impl));
    if (!impl)
        return E_OUTOFMEMORY;

    impl->IAgileReference_iface.lpVtbl = &agile_ref_vtbl;
    impl->option = option;
    impl->is_agile = object_has_interface(obj, &IID_IAgileObject);
    impl->ref = 1;
    if (FAILED(hr = CoGetContextToken((ULONG_PTR *)&impl->ctx)))
    {
        free( impl );
        return hr;
    }

    if (option == AGILEREFERENCE_DELAYEDMARSHAL || impl->is_agile)
    {
        impl->obj = obj;
        IUnknown_AddRef(impl->obj);
    }
    else if (option == AGILEREFERENCE_DEFAULT)
    {
        if (FAILED(hr = marshal_object_in_agile_reference(impl, riid, obj)))
        {
            free(impl);
            return hr;
        }
    }

    InitializeCriticalSection(&impl->cs);

    *agile_reference = &impl->IAgileReference_iface;
    return S_OK;
}

/***********************************************************************
 *      RoFailFastWithErrorContextInternal2 (combase.@)
 */
void WINAPI RoFailFastWithErrorContextInternal2(HRESULT error, ULONG exception_count, /* PSTOWED_EXCEPTION_INFORMATION_V2 */void *information)
{
    FIXME("%#lx, %lu, %p stub.\n", error, exception_count, information);
    RaiseFailFastException(NULL, NULL, 0);
}

#ifdef __REACTOS__
struct apartment_shutdown_registration
{
    struct list entry;
    IApartmentShutdown *callback;
};

struct activation_factory_registration
{
    struct list entry;
    UINT32 count;
    HSTRING *classes;
    PFNGETACTIVATIONFACTORY *callbacks;
};

static struct list activation_factory_registrations = LIST_INIT(activation_factory_registrations);
static CRITICAL_SECTION activation_factory_cs;
static CRITICAL_SECTION_DEBUG activation_factory_cs_debug =
{
    0, 0, &activation_factory_cs,
    { &activation_factory_cs_debug.ProcessLocksList, &activation_factory_cs_debug.ProcessLocksList },
      0, 0, { (DWORD_PTR)(__FILE__ ": activation_factory_cs") }
};
static CRITICAL_SECTION activation_factory_cs = { &activation_factory_cs_debug, -1, 0, 0, 0, 0 };

void apartment_notify_shutdown(struct apartment *apt)
{
    struct apartment_shutdown_registration *registration, *next;
    struct list registrations;

    list_init(&registrations);
    EnterCriticalSection(&apt->cs);
    list_move_tail(&registrations, &apt->shutdown_registrations);
    LeaveCriticalSection(&apt->cs);

    LIST_FOR_EACH_ENTRY_SAFE(registration, next, &registrations, struct apartment_shutdown_registration, entry)
    {
        list_remove(&registration->entry);
        IApartmentShutdown_OnUninitialize(registration->callback, apt->identifier);
        IApartmentShutdown_Release(registration->callback);
        free(registration);
    }
}

/***********************************************************************
 *      RoGetApartmentIdentifier (combase.@)
 */
HRESULT WINAPI RoGetApartmentIdentifier(UINT64 *identifier)
{
    struct apartment *apt;

    TRACE("(%p)\n", identifier);

    if (!identifier)
        return E_INVALIDARG;

    *identifier = 0;
    if (!(apt = apartment_get_current_or_mta()))
        return CO_E_NOTINITIALIZED;

    *identifier = apt->identifier;
    apartment_release(apt);
    return S_OK;
}

/***********************************************************************
 *      RoRegisterForApartmentShutdown (combase.@)
 */
HRESULT WINAPI RoRegisterForApartmentShutdown(IApartmentShutdown *callback,
        UINT64 *identifier, APARTMENT_SHUTDOWN_REGISTRATION_COOKIE *cookie)
{
    struct apartment_shutdown_registration *registration;
    struct apartment *apt;
    IUnknown *agile;

    TRACE("(%p, %p, %p)\n", callback, identifier, cookie);

    if (!identifier || !cookie)
        return E_INVALIDARG;

    *cookie = NULL;
    *identifier = 0;
    if (!(apt = apartment_get_current_or_mta()))
        return CO_E_NOTINITIALIZED;

    *identifier = apt->identifier;
    if (!callback)
    {
        apartment_release(apt);
        return E_INVALIDARG;
    }

    if (FAILED(IApartmentShutdown_QueryInterface(callback, &IID_IAgileObject, (void **)&agile)))
    {
        apartment_release(apt);
        return RO_E_MUST_BE_AGILE;
    }
    IUnknown_Release(agile);

    if (!(registration = malloc(sizeof(*registration))))
    {
        apartment_release(apt);
        return E_OUTOFMEMORY;
    }
    registration->callback = callback;
    IApartmentShutdown_AddRef(callback);

    EnterCriticalSection(&apt->cs);
    list_add_tail(&apt->shutdown_registrations, &registration->entry);
    LeaveCriticalSection(&apt->cs);

    *cookie = (APARTMENT_SHUTDOWN_REGISTRATION_COOKIE)registration;
    apartment_release(apt);
    return S_OK;
}

/***********************************************************************
 *      RoUnregisterForApartmentShutdown (combase.@)
 */
HRESULT WINAPI RoUnregisterForApartmentShutdown(APARTMENT_SHUTDOWN_REGISTRATION_COOKIE cookie)
{
    struct apartment_shutdown_registration *registration, *found = NULL;
    struct apartment *apt;

    TRACE("(%p)\n", cookie);

    if (!(apt = apartment_get_current_or_mta()))
        return CO_E_NOTINITIALIZED;

    EnterCriticalSection(&apt->cs);
    LIST_FOR_EACH_ENTRY(registration, &apt->shutdown_registrations, struct apartment_shutdown_registration, entry)
    {
        if (registration == (struct apartment_shutdown_registration *)cookie)
        {
            list_remove(&registration->entry);
            found = registration;
            break;
        }
    }
    LeaveCriticalSection(&apt->cs);
    apartment_release(apt);

    if (!found)
        return E_INVALIDARG;

    IApartmentShutdown_Release(found->callback);
    free(found);
    return S_OK;
}
#else
/***********************************************************************
 *      RoGetApartmentIdentifier (combase.@)
 */
HRESULT WINAPI RoGetApartmentIdentifier(UINT64 *identifier)
{
    FIXME("(%p): stub\n", identifier);

    if (!identifier)
        return E_INVALIDARG;

    *identifier = 0xdeadbeef;
    return S_OK;
}

/***********************************************************************
 *      RoRegisterForApartmentShutdown (combase.@)
 */
HRESULT WINAPI RoRegisterForApartmentShutdown(IApartmentShutdown *callback,
        UINT64 *identifier, APARTMENT_SHUTDOWN_REGISTRATION_COOKIE *cookie)
{
    HRESULT hr;

    FIXME("(%p, %p, %p): stub\n", callback, identifier, cookie);

    hr = RoGetApartmentIdentifier(identifier);
    if (FAILED(hr))
        return hr;

    if (cookie)
        *cookie = (void *)0xcafecafe;
    return S_OK;
}

#endif

/***********************************************************************
 *      RoGetServerActivatableClasses (combase.@)
 */
HRESULT WINAPI RoGetServerActivatableClasses(HSTRING name, HSTRING **classes, DWORD *count)
{
    FIXME("(%p, %p, %p): stub\n", name, classes, count);

    if (count)
        *count = 0;
    return S_OK;
}

#ifdef __REACTOS__
static HRESULT get_activatable_class_server(HSTRING class)
{
    static const WCHAR prefix[] = L"Software\\Microsoft\\WindowsRuntime\\ActivatableClassId\\";
    WCHAR key_name[ARRAY_SIZE(prefix) + 512];
    const WCHAR *name;
    DWORD type, value, size;
    UINT32 length;
    HKEY key;
    LSTATUS status;

    name = WindowsGetStringRawBuffer(class, &length);
    if (!length || length >= 512)
        return E_INVALIDARG;

    memcpy(key_name, prefix, sizeof(prefix) - sizeof(WCHAR));
    memcpy(key_name + ARRAY_SIZE(prefix) - 1, name, length * sizeof(WCHAR));
    key_name[ARRAY_SIZE(prefix) - 1 + length] = 0;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, key_name, 0, KEY_READ, &key))
        return REGDB_E_CLASSNOTREG;

    size = sizeof(value);
    status = RegQueryValueExW(key, L"ActivationType", NULL, &type, (BYTE *)&value, &size);
    RegCloseKey(key);
    if (status || type != REG_DWORD || value != 1)
        return REGDB_E_INVALIDVALUE;
    return S_OK;
}

static void free_activation_factory_registration(struct activation_factory_registration *registration)
{
    UINT32 i;

    for (i = 0; i < registration->count; i++)
        WindowsDeleteString(registration->classes[i]);
    free(registration->classes);
    free(registration->callbacks);
    free(registration);
}

/***********************************************************************
 *      RoRegisterActivationFactories (combase.@)
 */
HRESULT WINAPI RoRegisterActivationFactories(HSTRING *classes, PFNGETACTIVATIONFACTORY *callbacks,
                                             UINT32 count, RO_REGISTRATION_COOKIE *cookie)
{
    struct activation_factory_registration *registration;
    struct apartment *apt;
    HRESULT hr;
    UINT32 i;

    TRACE("(%p, %p, %d, %p)\n", classes, callbacks, count, cookie);

    if (!cookie)
        return E_INVALIDARG;

    *cookie = NULL;
    if (!(apt = apartment_get_current_or_mta()))
        return CO_E_NOTINITIALIZED;
    apartment_release(apt);

    if (!count || !classes)
        return E_INVALIDARG;

    for (i = 0; i < count; i++)
    {
        if (!classes[i])
            return E_INVALIDARG;
        if (FAILED(hr = get_activatable_class_server(classes[i])))
            return hr;
    }

    if (!callbacks)
        return E_INVALIDARG;
    for (i = 0; i < count; i++)
    {
        if (!callbacks[i])
            return E_INVALIDARG;
    }

    if (!(registration = calloc(1, sizeof(*registration))))
        return E_OUTOFMEMORY;
    registration->classes = calloc(count, sizeof(*registration->classes));
    registration->callbacks = calloc(count, sizeof(*registration->callbacks));
    if (!registration->classes || !registration->callbacks)
    {
        free_activation_factory_registration(registration);
        return E_OUTOFMEMORY;
    }

    for (i = 0; i < count; i++)
    {
        if (FAILED(hr = WindowsDuplicateString(classes[i], &registration->classes[i])))
        {
            free_activation_factory_registration(registration);
            return hr;
        }
        registration->callbacks[i] = callbacks[i];
        registration->count++;
    }

    EnterCriticalSection(&activation_factory_cs);
    list_add_tail(&activation_factory_registrations, &registration->entry);
    LeaveCriticalSection(&activation_factory_cs);

    *cookie = (RO_REGISTRATION_COOKIE)registration;
    return S_OK;
}

/***********************************************************************
 *      RoRevokeActivationFactories (combase.@)
 */
void WINAPI RoRevokeActivationFactories(RO_REGISTRATION_COOKIE cookie)
{
    struct activation_factory_registration *registration, *found = NULL;

    TRACE("(%p)\n", cookie);

    EnterCriticalSection(&activation_factory_cs);
    LIST_FOR_EACH_ENTRY(registration, &activation_factory_registrations, struct activation_factory_registration, entry)
    {
        if (registration == (struct activation_factory_registration *)cookie)
        {
            list_remove(&registration->entry);
            found = registration;
            break;
        }
    }
    LeaveCriticalSection(&activation_factory_cs);

    if (found)
        free_activation_factory_registration(found);
}
#else
/***********************************************************************
 *      RoRegisterActivationFactories (combase.@)
 */
HRESULT WINAPI RoRegisterActivationFactories(HSTRING *classes, PFNGETACTIVATIONFACTORY *callbacks,
                                             UINT32 count, RO_REGISTRATION_COOKIE *cookie)
{
    FIXME("(%p, %p, %d, %p): stub\n", classes, callbacks, count, cookie);

    return S_OK;
}

#endif

/***********************************************************************
 *      GetRestrictedErrorInfo (combase.@)
 */
HRESULT WINAPI GetRestrictedErrorInfo(IRestrictedErrorInfo **info)
{
    FIXME( "(%p)\n", info );
    return E_NOTIMPL;
}

/***********************************************************************
 *      SetRestrictedErrorInfo (combase.@)
 */
HRESULT WINAPI SetRestrictedErrorInfo(IRestrictedErrorInfo *info)
{
    FIXME( "(%p)\n", info );
    return E_NOTIMPL;
}

/***********************************************************************
 *      RoOriginateLanguageException (combase.@)
 */
BOOL WINAPI RoOriginateLanguageException(HRESULT error, HSTRING message, IUnknown *language_exception)
{
    FIXME("%#lx, %s, %p: stub\n", error, debugstr_hstring(message), language_exception);
    return FALSE;
}

/***********************************************************************
 *      RoOriginateError (combase.@)
 */
BOOL WINAPI RoOriginateError(HRESULT error, HSTRING message)
{
    FIXME("%#lx, %s: stub\n", error, debugstr_hstring(message));
    return FALSE;
}

/***********************************************************************
 *      RoOriginateErrorW (combase.@)
 */
BOOL WINAPI RoOriginateErrorW(HRESULT error, UINT max_len, const WCHAR *message)
{
    FIXME("%#lx, %u, %p: stub\n", error, max_len, message);
    return FALSE;
}

/***********************************************************************
 *      RoReportUnhandledError (combase.@)
 */
HRESULT WINAPI RoReportUnhandledError(IRestrictedErrorInfo *info)
{
    FIXME("(%p): stub\n", info);
    return S_OK;
}

/***********************************************************************
 *      RoSetErrorReportingFlags (combase.@)
 */
HRESULT WINAPI RoSetErrorReportingFlags(UINT32 flags)
{
    FIXME("(%08x): stub\n", flags);
    return S_OK;
}

/***********************************************************************
 *      RoGetErrorReportingFlags (combase.@)
 */
HRESULT WINAPI RoGetErrorReportingFlags(UINT32 *flags)
{
    FIXME("(%p): stub\n", flags);

    if (!flags)
        return E_POINTER;

    *flags = RO_ERROR_REPORTING_USESETERRORINFO;
    return S_OK;
}

BOOL WINAPI IsErrorPropagationEnabled(void)
{
    FIXME("(): stub\n");
    return FALSE;
}

HRESULT WINAPI RoGetMatchingRestrictedErrorInfo(HRESULT error, IRestrictedErrorInfo **info)
{
    FIXME("(%#lx, %p): stub\n", error, info);

    if (!info)
        return E_POINTER;

    *info = NULL;
    return E_NOTIMPL;
}

HRESULT WINAPI RoReportFailedDelegate(IUnknown *delegate, IRestrictedErrorInfo *info)
{
    FIXME("(%p, %p): stub\n", delegate, info);
    return S_OK;
}

BOOL WINAPI RoTransformError(HRESULT old_error, HRESULT new_error, HSTRING message)
{
    FIXME("%#lx, %#lx, %s: stub\n", old_error, new_error, debugstr_hstring(message));
    return FALSE;
}

BOOL WINAPI RoTransformErrorW(HRESULT old_error, HRESULT new_error, UINT max_len, const WCHAR *message)
{
    FIXME("%#lx, %#lx, %u, %p: stub\n", old_error, new_error, max_len, message);
    return FALSE;
}


/***********************************************************************
 *      CleanupTlsOleState (combase.@)
 */
void WINAPI CleanupTlsOleState(void *unknown)
{
    FIXME("(%p): stub\n", unknown);
}

/***********************************************************************
 *      DllGetActivationFactory (combase.@)
 */
HRESULT WINAPI DllGetActivationFactory(HSTRING classid, IActivationFactory **factory)
{
    FIXME("(%s, %p): stub\n", debugstr_hstring(classid), factory);

    return REGDB_E_CLASSNOTREG;
}

/***********************************************************************
 *      RoFailFastWithErrorContext (combase.@)
 */
void WINAPI RoFailFastWithErrorContext(HRESULT hr)
{
    FIXME("(0x%08lx)\n", hr);
    RaiseFailFastException(NULL, NULL, 0);
}
