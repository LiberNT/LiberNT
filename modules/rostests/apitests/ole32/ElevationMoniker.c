/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Names that ask for an object with administrator rights
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <ole2.h>

#define MKSYS_NOT_SYSTEM 0

DEFINE_GUID(CLSID_Elevation, 0x00000348, 0x0000, 0x0000, 0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46);
DEFINE_GUID(CLSID_Composite, 0x00000309, 0x0000, 0x0000, 0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46);
DEFINE_GUID(CLSID_NewMoniker, 0xecabafc6, 0x7f19, 0x11d2, 0x97, 0x8e, 0x00, 0x00, 0xf8, 0x75, 0x7e, 0x2a);
/* {A5C3E1D2-6B7F-4E09-9C41-2F3D8B5A7E60} is registered nowhere */
#define UNKNOWN_CLASS L"A5C3E1D2-6B7F-4E09-9C41-2F3D8B5A7E60"

static const struct
{
    PCWSTR Name;
    HRESULT Result;
    ULONG Eaten;
    DWORD System;
    const CLSID *Class;
    PCWSTR Display;
} Names[] =
{
    {L"Elevation:Administrator", S_OK, 23, MKSYS_LUAMONIKER, &CLSID_Elevation, L"Elevation:Administrator!"},
    {L"Elevation:Administrator!", S_OK, 24, MKSYS_LUAMONIKER, &CLSID_Elevation, L"Elevation:Administrator!"},
    {L"eLeVaTiOn:adMinIstrator!", S_OK, 24, MKSYS_LUAMONIKER, &CLSID_Elevation, L"Elevation:Administrator!"},
    {L"Elevation:Highest", S_OK, 17, MKSYS_LUAMONIKER, &CLSID_Elevation, L"Elevation:Highest!"},
    {L"Elevation:Highest!", S_OK, 18, MKSYS_LUAMONIKER, &CLSID_Elevation, L"Elevation:Highest!"},
    {L"Elevation:", MK_E_SYNTAX},
    {L"Elevation:!", MK_E_SYNTAX},
    {L"Elevation:User", MK_E_SYNTAX},
    {L"Elevation:Administrators!", MK_E_SYNTAX},
    {L"Elevation:!clsid:{" UNKNOWN_CLASS L"}", MK_E_SYNTAX},
    {L"Elevation:Administrator!clsid:{" UNKNOWN_CLASS L"}", S_OK, 68, MKSYS_GENERICCOMPOSITE, &CLSID_Composite, L"Elevation:Administrator!clsid:" UNKNOWN_CLASS L":"},
    {L"Elevation:Administrator!clsid:" UNKNOWN_CLASS, S_OK, 66, MKSYS_GENERICCOMPOSITE, &CLSID_Composite, L"Elevation:Administrator!clsid:" UNKNOWN_CLASS L":"},
    {L"Elevation:Highest!clsid:{" UNKNOWN_CLASS L"}", S_OK, 62, MKSYS_GENERICCOMPOSITE, &CLSID_Composite, L"Elevation:Highest!clsid:" UNKNOWN_CLASS L":"},
    {L"Elevation:Administrator!{" UNKNOWN_CLASS L"}", MK_E_SYNTAX, 24, MKSYS_LUAMONIKER, &CLSID_Elevation, L"Elevation:Administrator!"},
    {L"Elevation:Administrator!clsid:bad", MK_E_SYNTAX, 24, MKSYS_LUAMONIKER, &CLSID_Elevation, L"Elevation:Administrator!"},
    {L"Elevation:Administrator!bad:{" UNKNOWN_CLASS L"}", MK_E_SYNTAX, 24, MKSYS_LUAMONIKER, &CLSID_Elevation, L"Elevation:Administrator!"},
    {L"new:{" UNKNOWN_CLASS L"}", S_OK, 42, MKSYS_NOT_SYSTEM, &CLSID_NewMoniker, L"new:{" UNKNOWN_CLASS L"}"},
    {L"new:" UNKNOWN_CLASS, S_OK, 40, MKSYS_NOT_SYSTEM, &CLSID_NewMoniker, L"new:{" UNKNOWN_CLASS L"}"},
    {L"new:", MK_E_SYNTAX},
    {L"new:{bad}", CO_E_CLASSSTRING},
    {L"Elevation:Administrator!new:{" UNKNOWN_CLASS L"}", S_OK, 66, MKSYS_GENERICCOMPOSITE, &CLSID_Composite, L"Elevation:Administrator!new:{" UNKNOWN_CLASS L"}"},
    {L"Elevation:Highest!new:{" UNKNOWN_CLASS L"}", S_OK, 60, MKSYS_GENERICCOMPOSITE, &CLSID_Composite, L"Elevation:Highest!new:{" UNKNOWN_CLASS L"}"},
    {L"eLeVaTiOn:adMinIstrator!NEW:{" UNKNOWN_CLASS L"}", S_OK, 66, MKSYS_GENERICCOMPOSITE, &CLSID_Composite, L"Elevation:Administrator!new:{" UNKNOWN_CLASS L"}"},
    {L"Elevation:Administrator!new:", MK_E_SYNTAX, 24, MKSYS_LUAMONIKER, &CLSID_Elevation, L"Elevation:Administrator!"},
    {L"Elevation:Administrator!new:{bad}", CO_E_CLASSSTRING, 24, MKSYS_LUAMONIKER, &CLSID_Elevation, L"Elevation:Administrator!"},
};

static void
TestMoniker(ULONG Index, IBindCtx *Context, IMoniker *Moniker)
{
    DWORD System = 0xdead;
    LPOLESTR Display = NULL;
    IUnknown *Object;
    CLSID Class;
    HRESULT hr;

    hr = IMoniker_IsSystemMoniker(Moniker, &System);
    ok(hr == (Names[Index].System ? S_OK : S_FALSE), "%lu: IsSystemMoniker returned 0x%lx\n", Index, hr);
    ok(System == Names[Index].System, "%lu: system moniker %lu, expected %lu\n", Index, System, Names[Index].System);
    hr = IMoniker_GetClassID(Moniker, &Class);
    ok(hr == S_OK, "%lu: GetClassID returned 0x%lx\n", Index, hr);
    ok(IsEqualCLSID(&Class, Names[Index].Class), "%lu: class %s\n", Index, wine_dbgstr_guid(&Class));
    hr = IMoniker_GetDisplayName(Moniker, Context, NULL, &Display);
    ok(hr == S_OK, "%lu: GetDisplayName returned 0x%lx\n", Index, hr);
    ok(Display && !lstrcmpW(Display, Names[Index].Display), "%lu: name %s\n", Index, wine_dbgstr_w(Display));
    CoTaskMemFree(Display);

    Object = (IUnknown *)(ULONG_PTR)0xdeadbeef;
    hr = IMoniker_BindToObject(Moniker, Context, NULL, &IID_IUnknown, (void **)&Object);
    ok(hr == (Names[Index].System == MKSYS_LUAMONIKER ? E_NOINTERFACE : REGDB_E_CLASSNOTREG), "%lu: BindToObject returned 0x%lx\n", Index, hr);
    ok(Object == NULL, "%lu: object %p\n", Index, Object);
}

static void
TestNames(void)
{
    IBindCtx *Context;
    IMoniker *Moniker;
    ULONG Index, Eaten;
    HRESULT hr;

    hr = CreateBindCtx(0, &Context);
    ok(hr == S_OK, "CreateBindCtx returned 0x%lx\n", hr);
    if (FAILED(hr))
        return;
    for (Index = 0; Index < ARRAYSIZE(Names); ++Index)
    {
        Moniker = (IMoniker *)(ULONG_PTR)0xdeadbeef;
        Eaten = 0xdead;
        hr = MkParseDisplayName(Context, Names[Index].Name, &Eaten, &Moniker);
        ok(hr == Names[Index].Result, "%lu: MkParseDisplayName returned 0x%lx, expected 0x%lx\n", Index, hr, Names[Index].Result);
        ok(Eaten == Names[Index].Eaten, "%lu: %lu characters used, expected %lu\n", Index, Eaten, Names[Index].Eaten);
        ok(!Moniker == !Names[Index].Class, "%lu: moniker %p\n", Index, Moniker);
        if (!Moniker)
            continue;
        if (Names[Index].Class)
            TestMoniker(Index, Context, Moniker);
        IMoniker_Release(Moniker);
    }
    IBindCtx_Release(Context);
}

static void
TestGetObject(void)
{
    BIND_OPTS3 Options = {sizeof(Options)};
    IUnknown *Object;
    HRESULT hr;

    Options.dwClassContext = CLSCTX_LOCAL_SERVER;
    Object = (IUnknown *)(ULONG_PTR)0xdeadbeef;
    hr = CoGetObject(L"Elevation:Administrator!new:{" UNKNOWN_CLASS L"}", (BIND_OPTS *)&Options, &IID_IUnknown, (void **)&Object);
    ok(hr == REGDB_E_CLASSNOTREG, "CoGetObject returned 0x%lx\n", hr);
    ok(Object == NULL, "object %p\n", Object);
    Object = (IUnknown *)(ULONG_PTR)0xdeadbeef;
    hr = CoGetObject(L"Elevation:Administrator!bad:", (BIND_OPTS *)&Options, &IID_IUnknown, (void **)&Object);
    ok(hr == MK_E_SYNTAX, "CoGetObject returned 0x%lx\n", hr);
    ok(Object == NULL, "object %p\n", Object);
}

START_TEST(ElevationMoniker)
{
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(hr == S_OK, "CoInitializeEx returned 0x%lx\n", hr);
    if (FAILED(hr))
        return;
    TestNames();
    TestGetObject();
    CoUninitialize();
}
