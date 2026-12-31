/*
 * PROJECT:     LiberNT Windows Firewall service
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Windows Firewall service lifecycle and policy reload orchestration
 * COPYRIGHT:   Copyright 2026 Ostap Brehin <osbre@protonmail.com>
 */

#define COBJMACROS
#include <winsock2.h>
#include <windows.h>
#include <winsvc.h>
#include <rpc.h>
#include <fwpmu.h>
#include <ws2ipdef.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <objbase.h>
#include <netlistmgr.h>
#include <stdlib.h>

#include "mpssvc_policy.h"

#define MPS_SERVICE_NAME L"MpsSvc"
#define MPS_POLICY_KEY L"SYSTEM\\CurrentControlSet\\Services\\SharedAccess\\Parameters\\FirewallPolicy"
#define MPS_NETWORKS_KEY L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\NetworkList\\Profiles"
#define MPS_MAX_RULES 4096
#define MPS_LISTEN_INTERVAL 1000

static SERVICE_STATUS_HANDLE MpsStatusHandle;
static SERVICE_STATUS MpsStatus;
static HANDLE MpsStopEvent;

static VOID
MpsReportStatus(
    _In_ DWORD State,
    _In_ DWORD Error)
{
    MpsStatus.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
    MpsStatus.dwCurrentState = State;
    MpsStatus.dwWin32ExitCode = Error;
    MpsStatus.dwServiceSpecificExitCode = 0;
    MpsStatus.dwControlsAccepted = State == SERVICE_RUNNING ? SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN : 0;
    MpsStatus.dwCheckPoint = 0;
    MpsStatus.dwWaitHint = 0;
    SetServiceStatus(MpsStatusHandle, &MpsStatus);
}

static DWORD WINAPI
MpsControlHandler(
    _In_ DWORD Control,
    _In_ DWORD EventType,
    _In_opt_ LPVOID EventData,
    _In_opt_ LPVOID Context)
{
    UNREFERENCED_PARAMETER(EventType);
    UNREFERENCED_PARAMETER(EventData);
    UNREFERENCED_PARAMETER(Context);

    if (Control == SERVICE_CONTROL_STOP || Control == SERVICE_CONTROL_SHUTDOWN)
    {
        MpsReportStatus(SERVICE_STOP_PENDING, NO_ERROR);
        if (!SetEvent(MpsStopEvent))
            return GetLastError();
        return NO_ERROR;
    }

    if (Control == SERVICE_CONTROL_INTERROGATE)
    {
        SetServiceStatus(MpsStatusHandle, &MpsStatus);
        return NO_ERROR;
    }

    return ERROR_CALL_NOT_IMPLEMENTED;
}

static DWORD
MpsOpenEngine(
    _In_ UINT32 Flags,
    _Out_ HANDLE *Engine)
{
    FWPM_SESSION0 Session;

    ZeroMemory(&Session, sizeof(Session));
    Session.flags = Flags;
    return FwpmEngineOpen0(NULL, RPC_C_AUTHN_WINNT, NULL, &Session, Engine);
}

static DWORD
MpsAddSubLayer(VOID)
{
    HANDLE Engine;
    DWORD Error;

    Error = MpsOpenEngine(0, &Engine);
    if (Error != ERROR_SUCCESS)
        return Error;

    Error = MpsAddFirewallSubLayer(Engine, &FWPM_SUBLAYER_MPSSVC_WF);
    FwpmEngineClose0(Engine);
    return Error;
}

static ULONG
MpsGetCategoryProfile(
    _In_ INetwork *Network)
{
    NLM_NETWORK_CATEGORY Category;

    if (FAILED(INetwork_GetCategory(Network, &Category)) || Category == NLM_NETWORK_CATEGORY_PUBLIC)
        return MPS_PROFILE_PUBLIC;
    return Category == NLM_NETWORK_CATEGORY_PRIVATE ? MPS_PROFILE_PRIVATE : MPS_PROFILE_DOMAIN;
}

static VOID
MpsGetInterfaces(
    _In_ INetworkListManager *Manager,
    _Out_ MPS_INTERFACES *Interfaces)
{
    IEnumNetworkConnections *Connections;
    INetworkConnection *Connection;
    ULONG Fetched;

    Interfaces->Count = 0;
    if (INetworkListManager_GetNetworkConnections(Manager, &Connections) != S_OK)
        return;
    while (Interfaces->Count < MPS_MAX_INTERFACES &&
           IEnumNetworkConnections_Next(Connections, 1, &Connection, &Fetched) == S_OK)
    {
        INetwork *Network;
        NET_LUID Luid;
        NET_IFINDEX Index;
        GUID Adapter;

        if (SUCCEEDED(INetworkConnection_GetAdapterId(Connection, &Adapter)) &&
            ConvertInterfaceGuidToLuid(&Adapter, &Luid) == NO_ERROR &&
            ConvertInterfaceLuidToIndex(&Luid, &Index) == NO_ERROR &&
            SUCCEEDED(INetworkConnection_GetNetwork(Connection, &Network)))
        {
            Interfaces->Entries[Interfaces->Count].Profile = MpsGetCategoryProfile(Network);
            Interfaces->Entries[Interfaces->Count].Index = Index;
            Interfaces->Count++;
            INetwork_Release(Network);
        }
        INetworkConnection_Release(Connection);
    }
    IEnumNetworkConnections_Release(Connections);
}

static ULONG
MpsGetCurrentProfiles(
    _Out_ MPS_INTERFACES *Interfaces)
{
    INetworkListManager *Manager;
    IEnumNetworks *Networks;
    INetwork *Network;
    ULONG Profiles = 0;
    ULONG Fetched;

    Interfaces->Count = 0;
    if (FAILED(CoCreateInstance(&CLSID_NetworkListManager, NULL, CLSCTX_ALL,
                                &IID_INetworkListManager, (void **)&Manager)))
        return MPS_PROFILE_PUBLIC;

    if (INetworkListManager_GetNetworks(Manager, NLM_ENUM_NETWORK_CONNECTED, &Networks) == S_OK)
    {
        while (IEnumNetworks_Next(Networks, 1, &Network, &Fetched) == S_OK)
        {
            Profiles |= MpsGetCategoryProfile(Network);
            INetwork_Release(Network);
        }
        IEnumNetworks_Release(Networks);
    }
    MpsGetInterfaces(Manager, Interfaces);
    INetworkListManager_Release(Manager);
    return Profiles != 0 ? Profiles : MPS_PROFILE_PUBLIC;
}

static DWORD
MpsOpenAndLoadEngine(
    _In_ HKEY PolicyKey,
    _In_ ULONG Profiles,
    _In_ const MPS_INTERFACES *Interfaces,
    _Out_ HANDLE *Engine)
{
    HANDLE NewEngine = NULL;
    DWORD Error;

    *Engine = NULL;

    Error = MpsOpenEngine(FWPM_SESSION_FLAG_DYNAMIC, &NewEngine);
    if (Error != ERROR_SUCCESS)
        return Error;

    Error = MpsAddLoopbackPermit(NewEngine, &FWPM_SUBLAYER_MPSSVC_WF);
    if (Error == ERROR_SUCCESS)
        Error = MpsLoadFirewallPolicy(NewEngine, &FWPM_SUBLAYER_MPSSVC_WF, PolicyKey, Profiles, Interfaces);

    if (Error != ERROR_SUCCESS)
    {
        FwpmEngineClose0(NewEngine);
        return Error;
    }

    *Engine = NewEngine;
    return ERROR_SUCCESS;
}

static VOID
MpsWatchKey(
    _In_opt_ HKEY Key,
    _In_ HANDLE Event)
{
    if (Key != NULL)
        RegNotifyChangeKeyValue(Key, TRUE, REG_NOTIFY_CHANGE_NAME | REG_NOTIFY_CHANGE_LAST_SET, Event, TRUE);
}

static VOID
MpsHandleDrop(
    _In_ HKEY PolicyKey,
    _In_ ULONG Profiles,
    _In_ const struct FWPM_NET_EVENT0_ *Event)
{
    WCHAR Path[MAX_PATH], Final[MAX_PATH + 4];
    HANDLE File;
    DWORD Length;

    if (!MpsGetDroppedProgram(Event, Path, ARRAYSIZE(Path)))
        return;
    File = CreateFileW(Path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return;
    Length = GetFinalPathNameByHandleW(File, Final, ARRAYSIZE(Final), VOLUME_NAME_DOS);
    CloseHandle(File);
    if (Length > 4 && Length < ARRAYSIZE(Final) && !wcsncmp(Final, L"\\\\?\\", 4))
        lstrcpynW(Path, Final + 4, ARRAYSIZE(Path));
    MpsAskAboutProgram(PolicyKey, Path, MpsGetEndpointSession(Event), Profiles);
}

static VOID WINAPI
MpsServiceMain(
    _In_ DWORD ArgumentCount,
    _In_reads_(ArgumentCount) LPWSTR *Arguments)
{
    enum { StopWait, PolicyWait, NetworkWait, AddressWait, WaitCount };
    HANDLE Engine = NULL;
    HANDLE WaitHandles[WaitCount] = { NULL };
    HKEY PolicyKey = NULL;
    HKEY NetworksKey = NULL;
    OVERLAPPED Address;
    HANDLE AddressHandle;
    DWORD Error = ERROR_SUCCESS;
    DWORD WaitResult;
    ULONG Profiles;
    MPS_INTERFACES Interfaces;
    UINT32 Index;
    MPS_LOG_POSITION LogPosition = { 0 };
    FILETIME Now;
    BOOL ComInitialized = FALSE;

    UNREFERENCED_PARAMETER(ArgumentCount);
    UNREFERENCED_PARAMETER(Arguments);

    MpsStatusHandle = RegisterServiceCtrlHandlerExW(MPS_SERVICE_NAME,
                                                    MpsControlHandler,
                                                    NULL);
    if (MpsStatusHandle == NULL)
        return;

    MpsReportStatus(SERVICE_START_PENDING, NO_ERROR);

    for (Index = 0; Index < WaitCount; Index++)
    {
        WaitHandles[Index] = CreateEventW(NULL, Index == StopWait, FALSE, NULL);
        if (WaitHandles[Index] == NULL)
        {
            Error = GetLastError();
            goto Exit;
        }
    }
    MpsStopEvent = WaitHandles[StopWait];
    ComInitialized = SUCCEEDED(CoInitializeEx(NULL, COINIT_MULTITHREADED));

    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, MPS_POLICY_KEY, 0, KEY_READ, &PolicyKey);
    if (Error != ERROR_SUCCESS)
        goto Exit;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, MPS_NETWORKS_KEY, 0, NULL, 0, KEY_NOTIFY, NULL,
                        &NetworksKey, NULL) != ERROR_SUCCESS)
        NetworksKey = NULL;

    MpsWatchKey(PolicyKey, WaitHandles[PolicyWait]);
    MpsWatchKey(NetworksKey, WaitHandles[NetworkWait]);
    ZeroMemory(&Address, sizeof(Address));
    Address.hEvent = WaitHandles[AddressWait];
    NotifyAddrChange(&AddressHandle, &Address);

    Profiles = MpsGetCurrentProfiles(&Interfaces);
    Error = MpsAddSubLayer();
    if (Error == ERROR_SUCCESS)
        Error = MpsOpenAndLoadEngine(PolicyKey, Profiles, &Interfaces, &Engine);
    if (Error != ERROR_SUCCESS)
        goto Exit;

    GetSystemTimeAsFileTime(&Now);
    LogPosition.Drops.Time = ((UINT64)Now.dwHighDateTime << 32) | Now.dwLowDateTime;
    LogPosition.Allowed.Time = LogPosition.Drops.Time;
    LogPosition.Dropped = MpsHandleDrop;
    MpsCollectAllowed(Engine, PolicyKey, Profiles);
    MpsReportStatus(SERVICE_RUNNING, NO_ERROR);

    for (;;)
    {
        HANDLE NewEngine = NULL;
        HANDLE Handles[WaitCount + 1];
        HANDLE Prompt = MpsScanListeners(PolicyKey, Profiles);

        MpsLogEvents(Engine, PolicyKey, Profiles, &Interfaces, &LogPosition);

        CopyMemory(Handles, WaitHandles, sizeof(WaitHandles));
        Handles[WaitCount] = Prompt;
        WaitResult = WaitForMultipleObjects(Prompt != NULL ? WaitCount + 1 : WaitCount, Handles, FALSE,
                                            MPS_LISTEN_INTERVAL);
        if (WaitResult == WAIT_TIMEOUT)
            continue;
        if (Prompt != NULL && WaitResult == WAIT_OBJECT_0 + WaitCount)
        {
            MpsFinishPrompt();
            continue;
        }
        if (WaitResult == WAIT_OBJECT_0 + StopWait)
            break;
        if (WaitResult == WAIT_OBJECT_0 + PolicyWait)
            MpsWatchKey(PolicyKey, WaitHandles[PolicyWait]);
        else if (WaitResult == WAIT_OBJECT_0 + NetworkWait)
            MpsWatchKey(NetworksKey, WaitHandles[NetworkWait]);
        else if (WaitResult == WAIT_OBJECT_0 + AddressWait)
            NotifyAddrChange(&AddressHandle, &Address);
        else
        {
            Error = WaitResult == WAIT_FAILED ? GetLastError() : ERROR_GEN_FAILURE;
            break;
        }

        Profiles = MpsGetCurrentProfiles(&Interfaces);
        if (MpsOpenAndLoadEngine(PolicyKey, Profiles, &Interfaces, &NewEngine) == ERROR_SUCCESS)
        {
            MpsCollectAllowed(NewEngine, PolicyKey, Profiles);
            FwpmEngineClose0(Engine);
            Engine = NewEngine;
        }
    }

    CancelIPChangeNotify(&Address);

Exit:
    if (PolicyKey != NULL)
        RegCloseKey(PolicyKey);
    if (NetworksKey != NULL)
        RegCloseKey(NetworksKey);

    if (Engine != NULL)
    {
        DWORD CloseError = FwpmEngineClose0(Engine);
        if (Error == ERROR_SUCCESS)
            Error = CloseError;
    }

    if (ComInitialized)
        CoUninitialize();
    for (Index = 0; Index < WaitCount; Index++)
    {
        if (WaitHandles[Index] != NULL)
            CloseHandle(WaitHandles[Index]);
    }
    MpsStopEvent = NULL;
    MpsReportStatus(SERVICE_STOPPED, Error);
}

int
wmain(
    int ArgumentCount,
    wchar_t *Arguments[])
{
    SERVICE_TABLE_ENTRYW DispatchTable[] =
    {
        { (LPWSTR)MPS_SERVICE_NAME, MpsServiceMain },
        { NULL, NULL }
    };

    if (ArgumentCount == 4 && !wcscmp(Arguments[1], L"/prompt"))
        return MpsRunPrompt(wcstoul(Arguments[2], NULL, 10), Arguments[3]);

    if (!StartServiceCtrlDispatcherW(DispatchTable))
        return (int)GetLastError();

    return 0;
}
