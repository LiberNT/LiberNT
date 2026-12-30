/*
 * PROJECT:     LiberNT Windows Animation
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Class factories of the Windows Animation classes
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "uianimation_private.h"

WINE_DEFAULT_DEBUG_CHANNEL(uianimation);

HINSTANCE uianimation_instance;

struct class_factory
{
    IClassFactory IClassFactory_iface;
    HRESULT (*create)(REFIID iid, void **out);
};

static inline struct class_factory *impl_from_IClassFactory(IClassFactory *iface)
{
    return CONTAINING_RECORD(iface, struct class_factory, IClassFactory_iface);
}

static HRESULT WINAPI class_factory_QueryInterface(IClassFactory *iface, REFIID iid, void **out)
{
    TRACE("(%p, %s, %p)\n", iface, debugstr_guid(iid), out);

    if (!out)
        return E_POINTER;
    if (IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_IClassFactory))
    {
        *out = iface;
        IClassFactory_AddRef(iface);
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI class_factory_AddRef(IClassFactory *iface)
{
    return 2;
}

static ULONG WINAPI class_factory_Release(IClassFactory *iface)
{
    return 1;
}

static HRESULT WINAPI class_factory_CreateInstance(IClassFactory *iface, IUnknown *outer, REFIID iid, void **out)
{
    struct class_factory *factory = impl_from_IClassFactory(iface);

    TRACE("(%p, %p, %s, %p)\n", iface, outer, debugstr_guid(iid), out);

    if (!out)
        return E_POINTER;
    *out = NULL;
    if (outer)
        return CLASS_E_NOAGGREGATION;
    return factory->create(iid, out);
}

static HRESULT WINAPI class_factory_LockServer(IClassFactory *iface, BOOL lock)
{
    TRACE("(%p, %d)\n", iface, lock);
    return S_OK;
}

static const IClassFactoryVtbl class_factory_vtbl =
{
    class_factory_QueryInterface,
    class_factory_AddRef,
    class_factory_Release,
    class_factory_CreateInstance,
    class_factory_LockServer,
};

static struct class_factory manager_factory = { { &class_factory_vtbl }, manager_create };
static struct class_factory timer_factory = { { &class_factory_vtbl }, timer_create };
static struct class_factory library_factory = { { &class_factory_vtbl }, transition_library_create };
static struct class_factory transition_factory_factory = { { &class_factory_vtbl }, transition_factory_create };

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, void *reserved)
{
    TRACE("(%p, %lu, %p)\n", instance, reason, reserved);

    if (reason == DLL_PROCESS_ATTACH)
    {
        uianimation_instance = instance;
        DisableThreadLibraryCalls(instance);
    }
    return TRUE;
}

HRESULT WINAPI DllGetClassObject(REFCLSID clsid, REFIID iid, void **out)
{
    struct class_factory *factory;

    TRACE("(%s, %s, %p)\n", debugstr_guid(clsid), debugstr_guid(iid), out);

    if (!out)
        return E_POINTER;
    *out = NULL;
    if (IsEqualCLSID(clsid, &CLSID_UIAnimationManager))
        factory = &manager_factory;
    else if (IsEqualCLSID(clsid, &CLSID_UIAnimationTimer))
        factory = &timer_factory;
    else if (IsEqualCLSID(clsid, &CLSID_UIAnimationTransitionLibrary))
        factory = &library_factory;
    else if (IsEqualCLSID(clsid, &CLSID_UIAnimationTransitionFactory))
        factory = &transition_factory_factory;
    else
        /* TODO: UIAnimationManager2, UIAnimationTransitionLibrary2 and UIAnimationTransitionFactory2 */
        return CLASS_E_CLASSNOTAVAILABLE;
    return IClassFactory_QueryInterface(&factory->IClassFactory_iface, iid, out);
}
