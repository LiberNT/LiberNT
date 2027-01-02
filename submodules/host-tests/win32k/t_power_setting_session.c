/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     A power setting reaches the session that watches it from a system thread that is in no session
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kbase/power.c"
#include <libernt/lntspi.h>
#include <hostrt.h>
#include "session.h"

W32K_DECLARE_SESSION_PART(W32kPowerSession);
BOOLEAN W32kRegisterPowerNotify(_Inout_ PLNTPOWERNOTIFY Request);
BOOLEAN W32kUnregisterPowerNotify(_In_ const LNTPOWERNOTIFY *Request);

static const PCW32K_SESSION_PART HostFullParts[] = { &W32kPowerSessionPart };
static const GUID Watched = { 0x3a1c52d4, 0x91b7, 0x4c0e, { 0x8d, 0x21, 0x6b, 0x0f, 0x44, 0x9e, 0x17, 0xc3 } };

W32K_FULL_CALLBACKS W32kFullCallbacks;
static W32K_SESSION Sessions[2];
static PVOID FullStates[2];
static ULONG Current;
static BOOLEAN Locked;
static W32K_PROCESS Process;
static PPOWER_SETTING_CALLBACK Callbacks[2];
static PVOID Contexts[2];
static ULONG Registered;
static ULONG Unregistered;

PW32K_SESSION W32kCurrentSession(VOID)
{
    HOST_CHECK_MSG(!HostSessionDetached, "a thread outside every session asks for its session");
    return &Sessions[Current];
}

BOOLEAN NTAPI W32kIsUserLocked(VOID) { return Locked; }
BOOLEAN NTAPI W32kIsUserLockedExclusive(VOID) { return Locked; }
PW32K_PROCESS NTAPI W32kGetCurrentProcess(VOID) { return &Process; }
VOID NTAPI W32kSetLastError(DWORD Error) { HOST_CHECK_MSG(FALSE, "error %lu", (unsigned long)Error); }

NTSTATUS NTAPI PoRegisterPowerSettingCallback(PDEVICE_OBJECT DeviceObject, LPCGUID SettingGuid, PPOWER_SETTING_CALLBACK Callback,
                                              PVOID Context, PVOID *Handle)
{
    HOST_CHECK(IsEqualGUID(SettingGuid, &Watched));
    HOST_CHECK(Registered < RTL_NUMBER_OF(Callbacks));
    Callbacks[Registered] = Callback;
    Contexts[Registered] = Context;
    *Handle = &Callbacks[Registered++];
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI PoUnregisterPowerSettingCallback(PVOID Handle)
{
    HOST_CHECK(Handle == &Callbacks[Unregistered]);
    Unregistered++;
    return STATUS_SUCCESS;
}

static VOID EnterSession(ULONG Index)
{
    Current = Index;
    HostSessionState.FullState = FullStates[Index];
}

static VOID CheckRequest(ULONG Index, ULONG Expected)
{
    PW32K_POWER_REQUEST Request;

    EnterSession(Index);
    HOST_CHECK_MSG(!IsListEmpty(&Sessions[Index].PowerRequests), "session %u got nothing", (unsigned)Index);
    if (IsListEmpty(&Sessions[Index].PowerRequests))
        return;
    Request = CONTAINING_RECORD(RemoveHeadList(&Sessions[Index].PowerRequests), W32K_POWER_REQUEST, Link);
    HOST_CHECK(Request->Event == W32K_POWER_REQUEST_SETTING && Request->Cookie == 0 && Request->HasValue);
    HOST_CHECK(IsEqualGUID(&Request->Setting, &Watched));
    HOST_CHECK(Request->Length == sizeof(Expected) && *(PULONG)Request->Value == Expected);
    HOST_CHECK_MSG(IsListEmpty(&Sessions[Index].PowerRequests), "session %u got more than its own value", (unsigned)Index);
    W32kCompletePowerRequest(Request);
}

int main(void)
{
    LNTPOWERNOTIFY Requests[2] = { { sizeof(LNTPOWERNOTIFY) }, { sizeof(LNTPOWERNOTIFY) } };
    KEVENT Events[2];
    ULONG Values[2] = { 0x1234, 0x5678 };
    ULONG Index;

    for (Index = 0; Index < 2; Index++)
    {
        FullStates[Index] = HOST_SESSION_AREA(HostFullParts);
        ExInitializeFastMutex(&Sessions[Index].PowerRequestLock);
        InitializeListHead(&Sessions[Index].PowerRequests);
        KeInitializeEvent(&Events[Index], NotificationEvent, FALSE);
        EnterSession(Index);
        W32kSetPowerRequestEvent(&Events[Index]);
        Requests[Index].Setting = Watched;
        Locked = TRUE;
        HOST_CHECK(W32kRegisterPowerNotify(&Requests[Index]));
        Locked = FALSE;
    }
    HOST_CHECK(Registered == 2);

    HostSessionDetached = TRUE;
    for (Index = 0; Index < 2; Index++)
        HOST_CHECK(Callbacks[Index](&Watched, &Values[Index], sizeof(Values[Index]), Contexts[Index]) == STATUS_SUCCESS);
    HostSessionDetached = FALSE;

    for (Index = 0; Index < 2; Index++)
    {
        HOST_CHECK_MSG(KeReadStateEvent(&Events[Index]) != 0, "session %u is not woken", (unsigned)Index);
        CheckRequest(Index, Values[Index]);
        Locked = TRUE;
        HOST_CHECK(W32kUnregisterPowerNotify(&Requests[Index]));
        Locked = FALSE;
    }
    HOST_CHECK(Unregistered == 2);
    return HOST_CHECK_DONE();
}
