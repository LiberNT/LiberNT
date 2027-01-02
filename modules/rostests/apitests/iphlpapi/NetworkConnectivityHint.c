/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the network connectivity hints and their notification
 * COPYRIGHT:   Copyright 2026 Piery Garot <piery@garot.net>
 */

#include <apitest.h>
#include <winsock2.h>
#include <ws2ipdef.h>
#include <iphlpapi.h>
#include <netioapi.h>

typedef VOID (WINAPI *PHINT_CALLBACK)(PVOID, NL_NETWORK_CONNECTIVITY_HINT);
typedef DWORD (WINAPI *PGET_HINT)(NL_NETWORK_CONNECTIVITY_HINT *);
typedef DWORD (WINAPI *PGET_INTERFACE_HINT)(NET_IFINDEX, NL_NETWORK_CONNECTIVITY_HINT *);
typedef DWORD (WINAPI *PNOTIFY_HINT)(PHINT_CALLBACK, PVOID, BOOLEAN, PHANDLE);

typedef struct _GUARDED_HINT
{
    NL_NETWORK_CONNECTIVITY_HINT Hint;
    ULONG Guard;
} GUARDED_HINT;

typedef struct _CALLBACK_STATE
{
    HANDLE Event;
    LONG Calls;
    DWORD ThreadId;
    NL_NETWORK_CONNECTIVITY_HINT Hint;
} CALLBACK_STATE;

static PGET_HINT GetHint;
static PGET_INTERFACE_HINT GetInterfaceHint;
static PNOTIFY_HINT NotifyHint;

static VOID WINAPI
HintCallback(PVOID Context, NL_NETWORK_CONNECTIVITY_HINT Hint)
{
    CALLBACK_STATE *State = Context;

    if (InterlockedIncrement(&State->Calls) == 1)
    {
        State->ThreadId = GetCurrentThreadId();
        State->Hint = Hint;
        SetEvent(State->Event);
    }
}

static VOID
CheckHint(const NL_NETWORK_CONNECTIVITY_HINT *Hint, const char *Name)
{
    ok(Hint->ConnectivityLevel >= NetworkConnectivityLevelHintNone &&
       Hint->ConnectivityLevel <= NetworkConnectivityLevelHintConstrainedInternetAccess,
       "%s: level %d\n", Name, Hint->ConnectivityLevel);
    ok(Hint->ConnectivityCost <= NetworkConnectivityCostHintVariable, "%s: cost %d\n", Name, Hint->ConnectivityCost);
    ok(Hint->ApproachingDataLimit <= TRUE, "%s: ApproachingDataLimit %u\n", Name, Hint->ApproachingDataLimit);
    ok(Hint->OverDataLimit <= TRUE, "%s: OverDataLimit %u\n", Name, Hint->OverDataLimit);
    ok(Hint->Roaming <= TRUE, "%s: Roaming %u\n", Name, Hint->Roaming);
}

static VOID
CheckMissingInterface(NET_IFINDEX Index, const char *Name)
{
    static const NL_NETWORK_CONNECTIVITY_HINT Zero;
    GUARDED_HINT Buffer;
    DWORD Status;

    memset(&Buffer, 0xCC, sizeof(Buffer));
    Status = GetInterfaceHint(Index, &Buffer.Hint);
    ok(Status == ERROR_FILE_NOT_FOUND, "%s: status %lu\n", Name, Status);
    ok(!memcmp(&Buffer.Hint, &Zero, sizeof(Zero)), "%s: the hint is not cleared\n", Name);
    ok(Buffer.Guard == 0xCCCCCCCC, "%s: wrote past the hint\n", Name);
}

static BOOL
HasIpInterface(NET_IFINDEX Index)
{
    MIB_IPINTERFACE_ROW Row;

    InitializeIpInterfaceEntry(&Row);
    Row.Family = AF_INET;
    Row.InterfaceIndex = Index;
    if (GetIpInterfaceEntry(&Row) == NO_ERROR)
        return TRUE;
    InitializeIpInterfaceEntry(&Row);
    Row.Family = AF_INET6;
    Row.InterfaceIndex = Index;
    return GetIpInterfaceEntry(&Row) == NO_ERROR;
}

static VOID
TestInterfaces(VOID)
{
    NL_NETWORK_CONNECTIVITY_HINT Before, Hint, After;
    BOOL Internet = FALSE, Local = FALSE, Connected = FALSE;
    PMIB_IF_TABLE2 Table = NULL;
    DWORD Status;
    ULONG i;

    Status = GetHint(&Before);
    ok(Status == NO_ERROR, "Status %lu\n", Status);
    Status = GetIfTable2(&Table);
    ok(Status == NO_ERROR, "GetIfTable2 returned %lu\n", Status);
    if (Status != NO_ERROR)
        return;

    for (i = 0; i < Table->NumEntries; i++)
    {
        const MIB_IF_ROW2 *Row = &Table->Table[i];

        if (Row->Type == IF_TYPE_SOFTWARE_LOOPBACK)
        {
            CheckMissingInterface(Row->InterfaceIndex, "loopback");
            continue;
        }
        if (Row->InterfaceAndOperStatusFlags.FilterInterface)
            continue;
        if (Row->OperStatus != IfOperStatusUp)
        {
            CheckMissingInterface(Row->InterfaceIndex, "disconnected");
            continue;
        }
        if (!HasIpInterface(Row->InterfaceIndex))
            continue;
        Status = GetInterfaceHint(Row->InterfaceIndex, &Hint);
        ok(Status == NO_ERROR, "Interface %lu: status %lu\n", Row->InterfaceIndex, Status);
        if (Status != NO_ERROR)
            continue;
        CheckHint(&Hint, "interface");
        Connected = TRUE;
        Internet |= Hint.ConnectivityLevel == NetworkConnectivityLevelHintInternetAccess;
        Local |= Hint.ConnectivityLevel >= NetworkConnectivityLevelHintLocalAccess;
    }
    FreeMibTable(Table);

    Status = GetHint(&After);
    ok(Status == NO_ERROR, "Status %lu\n", Status);
    if (memcmp(&Before, &After, sizeof(After)))
    {
        skip("The network changed during the test\n");
        return;
    }
    ok(After.ConnectivityLevel != NetworkConnectivityLevelHintConstrainedInternetAccess, "Aggregate level %d\n", After.ConnectivityLevel);
    if (Internet)
        ok(After.ConnectivityLevel == NetworkConnectivityLevelHintInternetAccess, "Aggregate level %d\n", After.ConnectivityLevel);
    else if (Local)
        ok(After.ConnectivityLevel == NetworkConnectivityLevelHintLocalAccess, "Aggregate level %d\n", After.ConnectivityLevel);
    else
        ok(After.ConnectivityLevel == NetworkConnectivityLevelHintNone, "Aggregate level %d\n", After.ConnectivityLevel);
    ok((After.ConnectivityCost != NetworkConnectivityCostHintUnknown) == Connected, "Aggregate cost %d, connected %d\n",
       After.ConnectivityCost, Connected);
}

static VOID
TestNotification(VOID)
{
    CALLBACK_STATE State = {0}, Silent = {0};
    NL_NETWORK_CONNECTIVITY_HINT Before, After;
    HANDLE Handle, Second;
    DWORD Status;

    State.Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    Silent.Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(State.Event != NULL && Silent.Event != NULL, "CreateEventW failed with %lu\n", GetLastError());

    GetHint(&Before);
    Second = NULL;
    Status = NotifyHint(HintCallback, &Silent, FALSE, &Second);
    ok(Status == NO_ERROR, "Status %lu\n", Status);
    ok(Second != NULL, "No handle\n");
    Handle = NULL;
    Status = NotifyHint(HintCallback, &State, TRUE, &Handle);
    ok(Status == NO_ERROR, "Status %lu\n", Status);
    ok(Handle != NULL, "No handle\n");
    if (Status == NO_ERROR)
    {
        WaitForSingleObject(State.Event, INFINITE);
        Status = CancelMibChangeNotify2(Handle);
        ok(Status == NO_ERROR, "Status %lu\n", Status);
        ok(State.ThreadId != GetCurrentThreadId(), "The callback ran on the calling thread\n");
        CheckHint(&State.Hint, "callback");
    }
    Status = CancelMibChangeNotify2(Second);
    ok(Status == NO_ERROR, "Status %lu\n", Status);
    GetHint(&After);
    if (!memcmp(&Before, &After, sizeof(After)))
    {
        ok(State.Calls == 1, "%ld calls\n", State.Calls);
        ok(!memcmp(&State.Hint, &After, sizeof(After)), "The callback received level %d and cost %d\n",
           State.Hint.ConnectivityLevel, State.Hint.ConnectivityCost);
        ok(Silent.Calls == 0, "%ld calls without initial notification\n", Silent.Calls);
    }
    else
    {
        skip("The network changed during the test\n");
    }

    Handle = NULL;
    Status = NotifyHint(NULL, NULL, FALSE, &Handle);
    ok(Status == NO_ERROR, "Status %lu\n", Status);
    ok(Handle != NULL, "No handle\n");
    Second = NULL;
    Status = NotifyHint(NULL, NULL, TRUE, &Second);
    ok(Status == NO_ERROR, "Status %lu\n", Status);
    ok(Second != NULL && Second != Handle, "Handles %p and %p\n", Handle, Second);
    Status = CancelMibChangeNotify2(Handle);
    ok(Status == NO_ERROR, "Status %lu\n", Status);
    Status = CancelMibChangeNotify2(Second);
    ok(Status == NO_ERROR, "Status %lu\n", Status);

    CloseHandle(State.Event);
    CloseHandle(Silent.Event);
}

START_TEST(NetworkConnectivityHint)
{
    HMODULE Module = GetModuleHandleW(L"iphlpapi.dll");
    GUARDED_HINT Buffer;
    DWORD Status;

    GetHint = (PGET_HINT)GetProcAddress(Module, "GetNetworkConnectivityHint");
    GetInterfaceHint = (PGET_INTERFACE_HINT)GetProcAddress(Module, "GetNetworkConnectivityHintForInterface");
    NotifyHint = (PNOTIFY_HINT)GetProcAddress(Module, "NotifyNetworkConnectivityHintChange");
    ok(GetHint != NULL, "GetNetworkConnectivityHint is missing\n");
    ok(GetInterfaceHint != NULL, "GetNetworkConnectivityHintForInterface is missing\n");
    ok(NotifyHint != NULL, "NotifyNetworkConnectivityHintChange is missing\n");
    if (!GetHint || !GetInterfaceHint || !NotifyHint)
        return;

    memset(&Buffer, 0xCC, sizeof(Buffer));
    Status = GetHint(&Buffer.Hint);
    ok(Status == NO_ERROR, "Status %lu\n", Status);
    ok(Buffer.Guard == 0xCCCCCCCC, "Wrote past the hint\n");
    CheckHint(&Buffer.Hint, "aggregate");

    CheckMissingInterface(0, "index 0");
    CheckMissingInterface(0xFFFFFFFF, "index -1");
    TestInterfaces();
    TestNotification();
}
