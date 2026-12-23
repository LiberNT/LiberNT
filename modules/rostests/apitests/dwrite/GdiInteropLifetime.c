/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the GDI interop object and the font file loaders of a factory against concurrent use
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#define INITGUID
#include <apitest.h>
#include <dwrite.h>

/* Windows factories have more methods than the interface used here */
#define VTABLE_SLOTS 64

typedef struct _HOOKED_VTABLE
{
    PVOID *Original;
    PVOID Slots[VTABLE_SLOTS];
} HOOKED_VTABLE;

typedef struct _TEST_LOADER
{
    IDWriteFontFileLoader IDWriteFontFileLoader_iface;
    LONG RefCount;
    IDWriteFactory *Factory;
    HRESULT NestedResult;
} TEST_LOADER;

static HOOKED_VTABLE FactoryHook, InteropHook;
static IDWriteGdiInterop *NestedInterop;
static HRESULT NestedResult;
static ULONG HookCalls;

static VOID
HookVtable(
    _In_ PVOID Object,
    _Out_ HOOKED_VTABLE *Hook)
{
    Hook->Original = *(PVOID **)Object;
    CopyMemory(Hook->Slots, Hook->Original, sizeof(Hook->Slots));
    *(PVOID **)Object = Hook->Slots;
}

static VOID
UnhookVtable(
    _In_ PVOID Object,
    _In_ const HOOKED_VTABLE *Hook)
{
    *(PVOID **)Object = Hook->Original;
}

static IDWriteFactory *
CreateFactory(VOID)
{
    IDWriteFactory *Factory = NULL;
    HRESULT hr;

    hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, &IID_IDWriteFactory, (IUnknown **)&Factory);
    ok(hr == S_OK, "DWriteCreateFactory returned %#lx\n", hr);
    return Factory;
}

static ULONG STDMETHODCALLTYPE
ReleasingAddRef(
    IDWriteGdiInterop *Interop)
{
    const IDWriteGdiInteropVtbl *Vtbl = (const IDWriteGdiInteropVtbl *)InteropHook.Original;

    HookCalls++;
    UnhookVtable(Interop, &InteropHook);
    if (!Vtbl->Release(Interop))
        return 0;
    return Vtbl->AddRef(Interop);
}

static VOID
TestReleaseDuringGet(VOID)
{
    IDWriteGdiInterop *First = NULL, *Second = NULL;
    IDWriteFactory *Factory;
    HRESULT hr;
    ULONG Refs;

    Factory = CreateFactory();
    if (!Factory)
        return;

    hr = IDWriteFactory_GetGdiInterop(Factory, &First);
    ok(hr == S_OK, "GetGdiInterop returned %#lx\n", hr);
    ok(First != NULL, "GetGdiInterop returned no object\n");
    if (First)
    {
        HookCalls = 0;
        HookVtable(First, &InteropHook);
        ((IDWriteGdiInteropVtbl *)InteropHook.Slots)->AddRef = ReleasingAddRef;

        hr = IDWriteFactory_GetGdiInterop(Factory, &Second);
        ok(hr == S_OK, "GetGdiInterop returned %#lx\n", hr);
        ok(Second != NULL, "GetGdiInterop succeeded without an object\n");

        if (!HookCalls)
        {
            UnhookVtable(First, &InteropHook);
            IDWriteGdiInterop_Release(First);
        }
        if (Second)
            IDWriteGdiInterop_Release(Second);
    }

    Refs = IDWriteFactory_Release(Factory);
    ok(Refs == 0, "The factory has %lu references left\n", Refs);
}

static HRESULT STDMETHODCALLTYPE
GettingUnregisterFontFileLoader(
    IDWriteFactory *Factory,
    IDWriteFontFileLoader *Loader)
{
    const IDWriteFactoryVtbl *Vtbl = (const IDWriteFactoryVtbl *)FactoryHook.Original;

    if (!HookCalls++)
        NestedResult = Vtbl->GetGdiInterop(Factory, &NestedInterop);
    return Vtbl->UnregisterFontFileLoader(Factory, Loader);
}

static VOID
TestGetDuringRelease(VOID)
{
    IDWriteGdiInterop *First = NULL, *Third = NULL;
    IDWriteFactory *Factory;
    BOOL Reused;
    HRESULT hr;
    ULONG Refs;

    Factory = CreateFactory();
    if (!Factory)
        return;

    hr = IDWriteFactory_GetGdiInterop(Factory, &First);
    ok(hr == S_OK, "GetGdiInterop returned %#lx\n", hr);
    ok(First != NULL, "GetGdiInterop returned no object\n");
    if (First)
    {
        HookCalls = 0;
        NestedInterop = NULL;
        NestedResult = S_OK;
        HookVtable(Factory, &FactoryHook);
        ((IDWriteFactoryVtbl *)FactoryHook.Slots)->UnregisterFontFileLoader = GettingUnregisterFontFileLoader;
        IDWriteGdiInterop_Release(First);
        UnhookVtable(Factory, &FactoryHook);

        ok(NestedResult == S_OK, "GetGdiInterop returned %#lx during the last release\n", NestedResult);
        if (HookCalls)
        {
            Reused = NestedInterop == First;
            ok(NestedInterop != NULL, "GetGdiInterop succeeded without an object during the last release\n");
            ok(!Reused, "GetGdiInterop returned the object that is being destroyed\n");
            if (NestedInterop && !Reused)
            {
                hr = IDWriteFactory_GetGdiInterop(Factory, &Third);
                ok(hr == S_OK, "GetGdiInterop returned %#lx\n", hr);
                ok(Third == NestedInterop, "The factory forgot its interop object: %p, %p\n", Third, NestedInterop);
                if (Third)
                    IDWriteGdiInterop_Release(Third);
                IDWriteGdiInterop_Release(NestedInterop);
            }
        }
    }

    Refs = IDWriteFactory_Release(Factory);
    ok(Refs == 0, "The factory has %lu references left\n", Refs);
}

static HRESULT STDMETHODCALLTYPE
Loader_QueryInterface(
    IDWriteFontFileLoader *Iface,
    REFIID Iid,
    void **Object)
{
    if (IsEqualIID(Iid, &IID_IDWriteFontFileLoader) || IsEqualIID(Iid, &IID_IUnknown))
    {
        *Object = Iface;
        IDWriteFontFileLoader_AddRef(Iface);
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE
Loader_AddRef(
    IDWriteFontFileLoader *Iface)
{
    TEST_LOADER *Loader = CONTAINING_RECORD(Iface, TEST_LOADER, IDWriteFontFileLoader_iface);
    IDWriteFactory *Factory = Loader->Factory;
    ULONG Refs = InterlockedIncrement(&Loader->RefCount);

    if (Factory)
    {
        Loader->Factory = NULL;
        Loader->NestedResult = IDWriteFactory_RegisterFontFileLoader(Factory, Iface);
    }
    return Refs;
}

static ULONG STDMETHODCALLTYPE
Loader_Release(
    IDWriteFontFileLoader *Iface)
{
    TEST_LOADER *Loader = CONTAINING_RECORD(Iface, TEST_LOADER, IDWriteFontFileLoader_iface);

    return InterlockedDecrement(&Loader->RefCount);
}

static HRESULT STDMETHODCALLTYPE
Loader_CreateStreamFromKey(
    IDWriteFontFileLoader *Iface,
    const void *Key,
    UINT32 KeySize,
    IDWriteFontFileStream **Stream)
{
    *Stream = NULL;
    return E_NOTIMPL;
}

static IDWriteFontFileLoaderVtbl LoaderVtbl =
{
    Loader_QueryInterface,
    Loader_AddRef,
    Loader_Release,
    Loader_CreateStreamFromKey,
};

static VOID
TestRegisterDuringRegister(VOID)
{
    TEST_LOADER Loader = { { &LoaderVtbl }, 1, NULL, E_PENDING };
    IDWriteFontFileLoader *Iface = &Loader.IDWriteFontFileLoader_iface;
    IDWriteFactory *Factory;
    HRESULT hr;
    ULONG Refs;

    Factory = CreateFactory();
    if (!Factory)
        return;

    Loader.Factory = Factory;
    hr = IDWriteFactory_RegisterFontFileLoader(Factory, Iface);
    ok((hr == S_OK && Loader.NestedResult == DWRITE_E_ALREADYREGISTERED) ||
       (hr == DWRITE_E_ALREADYREGISTERED && Loader.NestedResult == S_OK),
       "The same loader was registered with %#lx and %#lx\n", hr, Loader.NestedResult);

    hr = IDWriteFactory_UnregisterFontFileLoader(Factory, Iface);
    ok(hr == S_OK, "UnregisterFontFileLoader returned %#lx\n", hr);
    hr = IDWriteFactory_UnregisterFontFileLoader(Factory, Iface);
    ok(hr == E_INVALIDARG, "The second UnregisterFontFileLoader returned %#lx\n", hr);
    ok(Loader.RefCount == 1, "The loader has %ld references\n", Loader.RefCount);

    Refs = IDWriteFactory_Release(Factory);
    ok(Refs == 0, "The factory has %lu references left\n", Refs);
}

START_TEST(GdiInteropLifetime)
{
    TestReleaseDuringGet();
    TestGetDuringRelease();
    TestRegisterDuringRegister();
}
