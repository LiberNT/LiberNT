/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that INetCfg::Apply reports a default route that was lost
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#undef NDEBUG
#include <arpa/inet.h>
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include <wchar.h>

#define WINAPI
#define VOID void
#define ERR(...) ((void)0)
#define TRACE(...) ((void)0)
#define FAILED(hr) ((hr) < 0)
#define SUCCEEDED(hr) ((hr) >= 0)
#define HRESULT_FROM_WIN32(Error) ((HRESULT)((Error) ? ((Error) & 0xFFFF) | 0x80070000u : 0))
#define _swprintf(Buffer, ...) swprintf(Buffer, sizeof(Buffer) / sizeof(*(Buffer)), __VA_ARGS__)

typedef int32_t HRESULT, BOOL;
typedef uint32_t DWORD, ULONG, UINT;
typedef uint8_t *LPBYTE;
typedef wchar_t WCHAR, *LPOLESTR;
typedef void *HKEY, *SC_HANDLE;
typedef struct { int Unused; } SERVICE_STATUS;
typedef struct { DWORD Value; } CLSID;
typedef struct { DWORD IpAddress; union { DWORD SubnetMask; } u; ULONG NTEContext; } IP_ADDR;
typedef struct AdapterSettings
{
    struct AdapterSettings *pNext;
    const WCHAR *AdapterName;
    DWORD Index;
    IP_ADDR *OldIp, *NewIp;
    UINT OldDhcpEnabled, NewDhcpEnabled;
} AdapterSettings;
typedef struct { int Unused; } INetCfgPnpReconfigCallback, INetCfg;
typedef struct { int Unused; } INetCfgComponentControl;
typedef struct { INetCfgComponentControl Control; AdapterSettings *pAdapterListHead; } TcpipConfNotifyImpl;
typedef struct NetCfgComponentItem
{
    WCHAR *szDisplayName;
    CLSID InstanceId;
    BOOL bChanged;
    INetCfgComponentControl *pControl;
    struct NetCfgComponentItem *pNext;
} NetCfgComponentItem;
typedef struct
{
    INetCfg Interface;
    int lpVtblPnpReconfigCallback;
    BOOL bInitialized;
    NetCfgComponentItem *pNet, *pClient, *pService, *pProtocol;
} INetCfgImpl;

enum { FALSE, TRUE };
enum { NO_ERROR, ERROR_SUCCESS = 0, NOERROR = 0, S_OK = 0, ERROR_ACCESS_DENIED = 5, ERROR_GEN_FAILURE = 31 };
enum { KEY_READ, REG_SZ, SC_MANAGER_CONNECT, SERVICE_PAUSE_CONTINUE, SERVICE_CONTROL_PARAMCHANGE };
#define NETCFG_E_NOT_INITIALIZED ((HRESULT)0x8004A020)
#define HKEY_LOCAL_MACHINE NULL

static const CLSID GUID_DEVCLASS_NET = { 1 }, GUID_DEVCLASS_NETCLIENT = { 2 };
static const CLSID GUID_DEVCLASS_NETSERVICE = { 3 }, GUID_DEVCLASS_NETTRANS = { 4 };
static DWORD ReplaceError[3], LostError[3], Replaced, Registry;

#define IsEqualGUID(a, b) ((a)->Value == (b)->Value)
#define StringFromCLSID(Id, String) ((void)(Id), *(String) = NULL, !NOERROR)
#define CoTaskMemFree(Memory) ((void)(Memory))
#define RegOpenKeyExW(Key, Name, Options, Access, Result) ((void)(Name), *(Result) = NULL, !ERROR_SUCCESS)
#define RegSetValueExW(Key, Name, Reserved, Type, Data, Size) ((void)(Data))
#define RegCloseKey(Key) ((void)(Key))
#define DeleteIPAddress(Context) ((void)(Context))
#define AddIPAddress(Address, Mask, Index, Context, Instance) ((void)(Context), (void)(Instance))
#define DhcpCApiInitialize(Version) (*(Version) = 0, !NO_ERROR)
#define DhcpStaticRefreshParams(Index, Address, Mask) ((void)(Index))
#define DhcpCApiCleanup() ((void)0)
#define DhcpNotifyConfigChange(Server, Name, New, Index, Address, Mask, Action) ((void)(Name))
#define IpAddressesChanged(Adapter) FALSE
#define GatewaysChanged(Adapter) TRUE
#define NameServersChanged(Adapter) FALSE
#define OpenSCManagerW(Machine, Database, Access) NULL
#define OpenServiceW(Manager, Name, Access) NULL
#define ControlService(Service, Control, Status) ((void)(Status))
#define CloseServiceHandle(Handle) ((void)(Handle))

static DWORD ReplaceDefaultRoute(const AdapterSettings *Adapter, DWORD *RestoreError)
{
    Replaced++;
    *RestoreError = LostError[Adapter->Index];
    return ReplaceError[Adapter->Index];
}

#include "apply-component.h"

static HRESULT INetCfgComponentControl_ApplyRegistryChanges(INetCfgComponentControl *Control)
{
    (void)Control;
    Registry++;
    return S_OK;
}

#define INetCfgComponentControl_ApplyPnpChanges INetCfgComponentControl_fnApplyPnpChanges
#define INetCfgComponentControl_CancelChanges(Control) ((void)(Control))

#include "apply-changes.h"

static HRESULT Apply(void)
{
    AdapterSettings Second = { NULL, L"b", 2 }, First = { &Second, L"a", 1 };
    TcpipConfNotifyImpl Tcpip = { { 0 }, &First }, Other = { { 0 }, NULL };
    NetCfgComponentItem Last = { NULL, { 0 }, TRUE, &Other.Control, NULL };
    NetCfgComponentItem Protocol = { NULL, { 0 }, TRUE, &Tcpip.Control, &Last };
    INetCfgImpl Config = { { 0 }, 0, TRUE, NULL, NULL, NULL, &Protocol };
    HRESULT hr;

    Replaced = Registry = 0;
    hr = INetCfg_fnApply(&Config.Interface);
    assert(Replaced == 2 && Registry == 2);
    assert(!Protocol.bChanged && !Last.bChanged);
    return hr;
}

int main(void)
{
    assert(Apply() == S_OK);

    ReplaceError[1] = ERROR_ACCESS_DENIED;
    assert(Apply() == S_OK);

    LostError[1] = ERROR_GEN_FAILURE;
    assert(Apply() == HRESULT_FROM_WIN32(ERROR_GEN_FAILURE));

    ReplaceError[2] = LostError[2] = ERROR_ACCESS_DENIED;
    assert(Apply() == HRESULT_FROM_WIN32(ERROR_GEN_FAILURE));

    ReplaceError[1] = LostError[1] = NO_ERROR;
    assert(Apply() == HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED));
    return 0;
}
