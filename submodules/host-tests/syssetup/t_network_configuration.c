/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The network configuration: its lock, its components, and nothing left behind when it goes away
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "networkworld.h"

#define TCPIP L"{00000000-0000-0000-0000-00000000000A}"
#define NETBT L"{00000000-0000-0000-0000-00000000000B}"
#define SERVER L"{00000000-0000-0000-0000-00000000000C}"
#define WORKSTATION L"{00000000-0000-0000-0000-00000000000D}"
#define THIRD L"{00000000-0000-0000-0000-00000000000E}"
#define CARD L"{00000000-0000-0000-0000-000000000001}"
#define SECOND_CARD L"{00000000-0000-0000-0000-000000000002}"

DEFINE_GUID(IID_Nothing, 0x99999999, 0x9999, 0x9999, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99);

static const GUID NoClass;
static INetCfg *Configuration;
static INetCfgLock *Lock;

/* The notify object keeps the component and the configuration, as its contract says */
static struct
{
    INetCfgComponentControl Control;
    INetCfgComponentPropertyUi PropertyUi;
    LONG References;
    ULONG Created, Initialized, Applied, PnpApplied, Cancelled, PagesApplied, PagesCancelled, Contexts, Queries;
    HRESULT InitializeResult, ApplyResult, QueryResult, MergeResult;
    BOOL NoPropertyUi;
    UINT Pages;
    IUnknown *Context;
    INetCfgComponent *Component;
    INetCfg *Configuration;
} Notify;

static struct
{
    ULONG Shown;
    INT_PTR Result;
} Sheet;

static HRESULT STDMETHODCALLTYPE
Notify_QueryInterface(INetCfgComponentControl *Interface, REFIID Id, PVOID *Object)
{
    *Object = NULL;
    if (IsEqualIID(Id, &IID_INetCfgComponentPropertyUi) && !Notify.NoPropertyUi)
        *Object = &Notify.PropertyUi;
    else if (IsEqualIID(Id, &IID_IUnknown) || IsEqualIID(Id, &IID_INetCfgComponentControl))
        *Object = &Notify.Control;
    if (*Object == NULL)
        return E_NOINTERFACE;
    Notify.References++;
    return S_OK;
}

static ULONG STDMETHODCALLTYPE Notify_AddRef(INetCfgComponentControl *Interface) { return (ULONG)++Notify.References; }

static ULONG STDMETHODCALLTYPE
Notify_Release(INetCfgComponentControl *Interface)
{
    HOST_CHECK(Notify.References > 0);
    if (--Notify.References == 0 && Notify.Component != NULL)
    {
        INetCfgComponent_Release(Notify.Component);
        INetCfg_Release(Notify.Configuration);
        Notify.Component = NULL;
    }
    return (ULONG)Notify.References;
}

static HRESULT STDMETHODCALLTYPE
Notify_Initialize(INetCfgComponentControl *Interface, INetCfgComponent *Component, INetCfg *Owner, BOOL Installing)
{
    Notify.Initialized++;
    HOST_CHECK(!Installing && Component != NULL && Owner != NULL);
    if (FAILED(Notify.InitializeResult))
        return Notify.InitializeResult;
    Notify.Component = Component;
    Notify.Configuration = Owner;
    INetCfgComponent_AddRef(Component);
    INetCfg_AddRef(Owner);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE Notify_ApplyRegistryChanges(INetCfgComponentControl *Interface) { Notify.Applied++; return Notify.ApplyResult; }
static HRESULT STDMETHODCALLTYPE Notify_ApplyPnpChanges(INetCfgComponentControl *Interface, INetCfgPnpReconfigCallback *Callback)
{
    HOST_CHECK(Callback != NULL);
    Notify.PnpApplied++;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE Notify_CancelChanges(INetCfgComponentControl *Interface) { Notify.Cancelled++; return S_OK; }

static HRESULT STDMETHODCALLTYPE Ui_QueryInterface(INetCfgComponentPropertyUi *Interface, REFIID Id, PVOID *Object) { return Notify_QueryInterface(NULL, Id, Object); }
static ULONG STDMETHODCALLTYPE Ui_AddRef(INetCfgComponentPropertyUi *Interface) { return Notify_AddRef(NULL); }
static ULONG STDMETHODCALLTYPE Ui_Release(INetCfgComponentPropertyUi *Interface) { return Notify_Release(NULL); }
static HRESULT STDMETHODCALLTYPE Ui_QueryPropertyUi(INetCfgComponentPropertyUi *Interface, IUnknown *Context) { Notify.Queries++; return Notify.QueryResult; }
static HRESULT STDMETHODCALLTYPE Ui_SetContext(INetCfgComponentPropertyUi *Interface, IUnknown *Context) { Notify.Contexts++; Notify.Context = Context; return S_OK; }
static HRESULT STDMETHODCALLTYPE
Ui_MergePropPages(INetCfgComponentPropertyUi *Interface, DWORD *DefaultPages, BYTE **Pages, UINT *Count, HWND Parent, LPCWSTR *Start)
{
    HOST_CHECK(Parent == WINDOW && DefaultPages != NULL);
    if (Notify.MergeResult != S_OK)
        return Notify.MergeResult;
    *Pages = CoTaskMemAlloc(2 * sizeof(HPROPSHEETPAGE));
    ((HPROPSHEETPAGE *)*Pages)[0] = PAGE;
    *Count = Notify.Pages;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE Ui_ValidateProperties(INetCfgComponentPropertyUi *Interface, HWND Window) { return S_OK; }
static HRESULT STDMETHODCALLTYPE Ui_ApplyProperties(INetCfgComponentPropertyUi *Interface) { Notify.PagesApplied++; return S_OK; }
static HRESULT STDMETHODCALLTYPE Ui_CancelProperties(INetCfgComponentPropertyUi *Interface) { Notify.PagesCancelled++; return S_OK; }

static INetCfgComponentControlVtbl ControlFunctions =
{
    Notify_QueryInterface, Notify_AddRef, Notify_Release, Notify_Initialize, Notify_ApplyRegistryChanges,
    Notify_ApplyPnpChanges, Notify_CancelChanges
};
static INetCfgComponentPropertyUiVtbl PropertyUiFunctions =
{
    Ui_QueryInterface, Ui_AddRef, Ui_Release, Ui_QueryPropertyUi, Ui_SetContext, Ui_MergePropPages,
    Ui_ValidateProperties, Ui_ApplyProperties, Ui_CancelProperties
};

HRESULT WINAPI
CoCreateInstance(REFCLSID Class, LPUNKNOWN Outer, DWORD Context, REFIID Id, LPVOID *Object)
{
    CLSID Expected;

    CLSIDFromString(NOTIFY_CLASS, &Expected);
    HOST_CHECK(IsEqualGUID(Class, &Expected) && Notify.References == 0);
    Notify.Created++;
    Notify.Control.lpVtbl = &ControlFunctions;
    Notify.PropertyUi.lpVtbl = &PropertyUiFunctions;
    return Notify_QueryInterface(NULL, Id, Object);
}

BOOL WINAPI IsWindow(HWND Window) { return Window == WINDOW; }
HICON WINAPI LoadIconW(HINSTANCE Instance, LPCWSTR Name) { return NULL; }
LRESULT WINAPI SendMessageW(HWND Window, UINT Message, WPARAM First, LPARAM Second) { return 0; }

INT_PTR WINAPI
PropertySheetW(LPCPROPSHEETHEADERW Header)
{
    Sheet.Shown++;
    HOST_CHECK(Header->hwndParent == WINDOW && Header->nPages == Notify.Pages && Header->u3.phpage[0] == PAGE);
    HOST_CHECK(!wcscmp(Header->pszCaption, L"Test protocol"));
    HOST_CHECK((Header->dwFlags & (PSH_PROPTITLE | PSH_NOAPPLYNOW)) == (PSH_PROPTITLE | PSH_NOAPPLYNOW));
    return Sheet.Result;
}

/* This component and an INF file have nothing to do with it here */
HRESULT WINAPI INetCfgClass_Constructor(IUnknown *Outer, REFIID Id, LPVOID *Object, const GUID *Class, INetCfg *Owner) { return E_NOTIMPL; }

static VOID
Prepare(VOID)
{
    static const WCHAR TcpipLinks[] = L"\\Device\\" CARD L"\0\\Device\\Other\0";
    static const WCHAR NetbtLinks[] = L"\\Device\\lnttcp\0";

    AddText(TRANSPORT TCPIP, L"ComponentId", L"lnt_tcpip");
    AddText(TRANSPORT TCPIP, L"Description", L"Test protocol");
    AddNumber(TRANSPORT TCPIP, L"Characteristics", NCF_HAS_UI | NCF_NOT_USER_REMOVABLE);
    AddText(TRANSPORT TCPIP L"\\Ndi", L"HelpText", L"What it is for");
    AddText(TRANSPORT TCPIP L"\\Ndi", L"Service", L"LntTcp");
    AddText(TRANSPORT TCPIP L"\\Ndi", L"ClsID", NOTIFY_CLASS);
    AddText(TRANSPORT TCPIP L"\\Ndi\\Interfaces", L"UpperRange", L"tdi,winnet5");
    AddText(TRANSPORT TCPIP L"\\Ndi\\Interfaces", L"LowerRange", L"ndis5,ndis5_ip,flpp4");
    AddValue(SERVICES L"LntTcp\\Linkage", L"Bind", REG_MULTI_SZ, TcpipLinks, sizeof(TcpipLinks));
    AddText(TRANSPORT NETBT, L"ComponentId", L"lnt_netbt");
    AddText(TRANSPORT NETBT, L"Description", L"Names");
    AddNumber(TRANSPORT NETBT, L"Characteristics", NCF_HIDDEN);
    AddText(TRANSPORT NETBT L"\\Ndi", L"Service", L"LntBt");
    AddText(TRANSPORT NETBT L"\\Ndi\\Interfaces", L"UpperRange", L"netbios");
    AddText(TRANSPORT NETBT L"\\Ndi\\Interfaces", L"LowerRange", L"tdi");
    AddValue(SERVICES L"LntBt\\Linkage", L"Bind", REG_MULTI_SZ, NetbtLinks, sizeof(NetbtLinks));
    AddText(TRANSPORT THIRD, L"ComponentId", L"lnt_third");
    AddText(TRANSPORT THIRD, L"Description", L"Third protocol");
    AddKey(CONTROL L"Network\\{4D36E974-E325-11CE-BFC1-08002BE10318}");
    AddKey(CONTROL L"Network\\{4D36E975-E325-11CE-BFC1-08002BE10318}");
    AddKey(CONTROL L"Network\\{4D36E973-E325-11CE-BFC1-08002BE10318}");
    AddText(CLIENT WORKSTATION, L"ComponentId", L"lnt_client");
    AddText(CLIENT WORKSTATION, L"Description", L"Test client");
    AddText(SERVICE SERVER, L"ComponentId", L"lnt_server");
    AddText(SERVICE SERVER, L"Description", L"Test server");
    AddText(SERVICE SERVER L"\\Ndi", L"BindForm", L"LntServer");
    AddText(SERVICE SERVER L"\\Ndi\\Interfaces", L"LowerRange", L"ipx,netbios");
    AddText(CONTROL L"Class\\" DRIVER_CLASS L"0002", L"DeviceInstanceID", L"PCI\\VEN_1234\\1");
    AddText(CONTROL L"Class\\" DRIVER_CLASS L"0002", L"ComponentId", L"pci\\lnt_card");
    AddText(CONTROL L"Class\\" DRIVER_CLASS L"0002", L"NetCfgInstanceId", CARD);
    AddText(CONTROL L"Class\\" DRIVER_CLASS L"0002", L"DriverDesc", L"Driver of the card");
    AddNumber(CONTROL L"Class\\" DRIVER_CLASS L"0002", L"Characteristics", NCF_PHYSICAL | NCF_HAS_UI);
    AddText(CONTROL L"Class\\" DRIVER_CLASS L"0003", L"DeviceInstanceID", L"ROOT\\NET\\0000");
    AddText(CONTROL L"Class\\" DRIVER_CLASS L"0003", L"ComponentId", L"root\\lnt_second");
    AddText(CONTROL L"Class\\" DRIVER_CLASS L"0003", L"NetCfgInstanceId", SECOND_CARD);
    AddDevice(L"PCI\\VEN_1234\\1", DRIVER_CLASS L"0002", L"The card", L"");
    AddDevice(L"ROOT\\NET\\0000", DRIVER_CLASS L"0003", L"The second card", L"The second card #2");
    Notify.Pages = 1;
}

static VOID
Open(BOOL TakeLock)
{
    HOST_CHECK(INetCfg_Constructor(NULL, &IID_INetCfg, (PVOID *)&Configuration) == S_OK);
    HOST_CHECK(INetCfg_QueryInterface(Configuration, &IID_INetCfgLock, (PVOID *)&Lock) == S_OK);
    if (TakeLock)
        HOST_CHECK(INetCfgLock_AcquireWriteLock(Lock, 0, L"test", NULL) == S_OK);
    HOST_CHECK(INetCfg_Initialize(Configuration, NULL) == S_OK);
}

static VOID
Close(VOID)
{
    INetCfg_Uninitialize(Configuration);
    INetCfgLock_Release(Lock);
    HOST_CHECK(INetCfg_Release(Configuration) == 0);
    CheckNothingLeft();
    HOST_CHECK_MSG(Notify.References == 0, "%d references to the notify object", Notify.References);
}

static INetCfgComponent *
Find(PCWSTR Id)
{
    INetCfgComponent *Component = NULL;

    HOST_CHECK_MSG(INetCfg_FindComponent(Configuration, Id, &Component) == S_OK && Component != NULL, "%ls", (const wchar_t *)Id);
    if (Component == NULL)
        _exit(1);
    return Component;
}

static INetCfgComponentBindings *
FindBindings(PCWSTR Id)
{
    INetCfgComponent *Component = Find(Id);
    INetCfgComponentBindings *Bindings = NULL;

    HOST_CHECK(INetCfgComponent_QueryInterface(Component, &IID_INetCfgComponentBindings, (PVOID *)&Bindings) == S_OK);
    INetCfgComponent_Release(Component);
    return Bindings;
}

static VOID
CheckText(HRESULT Result, LPWSTR Text, PCWSTR Expected, int Line)
{
    HOST_CHECK_MSG(Result == S_OK && Text != NULL && !wcscmp(Text, Expected), "line %d: %x", Line, Result);
    if (Result == S_OK)
        CoTaskMemFree(Text);
}
#define CHECK_TEXT(Function, Component, Expected) \
    do { LPWSTR Text = NULL; HRESULT Result = Function(Component, &Text); CheckText(Result, Text, Expected, __LINE__); } while (0)

/* The configuration goes with its last user, whoever that is */
static VOID
EnumeratorGoesAway(VOID)
{
    IEnumNetCfgComponent *Enumerator, *Same;
    INetCfgComponent *Component;
    ULONG Round;

    Open(FALSE);
    for (Round = 0; Round < 20; Round++)
    {
        HOST_CHECK(INetCfg_EnumComponents(Configuration, &GUID_DEVCLASS_NETTRANS, &Enumerator) == S_OK);
        HOST_CHECK(IEnumNetCfgComponent_QueryInterface(Enumerator, &IID_IUnknown, (PVOID *)&Same) == S_OK && Same == Enumerator);
        HOST_CHECK(IEnumNetCfgComponent_Release(Same) == 1);
        HOST_CHECK(IEnumNetCfgComponent_Next(Enumerator, 1, &Component, NULL) == S_OK);
        INetCfgComponent_Release(Component);
        HOST_CHECK(IEnumNetCfgComponent_Release(Enumerator) == 0);
    }
    Close();
}

static VOID
ComponentKeepsConfiguration(VOID)
{
    IEnumNetCfgComponent *Enumerator;
    INetCfgComponent *Component, *Next;

    Open(FALSE);
    Component = Find(L"lnt_tcpip");
    HOST_CHECK(INetCfg_EnumComponents(Configuration, &GUID_DEVCLASS_NETTRANS, &Enumerator) == S_OK);
    INetCfgLock_Release(Lock);
    HOST_CHECK(INetCfg_Release(Configuration) != 0);
    CHECK_TEXT(INetCfgComponent_GetDisplayName, Component, L"Test protocol");
    HOST_CHECK(IEnumNetCfgComponent_Next(Enumerator, 1, &Next, NULL) == S_OK && Next == Component);
    INetCfgComponent_Release(Next);
    INetCfgComponent_Release(Component);
    HOST_CHECK(IEnumNetCfgComponent_Next(Enumerator, 1, &Next, NULL) == S_OK);
    HOST_CHECK(IEnumNetCfgComponent_Release(Enumerator) == 0);
    CHECK_TEXT(INetCfgComponent_GetId, Next, L"lnt_netbt");
    HOST_CHECK(INetCfgComponent_Release(Next) == 0);
    CheckNothingLeft();
}

static VOID
LockQueries(VOID)
{
    INetCfgLock *Again;
    IUnknown *First, *Second;
    ULONG Round;

    HOST_CHECK(INetCfg_Constructor(NULL, &IID_INetCfg, (PVOID *)&Configuration) == S_OK);
    for (Round = 0; Round < 50; Round++)
    {
        HOST_CHECK(INetCfg_QueryInterface(Configuration, &IID_INetCfgLock, (PVOID *)&Again) == S_OK);
        INetCfgLock_Release(Again);
    }
    HOST_CHECK(INetCfg_QueryInterface(Configuration, &IID_INetCfgLock, (PVOID *)&Lock) == S_OK);
    HOST_CHECK(INetCfg_QueryInterface(Configuration, &IID_IUnknown, (PVOID *)&First) == S_OK);
    HOST_CHECK(INetCfgLock_QueryInterface(Lock, &IID_IUnknown, (PVOID *)&Second) == S_OK && First == Second);
    IUnknown_Release(First);
    IUnknown_Release(Second);
    First = UNTOUCHED;
    HOST_CHECK(INetCfg_QueryInterface(Configuration, &IID_Nothing, (PVOID *)&First) == E_NOINTERFACE && First == NULL);
    HOST_CHECK(INetCfg_QueryInterface(Configuration, &IID_IUnknown, NULL) == E_POINTER);

    /* Also from a configuration that is in use */
    HOST_CHECK(INetCfg_Initialize(Configuration, NULL) == S_OK);
    HOST_CHECK(INetCfg_QueryInterface(Configuration, &IID_INetCfgLock, (PVOID *)&Again) == S_OK);
    INetCfgLock_Release(Again);
    Close();
}

static VOID
LockStates(VOID)
{
    INetCfg *Other;
    INetCfgLock *OtherLock;
    LPWSTR Holder = UNTOUCHED;

    HOST_CHECK(INetCfg_Constructor(NULL, &IID_INetCfg, (PVOID *)&Configuration) == S_OK);
    HOST_CHECK(INetCfg_QueryInterface(Configuration, &IID_INetCfgLock, (PVOID *)&Lock) == S_OK);
    HOST_CHECK(INetCfg_Constructor(NULL, &IID_INetCfg, (PVOID *)&Other) == S_OK);
    HOST_CHECK(INetCfg_QueryInterface(Other, &IID_INetCfgLock, (PVOID *)&OtherLock) == S_OK);

    HOST_CHECK(INetCfgLock_IsWriteLocked(Lock, &Holder) == S_FALSE && Holder == NULL);
    HOST_CHECK(INetCfgLock_IsWriteLocked(Lock, NULL) == S_FALSE);
    HOST_CHECK(INetCfgLock_ReleaseWriteLock(Lock) == S_OK);
    HOST_CHECK(INetCfgLock_AcquireWriteLock(Lock, 0, NULL, NULL) == E_POINTER);
    Holder = UNTOUCHED;
    HOST_CHECK(INetCfgLock_AcquireWriteLock(Lock, 0, L"first", &Holder) == S_OK && Holder == UNTOUCHED);
    CHECK_TEXT(INetCfgLock_IsWriteLocked, Lock, L"first");
    HOST_CHECK(INetCfgLock_IsWriteLocked(Lock, NULL) == S_OK);
    HOST_CHECK(INetCfgLock_AcquireWriteLock(Lock, 0, L"again", NULL) == S_OK);
    CHECK_TEXT(INetCfgLock_IsWriteLocked, Lock, L"again");

    /* Another configuration has a lock of its own */
    HOST_CHECK(INetCfgLock_IsWriteLocked(OtherLock, NULL) == S_FALSE);
    HOST_CHECK(INetCfgLock_AcquireWriteLock(OtherLock, 0, L"other", NULL) == S_OK);
    CHECK_TEXT(INetCfgLock_IsWriteLocked, Lock, L"again");

    HOST_CHECK(INetCfg_Initialize(Configuration, NULL) == S_OK);
    HOST_CHECK(INetCfgLock_AcquireWriteLock(Lock, 0, L"late", NULL) == NETCFG_E_ALREADY_INITIALIZED);
    HOST_CHECK(INetCfgLock_ReleaseWriteLock(Lock) == S_OK);
    HOST_CHECK(INetCfgLock_IsWriteLocked(Lock, NULL) == S_FALSE);
    INetCfgLock_Release(OtherLock);
    HOST_CHECK(INetCfg_Release(Other) == 0);
    Close();
}

static VOID
ConfigurationStates(VOID)
{
    IEnumNetCfgComponent *Enumerator = UNTOUCHED;
    INetCfgComponent *Component = UNTOUCHED;
    ULONG Round;

    HOST_CHECK(INetCfg_Constructor(NULL, &IID_INetCfg, (PVOID *)&Configuration) == S_OK);
    HOST_CHECK(INetCfg_QueryInterface(Configuration, &IID_INetCfgLock, (PVOID *)&Lock) == S_OK);
    for (Round = 0; Round < 2; Round++)
    {
        HOST_CHECK(INetCfg_Apply(Configuration) == NETCFG_E_NOT_INITIALIZED);
        HOST_CHECK(INetCfg_Cancel(Configuration) == NETCFG_E_NOT_INITIALIZED);
        HOST_CHECK(INetCfg_Uninitialize(Configuration) == NETCFG_E_NOT_INITIALIZED);
        HOST_CHECK(INetCfg_EnumComponents(Configuration, NULL, &Enumerator) == NETCFG_E_NOT_INITIALIZED && Enumerator == UNTOUCHED);
        HOST_CHECK(INetCfg_FindComponent(Configuration, L"lnt_tcpip", &Component) == NETCFG_E_NOT_INITIALIZED && Component == UNTOUCHED);
        HOST_CHECK(INetCfg_Initialize(Configuration, NULL) == S_OK);
        HOST_CHECK(INetCfg_Initialize(Configuration, NULL) == NETCFG_E_ALREADY_INITIALIZED);
        HOST_CHECK(INetCfg_Apply(Configuration) == S_OK && INetCfg_Cancel(Configuration) == S_OK);
        HOST_CHECK(INetCfg_Uninitialize(Configuration) == S_OK);
    }

    /* The last reference takes everything along, also without Uninitialize */
    HOST_CHECK(INetCfgLock_AcquireWriteLock(Lock, 0, L"test", NULL) == S_OK);
    HOST_CHECK(INetCfg_Initialize(Configuration, NULL) == S_OK);
    INetCfgLock_Release(Lock);
    HOST_CHECK(INetCfg_Release(Configuration) == 0);
    CheckNothingLeft();
}

static VOID
Searches(VOID)
{
    INetCfgComponent *Component, *Same;
    IEnumNetCfgComponent *Enumerator = UNTOUCHED;

    Open(FALSE);
    Component = Find(L"LNT_TcpIp");
    Same = Find(L"lnt_tcpip");
    HOST_CHECK(Component == Same);
    INetCfgComponent_Release(Same);
    INetCfgComponent_Release(Component);
    Component = Find(L"pci\\lnt_card");
    INetCfgComponent_Release(Component);
    Component = UNTOUCHED;
    HOST_CHECK(INetCfg_FindComponent(Configuration, L"lnt_none", &Component) == S_FALSE && Component == NULL);
    HOST_CHECK(INetCfg_FindComponent(Configuration, L"", &Component) == S_FALSE);
    HOST_CHECK(INetCfg_FindComponent(Configuration, L"lnt_none", NULL) == S_FALSE);
    HOST_CHECK(INetCfg_FindComponent(Configuration, L"lnt_tcpip", NULL) == S_OK);
    HOST_CHECK(INetCfg_FindComponent(Configuration, NULL, &Component) == E_POINTER);
    HOST_CHECK(INetCfg_EnumComponents(Configuration, &GUID_DEVCLASS_DISKDRIVE, &Enumerator) == E_INVALIDARG && Enumerator == NULL);
    HOST_CHECK(INetCfg_EnumComponents(Configuration, NULL, NULL) == E_POINTER);
    Close();
}

static ULONG
CountComponents(const GUID *Class)
{
    INetCfgComponent *Components[16];
    IEnumNetCfgComponent *Enumerator;
    ULONG Count = 99, Index;

    if (INetCfg_EnumComponents(Configuration, Class, &Enumerator) != S_OK)
        return 99;
    HOST_CHECK(IEnumNetCfgComponent_Next(Enumerator, ARRAYSIZE(Components), Components, &Count) == S_FALSE);
    for (Index = 0; Index < Count && Count < 99; Index++)
        INetCfgComponent_Release(Components[Index]);
    IEnumNetCfgComponent_Release(Enumerator);
    return Count;
}

static VOID
Lists(VOID)
{
    static const PCWSTR Order[] = { L"lnt_server", L"pci\\lnt_card", L"root\\lnt_second", L"lnt_tcpip", L"lnt_netbt", L"lnt_third", L"lnt_client" };
    INetCfgComponent *Components[9];
    IEnumNetCfgComponent *Enumerator;
    ULONG Index, Count = 99;

    Open(FALSE);
    HOST_CHECK(CountComponents(&GUID_DEVCLASS_NETSERVICE) == 1);
    HOST_CHECK(CountComponents(&GUID_DEVCLASS_NET) == 2);
    HOST_CHECK(CountComponents(&GUID_DEVCLASS_INFRARED) == 2);
    HOST_CHECK(CountComponents(&GUID_DEVCLASS_NETTRANS) == 3);
    HOST_CHECK(CountComponents(&GUID_DEVCLASS_NETCLIENT) == 1);

    HOST_CHECK(INetCfg_EnumComponents(Configuration, NULL, &Enumerator) == S_OK);
    memset(Components, 0xCC, sizeof(Components));
    HOST_CHECK(IEnumNetCfgComponent_Next(Enumerator, 9, Components, &Count) == S_FALSE && Count == ARRAYSIZE(Order));
    HOST_CHECK(Components[7] == NULL && Components[8] == NULL);
    for (Index = 0; Index < ARRAYSIZE(Order); Index++)
    {
        CHECK_TEXT(INetCfgComponent_GetId, Components[Index], Order[Index]);
        INetCfgComponent_Release(Components[Index]);
    }
    IEnumNetCfgComponent_Release(Enumerator);
    Close();
}

static VOID
EnumeratorSteps(VOID)
{
    INetCfgComponent *Components[4] = { UNTOUCHED, UNTOUCHED, UNTOUCHED, UNTOUCHED }, *First;
    IEnumNetCfgComponent *Enumerator, *Copy = UNTOUCHED;
    ULONG Count = 99;

    Open(FALSE);
    HOST_CHECK(INetCfg_EnumComponents(Configuration, &GUID_DEVCLASS_NETTRANS, &Enumerator) == S_OK);
    HOST_CHECK(IEnumNetCfgComponent_Next(Enumerator, 1, NULL, &Count) == E_POINTER && Count == 99);
    HOST_CHECK(IEnumNetCfgComponent_Next(Enumerator, 2, Components, NULL) == E_POINTER);
    HOST_CHECK(IEnumNetCfgComponent_Next(Enumerator, 0, Components, &Count) == S_OK && Count == 0 && Components[0] == UNTOUCHED);
    HOST_CHECK(IEnumNetCfgComponent_Next(Enumerator, 2, Components, &Count) == S_OK && Count == 2 && Components[2] == UNTOUCHED);
    First = Components[0];
    INetCfgComponent_Release(Components[0]);
    INetCfgComponent_Release(Components[1]);
    HOST_CHECK(IEnumNetCfgComponent_Next(Enumerator, 2, Components, &Count) == S_FALSE && Count == 1 && Components[1] == NULL);
    INetCfgComponent_Release(Components[0]);
    Count = 99;
    HOST_CHECK(IEnumNetCfgComponent_Next(Enumerator, 1, Components, &Count) == S_FALSE && Count == 0 && Components[0] == NULL);
    HOST_CHECK(IEnumNetCfgComponent_Skip(Enumerator, 0) == S_OK && IEnumNetCfgComponent_Skip(Enumerator, 1) == S_FALSE);
    HOST_CHECK(IEnumNetCfgComponent_Reset(Enumerator) == S_OK && IEnumNetCfgComponent_Skip(Enumerator, 2) == S_OK);
    HOST_CHECK(IEnumNetCfgComponent_Skip(Enumerator, 2) == S_FALSE && IEnumNetCfgComponent_Reset(Enumerator) == S_OK);
    HOST_CHECK(IEnumNetCfgComponent_Clone(Enumerator, &Copy) == E_NOTIMPL && Copy == UNTOUCHED);

    HOST_CHECK(INetCfg_Uninitialize(Configuration) == S_OK);
    Count = 99;
    Components[0] = UNTOUCHED;
    HOST_CHECK(IEnumNetCfgComponent_Next(Enumerator, 1, Components, &Count) == NETCFG_E_NOT_INITIALIZED && Count == 99 && Components[0] == NULL);
    HOST_CHECK(IEnumNetCfgComponent_Skip(Enumerator, 1) == NETCFG_E_NOT_INITIALIZED && IEnumNetCfgComponent_Reset(Enumerator) == S_OK);
    HOST_CHECK(INetCfg_Initialize(Configuration, NULL) == S_OK);
    HOST_CHECK(IEnumNetCfgComponent_Next(Enumerator, 1, Components, NULL) == S_OK && Components[0] == First);
    INetCfgComponent_Release(Components[0]);
    IEnumNetCfgComponent_Release(Enumerator);
    Close();
}

static VOID
Names(VOID)
{
    INetCfgComponent *Component;
    GUID Id, Expected;
    DWORD Number = 0;
    ULONG Status = 99;

    Open(FALSE);
    Component = Find(L"lnt_tcpip");
    CHECK_TEXT(INetCfgComponent_GetId, Component, L"lnt_tcpip");
    CHECK_TEXT(INetCfgComponent_GetDisplayName, Component, L"Test protocol");
    CHECK_TEXT(INetCfgComponent_GetHelpText, Component, L"What it is for");
    CHECK_TEXT(INetCfgComponent_GetBindName, Component, L"LntTcp");
    CLSIDFromString(TCPIP, &Expected);
    HOST_CHECK(INetCfgComponent_GetInstanceGuid(Component, &Id) == S_OK && IsEqualGUID(&Id, &Expected));
    HOST_CHECK(INetCfgComponent_GetClassGuid(Component, &Id) == S_OK && IsEqualGUID(&Id, &GUID_DEVCLASS_NETTRANS));
    HOST_CHECK(INetCfgComponent_GetCharacteristics(Component, &Number) == S_OK && Number == (NCF_HAS_UI | NCF_NOT_USER_REMOVABLE));
    HOST_CHECK(INetCfgComponent_GetDeviceStatus(Component, &Status) == E_UNEXPECTED && Status == 99);
    HOST_CHECK(INetCfgComponent_GetPnpDevNodeId(Component, NULL) == E_NOTIMPL);
    HOST_CHECK(INetCfgComponent_GetDisplayName(Component, NULL) == E_POINTER && INetCfgComponent_GetId(Component, NULL) == E_POINTER);
    HOST_CHECK(INetCfgComponent_GetHelpText(Component, NULL) == E_POINTER && INetCfgComponent_GetBindName(Component, NULL) == E_POINTER);
    HOST_CHECK(INetCfgComponent_GetInstanceGuid(Component, NULL) == E_POINTER && INetCfgComponent_GetClassGuid(Component, NULL) == E_POINTER);
    HOST_CHECK(INetCfgComponent_GetCharacteristics(Component, NULL) == E_POINTER && INetCfgComponent_OpenParamKey(Component, NULL) == E_POINTER);
    HOST_CHECK(INetCfgComponent_GetDeviceStatus(Component, NULL) == E_POINTER);
    INetCfgComponent_Release(Component);

    Component = Find(L"lnt_client");
    CHECK_TEXT(INetCfgComponent_GetHelpText, Component, L"");
    HOST_CHECK(INetCfgComponent_GetCharacteristics(Component, &Number) == S_OK && Number == 0);
    INetCfgComponent_Release(Component);
    Component = Find(L"lnt_server");
    CHECK_TEXT(INetCfgComponent_GetBindName, Component, L"LntServer");
    INetCfgComponent_Release(Component);
    Close();
}

/* Neither an identifier nor anything else that could be used, and no text where one belongs */
static VOID
Damaged(VOID)
{
    static const WCHAR NoText[] = { L'x', L'y' };
    INetCfgComponentBindings *Bindings;
    IEnumNetCfgComponent *Enumerator;
    INetCfgComponent *Component = NULL, *Card;
    HKEY Key = NULL;

    AddValue(CLIENT L"{00000000-0000-0000-0000-000000000010}", L"Description", REG_BINARY, NoText, sizeof(NoText));
    Open(TRUE);
    HOST_CHECK(CountComponents(&GUID_DEVCLASS_NETCLIENT) == 2);
    HOST_CHECK(INetCfg_FindComponent(Configuration, L"lnt_none", NULL) == S_FALSE);
    HOST_CHECK(INetCfg_FindComponent(Configuration, L"", NULL) == S_FALSE);
    HOST_CHECK(INetCfg_EnumComponents(Configuration, &GUID_DEVCLASS_NETCLIENT, &Enumerator) == S_OK);
    HOST_CHECK(IEnumNetCfgComponent_Skip(Enumerator, 1) == S_OK);
    HOST_CHECK(IEnumNetCfgComponent_Next(Enumerator, 1, &Component, NULL) == S_OK);
    IEnumNetCfgComponent_Release(Enumerator);
    CHECK_TEXT(INetCfgComponent_GetId, Component, L"");
    CHECK_TEXT(INetCfgComponent_GetDisplayName, Component, L"");
    CHECK_TEXT(INetCfgComponent_GetHelpText, Component, L"");
    CHECK_TEXT(INetCfgComponent_GetBindName, Component, L"");
    HOST_CHECK(INetCfgComponent_OpenParamKey(Component, &Key) == S_OK);
    RegCloseKey(Key);
    HOST_CHECK(INetCfgComponent_RaisePropertyUi(Component, NULL, NCRP_QUERY_PROPERTY_UI, NULL) == S_FALSE);
    HOST_CHECK(INetCfgComponent_QueryInterface(Component, &IID_INetCfgComponentBindings, (PVOID *)&Bindings) == S_OK);
    Card = Find(L"pci\\lnt_card");
    HOST_CHECK(INetCfgComponentBindings_IsBoundTo(Bindings, Card) == S_FALSE);
    HOST_CHECK(INetCfgComponentBindings_IsBindableTo(Bindings, Card) == S_FALSE);
    INetCfgComponentBindings_Release(Bindings);
    INetCfgComponent_Release(Card);
    INetCfgComponent_Release(Component);
    Close();
}

/* A name has no greatest length */
static VOID
LongNames(VOID)
{
    WCHAR Long[600];
    INetCfgComponent *Component;
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Long) - 1; Index++)
        Long[Index] = (WCHAR)(L'a' + Index % 26);
    Long[Index] = 0;
    AddText(CLIENT L"{00000000-0000-0000-0000-00000000000F}", L"ComponentId", L"lnt_long");
    AddText(CLIENT L"{00000000-0000-0000-0000-00000000000F}", L"Description", Long);
    AddText(CLIENT L"{00000000-0000-0000-0000-00000000000F}\\Ndi", L"HelpText", Long);
    Open(FALSE);
    Component = Find(L"lnt_long");
    CHECK_TEXT(INetCfgComponent_GetDisplayName, Component, Long);
    CHECK_TEXT(INetCfgComponent_GetHelpText, Component, Long);
    INetCfgComponent_Release(Component);
    Close();
}

static VOID
Adapters(VOID)
{
    INetCfgComponent *Component;
    DWORD Number = 0;
    ULONG Status = 99;
    GUID Id, Expected;

    Devices[0].Status = DN_STARTED;
    Devices[1].Status = DN_HAS_PROBLEM;
    Devices[1].Problem = CM_PROB_DISABLED;
    Open(FALSE);
    Component = Find(L"pci\\lnt_card");
    CHECK_TEXT(INetCfgComponent_GetDisplayName, Component, L"The card");
    CHECK_TEXT(INetCfgComponent_GetBindName, Component, CARD);
    CHECK_TEXT(INetCfgComponent_GetPnpDevNodeId, Component, L"PCI\\VEN_1234\\1");
    HOST_CHECK(INetCfgComponent_GetPnpDevNodeId(Component, NULL) == E_POINTER);
    HOST_CHECK(INetCfgComponent_GetCharacteristics(Component, &Number) == S_OK && Number == (NCF_PHYSICAL | NCF_HAS_UI));
    HOST_CHECK(INetCfgComponent_GetDeviceStatus(Component, &Status) == S_OK && Status == 0);
    CLSIDFromString(CARD, &Expected);
    HOST_CHECK(INetCfgComponent_GetInstanceGuid(Component, &Id) == S_OK && IsEqualGUID(&Id, &Expected));
    HOST_CHECK(INetCfgComponent_GetClassGuid(Component, &Id) == S_OK && IsEqualGUID(&Id, &GUID_DEVCLASS_NET));
    INetCfgComponent_Release(Component);

    Component = Find(L"root\\lnt_second");
    CHECK_TEXT(INetCfgComponent_GetDisplayName, Component, L"The second card #2");
    HOST_CHECK(INetCfgComponent_GetDeviceStatus(Component, &Status) == S_OK && Status == CM_PROB_DISABLED);
    Devices[1].Gone = TRUE;
    HOST_CHECK(INetCfgComponent_GetDeviceStatus(Component, &Status) == NETCFG_E_ADAPTER_NOT_FOUND);
    INetCfgComponent_Release(Component);
    Close();
}

/* A device that is not installed completely is no adapter, and the ones behind it are there */
static VOID
UnfinishedAdapters(VOID)
{
    DeviceCount = 0;
    AddText(CONTROL L"Class\\" DRIVER_CLASS L"0001", L"ComponentId", L"pci\\nothing");
    AddDevice(L"PCI\\BROKEN\\0", NULL, L"No driver yet", L"");
    AddDevice(L"PCI\\BROKEN\\1", DRIVER_CLASS L"0001", L"No instance yet", L"");
    AddDevice(L"PCI\\VEN_1234\\1", DRIVER_CLASS L"0002", L"The card", L"");
    Open(FALSE);
    HOST_CHECK(CountComponents(&GUID_DEVCLASS_NET) == 1);
    HOST_CHECK(INetCfg_FindComponent(Configuration, L"pci\\lnt_card", NULL) == S_OK);
    Close();
}

/* The key of a class has other keys than components */
static VOID
OtherKeys(VOID)
{
    AddKey(CLIENT L"Descriptions");
    Open(FALSE);
    HOST_CHECK(CountComponents(&GUID_DEVCLASS_NETCLIENT) == 1);
    HOST_CHECK(INetCfg_FindComponent(Configuration, L"lnt_none", NULL) == S_FALSE);
    Close();
}

static VOID
Rename(VOID)
{
    INetCfgComponent *Card, *Protocol;

    Open(FALSE);
    Card = Find(L"pci\\lnt_card");
    Protocol = Find(L"lnt_tcpip");
    HOST_CHECK(INetCfgComponent_SetDisplayName(Card, NULL) == E_POINTER);
    HOST_CHECK(INetCfgComponent_SetDisplayName(Protocol, L"New") == E_NOTIMPL);
    HOST_CHECK(INetCfgComponent_SetDisplayName(Card, L"New") == NETCFG_E_NO_WRITE_LOCK);
    INetCfg_Uninitialize(Configuration);
    HOST_CHECK(INetCfgComponent_SetDisplayName(Card, L"New") == NETCFG_E_NOT_INITIALIZED);
    HOST_CHECK(INetCfgLock_AcquireWriteLock(Lock, 0, L"test", NULL) == S_OK && INetCfg_Initialize(Configuration, NULL) == S_OK);
    HOST_CHECK(INetCfgComponent_SetDisplayName(Card, L"New \\ name") == S_OK);
    HOST_CHECK(!wcscmp(Devices[0].FriendlyName, L"New \\ name"));
    CHECK_TEXT(INetCfgComponent_GetDisplayName, Card, L"New \\ name");
    HOST_CHECK(INetCfg_Cancel(Configuration) == S_OK);
    CHECK_TEXT(INetCfgComponent_GetDisplayName, Card, L"New \\ name");
    Devices[0].Gone = TRUE;
    HOST_CHECK(FAILED(INetCfgComponent_SetDisplayName(Card, L"Late")));
    CHECK_TEXT(INetCfgComponent_GetDisplayName, Card, L"New \\ name");
    INetCfgComponent_Release(Card);
    INetCfgComponent_Release(Protocol);
    Close();
}

static VOID
CheckParameters(PCWSTR Id, PCWSTR Path)
{
    INetCfgComponent *Component = Find(Id);
    HKEY Key = UNTOUCHED;
    HRESULT hr = INetCfgComponent_OpenParamKey(Component, &Key);

    HOST_CHECK_MSG(hr == S_OK && !_wcsicmp(KeyPaths[(ULONG_PTR)Key - FIRST_KEY], Path), "%ls: %x", (const wchar_t *)Id, hr);
    if (hr == S_OK)
        RegCloseKey(Key);
    INetCfgComponent_Release(Component);
}

static VOID
Parameters(VOID)
{
    Open(FALSE);
    HOST_CHECK(FindKey(SERVICES L"LntTcp\\Parameters") < 0);
    CheckParameters(L"lnt_tcpip", SERVICES L"LntTcp\\Parameters");
    CheckParameters(L"lnt_server", SERVICE SERVER);
    CheckParameters(L"pci\\lnt_card", CONTROL L"Class\\" DRIVER_CLASS L"0002");
    Close();
}

/* A component that somebody holds says so when the configuration is closed, and is there again afterwards */
static VOID
Closed(VOID)
{
    INetCfgComponentPrivate *Private;
    INetCfgComponentBindings *Bindings;
    INetCfgComponent *Component, *Client;
    LPWSTR Text = UNTOUCHED;
    DWORD Number = 99;
    HKEY Key = UNTOUCHED;
    PVOID Object = UNTOUCHED;
    GUID Id;

    Open(TRUE);
    Component = Find(L"lnt_tcpip");
    Client = Find(L"lnt_client");
    HOST_CHECK(INetCfgComponent_QueryInterface(Component, &IID_INetCfgComponentPrivate, (PVOID *)&Private) == S_OK);
    HOST_CHECK(INetCfgComponent_QueryInterface(Component, &IID_INetCfgComponentBindings, (PVOID *)&Bindings) == S_OK);
    HOST_CHECK(INetCfg_Uninitialize(Configuration) == S_OK);
    HOST_CHECK(INetCfgComponent_GetDisplayName(Component, &Text) == NETCFG_E_NOT_INITIALIZED && Text == UNTOUCHED);
    HOST_CHECK(INetCfgComponent_GetId(Component, &Text) == NETCFG_E_NOT_INITIALIZED && Text == UNTOUCHED);
    HOST_CHECK(INetCfgComponent_GetCharacteristics(Component, &Number) == NETCFG_E_NOT_INITIALIZED && Number == 0);
    HOST_CHECK(INetCfgComponent_GetClassGuid(Component, &Id) == NETCFG_E_NOT_INITIALIZED && IsEqualGUID(&Id, &NoClass));
    HOST_CHECK(INetCfgComponent_OpenParamKey(Component, &Key) == NETCFG_E_NOT_INITIALIZED && Key == NULL);
    HOST_CHECK(INetCfgComponent_RaisePropertyUi(Component, WINDOW, NCRP_QUERY_PROPERTY_UI, NULL) == NETCFG_E_NOT_INITIALIZED);
    HOST_CHECK(INetCfgComponentPrivate_Unknown1(Private, &IID_IUnknown, &Object) == NETCFG_E_NOT_INITIALIZED && Object == NULL);
    HOST_CHECK(INetCfgComponentBindings_IsBoundTo(Bindings, Component) == NETCFG_E_NOT_INITIALIZED);
    HOST_CHECK(INetCfgComponentBindings_SupportsBindingInterface(Bindings, NCF_LOWER, L"ndis5") == NETCFG_E_NOT_INITIALIZED);

    /* One of them is gone by now */
    wcscpy(KeyPaths[FindKey(CLIENT WORKSTATION)], CLIENT L"Removed");
    HOST_CHECK(INetCfg_Initialize(Configuration, NULL) == S_OK);
    CHECK_TEXT(INetCfgComponent_GetDisplayName, Component, L"Test protocol");
    HOST_CHECK(INetCfg_FindComponent(Configuration, L"lnt_client", NULL) == S_FALSE);
    HOST_CHECK(CountComponents(&GUID_DEVCLASS_NETCLIENT) == 0 && CountComponents(&GUID_DEVCLASS_NETTRANS) == 3);
    HOST_CHECK(FAILED(INetCfgComponent_GetId(Client, &Text)));
    INetCfgComponent_Release(Component);
    INetCfgComponent_Release(Client);
    INetCfgComponentPrivate_Release(Private);
    INetCfgComponentBindings_Release(Bindings);
    Close();
}

static VOID
NotifyObject(VOID)
{
    INetCfgComponentPrivate *Private;
    INetCfgComponent *Component;
    IUnknown *Object = UNTOUCHED;

    Open(TRUE);
    Component = Find(L"lnt_client");
    HOST_CHECK(INetCfgComponent_QueryInterface(Component, &IID_INetCfgComponentPrivate, (PVOID *)&Private) == S_OK);
    INetCfgComponent_Release(Component);
    HOST_CHECK(INetCfgComponentPrivate_Unknown1(Private, &IID_IUnknown, (PVOID *)&Object) == E_NOINTERFACE && Object == NULL);
    HOST_CHECK(INetCfgComponentPrivate_Unknown1(Private, &IID_IUnknown, NULL) == E_POINTER);
    INetCfgComponentPrivate_Release(Private);

    Component = Find(L"lnt_tcpip");
    HOST_CHECK(INetCfgComponent_QueryInterface(Component, &IID_INetCfgComponentPrivate, (PVOID *)&Private) == S_OK);
    Notify.InitializeResult = E_ACCESSDENIED;
    HOST_CHECK(INetCfgComponentPrivate_Unknown1(Private, &IID_IUnknown, (PVOID *)&Object) == E_ACCESSDENIED && Object == NULL);
    HOST_CHECK_MSG(Notify.References == 0, "%d references after a failure", Notify.References);
    Notify.InitializeResult = S_OK;
    Notify.Created = 0;
    HOST_CHECK(INetCfgComponentPrivate_Unknown1(Private, &IID_IUnknown, (PVOID *)&Object) == S_OK && Object == (IUnknown *)&Notify.Control);
    IUnknown_Release(Object);
    HOST_CHECK(INetCfgComponentPrivate_Unknown1(Private, &IID_Nothing, (PVOID *)&Object) == E_NOINTERFACE && Object == NULL);
    HOST_CHECK(Notify.Created == 1);
    INetCfgComponentPrivate_Release(Private);
    INetCfgComponent_Release(Component);
    Close();
}

static VOID
PropertyPages(VOID)
{
    INetCfgComponent *Component, *Other;

    Open(FALSE);
    Component = Find(L"lnt_tcpip");
    Other = Find(L"lnt_client");
    HOST_CHECK(INetCfgComponent_RaisePropertyUi(Component, WINDOW, 0, NULL) == E_INVALIDARG);
    HOST_CHECK(INetCfgComponent_RaisePropertyUi(Component, WINDOW, 3, NULL) == E_INVALIDARG);
    HOST_CHECK(INetCfgComponent_RaisePropertyUi(Component, NULL, NCRP_SHOW_PROPERTY_UI, NULL) == E_INVALIDARG);
    HOST_CHECK(INetCfgComponent_RaisePropertyUi(Component, NULL, NCRP_QUERY_PROPERTY_UI, NULL) == NETCFG_E_NO_WRITE_LOCK);
    HOST_CHECK(Notify.Created == 0 && INetCfg_Uninitialize(Configuration) == S_OK);
    HOST_CHECK(INetCfgLock_AcquireWriteLock(Lock, 0, L"test", NULL) == S_OK && INetCfg_Initialize(Configuration, NULL) == S_OK);
    HOST_CHECK(INetCfgComponent_RaisePropertyUi(Other, NULL, NCRP_QUERY_PROPERTY_UI, NULL) == S_FALSE);
    HOST_CHECK(INetCfgComponent_RaisePropertyUi(Component, NULL, NCRP_QUERY_PROPERTY_UI, NULL) == S_OK && Notify.Queries == 1);
    Notify.QueryResult = S_FALSE;
    HOST_CHECK(INetCfgComponent_RaisePropertyUi(Component, NULL, NCRP_QUERY_PROPERTY_UI, NULL) == S_FALSE);

    /* Closed with OK, cancelled, not shown at all */
    Sheet.Result = 1;
    HOST_CHECK(INetCfgComponent_RaisePropertyUi(Component, WINDOW, NCRP_SHOW_PROPERTY_UI, (IUnknown *)Configuration) == S_OK);
    HOST_CHECK(Sheet.Shown == 1 && Notify.PagesApplied == 1 && Notify.Contexts == 2 && Notify.Context == NULL);
    HOST_CHECK(INetCfg_Apply(Configuration) == S_OK && Notify.Applied == 1 && Notify.PnpApplied == 1);
    HOST_CHECK(INetCfg_Apply(Configuration) == S_OK && Notify.Applied == 1);
    Sheet.Result = 0;
    HOST_CHECK(INetCfgComponent_RaisePropertyUi(Component, WINDOW, NCRP_SHOW_PROPERTY_UI, NULL) == HRESULT_FROM_WIN32(ERROR_CANCELLED));
    HOST_CHECK(Notify.PagesApplied == 1 && Notify.PagesCancelled == 1);
    HOST_CHECK(INetCfg_Apply(Configuration) == S_OK && Notify.Applied == 1);
    Sheet.Result = -1;
    HOST_CHECK(INetCfgComponent_RaisePropertyUi(Component, WINDOW, NCRP_SHOW_PROPERTY_UI, NULL) == E_FAIL);
    Notify.MergeResult = S_FALSE;
    Sheet.Shown = 0;
    HOST_CHECK(INetCfgComponent_RaisePropertyUi(Component, WINDOW, NCRP_SHOW_PROPERTY_UI, NULL) == S_FALSE && Sheet.Shown == 0);

    /* What cannot be applied is still to be done */
    Notify.MergeResult = S_OK;
    Sheet.Result = 1;
    HOST_CHECK(INetCfgComponent_RaisePropertyUi(Component, WINDOW, NCRP_SHOW_PROPERTY_UI, NULL) == S_OK);
    Notify.ApplyResult = E_ACCESSDENIED;
    HOST_CHECK(INetCfg_Apply(Configuration) == E_ACCESSDENIED && Notify.PnpApplied == 1);
    Notify.ApplyResult = NETCFG_S_REBOOT;
    HOST_CHECK(INetCfg_Apply(Configuration) == S_OK && Notify.PnpApplied == 2);
    HOST_CHECK(INetCfgComponent_RaisePropertyUi(Component, WINDOW, NCRP_SHOW_PROPERTY_UI, NULL) == S_OK);
    HOST_CHECK(INetCfg_Cancel(Configuration) == S_OK && Notify.Cancelled == 1);
    HOST_CHECK(INetCfg_Apply(Configuration) == S_OK && Notify.PnpApplied == 2);
    INetCfgComponent_Release(Component);
    INetCfgComponent_Release(Other);
    Close();
}

static VOID
Ranges(VOID)
{
    static const struct { DWORD Flags; PCWSTR Name; HRESULT Result; } Tests[] =
    {
        { NCF_LOWER, L"ndis5", S_OK }, { NCF_LOWER, L"ndis5_ip", S_OK }, { NCF_LOWER, L"flpp4", S_OK },
        { NCF_LOWER, L"NDIS5", S_FALSE }, { NCF_LOWER, L"ndis", S_FALSE }, { NCF_LOWER, L"ndis5_", S_FALSE },
        { NCF_LOWER, L"ndis5,", S_FALSE }, { NCF_LOWER, L"ndis5,ndis5_ip", S_FALSE }, { NCF_LOWER, L" flpp4", S_FALSE },
        { NCF_LOWER, L"", S_FALSE }, { NCF_LOWER, L"tdi", S_FALSE }, { NCF_UPPER, L"tdi", S_OK }, { NCF_UPPER, L"winnet5", S_OK },
        { NCF_UPPER, L"ndis5", S_FALSE }, { 3, L"ndis5", S_OK }, { 3, L"tdi", S_FALSE }, { 5, L"ndis5", S_OK },
        { 0, L"tdi", E_INVALIDARG }, { 4, L"tdi", E_INVALIDARG }, { 0, NULL, E_INVALIDARG }, { NCF_LOWER, NULL, E_POINTER },
    };
    INetCfgComponentBindings *Bindings;
    ULONG Index;
    HRESULT hr;

    Open(FALSE);
    Bindings = FindBindings(L"lnt_tcpip");
    for (Index = 0; Index < ARRAYSIZE(Tests); Index++)
    {
        hr = INetCfgComponentBindings_SupportsBindingInterface(Bindings, Tests[Index].Flags, Tests[Index].Name);
        HOST_CHECK_MSG(hr == Tests[Index].Result, "%u: %x", Index, hr);
    }
    INetCfgComponentBindings_Release(Bindings);

    /* A component without ranges */
    Bindings = FindBindings(L"lnt_client");
    HOST_CHECK(INetCfgComponentBindings_SupportsBindingInterface(Bindings, NCF_LOWER, L"tdi") == S_FALSE);
    INetCfgComponentBindings_Release(Bindings);
    Close();
}

static VOID
Links(VOID)
{
    static const struct { PCWSTR Upper; PCWSTR Lower; HRESULT Bound; HRESULT Bindable; } Tests[] =
    {
        { L"lnt_tcpip", L"pci\\lnt_card", S_OK, S_OK }, { L"lnt_tcpip", L"root\\lnt_second", S_FALSE, S_FALSE },
        { L"lnt_netbt", L"lnt_tcpip", S_OK, S_OK }, { L"lnt_netbt", L"pci\\lnt_card", S_OK, S_OK },
        { L"lnt_server", L"lnt_netbt", S_FALSE, S_OK }, { L"lnt_server", L"lnt_tcpip", S_FALSE, S_OK },
        { L"lnt_server", L"lnt_client", S_FALSE, S_FALSE }, { L"lnt_client", L"pci\\lnt_card", S_FALSE, S_FALSE },
        { L"pci\\lnt_card", L"lnt_tcpip", S_FALSE, S_FALSE }, { L"lnt_tcpip", L"lnt_tcpip", S_FALSE, S_FALSE },
        { L"lnt_tcpip", L"lnt_netbt", S_FALSE, S_FALSE },
    };
    INetCfgComponentBindings *Bindings;
    INetCfgComponent *Lower;
    INetCfg *Other;
    ULONG Index;
    HRESULT hr;

    Open(FALSE);
    for (Index = 0; Index < ARRAYSIZE(Tests); Index++)
    {
        Bindings = FindBindings(Tests[Index].Upper);
        Lower = Find(Tests[Index].Lower);
        hr = INetCfgComponentBindings_IsBoundTo(Bindings, Lower);
        HOST_CHECK_MSG(hr == Tests[Index].Bound, "%u bound: %x", Index, hr);
        hr = INetCfgComponentBindings_IsBindableTo(Bindings, Lower);
        HOST_CHECK_MSG(hr == Tests[Index].Bindable, "%u bindable: %x", Index, hr);

        /* A change that is none succeeds, one that does not exist yet does not say so */
        hr = INetCfgComponentBindings_BindTo(Bindings, Lower);
        HOST_CHECK_MSG(hr == (Tests[Index].Bindable != S_OK ? S_FALSE : Tests[Index].Bound == S_OK ? S_OK : E_NOTIMPL), "%u bind: %x", Index, hr);
        hr = INetCfgComponentBindings_UnbindFrom(Bindings, Lower);
        HOST_CHECK_MSG(hr == (Tests[Index].Bindable != S_OK ? S_FALSE : Tests[Index].Bound == S_OK ? E_NOTIMPL : S_OK), "%u unbind: %x", Index, hr);
        INetCfgComponent_Release(Lower);
        INetCfgComponentBindings_Release(Bindings);
    }

    Bindings = FindBindings(L"lnt_tcpip");
    HOST_CHECK(INetCfgComponentBindings_IsBoundTo(Bindings, NULL) == E_POINTER);
    HOST_CHECK(INetCfgComponentBindings_IsBindableTo(Bindings, NULL) == E_POINTER);
    HOST_CHECK(INetCfgComponentBindings_BindTo(Bindings, NULL) == E_POINTER);
    HOST_CHECK(INetCfgComponentBindings_UnbindFrom(Bindings, NULL) == E_POINTER);

    /* A component of another configuration is no partner */
    INetCfg_Constructor(NULL, &IID_INetCfg, (PVOID *)&Other);
    HOST_CHECK(INetCfg_Initialize(Other, NULL) == S_OK && INetCfg_FindComponent(Other, L"pci\\lnt_card", &Lower) == S_OK);
    HOST_CHECK(FAILED(INetCfgComponentBindings_IsBoundTo(Bindings, Lower)));
    INetCfg_Release(Other);
    HOST_CHECK(INetCfgComponent_Release(Lower) == 0);
    INetCfgComponentBindings_Release(Bindings);
    Close();
}

/* Two components that name each other do not keep the search busy */
static VOID
Circle(VOID)
{
    static const WCHAR First[] = L"\\Device\\LntTwo\0", Second[] = L"\\Device\\LntOne\0";
    INetCfgComponentBindings *Bindings;
    INetCfgComponent *Component;

    AddText(CLIENT L"{00000000-0000-0000-0000-000000000011}", L"ComponentId", L"lnt_one");
    AddText(CLIENT L"{00000000-0000-0000-0000-000000000011}\\Ndi", L"Service", L"LntOne");
    AddValue(SERVICES L"LntOne\\Linkage", L"Bind", REG_MULTI_SZ, First, sizeof(First));
    AddText(CLIENT L"{00000000-0000-0000-0000-000000000012}", L"ComponentId", L"lnt_two");
    AddText(CLIENT L"{00000000-0000-0000-0000-000000000012}\\Ndi", L"Service", L"LntTwo");
    AddValue(SERVICES L"LntTwo\\Linkage", L"Bind", REG_MULTI_SZ, Second, sizeof(Second));
    Open(FALSE);
    Bindings = FindBindings(L"lnt_one");
    Component = Find(L"lnt_tcpip");
    HOST_CHECK(INetCfgComponentBindings_IsBoundTo(Bindings, Component) == S_FALSE);
    INetCfgComponent_Release(Component);
    Component = Find(L"lnt_two");
    HOST_CHECK(INetCfgComponentBindings_IsBoundTo(Bindings, Component) == S_OK);
    INetCfgComponent_Release(Component);
    INetCfgComponentBindings_Release(Bindings);
    Close();
}

#define CARD_PATH L"PCI\\VEN_1234\\1"
#define SECOND_PATH L"ROOT\\NET\\0000"
#define FILTER L"{00000000-0000-0000-0000-00000000000F}"

static VOID
PreparePaths(VOID)
{
    AddText(CONTROL L"Class\\" DRIVER_CLASS L"0002\\Ndi\\Interfaces", L"UpperRange", L"ndis5");
    AddText(CONTROL L"Class\\" DRIVER_CLASS L"0002\\Ndi\\Interfaces", L"LowerRange", L"ethernet");
    AddText(CONTROL L"Class\\" DRIVER_CLASS L"0003\\Ndi\\Interfaces", L"UpperRange", L" other, flpp4");
    AddText(CONTROL L"Class\\" DRIVER_CLASS L"0003\\Ndi\\Interfaces", L"LowerRange", L"ppp");
    AddText(SERVICE FILTER, L"ComponentId", L"lnt_filter");
    AddText(SERVICE FILTER L"\\Ndi\\Interfaces", L"UpperRange", L"netbios,tdi");
    AddText(SERVICE FILTER L"\\Ndi\\Interfaces", L"LowerRange", L"ndis5");
    AddText(SERVICE FILTER L"\\Ndi\\Interfaces", L"FilterMediaTypes", L"wlan, ethernet");
}

static VOID
CheckInterfaces(INetCfgBindingPath *Path, ULONG Depth)
{
    static const PCWSTR Ids[] = { L"lnt_server", L"lnt_netbt", L"lnt_tcpip" }, Names[] = { L"netbios", L"tdi" };
    INetCfgBindingInterface *Interfaces[4];
    IEnumNetCfgBindingInterface *Enumerator;
    INetCfgComponent *Upper, *Lower;
    ULONG Index, Fetched = 77;

    HOST_CHECK(INetCfgBindingPath_EnumBindingInterfaces(Path, NULL) == E_POINTER);
    HOST_CHECK(INetCfgBindingPath_EnumBindingInterfaces(Path, &Enumerator) == S_OK);
    HOST_CHECK(IEnumNetCfgBindingInterface_Next(Enumerator, 2, Interfaces, NULL) == E_POINTER);
    HOST_CHECK(IEnumNetCfgBindingInterface_Next(Enumerator, 4, Interfaces, &Fetched) == S_FALSE && Fetched == Depth - 1);
    for (Index = 0; Index < 4; Index++)
    {
        HOST_CHECK((Interfaces[Index] != NULL) == (Index < Depth - 1));
        if (Interfaces[Index] == NULL)
            continue;
        if (Index < ARRAYSIZE(Names))
            CHECK_TEXT(INetCfgBindingInterface_GetName, Interfaces[Index], Names[Index]);
        HOST_CHECK(INetCfgBindingInterface_GetUpperComponent(Interfaces[Index], &Upper) == S_OK);
        CHECK_TEXT(INetCfgComponent_GetId, Upper, Ids[Index]);
        HOST_CHECK(INetCfgBindingInterface_GetLowerComponent(Interfaces[Index], &Lower) == S_OK && Lower != Upper);
        HOST_CHECK(INetCfgBindingInterface_GetName(Interfaces[Index], NULL) == E_POINTER);
        HOST_CHECK(INetCfgBindingInterface_GetLowerComponent(Interfaces[Index], NULL) == E_POINTER);
        INetCfgComponent_Release(Upper);
        INetCfgComponent_Release(Lower);
        HOST_CHECK(INetCfgBindingInterface_Release(Interfaces[Index]) == 0);
    }
    HOST_CHECK(IEnumNetCfgBindingInterface_Next(Enumerator, 1, Interfaces, &Fetched) == S_FALSE);
    HOST_CHECK(Fetched == 0 && Interfaces[0] == NULL);
    HOST_CHECK(IEnumNetCfgBindingInterface_Reset(Enumerator) == S_OK);
    HOST_CHECK(IEnumNetCfgBindingInterface_Skip(Enumerator, Depth - 1) == S_OK);
    HOST_CHECK(IEnumNetCfgBindingInterface_Skip(Enumerator, 1) == S_FALSE);
    HOST_CHECK(IEnumNetCfgBindingInterface_Release(Enumerator) == 0);
}

/* From the owner over the components in between down to each adapter */
static VOID
Paths(VOID)
{
    static const struct { PCWSTR Id; DWORD Flags; PCWSTR Tokens[7]; } Tests[] =
    {
        { L"lnt_server", EBP_BELOW, { L"lnt_server->lnt_netbt->lnt_tcpip->" CARD_PATH, L"lnt_server->lnt_netbt->lnt_tcpip->" SECOND_PATH } },
        { L"lnt_server", EBP_ABOVE, { L"lnt_server->lnt_netbt->lnt_tcpip->" CARD_PATH, L"lnt_server->lnt_netbt->lnt_tcpip->" SECOND_PATH } },
        { L"lnt_tcpip", EBP_BELOW, { L"lnt_tcpip->" CARD_PATH, L"lnt_tcpip->" SECOND_PATH } },
        { L"lnt_netbt", EBP_ABOVE, { L"lnt_server->lnt_netbt->lnt_tcpip->" CARD_PATH, L"lnt_server->lnt_netbt->lnt_tcpip->" SECOND_PATH,
                                     L"lnt_netbt->lnt_tcpip->" CARD_PATH, L"lnt_netbt->lnt_tcpip->" SECOND_PATH } },
        { L"lnt_tcpip", EBP_ABOVE, { L"lnt_server->lnt_netbt->lnt_tcpip->" CARD_PATH, L"lnt_server->lnt_netbt->lnt_tcpip->" SECOND_PATH,
                                     L"lnt_tcpip->" CARD_PATH, L"lnt_tcpip->" SECOND_PATH, L"lnt_netbt->lnt_tcpip->" CARD_PATH,
                                     L"lnt_netbt->lnt_tcpip->" SECOND_PATH } },
        { L"lnt_filter", EBP_BELOW, { L"lnt_filter->" CARD_PATH } },
        { L"lnt_filter", EBP_ABOVE, { L"lnt_filter->" CARD_PATH } },
        { L"pci\\lnt_card", EBP_ABOVE, { L"lnt_server->lnt_netbt->lnt_tcpip->" CARD_PATH, L"lnt_filter->" CARD_PATH,
                                         L"lnt_tcpip->" CARD_PATH, L"lnt_netbt->lnt_tcpip->" CARD_PATH } },
        { L"pci\\lnt_card", EBP_BELOW, { NULL } }, { L"lnt_client", EBP_BELOW, { NULL } }, { L"lnt_third", EBP_ABOVE, { NULL } },
    };
    INetCfgComponentBindings *Bindings;
    INetCfgBindingPath *Path, *First;
    IEnumNetCfgBindingPath *Enumerator;
    INetCfgComponent *Owner;
    ULONG Index, Number, Depth, Fetched;

    PreparePaths();
    Open(FALSE);
    for (Index = 0; Index < ARRAYSIZE(Tests); Index++)
    {
        Bindings = FindBindings(Tests[Index].Id);
        HOST_CHECK(INetCfgComponentBindings_EnumBindingPaths(Bindings, Tests[Index].Flags, &Enumerator) == S_OK);
        for (Number = 0, First = NULL; IEnumNetCfgBindingPath_Next(Enumerator, 1, &Path, &Fetched) == S_OK; Number++)
        {
            HOST_CHECK_MSG(Fetched == 1 && Number < 6 && Tests[Index].Tokens[Number] != NULL, "%u: path %u", Index, Number);
            if (Tests[Index].Tokens[Number] != NULL)
                CHECK_TEXT(INetCfgBindingPath_GetPathToken, Path, Tests[Index].Tokens[Number]);
            HOST_CHECK(INetCfgBindingPath_IsEnabled(Path) == S_OK && INetCfgBindingPath_GetDepth(Path, &Depth) == S_OK);
            HOST_CHECK(INetCfgBindingPath_GetOwner(Path, &Owner) == S_OK);
            INetCfgComponent_Release(Owner);
            if (Index == 0)
            {
                HOST_CHECK(Depth == 4);
                CheckInterfaces(Path, Depth);
            }
            HOST_CHECK(INetCfgBindingPath_IsSamePathAs(Path, NULL) == E_POINTER);
            HOST_CHECK(INetCfgBindingPath_IsSamePathAs(Path, First != NULL ? First : Path) == (First != NULL ? S_FALSE : S_OK));
            if (First != NULL)
                INetCfgBindingPath_Release(Path);
            else
                First = Path;
        }
        HOST_CHECK_MSG(Fetched == 0 && Path == NULL && Tests[Index].Tokens[Number] == NULL, "%u: %u paths", Index, Number);
        HOST_CHECK(IEnumNetCfgBindingPath_Reset(Enumerator) == S_OK);
        if (First != NULL)
        {
            HOST_CHECK(IEnumNetCfgBindingPath_Next(Enumerator, 1, &Path, NULL) == S_OK);
            HOST_CHECK(INetCfgBindingPath_IsSamePathAs(Path, First) == S_OK);
            INetCfgBindingPath_Release(Path);
            INetCfgBindingPath_Release(First);
            HOST_CHECK(IEnumNetCfgBindingPath_Skip(Enumerator, Number - 1) == S_OK);
        }
        HOST_CHECK(IEnumNetCfgBindingPath_Skip(Enumerator, 1) == S_FALSE);
        HOST_CHECK(IEnumNetCfgBindingPath_Release(Enumerator) == 0);
        INetCfgComponentBindings_Release(Bindings);
    }
    Close();
}

static VOID
PathStates(VOID)
{
    static const DWORD Wrong[] = { 0, EBP_ABOVE | EBP_BELOW, 4 };
    INetCfgComponentBindings *Bindings;
    IEnumNetCfgBindingPath *Enumerator;
    INetCfgBindingPath *Found[3];
    ULONG Index, Fetched;
    HRESULT hr = E_OUTOFMEMORY;

    PreparePaths();
    Open(FALSE);
    Bindings = FindBindings(L"lnt_server");
    HOST_CHECK(INetCfgComponentBindings_EnumBindingPaths(Bindings, EBP_BELOW, NULL) == E_POINTER);
    for (Index = 0; Index < ARRAYSIZE(Wrong); Index++)
    {
        Enumerator = UNTOUCHED;
        HOST_CHECK(INetCfgComponentBindings_EnumBindingPaths(Bindings, Wrong[Index], &Enumerator) == E_INVALIDARG);
        HOST_CHECK(Enumerator == UNTOUCHED);
    }

    for (Index = 0; hr != S_OK && Index < 20; Index++)
    {
        FailAllocation = (LONG)Index;
        Enumerator = UNTOUCHED;
        hr = INetCfgComponentBindings_EnumBindingPaths(Bindings, EBP_BELOW, &Enumerator);
        HOST_CHECK(hr == S_OK || (hr == E_OUTOFMEMORY && Enumerator == NULL));
    }
    HOST_CHECK(hr == S_OK && Index == 4);

    /* A call that runs out of memory gives nothing out and can be repeated */
    FailAllocation = 1;
    Fetched = 77;
    HOST_CHECK(IEnumNetCfgBindingPath_Next(Enumerator, 3, Found, &Fetched) == E_OUTOFMEMORY);
    HOST_CHECK(Fetched == 0 && Found[0] == NULL && Found[1] == NULL);
    FailAllocation = -1;
    HOST_CHECK(IEnumNetCfgBindingPath_Next(Enumerator, 3, Found, NULL) == E_POINTER);
    HOST_CHECK(IEnumNetCfgBindingPath_Next(Enumerator, 3, Found, &Fetched) == S_FALSE && Fetched == 2 && Found[2] == NULL);
    IEnumNetCfgBindingPath_Release(Enumerator);
    INetCfgBindingPath_Release(Found[1]);
    INetCfgComponentBindings_Release(Bindings);

    /* The path keeps the configuration */
    INetCfgLock_Release(Lock);
    HOST_CHECK(INetCfg_Release(Configuration) != 0);
    CHECK_TEXT(INetCfgBindingPath_GetPathToken, Found[0], L"lnt_server->lnt_netbt->lnt_tcpip->" CARD_PATH);
    HOST_CHECK(INetCfgBindingPath_Release(Found[0]) == 0);
    CheckNothingLeft();
}

/* Two components that bind to each other are on a path only once */
static VOID
PathCircle(VOID)
{
    INetCfgComponentBindings *Bindings;
    IEnumNetCfgBindingPath *Enumerator;
    INetCfgBindingPath *Path;

    PreparePaths();
    AddText(CLIENT L"{00000000-0000-0000-0000-000000000011}", L"ComponentId", L"lnt_one");
    AddText(CLIENT L"{00000000-0000-0000-0000-000000000011}\\Ndi\\Interfaces", L"UpperRange", L"lnt_x");
    AddText(CLIENT L"{00000000-0000-0000-0000-000000000011}\\Ndi\\Interfaces", L"LowerRange", L"lnt_y,ndis5,lnt_x");
    AddText(CLIENT L"{00000000-0000-0000-0000-000000000012}", L"ComponentId", L"lnt_two");
    AddText(CLIENT L"{00000000-0000-0000-0000-000000000012}\\Ndi\\Interfaces", L"UpperRange", L"lnt_y");
    AddText(CLIENT L"{00000000-0000-0000-0000-000000000012}\\Ndi\\Interfaces", L"LowerRange", L"lnt_x");
    Open(FALSE);
    Bindings = FindBindings(L"lnt_two");
    HOST_CHECK(INetCfgComponentBindings_EnumBindingPaths(Bindings, EBP_BELOW, &Enumerator) == S_OK);
    HOST_CHECK(IEnumNetCfgBindingPath_Next(Enumerator, 1, &Path, NULL) == S_OK);
    CHECK_TEXT(INetCfgBindingPath_GetPathToken, Path, L"lnt_two->lnt_one->" CARD_PATH);
    INetCfgBindingPath_Release(Path);
    HOST_CHECK(IEnumNetCfgBindingPath_Next(Enumerator, 1, &Path, NULL) == S_FALSE && Path == NULL);
    IEnumNetCfgBindingPath_Release(Enumerator);
    INetCfgComponentBindings_Release(Bindings);
    Close();
}

static VOID
Reconfiguration(VOID)
{
    INetCfgPnpReconfigCallback *Callback;

    Open(FALSE);
    HOST_CHECK(INetCfg_QueryInterface(Configuration, &IID_INetCfgPnpReconfigCallback, (PVOID *)&Callback) == S_OK);
    HOST_CHECK(INetCfgPnpReconfigCallback_SendPnpReconfig(Callback, (NCPNP_RECONFIG_LAYER)9, L"LntTcp", L"card", NULL, 0) == E_INVALIDARG);
    HOST_CHECK(FAILED(INetCfgPnpReconfigCallback_SendPnpReconfig(Callback, NCRL_NDIS, L"LntTcp", L"card", NULL, 0)));
    INetCfgPnpReconfigCallback_Release(Callback);
    Close();
}

/* Every allocation fails once */
static VOID
NoMemory(VOID)
{
    HRESULT hr = E_OUTOFMEMORY;
    LONG Number;

    for (Number = 0; hr != S_OK && Number < 500; Number++)
    {
        FailAllocation = Number;
        Configuration = UNTOUCHED;
        hr = INetCfg_Constructor(NULL, &IID_INetCfg, (PVOID *)&Configuration);
        if (hr == S_OK)
        {
            hr = INetCfg_Initialize(Configuration, NULL);
            if (hr != S_OK)
                HOST_CHECK(INetCfg_Uninitialize(Configuration) == NETCFG_E_NOT_INITIALIZED);
            HOST_CHECK(INetCfg_Release(Configuration) == 0);
        }
        else
        {
            HOST_CHECK(Configuration == NULL);
        }
        HOST_CHECK_MSG(hr == S_OK || hr == E_OUTOFMEMORY, "%d: %x", Number, hr);
        HOST_CHECK_MSG(hr == E_OUTOFMEMORY || FailAllocation >= 0, "%d: a failure was not reported", Number);
        CheckNothingLeft();
    }
    HOST_CHECK(Number > 30 && Number < 500);
}

static const WORLD_CASE Cases[] =
{
    { "enumerator", EnumeratorGoesAway }, { "component keeps configuration", ComponentKeepsConfiguration },
    { "lock queries", LockQueries }, { "lock states", LockStates }, { "configuration states", ConfigurationStates },
    { "searches", Searches }, { "lists", Lists }, { "enumerator steps", EnumeratorSteps }, { "names", Names },
    { "damaged", Damaged }, { "long names", LongNames }, { "adapters", Adapters }, { "unfinished adapters", UnfinishedAdapters },
    { "other keys", OtherKeys }, { "rename", Rename }, { "parameters", Parameters },
    { "closed", Closed }, { "notify object", NotifyObject }, { "property pages", PropertyPages }, { "ranges", Ranges },
    { "links", Links }, { "circle", Circle }, { "paths", Paths }, { "path states", PathStates }, { "path circle", PathCircle },
    { "reconfiguration", Reconfiguration }, { "no memory", NoMemory },
};

int
main(void)
{
    RunCases(Cases, ARRAYSIZE(Cases), Prepare);
    return HOST_CHECK_DONE();
}
