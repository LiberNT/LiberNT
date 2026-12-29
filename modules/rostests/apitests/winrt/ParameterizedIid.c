/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for RoGetParameterizedTypeInstanceIID
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "winrt_apitest.h"

#include <roparameterizediid.h>

#define VECTOR_NAME L"Windows.Foundation.Collections.IVector`1"
#define VECTOR_SIG "pinterface({913337e9-11a1-4345-a3a2-4e7f956e222d};"
#define MAP_NAME L"Windows.Foundation.Collections.IMap`2"
#define MAP_SIG "pinterface({3c2925fe-8519-45c1-aa79-197b6718c1c1};"

static const GUID IID_Vector = { 0x913337e9, 0x11a1, 0x4345, { 0xa3, 0xa2, 0x4e, 0x7f, 0x95, 0x6e, 0x22, 0x2d } };
static const GUID IID_Map = { 0x3c2925fe, 0x8519, 0x45c1, { 0xaa, 0x79, 0x19, 0x7b, 0x67, 0x18, 0xc1, 0xc1 } };
static const GUID IID_Handler = { 0x9de1c535, 0x6ae1, 0x11e0, { 0x84, 0xe1, 0x18, 0xa9, 0x05, 0xbc, 0xc5, 0x3f } };
static const GUID IID_Plain = { 0x12345678, 0x9abc, 0xdef0, { 0x01, 0x23, 0x45, 0x67, 0x89, 0xab, 0xcd, 0xef } };

static HRESULT (WINAPI *pRoGetParameterizedTypeInstanceIID)(UINT32, const WCHAR **, const IRoMetaDataLocator *, GUID *,
                                                            ROPARAMIIDHANDLE *);
static const char *(WINAPI *pRoParameterizedTypeExtraGetTypeSignature)(ROPARAMIIDHANDLE);
static void (WINAPI *pRoFreeParameterizedTypeExtra)(ROPARAMIIDHANDLE);

static HRESULT WINAPI
Locator_Locate(IRoMetaDataLocator *This, const WCHAR *Name, IRoSimpleMetaDataBuilder *Builder)
{
    static const WCHAR *Fields[] = { L"UInt8", L"Int16", L"UInt16", L"Int32", L"UInt32", L"Int64", L"UInt64", L"Single",
                                     L"Double", L"Boolean", L"Char16", L"String", L"Guid", L"Object", L"T.Enum" };
    static const WCHAR *Default[] = { VECTOR_NAME, L"String" };
    static const WCHAR *Recursive[] = { VECTOR_NAME, L"T.Recursive" };
    static const WCHAR *RecursiveGroup[] = { VECTOR_NAME, L"T.RecursiveGroup" };
    static const WCHAR *PairA[] = { VECTOR_NAME, L"T.PairA" };
    static const WCHAR *PairB[] = { VECTOR_NAME, L"T.PairB" };
    static const WCHAR *Extra[] = { VECTOR_NAME, L"String", L"String" };
    static const WCHAR *Loop[] = { L"T.Loop" };

    if (!wcscmp(Name, VECTOR_NAME))
        return Builder->lpVtbl->SetParameterizedInterface(Builder, IID_Vector, 1);
    if (!wcscmp(Name, MAP_NAME))
        return Builder->lpVtbl->SetParameterizedInterface(Builder, IID_Map, 2);
    if (!wcscmp(Name, L"Windows.Foundation.EventHandler`1"))
        return Builder->lpVtbl->SetParameterizedDelegate(Builder, IID_Handler, 1);
    if (!wcscmp(Name, L"T.IPlain"))
        return Builder->lpVtbl->SetWinRtInterface(Builder, IID_Plain);
    if (!wcscmp(Name, L"T.Delegate"))
        return Builder->lpVtbl->SetDelegate(Builder, IID_Plain);
    if (!wcscmp(Name, L"T.Group"))
        return Builder->lpVtbl->SetInterfaceGroupSimpleDefault(Builder, Name, L"T.IPlain", &IID_Plain);
    if (!wcscmp(Name, L"T.GroupOfList"))
        return Builder->lpVtbl->SetInterfaceGroupParameterizedDefault(Builder, Name, 2, Default);
    if (!wcscmp(Name, L"T.Class"))
        return Builder->lpVtbl->SetRuntimeClassSimpleDefault(Builder, Name, L"T.IPlain", &IID_Plain);
    if (!wcscmp(Name, L"T.ClassByName"))
        return Builder->lpVtbl->SetRuntimeClassSimpleDefault(Builder, Name, L"T.IPlain", NULL);
    if (!wcscmp(Name, L"T.ClassOfList"))
        return Builder->lpVtbl->SetRuntimeClassParameterizedDefault(Builder, Name, 2, Default);
    if (!wcscmp(Name, L"T.ClassExtra"))
        return Builder->lpVtbl->SetRuntimeClassParameterizedDefault(Builder, Name, 3, Extra);
    if (!wcscmp(Name, L"T.Recursive"))
        return Builder->lpVtbl->SetRuntimeClassParameterizedDefault(Builder, Name, 2, Recursive);
    if (!wcscmp(Name, L"T.RecursiveGroup"))
        return Builder->lpVtbl->SetInterfaceGroupParameterizedDefault(Builder, Name, 2, RecursiveGroup);
    if (!wcscmp(Name, L"T.OddEnum"))
        return Builder->lpVtbl->SetEnum(Builder, Name, L"T.IPlain");
    if (!wcscmp(Name, L"T.NoArguments"))
        return Builder->lpVtbl->SetParameterizedInterface(Builder, IID_Vector, 0);
    if (!wcscmp(Name, L"T.ClassNoDefault"))
        return Builder->lpVtbl->SetRuntimeClassParameterizedDefault(Builder, Name, 0, NULL);
    if (!wcscmp(Name, L"T.PairA"))
        return Builder->lpVtbl->SetRuntimeClassParameterizedDefault(Builder, Name, 2, PairB);
    if (!wcscmp(Name, L"T.PairB"))
        return Builder->lpVtbl->SetRuntimeClassParameterizedDefault(Builder, Name, 2, PairA);
    if (!wcscmp(Name, L"T.Renamed"))
        return Builder->lpVtbl->SetRuntimeClassSimpleDefault(Builder, L"T.Other", L"T.IPlain", &IID_Plain);
    if (!wcscmp(Name, L"T.Struct"))
        return Builder->lpVtbl->SetStruct(Builder, Name, ARRAYSIZE(Fields), Fields);
    if (!wcscmp(Name, L"T.Loop"))
        return Builder->lpVtbl->SetStruct(Builder, Name, 1, Loop);
    if (!wcscmp(Name, L"T.Empty"))
        return Builder->lpVtbl->SetStruct(Builder, Name, 0, NULL);
    if (!wcscmp(Name, L"T.Enum"))
        return Builder->lpVtbl->SetEnum(Builder, Name, L"Int32");
    if (!wcscmp(Name, L"T.Flags"))
        return Builder->lpVtbl->SetEnum(Builder, Name, L"UInt32");
    if (!wcscmp(Name, L"T.BadEnum"))
        return Builder->lpVtbl->SetEnum(Builder, Name, L"String");
    if (!wcscmp(Name, L"T.Silent"))
        return S_OK;
    if (!wcscmp(Name, L"T.Twice"))
    {
        HRESULT hr = Builder->lpVtbl->SetWinRtInterface(Builder, IID_Plain);

        ok(hr == S_OK, "The first description returned %#lx\n", hr);
        return Builder->lpVtbl->SetWinRtInterface(Builder, IID_Plain);
    }
    return HRESULT_FROM_WIN32(ERROR_ALREADY_ASSIGNED);
}

static const IRoMetaDataLocatorVtbl LocatorVtbl = { Locator_Locate };

START_TEST(ParameterizedIid)
{
    static const struct
    {
        UINT32 Count;
        const WCHAR *Names[5];
        HRESULT Result;
        const char *Signature;
        const char *Iid;
    } Types[] =
    {
        { 2, { VECTOR_NAME, L"String" }, S_OK, VECTOR_SIG "string)", "{98B9ACC1-4B56-532E-AC73-03D5291CCA90}" },
        { 2, { VECTOR_NAME, L"Object" }, S_OK, VECTOR_SIG "cinterface(IInspectable))", "{B32BDCA4-5E52-5B27-BC5D-D66A1A268C2A}" },
        { 3, { MAP_NAME, L"String", L"String" }, S_OK, MAP_SIG "string;string)", "{F6D1F700-49C2-52AE-8154-826F9908773C}" },
        { 4, { MAP_NAME, L"String", VECTOR_NAME, L"Object" }, S_OK,
          MAP_SIG "string;" VECTOR_SIG "cinterface(IInspectable)))",
          "{F9F7D773-FB8C-5C61-B0E4-F3FA8D6E4A26}" },
        { 4, { MAP_NAME, VECTOR_NAME, L"Object", L"Guid" }, S_OK,
          MAP_SIG VECTOR_SIG "cinterface(IInspectable));g16)",
          "{171FA6A4-714B-5404-B1B8-7B392D008096}" },
        { 2, { L"Windows.Foundation.EventHandler`1", L"Object" }, S_OK,
          "pinterface({9de1c535-6ae1-11e0-84e1-18a905bcc53f};cinterface(IInspectable))", "{C50898F6-C536-5F47-8583-8B2C2438A13B}" },
        { 2, { VECTOR_NAME, L"T.IPlain" }, S_OK, VECTOR_SIG "{12345678-9abc-def0-0123-456789abcdef})",
          "{1C9ACE49-D643-5D45-85E3-01BA4CA5CF5D}" },
        { 2, { VECTOR_NAME, L"T.Delegate" }, S_OK, VECTOR_SIG "delegate({12345678-9abc-def0-0123-456789abcdef}))",
          "{F3583FBF-4734-5D8E-8E97-2BF648F86F36}" },
        { 2, { VECTOR_NAME, L"T.Group" }, S_OK, VECTOR_SIG "ig(T.Group;{12345678-9abc-def0-0123-456789abcdef}))",
          "{14F97425-2C60-5AD5-A80D-8077DFC7B710}" },
        { 2, { VECTOR_NAME, L"T.GroupOfList" }, S_OK, VECTOR_SIG "ig(T.GroupOfList;" VECTOR_SIG "string)))",
          "{9276E056-810F-5180-BDD4-35938DA581C2}" },
        { 2, { VECTOR_NAME, L"T.Class" }, S_OK, VECTOR_SIG "rc(T.Class;{12345678-9abc-def0-0123-456789abcdef}))",
          "{635A446D-8149-5DE1-A155-307948034E74}" },
        { 2, { VECTOR_NAME, L"T.ClassByName" }, S_OK, VECTOR_SIG "rc(T.ClassByName;{12345678-9abc-def0-0123-456789abcdef}))",
          "{F45D4A6D-6C1E-5003-BF33-376C15092545}" },
        { 2, { VECTOR_NAME, L"T.ClassOfList" }, S_OK, VECTOR_SIG "rc(T.ClassOfList;" VECTOR_SIG "string)))",
          "{F02DF0ED-3002-5016-8C49-018BC197D522}" },
        { 2, { VECTOR_NAME, L"T.Struct" }, S_OK,
          VECTOR_SIG "struct(T.Struct;u1;i2;u2;i4;u4;i8;u8;f4;f8;b1;c2;string;g16;cinterface(IInspectable);enum(T.Enum;i4)))",
          "{A531A78C-3BE8-5845-A019-95722070442C}" },
        { 2, { VECTOR_NAME, L"T.Empty" }, E_UNEXPECTED },
        { 2, { VECTOR_NAME, L"T.Flags" }, S_OK, VECTOR_SIG "enum(T.Flags;u4))",
          "{C6504881-91BD-5E01-94F7-915C069EE878}" },
        { 2, { VECTOR_NAME, L"T.BadEnum" }, S_OK, VECTOR_SIG "enum(T.BadEnum;string))",
          "{21AC96F2-64BA-5D34-B8AC-2C5061A357C9}" },
        { 2, { VECTOR_NAME, L"Int8" }, HRESULT_FROM_WIN32(ERROR_ALREADY_ASSIGNED) },
        { 2, { VECTOR_NAME, L"T.Recursive" }, S_OK,
          VECTOR_SIG "rc(T.Recursive;" VECTOR_SIG "rc(T.Recursive;*))))", "{F8D1EB6B-0E54-5E99-89E5-1E0FB885940B}" },
        { 2, { VECTOR_NAME, L"T.ClassExtra" }, S_OK, VECTOR_SIG "rc(T.ClassExtra;" VECTOR_SIG "string);string))",
          "{E9FCCE54-7569-54F0-980D-19DD7322BFA9}" },
        { 2, { VECTOR_NAME, L"T.Loop" }, E_UNEXPECTED },
        { 2, { VECTOR_NAME, L"T.Silent" }, E_INVALIDARG },
        { 2, { VECTOR_NAME, L"T.Twice" }, E_INVALIDARG },
        { 2, { VECTOR_NAME, L"T.Missing" }, HRESULT_FROM_WIN32(ERROR_ALREADY_ASSIGNED) },
        { 2, { VECTOR_NAME, L"" }, HRESULT_FROM_WIN32(ERROR_ALREADY_ASSIGNED) },
        { 1, { VECTOR_NAME }, E_INVALIDARG },
        { 3, { VECTOR_NAME, L"String", L"String" }, E_INVALIDARG },
        { 1, { L"T.IPlain" }, S_OK, "{12345678-9abc-def0-0123-456789abcdef}", "{55FA07D6-9BBE-54C7-97F6-EF84DC2C2665}" },
        { 1, { L"T.Class" }, S_OK, "rc(T.Class;{12345678-9abc-def0-0123-456789abcdef})", "{EF72ECBF-48D8-562F-B04C-0A1DCEE1F230}" },
        { 1, { L"String" }, S_OK, "string", "{CCE04BC6-88C4-5A4A-925A-9C344CF5EA2E}" },
        { 2, { VECTOR_NAME, L"T.RecursiveGroup" }, S_OK,
          VECTOR_SIG "ig(T.RecursiveGroup;" VECTOR_SIG "ig(T.RecursiveGroup;*))))", "{375D598F-6F48-5C34-9B0C-8230652FBA43}" },
        { 2, { VECTOR_NAME, L"T.OddEnum" }, S_OK, VECTOR_SIG "enum(T.OddEnum;{12345678-9abc-def0-0123-456789abcdef}))",
          "{15E4923E-F443-5B01-AA76-2FA350A33EF4}" },
        { 2, { VECTOR_NAME, L"T.NoArguments" }, S_OK, VECTOR_SIG "pinterface({913337e9-11a1-4345-a3a2-4e7f956e222d}))",
          "{F342BAC7-6C8B-5E9B-9918-B60119586B98}" },
        { 2, { VECTOR_NAME, L"T.ClassNoDefault" }, E_UNEXPECTED },
        { 2, { VECTOR_NAME, L"T.PairA" }, S_OK,
          VECTOR_SIG "rc(T.PairA;" VECTOR_SIG "rc(T.PairB;" VECTOR_SIG "rc(T.PairA;*))))))", "{EB7C82C6-B820-59B4-B227-F5060AD20B21}" },
        { 2, { VECTOR_NAME, L"T.Renamed" }, S_OK, VECTOR_SIG "rc(T.Other;{12345678-9abc-def0-0123-456789abcdef}))",
          "{004690D7-61A1-55DA-921F-F74A93DC1CD8}" },
        { 0, { NULL }, E_UNEXPECTED },
    };
    static const GUID Unset = { 0xdeadbeef };
    IRoMetaDataLocator Locator = { (IRoMetaDataLocatorVtbl *)&LocatorVtbl };
    HMODULE Combase = GetModuleHandleW(L"combase.dll");
    ROPARAMIIDHANDLE Extra;
    const char *Signature;
    char Text[40];
    HRESULT hr;
    GUID Iid, Again;
    UINT i;

    pRoGetParameterizedTypeInstanceIID = (void *)GetProcAddress(Combase, "RoGetParameterizedTypeInstanceIID");
    pRoParameterizedTypeExtraGetTypeSignature = (void *)GetProcAddress(Combase, "RoParameterizedTypeExtraGetTypeSignature");
    pRoFreeParameterizedTypeExtra = (void *)GetProcAddress(Combase, "RoFreeParameterizedTypeExtra");
    ok(pRoGetParameterizedTypeInstanceIID && pRoParameterizedTypeExtraGetTypeSignature && pRoFreeParameterizedTypeExtra,
       "An export is missing\n");
    if (!pRoGetParameterizedTypeInstanceIID || !pRoParameterizedTypeExtraGetTypeSignature || !pRoFreeParameterizedTypeExtra)
        return;

    for (i = 0; i < ARRAYSIZE(Types); i++)
    {
        winetest_push_context("Type %u", i);
        Iid = Unset;
        Extra = (ROPARAMIIDHANDLE)0xdeadbeef;
        hr = pRoGetParameterizedTypeInstanceIID(Types[i].Count, (const WCHAR **)Types[i].Names, &Locator, &Iid, &Extra);
        ok(hr == Types[i].Result, "Returned %#lx, expected %#lx\n", hr, Types[i].Result);
        if (FAILED(hr))
        {
            ok(IsEqualGUID(&Iid, &GUID_NULL), "Failed and set the IID to %s\n", wine_dbgstr_guid(&Iid));
            winetest_pop_context();
            continue;
        }
        ok(Extra != NULL, "No extra\n");
        Signature = pRoParameterizedTypeExtraGetTypeSignature(Extra);
        ok(Types[i].Signature && !strcmp(Signature, Types[i].Signature), "Signature %s, expected %s\n", Signature,
           Types[i].Signature ? Types[i].Signature : "none");
        sprintf(Text, "{%08lX-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X}", Iid.Data1, Iid.Data2, Iid.Data3, Iid.Data4[0],
                Iid.Data4[1], Iid.Data4[2], Iid.Data4[3], Iid.Data4[4], Iid.Data4[5], Iid.Data4[6], Iid.Data4[7]);
        ok(Types[i].Iid && !strcmp(Text, Types[i].Iid), "IID %s, expected %s\n", Text, Types[i].Iid ? Types[i].Iid : "none");
        pRoFreeParameterizedTypeExtra(Extra);
        hr = pRoGetParameterizedTypeInstanceIID(Types[i].Count, (const WCHAR **)Types[i].Names, &Locator, &Again, NULL);
        ok(hr == S_OK && IsEqualGUID(&Again, &Iid), "Without the extra: %#lx, %s\n", hr, wine_dbgstr_guid(&Again));
        winetest_pop_context();
    }
}
