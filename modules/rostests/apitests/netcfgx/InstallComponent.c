/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     INetCfgClassSetup component selection, installation and removal
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <objbase.h>
#include <winreg.h>
#include <winsvc.h>
#include <setupapi.h>
#include <netcfgx.h>
#include <devguid.h>
#include <stdio.h>

#if defined(_M_AMD64)
#define NATIVE "NTamd64"
#define FOREIGN "NTarm64"
#elif defined(_M_ARM64)
#define NATIVE "NTarm64"
#define FOREIGN "NTamd64"
#else
#define NATIVE "NTx86"
#define FOREIGN "NTamd64"
#endif

#define CLASS_KEY L"SYSTEM\\CurrentControlSet\\Control\\Network\\{4D36E974-E325-11CE-BFC1-08002BE10318}"
#define FILTER_ID L"{6F0C2D51-8E0B-4B55-9C0E-3A7E5B1D2C94}"
#define FILTER_SERVICE L"LntNetFilter"

#define NDI_REG(Section, Marker) \
    "[" Section ".Reg]\r\nHKR,Ndi,Marker,0,\"" Marker "\"\r\nHKR,Ndi\\Interfaces,UpperRange,0,\"noupper\"\r\n" \
    "HKR,Ndi\\Interfaces,LowerRange,0,\"nolower\"\r\n"
#define NDI(Section, Characteristics, Marker) \
    "[" Section "]\r\nCharacteristics=" Characteristics "\r\nAddReg=" Section ".Reg\r\n" NDI_REG(Section, Marker)

typedef struct _PACKAGE
{
    PCWSTR Id;
    PCSTR Body;
    PCWSTR Section;
    PCWSTR Marker;
    DWORD Characteristics;
    BOOL NoClassGuid;
    PCSTR DriverVer;
} PACKAGE;

static const PACKAGE Packages[] =
{
    /* Models without a platform are for 32-bit x86 only */
    { L"lnt_a", "%P%=M\r\n[M]\r\n%D%=A.ndi,lnt_a\r\n" NDI("A.ndi", "0x8", "plain"),
      sizeof(PVOID) == 4 ? L"A.ndi" : NULL, L"plain", 0x8 },
    { L"lnt_b", "%P%=M," NATIVE "\r\n[M." NATIVE "]\r\n%D%=B.ndi,lnt_b\r\n" NDI("B.ndi", "0x8", "models"),
      L"B.ndi", L"models", 0x8 },
    { L"lnt_c", "%P%=M," NATIVE "\r\n[M." NATIVE "]\r\n%D%=C.ndi,lnt_c\r\n" NDI("C.ndi", "0x8", "plain")
      NDI("C.ndi." NATIVE, "0x28", "decorated"), L"C.ndi." NATIVE, L"decorated", 0x28 },
    { L"lnt_d", "%P%=M," FOREIGN "\r\n[M." FOREIGN "]\r\n%D%=D.ndi,lnt_d\r\n" NDI("D.ndi", "0x8", "foreign") },
    { L"lnt_e", "%P%=M," NATIVE ".99.0\r\n[M." NATIVE ".99.0]\r\n%D%=E.ndi,lnt_e\r\n" NDI("E.ndi", "0x8", "future") },
    { L"lnt_f", "%P%=M," NATIVE "\r\n[M]\r\n%D%=F.ndi,lnt_f\r\n[M." NATIVE "]\r\n%D%=F.ndi,lnt_other\r\n"
      NDI("F.ndi", "0x8", "plain") },
    { L"lnt_g", "%P%=M," NATIVE ".6.0," NATIVE ".10.0\r\n[M." NATIVE ".6.0]\r\n%D%=G6.ndi,lnt_g\r\n"
      "[M." NATIVE ".10.0]\r\n%D%=G10.ndi,lnt_g\r\n" NDI("G6.ndi", "0x8", "six") NDI("G10.ndi", "0x8", "ten"),
      L"G10.ndi", L"ten", 0x8 },
    { L"lnt_h", "%P%=M," NATIVE "\r\n[M." NATIVE "]\r\n%D%=H.ndi,lnt_h\r\n"
      "[H.ndi]\r\nCharacteristics=0x40000\r\nAddReg=H.ndi.Reg,H.filter.Reg\r\n"
      "NetCfgInstanceId=\"{6F0C2D51-8E0B-4B55-9C0E-3A7E5B1D2C94}\"\r\n" NDI_REG("H.ndi", "filter")
      "[H.filter.Reg]\r\nHKR,Ndi,FilterClass,0,compression\r\nHKR,Ndi,FilterType,0x10001,2\r\n"
      "HKR,Ndi,FilterRunType,0x10001,2\r\nHKR,Ndi,Service,0,LntNetFilter\r\n"
      "HKR,Ndi,CoServices,0x10000,LntNetFilter\r\nHKR,Ndi\\Interfaces,FilterMediaTypes,0,ethernet\r\n"
      "[H.ndi.Services]\r\nAddService=LntNetFilter,,H.service\r\n"
      "[H.service]\r\nServiceType=1\r\nStartType=3\r\nErrorControl=1\r\nServiceBinary=%12%\\LntNetFilter.sys\r\n"
      "[H.ndi.Remove.Services]\r\nDelService=LntNetFilter,0x200\r\n",
      L"H.ndi", L"filter", 0x40000 },
    { L"lnt_i", "%P%=M," NATIVE "\r\n[M." NATIVE "]\r\n%D%=I.ndi,lnt_i\r\n"
      "[I.ndi]\r\nCharacteristics=0x8\r\nAddReg=I.ndi.Reg\r\n[I.ndi.Reg]\r\nHKR,Ndi,Marker,0,\"middle\"\r\n"
      "HKR,Ndi\\Interfaces,UpperRange,0,\"lnt_one,lnt_two\"\r\nHKR,Ndi\\Interfaces,LowerRange,0,\"lnt_three,ndis5\"\r\n",
      L"I.ndi", L"middle", 0x8 },
    { L"lnt_j", "%P%=M," NATIVE "\r\n[M." NATIVE "]\r\n%D%=J.ndi,lnt_j\r\n"
      "[J.ndi]\r\nCharacteristics=0x8\r\nAddReg=J.ndi.Reg\r\n[J.ndi.Reg]\r\nHKR,Ndi,Marker,0,\"top\"\r\n"
      "HKR,Ndi\\Interfaces,UpperRange,0,\"noupper\"\r\nHKR,Ndi\\Interfaces,LowerRange,0,\"lnt_two\"\r\n",
      L"J.ndi", L"top", 0x8 },
};

#define INF_ID "{0B7C1E9A-52D4-4F6E-8A13-C95E20D7F481}"
#define MODELS(Section, Id) "%P%=M," NATIVE "\r\n[M." NATIVE "]\r\n%D%=" Section "," Id "\r\n"
#define NDI_ID(Section, Characteristics, Marker) \
    "[" Section "]\r\nCharacteristics=" Characteristics "\r\nAddReg=" Section ".Reg\r\n" \
    "NetCfgInstanceId=\"" INF_ID "\"\r\n" NDI_REG(Section, Marker)
#define OLDER "06/21/2020,1.0.0.0"
#define NEWER "12/30/2026,2.0.0.0"

/* The INFs are copied in this order and offer the same component */
typedef struct _SELECTION
{
    PCWSTR Id;
    ULONG Selected;
    PACKAGE Packages[2];
} SELECTION;

static const SELECTION Selections[] =
{
    { L"lnt_k", 0,
      { { L"lnt_k1", MODELS("K1.ndi", "lnt_k") NDI_ID("K1.ndi", "0x20", "first"), L"K1.ndi", L"first", 0x20, TRUE },
        { L"lnt_k2", MODELS("K2.ndi", "lnt_k") NDI("K2.ndi", "0x8", "second"), L"K2.ndi", L"second", 0x8 } } },
    { L"lnt_l", 0,
      { { L"lnt_l1", MODELS("L1.ndi", "lnt_l") NDI_ID("L1.ndi", "0x8", "first"), L"L1.ndi", L"first", 0x8 } } },
    { L"lnt_m", 0,
      { { L"lnt_m1", MODELS("M1.ndi", "lnt_m") NDI_ID("M1.ndi", "0x20", "first"), L"M1.ndi", L"first", 0x20 } } },
    { L"lnt_o", 1,
      { { L"lnt_o1", MODELS("O1.ndi", "lnt_o") NDI("O1.ndi", "0x8", "first"), L"O1.ndi", L"first", 0x8, FALSE, OLDER },
        { L"lnt_o2", MODELS("O2.ndi", "lnt_o") NDI("O2.ndi", "0x20", "second"), L"O2.ndi", L"second", 0x20, FALSE, NEWER } } },
    { L"lnt_p", 0,
      { { L"lnt_p1", MODELS("P1.ndi", "lnt_p") NDI("P1.ndi", "0x8", "first"), L"P1.ndi", L"first", 0x8, FALSE, NEWER },
        { L"lnt_p2", MODELS("P2.ndi", "lnt_p") NDI("P2.ndi", "0x20", "second"), L"P2.ndi", L"second", 0x20, FALSE, OLDER } } },
    { L"lnt_q", 0,
      { { L"lnt_q1", MODELS("Q1.ndi", "lnt_q") NDI("Q1.ndi", "0x8", "first"), L"Q1.ndi", L"first", 0x8 },
        { L"lnt_q2", MODELS("Q2.ndi", "lnt_q") NDI("Q2.ndi", "0x20", "second"), L"Q2.ndi", L"second", 0x20 } } },
    { L"lnt_s", 0,
      { { L"lnt_s1", MODELS("S1.ndi", "lnt_s") NDI_ID("S1.ndi", "0x28", "first"), L"S1.ndi", L"first", 0x28 } } },
    { L"lnt_t", 0,
      { { L"lnt_t1", MODELS("T1.ndi", "lnt_t") NDI_ID("T1.ndi", "0x0", "first"), L"T1.ndi", L"first", 0 } } },
    { L"lnt_u", 0,
      { { L"lnt_u1", MODELS("U1.ndi", "lnt_u") NDI_ID("U1.ndi", "0xA0", "first"), L"U1.ndi", L"first", 0xA0 } } },
};

static INetCfg *NetCfg;
static INetCfgClassSetup *Setup;

static BOOL WritePackage(PCWSTR Directory, const PACKAGE *Package)
{
    char Text[4096];
    WCHAR Path[MAX_PATH];
    DWORD Written;
    HANDLE File;
    BOOL Ret;

    _snprintf(Text, sizeof(Text),
              "[Version]\r\nSignature=\"$Windows NT$\"\r\nClass=NetService\r\n"
              "%sProvider=%%P%%\r\nCatalogFile=lnt.cat\r\n"
              "DriverVer=%s\r\n[Manufacturer]\r\n%s[Strings]\r\nP=\"LiberNT test\"\r\nD=\"LiberNT %ls\"\r\n",
              Package->NoClassGuid ? "" : "ClassGUID={4D36E974-E325-11CE-BFC1-08002BE10318}\r\n",
              Package->DriverVer ? Package->DriverVer : "12/31/2026,1.0.0.0", Package->Body, Package->Id);
    _snwprintf(Path, ARRAYSIZE(Path), L"%s\\%s", Directory, Package->Id);
    CreateDirectoryW(Path, NULL);
    _snwprintf(Path, ARRAYSIZE(Path), L"%s\\%s\\%s.inf", Directory, Package->Id, Package->Id);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Ret = WriteFile(File, Text, strlen(Text), &Written, NULL);
    CloseHandle(File);
    return Ret;
}

static BOOL OpenInstance(PCWSTR Id, PWSTR Name, DWORD Count, PHKEY Key)
{
    WCHAR Value[100];
    DWORD Index, Length, Size;
    BOOL Found = FALSE;
    HKEY Class;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, CLASS_KEY, 0, KEY_READ, &Class))
        return FALSE;
    for (Index = 0; !Found; Index++)
    {
        Length = Count;
        if (RegEnumKeyExW(Class, Index, Name, &Length, NULL, NULL, NULL, NULL))
            break;
        if (RegOpenKeyExW(Class, Name, 0, KEY_READ, Key))
            continue;
        Size = sizeof(Value);
        Found = !RegGetValueW(*Key, NULL, L"ComponentId", RRF_RT_REG_SZ, NULL, Value, &Size) && !_wcsicmp(Value, Id);
        if (!Found)
            RegCloseKey(*Key);
    }
    RegCloseKey(Class);
    return Found;
}

static BOOL ServiceExists(void)
{
    SC_HANDLE Manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    SC_HANDLE Service = OpenServiceW(Manager, FILTER_SERVICE, SERVICE_QUERY_CONFIG);
    BOOL Exists = Service != NULL;

    if (Service)
        CloseServiceHandle(Service);
    CloseServiceHandle(Manager);
    return Exists;
}

static void CheckValue(HKEY Key, PCWSTR SubKey, PCWSTR Name, PCWSTR Expected)
{
    WCHAR Value[200] = L"";
    DWORD Size = sizeof(Value);

    ok_long(RegGetValueW(Key, SubKey, Name, RRF_RT_REG_SZ, NULL, Value, &Size), ERROR_SUCCESS);
    ok(!wcscmp(Value, Expected), "%ls: got %ls, expected %ls\n", Name, Value, Expected);
}

static void TestPackage(const PACKAGE *Package)
{
    OBO_TOKEN Token = { OBO_USER };
    INetCfgComponent *Component = (INetCfgComponent *)0xdeadbeef, *Found = NULL;
    WCHAR Name[100];
    DWORD Value;
    BOOL Installed;
    HKEY Key;

    ok_hex(INetCfgClassSetup_Install(Setup, Package->Id, &Token, 0, 0, NULL, NULL, &Component),
           Package->Section ? S_OK : SPAPI_E_NO_DRIVER_SELECTED);
    ok(!Component == !Package->Section, "Got component %p\n", Component);
    ok_hex(INetCfg_Apply(NetCfg), S_OK);
    ok_hex(INetCfg_FindComponent(NetCfg, Package->Id, &Found), Package->Section ? S_OK : S_FALSE);
    ok(!Found == !Package->Section, "Found component %p\n", Found);

    Installed = OpenInstance(Package->Id, Name, ARRAYSIZE(Name), &Key);
    ok(Installed == !!Package->Section, "Installed %d\n", Installed);
    if (Installed)
    {
        CheckValue(Key, NULL, L"InfSection", Package->Section ? Package->Section : L"");
        CheckValue(Key, L"Ndi", L"Marker", Package->Marker ? Package->Marker : L"");
        if (Package->Characteristics == 0x40000)
        {
            ok(!_wcsicmp(Name, FILTER_ID), "Got instance %ls\n", Name);
            ok(ServiceExists(), "The service is missing\n");
        }
        RegCloseKey(Key);
    }

    if (Found)
    {
        ok_hex(INetCfgComponent_GetCharacteristics(Found, &Value), S_OK);
        ok_hex(Value, Package->Characteristics);
        ok_hex(INetCfgClassSetup_DeInstall(Setup, Found, &Token, NULL), S_OK);
        ok_hex(INetCfg_Apply(NetCfg), S_OK);
        INetCfgComponent_Release(Found);
        Found = NULL;
        ok_hex(INetCfg_FindComponent(NetCfg, Package->Id, &Found), S_FALSE);
        Installed = OpenInstance(Package->Id, Name, ARRAYSIZE(Name), &Key);
        ok(!Installed, "The component key is still there\n");
        if (Installed)
            RegCloseKey(Key);
        if (Package->Characteristics == 0x40000)
            ok(!ServiceExists(), "The service is still there\n");
    }
    if (Component && Component != (INetCfgComponent *)0xdeadbeef)
        INetCfgComponent_Release(Component);
}

static BOOL HasId(INetCfgComponent *Component, PCWSTR Expected)
{
    PWSTR Id = NULL;
    BOOL Same;

    if (!Component || INetCfgComponent_GetId(Component, &Id) != S_OK)
        return FALSE;
    Same = !_wcsicmp(Id, Expected);
    CoTaskMemFree(Id);
    return Same;
}

static BOOL IsAdapter(INetCfgComponent *Component)
{
    GUID Class;

    return Component && INetCfgComponent_GetClassGuid(Component, &Class) == S_OK && IsEqualGUID(&Class, &GUID_DEVCLASS_NET);
}

static BOOL Supports(INetCfgComponent *Component, DWORD Flags, PCWSTR Name)
{
    INetCfgComponentBindings *Bindings;
    HRESULT hr;

    if (INetCfgComponent_QueryInterface(Component, &IID_INetCfgComponentBindings, (void **)&Bindings) != S_OK)
        return FALSE;
    hr = INetCfgComponentBindings_SupportsBindingInterface(Bindings, Flags, Name);
    INetCfgComponentBindings_Release(Bindings);
    return hr == S_OK;
}

static ULONG CountAdapters(DWORD Flags, PCWSTR Name)
{
    IEnumNetCfgComponent *Enum = NULL;
    INetCfgComponent *Component;
    ULONG Count = 0;

    ok_hex(INetCfg_EnumComponents(NetCfg, &GUID_DEVCLASS_NET, &Enum), S_OK);
    while (Enum && IEnumNetCfgComponent_Next(Enum, 1, &Component, NULL) == S_OK)
    {
        Count += Supports(Component, Flags, Name);
        INetCfgComponent_Release(Component);
    }
    if (Enum)
        IEnumNetCfgComponent_Release(Enum);
    return Count;
}

/* Every path has to run through the given components and end at an adapter */
static void CheckPath(INetCfgBindingPath *Path, PCWSTR const *Ids, PCWSTR const *Names, ULONG Count)
{
    IEnumNetCfgBindingInterface *Enum = NULL;
    INetCfgBindingInterface *Interface;
    INetCfgComponent *Upper, *Lower;
    PWSTR Token = NULL, Name;
    WCHAR Prefix[100] = L"";
    ULONG Depth = 0, Fetched, i;

    for (i = 0; i < Count; i++)
    {
        wcscat(Prefix, Ids[i]);
        wcscat(Prefix, L"->");
    }
    ok_hex(INetCfgBindingPath_IsEnabled(Path), S_OK);
    ok_hex(INetCfgBindingPath_GetDepth(Path, &Depth), S_OK);
    ok_int(Depth, Count + 1);
    ok_hex(INetCfgBindingPath_GetPathToken(Path, &Token), S_OK);
    ok(Token && !_wcsnicmp(Token, Prefix, wcslen(Prefix)) && Token[wcslen(Prefix)], "Got token %ls\n", Token);
    CoTaskMemFree(Token);
    Upper = NULL;
    ok_hex(INetCfgBindingPath_GetOwner(Path, &Upper), S_OK);
    ok(HasId(Upper, Ids[0]), "Wrong owner\n");
    if (Upper)
        INetCfgComponent_Release(Upper);

    ok_hex(INetCfgBindingPath_EnumBindingInterfaces(Path, &Enum), S_OK);
    for (i = 0; Enum && i < Count; i++)
    {
        Interface = NULL;
        Fetched = 77;
        ok_hex(IEnumNetCfgBindingInterface_Next(Enum, 1, &Interface, &Fetched), S_OK);
        ok_int(Fetched, 1);
        if (!Interface)
            break;
        Name = NULL;
        Upper = Lower = NULL;
        ok_hex(INetCfgBindingInterface_GetName(Interface, &Name), S_OK);
        ok(Name && !_wcsicmp(Name, Names[i]), "Got interface %ls, expected %ls\n", Name, Names[i]);
        CoTaskMemFree(Name);
        ok_hex(INetCfgBindingInterface_GetUpperComponent(Interface, &Upper), S_OK);
        ok(HasId(Upper, Ids[i]), "Wrong upper component\n");
        ok_hex(INetCfgBindingInterface_GetLowerComponent(Interface, &Lower), S_OK);
        ok(i + 1 < Count ? HasId(Lower, Ids[i + 1]) : IsAdapter(Lower), "Wrong lower component\n");
        if (Upper)
            INetCfgComponent_Release(Upper);
        if (Lower)
            INetCfgComponent_Release(Lower);
        INetCfgBindingInterface_Release(Interface);
    }
    if (Enum)
    {
        Interface = (INetCfgBindingInterface *)0xdeadbeef;
        Fetched = 77;
        ok_hex(IEnumNetCfgBindingInterface_Next(Enum, 1, &Interface, &Fetched), S_FALSE);
        ok_int(Fetched, 0);
        ok(Interface == NULL, "Got interface %p\n", Interface);
        IEnumNetCfgBindingInterface_Release(Enum);
    }
}

static void CheckPaths(PCWSTR Id, DWORD Flags, ULONG Adapters, PCWSTR const *Ids, PCWSTR const *Names, ULONG Count, ULONG Shared)
{
    IEnumNetCfgBindingPath *Enum = NULL;
    INetCfgComponentBindings *Bindings = NULL;
    INetCfgBindingPath *Path, *First = NULL;
    INetCfgComponent *Component = NULL;
    ULONG Depth, Fetched, Paths = 0;
    HRESULT hr;

    winetest_push_context("%ls %lu", Id, Flags);
    ok_hex(INetCfg_FindComponent(NetCfg, Id, &Component), S_OK);
    if (!Component)
    {
        winetest_pop_context();
        return;
    }
    ok_hex(INetCfgComponent_QueryInterface(Component, &IID_INetCfgComponentBindings, (void **)&Bindings), S_OK);

    Enum = (IEnumNetCfgBindingPath *)0xdeadbeef;
    ok_hex(INetCfgComponentBindings_EnumBindingPaths(Bindings, 0, &Enum), E_INVALIDARG);
    ok_ptr(Enum, (IEnumNetCfgBindingPath *)0xdeadbeef);
    Enum = (IEnumNetCfgBindingPath *)0xdeadbeef;
    ok_hex(INetCfgComponentBindings_EnumBindingPaths(Bindings, EBP_ABOVE | EBP_BELOW, &Enum), E_INVALIDARG);
    ok_ptr(Enum, (IEnumNetCfgBindingPath *)0xdeadbeef);

    Enum = NULL;
    ok_hex(INetCfgComponentBindings_EnumBindingPaths(Bindings, Flags, &Enum), S_OK);
    while (Enum)
    {
        Path = (INetCfgBindingPath *)0xdeadbeef;
        Fetched = 77;
        hr = IEnumNetCfgBindingPath_Next(Enum, 1, &Path, &Fetched);
        ok_int(Fetched, hr == S_OK);
        if (hr != S_OK)
        {
            ok_hex(hr, S_FALSE);
            ok(Path == NULL, "Got path %p\n", Path);
            break;
        }
        /* The paths of the components in the middle come in any order */
        Depth = 0;
        INetCfgBindingPath_GetDepth(Path, &Depth);
        ok(Depth == Count + 1 || (Shared && Depth == Count), "Got depth %lu\n", Depth);
        if (Depth == Count)
            CheckPath(Path, Ids + 1, Names + 1, Count - 1);
        else
            CheckPath(Path, Ids, Names, Count);
        ok_hex(INetCfgBindingPath_IsSamePathAs(Path, First ? First : Path), First ? S_FALSE : S_OK);
        Paths++;
        if (First)
            INetCfgBindingPath_Release(Path);
        else
            First = Path;
    }
    ok_int(Paths, Adapters * (Shared + 1));
    if (Enum)
    {
        ok_hex(IEnumNetCfgBindingPath_Reset(Enum), S_OK);
        Path = NULL;
        ok_hex(IEnumNetCfgBindingPath_Next(Enum, 1, &Path, NULL), S_OK);
        if (Path && First)
            ok_hex(INetCfgBindingPath_IsSamePathAs(Path, First), S_OK);
        if (Path)
            INetCfgBindingPath_Release(Path);
        ok_hex(IEnumNetCfgBindingPath_Skip(Enum, Paths - 1), S_OK);
        ok_hex(IEnumNetCfgBindingPath_Skip(Enum, 1), S_FALSE);
        IEnumNetCfgBindingPath_Release(Enum);
    }
    if (First)
        INetCfgBindingPath_Release(First);
    INetCfgComponentBindings_Release(Bindings);
    INetCfgComponent_Release(Component);
    winetest_pop_context();
}

static void TestBindings(void)
{
    static const PCWSTR Installed[] = { L"lnt_h", L"lnt_i", L"lnt_j" };
    static const PCWSTR FilterIds[] = { L"lnt_h" }, FilterNames[] = { L"ndis5" };
    static const PCWSTR StackIds[] = { L"lnt_j", L"lnt_i" }, StackNames[] = { L"lnt_two", L"ndis5" };
    OBO_TOKEN Token = { OBO_USER };
    INetCfgComponent *Component;
    ULONG Ethernet, Ndis5, i;

    for (i = 0; i < ARRAYSIZE(Installed); i++)
    {
        Component = NULL;
        ok_hex(INetCfgClassSetup_Install(Setup, Installed[i], &Token, 0, 0, NULL, NULL, &Component), S_OK);
        if (Component)
            INetCfgComponent_Release(Component);
    }
    ok_hex(INetCfg_Apply(NetCfg), S_OK);

    Component = NULL;
    ok_hex(INetCfg_FindComponent(NetCfg, L"lnt_i", &Component), S_OK);
    if (Component)
    {
        for (i = 0; i < 2; i++)
        {
            ok(Supports(Component, NCF_LOWER, L"lnt_three"), "%lu: lnt_three is missing\n", i);
            ok(Supports(Component, NCF_LOWER, L"ndis5"), "%lu: ndis5 is missing\n", i);
            ok(!Supports(Component, NCF_LOWER, L"NDIS5"), "%lu: the case is ignored\n", i);
            ok(Supports(Component, NCF_UPPER, L"lnt_one"), "%lu: lnt_one is missing\n", i);
            ok(Supports(Component, NCF_UPPER, L"lnt_two"), "%lu: lnt_two is missing\n", i);
            ok(!Supports(Component, NCF_UPPER, L"ndis5"), "%lu: ndis5 is an upper interface\n", i);
            ok(!Supports(Component, NCF_LOWER, L"ndis"), "%lu: a part of a name matches\n", i);
        }
        INetCfgComponent_Release(Component);
    }

    Ethernet = CountAdapters(NCF_LOWER, L"ethernet");
    Ndis5 = CountAdapters(NCF_UPPER, L"ndis5");
    ok(Ethernet > 0 && Ndis5 > 0, "No network adapter to bind to\n");
    if (Ethernet > 0 && Ndis5 > 0)
    {
        CheckPaths(L"lnt_h", EBP_BELOW, Ethernet, FilterIds, FilterNames, 1, 0);
        CheckPaths(L"lnt_h", EBP_ABOVE, Ethernet, FilterIds, FilterNames, 1, 0);
        CheckPaths(L"lnt_i", EBP_BELOW, Ndis5, StackIds + 1, StackNames + 1, 1, 0);
        CheckPaths(L"lnt_i", EBP_ABOVE, Ndis5, StackIds, StackNames, 2, 1);
        CheckPaths(L"lnt_j", EBP_BELOW, Ndis5, StackIds, StackNames, 2, 0);
    }

    for (i = ARRAYSIZE(Installed); i-- > 0;)
    {
        Component = NULL;
        ok_hex(INetCfg_FindComponent(NetCfg, Installed[i], &Component), S_OK);
        if (!Component)
            continue;
        ok_hex(INetCfgClassSetup_DeInstall(Setup, Component, &Token, NULL), S_OK);
        INetCfgComponent_Release(Component);
    }
    ok_hex(INetCfg_Apply(NetCfg), S_OK);
}

static void InstallSelection(const SELECTION *Selection)
{
    const PACKAGE *Package = &Selection->Packages[Selection->Selected];
    INetCfgComponent *Component = NULL;
    OBO_TOKEN Token = { OBO_USER };
    DWORD Characteristics = ~0u, Size = sizeof(Characteristics);
    WCHAR Name[100] = L"", Section[100] = L"";
    HKEY Key;

    ok_hex(INetCfgClassSetup_Install(Setup, Selection->Id, &Token, 0, 0, NULL, NULL, &Component), S_OK);
    ok_hex(INetCfg_Apply(NetCfg), S_OK);
    if (OpenInstance(Selection->Id, Name, ARRAYSIZE(Name), &Key))
    {
        RegQueryValueExW(Key, L"Characteristics", NULL, NULL, (PBYTE)&Characteristics, &Size);
        Size = sizeof(Section);
        RegGetValueW(Key, NULL, L"InfSection", RRF_RT_REG_SZ, NULL, Section, &Size);
        trace("Instance %ls, Characteristics 0x%lx, section %ls\n", Name, Characteristics, Section);
        ok(_wcsicmp(Name, L"" INF_ID), "The instance has the GUID of the INF\n");
        ok_hex(Characteristics, Package->Characteristics);
        CheckValue(Key, NULL, L"InfSection", Package->Section);
        CheckValue(Key, L"Ndi", L"Marker", Package->Marker);
        RegCloseKey(Key);
    }
    else
    {
        ok(FALSE, "Not installed\n");
    }
    if (Component)
    {
        ok_hex(INetCfgClassSetup_DeInstall(Setup, Component, &Token, NULL), S_OK);
        ok_hex(INetCfg_Apply(NetCfg), S_OK);
        INetCfgComponent_Release(Component);
    }
}

static void TestSelection(PCWSTR Directory, const SELECTION *Selection)
{
    WCHAR Path[MAX_PATH], Copied[2][MAX_PATH], *FileName[2] = { NULL };
    BOOL Plain[2] = { FALSE };
    ULONG i;

    for (i = 0; i < 2 && Selection->Packages[i].Id; i++)
    {
        _snwprintf(Path, ARRAYSIZE(Path), L"%s\\%s\\%s.inf", Directory, Selection->Packages[i].Id, Selection->Packages[i].Id);
        if (SetupCopyOEMInfW(Path, NULL, SPOST_PATH, 0, Copied[i], MAX_PATH, NULL, &FileName[i]))
        {
            trace("%ls is %ls\n", Selection->Packages[i].Id, FileName[i]);
            continue;
        }
        trace("SetupCopyOEMInfW refused %ls with 0x%08lx, copying the file\n", Selection->Packages[i].Id, GetLastError());
        FileName[i] = NULL;
        GetWindowsDirectoryW(Copied[i], MAX_PATH);
        wcscat(Copied[i], L"\\inf\\");
        wcscat(Copied[i], Selection->Packages[i].Id);
        wcscat(Copied[i], L".inf");
        Plain[i] = CopyFileW(Path, Copied[i], FALSE);
        ok(Plain[i], "CopyFileW failed with %lu\n", GetLastError());
    }

    InstallSelection(Selection);

    for (i = 0; i < 2; i++)
    {
        if (FileName[i])
            SetupUninstallOEMInfW(FileName[i], SUOI_FORCEDELETE, NULL);
        else if (Plain[i])
            DeleteFileW(Copied[i]);
    }
}

static void TestInboxInfs(void)
{
    static const struct
    {
        PCWSTR File, Id;
    } Infs[] = { { L"nettcpip.inf", L"MS_TCPIP" }, { L"ndisuio.inf", L"MS_NDISUIO" } };
    static const WORD Architectures[] =
    {
        PROCESSOR_ARCHITECTURE_INTEL, PROCESSOR_ARCHITECTURE_AMD64, PROCESSOR_ARCHITECTURE_ARM,
        PROCESSOR_ARCHITECTURE_ARM64, PROCESSOR_ARCHITECTURE_RISCV64, PROCESSOR_ARCHITECTURE_PPC
    };
    SP_ALTPLATFORM_INFO Platform = { sizeof(Platform), VER_PLATFORM_WIN32_NT, 10, 0 };
    INFCONTEXT Manufacturer, Model;
    WCHAR Section[LINE_LEN], Id[LINE_LEN];
    ULONG i, j;
    HINF Inf;

    if (!is_reactos())
    {
        skip("The INFs of Windows are for one architecture\n");
        return;
    }
    for (i = 0; i < ARRAYSIZE(Infs); i++)
    {
        Inf = SetupOpenInfFileW(Infs[i].File, NULL, INF_STYLE_WIN4, NULL);
        ok(Inf != INVALID_HANDLE_VALUE, "%ls does not open, error 0x%08lx\n", Infs[i].File, GetLastError());
        if (Inf == INVALID_HANDLE_VALUE)
            continue;
        ok(SetupFindFirstLineW(Inf, L"Manufacturer", NULL, &Manufacturer), "%ls has no manufacturer\n", Infs[i].File);
        for (j = 0; j < ARRAYSIZE(Architectures); j++)
        {
            Platform.ProcessorArchitecture = Architectures[j];
            Id[0] = UNICODE_NULL;
            if (SetupDiGetActualModelsSectionW(&Manufacturer, &Platform, Section, ARRAYSIZE(Section), NULL, NULL) &&
                SetupFindFirstLineW(Inf, Section, NULL, &Model))
                SetupGetStringFieldW(&Model, 2, Id, ARRAYSIZE(Id), NULL);
            ok(!wcscmp(Id, Infs[i].Id), "%ls, architecture %u: got '%ls'\n", Infs[i].File, Architectures[j], Id);
        }
        SetupCloseInfFile(Inf);
    }
}

static void RunPackages(PCWSTR Directory)
{
    WCHAR Path[MAX_PATH], Copied[ARRAYSIZE(Packages)][MAX_PATH], *FileName[ARRAYSIZE(Packages)] = { NULL };
    OBO_TOKEN Token = { OBO_USER };
    INetCfgComponent *Component = (INetCfgComponent *)0xdeadbeef;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Packages); i++)
    {
        _snwprintf(Path, ARRAYSIZE(Path), L"%s\\%s\\%s.inf", Directory, Packages[i].Id, Packages[i].Id);
        if (!SetupCopyOEMInfW(Path, NULL, SPOST_PATH, 0, Copied[i], MAX_PATH, NULL, &FileName[i]))
        {
            FileName[i] = NULL;
            skip("%ls was not copied: %08lx\n", Path, GetLastError());
        }
    }

    ok_hex(INetCfgClassSetup_Install(Setup, L"lnt_none", &Token, 0, 0, NULL, NULL, &Component), SPAPI_E_NO_DRIVER_SELECTED);
    ok(Component == NULL, "Got component %p\n", Component);

    TestBindings();
    for (i = 0; i < ARRAYSIZE(Selections); i++)
    {
        winetest_push_context("%ls", Selections[i].Id);
        TestSelection(Directory, &Selections[i]);
        winetest_pop_context();
    }
    TestInboxInfs();

    for (i = 0; i < ARRAYSIZE(Packages); i++)
    {
        if (!FileName[i])
            continue;
        winetest_push_context("%ls", Packages[i].Id);
        TestPackage(&Packages[i]);
        winetest_pop_context();
        SetupUninstallOEMInfW(FileName[i], SUOI_FORCEDELETE, NULL);
    }
}

START_TEST(InstallComponent)
{
    WCHAR Directory[MAX_PATH], Path[MAX_PATH];
    INetCfgLock *Lock = NULL;
    PWSTR Holder = NULL;
    HRESULT hr;
    char **Argv;
    int Argc;
    ULONG i;

    Argc = winetest_get_mainargs(&Argv);
    if (Argc > 2)
    {
        MultiByteToWideChar(CP_ACP, 0, Argv[2], -1, Directory, ARRAYSIZE(Directory));
    }
    else
    {
        GetTempPathW(ARRAYSIZE(Path), Path);
        _snwprintf(Directory, ARRAYSIZE(Directory), L"%slntnetcfg", Path);
        CreateDirectoryW(Directory, NULL);
    }
    if (Argc != 3)
    {
        for (i = 0; i < ARRAYSIZE(Packages); i++)
            ok(WritePackage(Directory, &Packages[i]), "No INF for %ls\n", Packages[i].Id);
        for (i = 0; i < 2 * ARRAYSIZE(Selections); i++)
        {
            const PACKAGE *Package = &Selections[i / 2].Packages[i % 2];
            ok(!Package->Id || WritePackage(Directory, Package), "No INF for %ls\n", Package->Id);
        }
        if (Argc > 3)
            return;
    }

    ok_hex(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED), S_OK);
    hr = CoCreateInstance(&CLSID_CNetCfg, NULL, CLSCTX_INPROC_SERVER, &IID_INetCfg, (void **)&NetCfg);
    ok_hex(hr, S_OK);
    if (hr == S_OK)
        hr = INetCfg_QueryInterface(NetCfg, &IID_INetCfgLock, (void **)&Lock);
    if (hr == S_OK)
        hr = INetCfgLock_AcquireWriteLock(Lock, 5000, L"netcfgx_apitest", &Holder);
    if (hr != S_OK)
    {
        skip("No write lock: %08lx, an administrator is needed\n", hr);
    }
    else
    {
        ok_hex(INetCfg_Initialize(NetCfg, NULL), S_OK);
        ok_hex(INetCfg_QueryNetCfgClass(NetCfg, &GUID_DEVCLASS_NETSERVICE, &IID_INetCfgClassSetup, (void **)&Setup), S_OK);
        if (Setup)
        {
            RunPackages(Directory);
            INetCfgClassSetup_Release(Setup);
        }
        ok_hex(INetCfg_Uninitialize(NetCfg), S_OK);
        INetCfgLock_ReleaseWriteLock(Lock);
    }
    if (Lock)
        INetCfgLock_Release(Lock);
    if (NetCfg)
        INetCfg_Release(NetCfg);
    CoUninitialize();

    if (Argc < 3)
    {
        for (i = 0; i < ARRAYSIZE(Packages); i++)
        {
            _snwprintf(Path, ARRAYSIZE(Path), L"%s\\%s\\%s.inf", Directory, Packages[i].Id, Packages[i].Id);
            DeleteFileW(Path);
            *wcsrchr(Path, L'\\') = UNICODE_NULL;
            RemoveDirectoryW(Path);
        }
        for (i = 0; i < 2 * ARRAYSIZE(Selections); i++)
        {
            const PACKAGE *Package = &Selections[i / 2].Packages[i % 2];
            if (!Package->Id)
                continue;
            _snwprintf(Path, ARRAYSIZE(Path), L"%s\\%s\\%s.inf", Directory, Package->Id, Package->Id);
            DeleteFileW(Path);
            *wcsrchr(Path, L'\\') = UNICODE_NULL;
            RemoveDirectoryW(Path);
        }
        RemoveDirectoryW(Directory);
    }
}
