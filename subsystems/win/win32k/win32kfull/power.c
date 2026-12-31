/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The power thread of csrss: the session's queued power requests, handled one by one
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"
#include <libernt/win32callout.h>

/* All windows together get this long to answer a power message; the rest is told without waiting */
#define W32K_POWER_ANSWER_TIME 2000

/* The value the power manager last gave for a setting it owns */
typedef struct _W32K_POWER_SETTING
{
    LIST_ENTRY Link;
    GUID Setting;
    PVOID Registration;
    ULONG References;
    BOOLEAN HasValue;
    ULONG Length;
    ULONG64 Value[W32K_POWER_VALUE_MAX / sizeof(ULONG64)];
} W32K_POWER_SETTING, *PW32K_POWER_SETTING;

typedef struct _W32K_POWER_NOTIFY
{
    LIST_ENTRY Link;
    PW32K_PROCESS Process;
    ULONG64 Recipient;
    BOOLEAN Service;
    ULONG Cookie;
    GUID Setting;
    /* NULL for a display setting, which the window manager answers itself */
    PW32K_POWER_SETTING Source;
} W32K_POWER_NOTIFY, *PW32K_POWER_NOTIFY;

typedef struct _W32K_POWER_DELIVERY
{
    ULONG64 Recipient;
    BOOLEAN Service;
    union
    {
        POWERBROADCAST_SETTING Setting;
        ULONG64 Align[(sizeof(POWERBROADCAST_SETTING) + W32K_POWER_VALUE_MAX + sizeof(ULONG64) - 1) / sizeof(ULONG64)];
    };
} W32K_POWER_DELIVERY, *PW32K_POWER_DELIVERY;

typedef struct _W32K_POWER_SESSION
{
    LIST_ENTRY Notifies;
    LIST_ENTRY Settings;
    ULONG LastCookie;
} W32K_POWER_SESSION, *PW32K_POWER_SESSION;

NTKERNELAPI
BOOLEAN
NTAPI
IoPnPDeliverServicePowerSetting(
    _In_ ULONG PowerNotificationCode,
    _In_ ULONG ServiceStatusHandle,
    _In_reads_bytes_(SettingSize) PVOID Setting,
    _In_ ULONG SettingSize);

static const GUID W32kGuidConsoleDisplayState = { 0x6fe69556, 0x704a, 0x47a0, { 0x8f, 0x24, 0xc2, 0x8d, 0x93, 0x6f, 0xda, 0x47 } };
static const GUID W32kGuidMonitorPowerOn = { 0x02731015, 0x4510, 0x4526, { 0x99, 0xe6, 0xe5, 0xa1, 0x7e, 0xbd, 0x1a, 0xea } };
static const GUID W32kGuidSessionDisplayStatus = { 0x2b84c20e, 0xad23, 0x4ddf, { 0x93, 0xdb, 0x05, 0xff, 0xbd, 0x7e, 0xfc, 0xa5 } };

static
VOID
NTAPI
W32kInitializePowerSession(
    _Inout_ PVOID Part)
{
    PW32K_POWER_SESSION Session = Part;

    InitializeListHead(&Session->Notifies);
    InitializeListHead(&Session->Settings);
}

W32K_DEFINE_SESSION_PART(W32kPowerSession, W32K_POWER_SESSION, W32kInitializePowerSession);

#define W32kPowerSessionOf() W32K_FULL_SESSION(W32kPowerSession, W32K_POWER_SESSION)

static
BOOLEAN
W32kDisplaySettingValue(
    _In_ const GUID *Setting,
    _Out_ PULONG Value)
{
    ULONG State = W32kGetConsoleDisplayState();

    *Value = State;
    if (IsEqualGUID(Setting, &W32kGuidConsoleDisplayState) || IsEqualGUID(Setting, &W32kGuidSessionDisplayStatus))
        return TRUE;
    if (!IsEqualGUID(Setting, &W32kGuidMonitorPowerOn))
        return FALSE;
    *Value = State != PowerMonitorOff;
    return TRUE;
}

/* The milliseconds left until the deadline, 0 once it has passed */
static
UINT
W32kPowerTimeLeft(
    _In_ ULONG64 Deadline)
{
    ULONG64 Now = KeQueryInterruptTime();

    return Now < Deadline ? (UINT)max((Deadline - Now) / 10000, 1) : 0;
}

/* Waits for the answer until the deadline; a deadline that has passed, 0 included, only leaves the message */
static
VOID
W32kSendPowerMessage(
    _In_ HWND Handle,
    _In_ WPARAM Event,
    _In_ LPARAM LParam,
    _In_ ULONG64 Deadline)
{
    UINT Left = W32kPowerTimeLeft(Deadline);

    ASSERT(W32kIsUserLockedExclusive());
    if (Left != 0)
        (VOID)W32kSendMessageTimeout(Handle, WM_POWERBROADCAST, Event, LParam, SMTO_ABORTIFHUNG, Left, NULL);
    else
        (VOID)W32kSendNotifyMessage(Handle, WM_POWERBROADCAST, Event, LParam);
}

/* Tells the program with the cookie, or without one all that follow the source; no source stands for the display settings */
static
VOID
W32kDeliverPowerSettings(
    _In_opt_ PW32K_POWER_SETTING Source,
    _In_ ULONG Cookie,
    _In_ ULONG64 Deadline)
{
    PW32K_POWER_SESSION Session = W32kPowerSessionOf();
    PW32K_POWER_DELIVERY Deliveries;
    PW32K_POWER_DELIVERY Delivery;
    PW32K_POWER_SETTING From;
    PW32K_POWER_NOTIFY Notify;
    W32K_POOL_LOCK Lock;
    PLIST_ENTRY Entry;
    ULONG Count = 0;
    ULONG Index;
    ULONG Value;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Source == NULL || Cookie == 0);

    for (Entry = Session->Notifies.Flink; Entry != &Session->Notifies; Entry = Entry->Flink)
        Count++;
    if (Count == 0)
        return;
    Deliveries = ExAllocatePoolZero(PagedPool, Count * sizeof(*Deliveries), W32K_TAG_FULL);
    if (Deliveries == NULL)
        return;

    Count = 0;
    for (Entry = Session->Notifies.Flink; Entry != &Session->Notifies; Entry = Entry->Flink)
    {
        Notify = CONTAINING_RECORD(Entry, W32K_POWER_NOTIFY, Link);
        From = Notify->Source;
        if (Cookie != 0 ? Notify->Cookie != Cookie : From != Source)
            continue;
        if (From != NULL && !From->HasValue)
            continue;
        Delivery = &Deliveries[Count++];
        Delivery->Recipient = Notify->Recipient;
        Delivery->Service = Notify->Service;
        Delivery->Setting.PowerSetting = Notify->Setting;
        if (From != NULL)
        {
            ASSERT(From->Length <= W32K_POWER_VALUE_MAX);
            Delivery->Setting.DataLength = From->Length;
            RtlCopyMemory(Delivery->Setting.Data, From->Value, From->Length);
        }
        else
        {
            (VOID)W32kDisplaySettingValue(&Notify->Setting, &Value);
            Delivery->Setting.DataLength = sizeof(Value);
            RtlCopyMemory(Delivery->Setting.Data, &Value, sizeof(Value));
        }
    }

    W32kPushPoolLock(Deliveries, W32K_TAG_FULL, &Lock);
    for (Index = 0; Index < Count; Index++)
    {
        Delivery = &Deliveries[Index];
        if (Delivery->Service)
            (VOID)IoPnPDeliverServicePowerSetting(PBT_POWERSETTINGCHANGE, (ULONG)Delivery->Recipient, &Delivery->Setting,
                                                  FIELD_OFFSET(POWERBROADCAST_SETTING, Data) + Delivery->Setting.DataLength);
        else if (W32kValidateWindow((HWND)(ULONG_PTR)Delivery->Recipient) != NULL)
            W32kSendPowerMessage((HWND)(ULONG_PTR)Delivery->Recipient, PBT_POWERSETTINGCHANGE, (LPARAM)&Delivery->Setting, Deadline);
    }
    W32kPopAndFreePoolLock(&Lock);
}

static
PW32K_POWER_SETTING
W32kFindPowerSetting(
    _In_ const GUID *Setting)
{
    PW32K_POWER_SESSION Session = W32kPowerSessionOf();
    PW32K_POWER_SETTING Source;
    PLIST_ENTRY Entry;

    ASSERT(W32kIsUserLockedExclusive());
    for (Entry = Session->Settings.Flink; Entry != &Session->Settings; Entry = Entry->Flink)
    {
        Source = CONTAINING_RECORD(Entry, W32K_POWER_SETTING, Link);
        if (IsEqualGUID(&Source->Setting, Setting))
            return Source;
    }
    return NULL;
}

/* The power manager calls this in the session that registered */
static
NTSTATUS
NTAPI
W32kPowerSettingChanged(
    _In_ LPCGUID Setting,
    _In_reads_bytes_(Length) PVOID Value,
    _In_ ULONG Length,
    _Inout_opt_ PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);

    W32kQueuePowerSetting(Setting, 0, Value, Length);
    return STATUS_SUCCESS;
}

static
VOID
W32kReleasePowerSetting(
    _In_ PW32K_POWER_SETTING Source)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Source->References != 0);

    if (--Source->References != 0)
        return;
    RemoveEntryList(&Source->Link);
    if (Source->Registration != NULL)
        (VOID)PoUnregisterPowerSettingCallback(Source->Registration);
    ExFreePoolWithTag(Source, W32K_TAG_FULL);
}

static
VOID
W32kFreePowerNotify(
    _In_ PW32K_POWER_NOTIFY Notify)
{
    ASSERT(W32kIsUserLockedExclusive());

    RemoveEntryList(&Notify->Link);
    if (Notify->Source != NULL)
        W32kReleasePowerSetting(Notify->Source);
    ExFreePoolWithTag(Notify, W32K_TAG_FULL);
}

static
PW32K_POWER_SETTING
W32kReferencePowerSetting(
    _In_ const GUID *Setting)
{
    PW32K_POWER_SETTING Source = W32kFindPowerSetting(Setting);

    if (Source != NULL)
    {
        Source->References++;
        return Source;
    }
    Source = ExAllocatePoolZero(PagedPool, sizeof(*Source), W32K_TAG_FULL);
    if (Source == NULL)
        return NULL;
    Source->Setting = *Setting;
    Source->References = 1;
    InsertTailList(&W32kPowerSessionOf()->Settings, &Source->Link);
    if (!NT_SUCCESS(PoRegisterPowerSettingCallback(NULL, &Source->Setting, W32kPowerSettingChanged, NULL, &Source->Registration)))
        Source->Registration = NULL;
    return Source;
}

BOOLEAN
W32kRegisterPowerNotify(
    _Inout_ PLNTPOWERNOTIFY Request)
{
    PW32K_POWER_SESSION Session = W32kPowerSessionOf();
    PW32K_POWER_SETTING Source = NULL;
    PW32K_POWER_NOTIFY Notify;
    ULONG Value;

    ASSERT(W32kIsUserLockedExclusive());

    Request->ulCookie = 0;
    if (Request->cbSize != sizeof(*Request) ||
        (Request->fService && IsEqualGUID(&Request->Setting, &W32kGuidSessionDisplayStatus)))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Notify = ExAllocatePoolZero(PagedPool, sizeof(*Notify), W32K_TAG_FULL);
    if (Notify != NULL && !W32kDisplaySettingValue(&Request->Setting, &Value))
    {
        Source = W32kReferencePowerSetting(&Request->Setting);
        if (Source == NULL)
        {
            ExFreePoolWithTag(Notify, W32K_TAG_FULL);
            Notify = NULL;
        }
    }
    if (Notify == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }

    if (++Session->LastCookie == 0)
        Session->LastCookie = 1;
    Notify->Process = W32kGetCurrentProcess();
    Notify->Recipient = Request->ullRecipient;
    Notify->Service = Request->fService != FALSE;
    Notify->Cookie = Session->LastCookie;
    Notify->Setting = Request->Setting;
    Notify->Source = Source;
    ASSERT(Notify->Process != NULL);
    InsertTailList(&Session->Notifies, &Notify->Link);
    Request->ulCookie = Notify->Cookie;

    /* A new callback reports its first value itself */
    if (Source == NULL || Source->HasValue)
        W32kQueuePowerSetting(&Notify->Setting, Notify->Cookie, NULL, 0);
    return TRUE;
}

BOOLEAN
W32kUnregisterPowerNotify(
    _In_ const LNTPOWERNOTIFY *Request)
{
    PW32K_POWER_SESSION Session = W32kPowerSessionOf();
    PW32K_POWER_NOTIFY Notify;
    PLIST_ENTRY Entry;

    ASSERT(W32kIsUserLockedExclusive());

    for (Entry = Session->Notifies.Flink; Entry != &Session->Notifies; Entry = Entry->Flink)
    {
        Notify = CONTAINING_RECORD(Entry, W32K_POWER_NOTIFY, Link);
        if (Notify->Cookie == Request->ulCookie && Notify->Process == W32kGetCurrentProcess())
        {
            W32kFreePowerNotify(Notify);
            return TRUE;
        }
    }
    W32kSetLastError(ERROR_INVALID_PARAMETER);
    return FALSE;
}

VOID
W32kPowerProcessExit(
    _In_ PW32K_PROCESS W32Process)
{
    PW32K_POWER_SESSION Session = W32kPowerSessionOf();
    PW32K_POWER_NOTIFY Notify;
    PLIST_ENTRY Entry;

    ASSERT(W32kIsUserLockedExclusive());

    Entry = Session->Notifies.Flink;
    while (Entry != &Session->Notifies)
    {
        Notify = CONTAINING_RECORD(Entry, W32K_POWER_NOTIFY, Link);
        Entry = Entry->Flink;
        if (Notify->Process == W32Process)
            W32kFreePowerNotify(Notify);
    }
}

/* Every top-level window of every desktop on the display is told, menus aside */
static
VOID
W32kBroadcastPowerMessage(
    _In_ WPARAM Event)
{
    ULONG64 Deadline = KeQueryInterruptTime() + W32K_POWER_ANSWER_TIME * 10000ULL;
    PW32K_DESKTOP *Desktops;
    PW32K_DESKTOP Fallback;
    PW32K_WINDOW Window;
    W32K_POOL_LOCK Lock;
    ULONG DesktopCount;
    ULONG DesktopIndex;
    HWND *Handles;
    ULONG Count;
    ULONG Index;

    PAGED_CODE();

    W32kEnterUserExclusive();
    DesktopCount = W32kSnapshotDisplayDesktopsLocked(&Desktops, &Fallback);
    for (DesktopIndex = 0; DesktopIndex < DesktopCount; DesktopIndex++)
    {
        if (Desktops[DesktopIndex]->FullState == NULL || W32kGetDesktopWindow(Desktops[DesktopIndex]) == NULL)
            continue;
        Count = W32kSnapshotTopLevel(Desktops[DesktopIndex], &Handles, &Lock);
        if (Handles == NULL)
            continue;
        for (Index = 0; Index < Count; Index++)
        {
            Window = W32kValidateWindow(Handles[Index]);
            if (Window != NULL && Window->Fnid != (W32K_FNID_BUILTIN | W32kProcMenu))
                W32kSendPowerMessage(Handles[Index], Event, 0, Deadline);
        }
        W32kFreeSnapshot(Handles, &Lock);
    }
    W32kLeaveUser();
    W32kReleaseDisplayDesktops(Desktops, DesktopCount, &Fallback);
}

static
VOID
W32kBroadcastTimeChange(VOID)
{
    PW32K_DESKTOP *Desktops;
    PW32K_DESKTOP Fallback;
    ULONG Count;
    ULONG Index;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Count = W32kSnapshotDisplayDesktopsLocked(&Desktops, &Fallback);
    for (Index = 0; Index < Count; Index++)
    {
        if (Desktops[Index]->FullState != NULL)
            W32kSendNotifyDesktop(Desktops[Index], WM_TIMECHANGE, 0, 0);
    }
    W32kLeaveUser();
    W32kReleaseDisplayDesktops(Desktops, Count, &Fallback);
}

static
VOID
W32kChangeConsoleDisplayState(
    _In_ ULONG State,
    _In_ BOOLEAN Wait)
{
    PAGED_CODE();

    W32kEnterUserExclusive();
    W32kSetConsoleDisplayState(State);
    W32kDeliverPowerSettings(NULL, 0, Wait ? KeQueryInterruptTime() + W32K_POWER_ANSWER_TIME * 10000ULL : 0);
    W32kLeaveUser();
}

/* The logon process asks the programs and ends the session; without one the system goes down at once */
static
VOID
W32kRequestShutdown(
    _In_ ULONG_PTR Code)
{
    BOOLEAN Restart = (Code & W32_POWER_SHUTDOWN_RESTART) != 0;
    ULONG Flags = EWX_SHUTDOWN | (Restart ? EWX_REBOOT : EWX_POWEROFF);
    BOOL Taken;

    PAGED_CODE();

    if (Code & W32_POWER_SHUTDOWN_FORCE)
        Flags |= EWX_FORCE;
    W32kEnterUserExclusive();
    Taken = W32kNotifyLogonProcess(W32K_LN_LOGOFF, (LPARAM)Flags);
    W32kLeaveUser();
    if (!Taken)
        (VOID)ZwInitiatePowerAction(Restart ? PowerActionShutdownReset : PowerActionShutdownOff, PowerSystemShutdown, 0, TRUE);
}

static
VOID
W32kHandlePowerSetting(
    _In_ const W32K_POWER_REQUEST *Request)
{
    PW32K_POWER_SETTING Source;

    PAGED_CODE();

    W32kEnterUserExclusive();
    if (Request->Cookie != 0)
    {
        W32kDeliverPowerSettings(NULL, Request->Cookie, 0);
    }
    else if (Request->HasValue && (Source = W32kFindPowerSetting(&Request->Setting)) != NULL)
    {
        ASSERT(Request->Length <= sizeof(Source->Value));
        Source->HasValue = TRUE;
        Source->Length = Request->Length;
        RtlCopyMemory(Source->Value, Request->Value, Request->Length);
        W32kDeliverPowerSettings(Source, 0, 0);
    }
    W32kLeaveUser();
}

static
VOID
W32kHandlePowerTask(
    _In_ ULONG_PTR Task)
{
    PAGED_CODE();

    switch (Task)
    {
        case W32_POWER_TASK_LOCK_CONSOLE:
            W32kEnterUserExclusive();
            (VOID)W32kNotifyLogonProcess(W32K_LN_LOCK_WORKSTATION, 0);
            W32kLeaveUser();
            break;
        case W32_POWER_TASK_SUSPEND_APPS:
            W32kBroadcastPowerMessage(PBT_APMSUSPEND);
            break;
        case W32_POWER_TASK_RESUME_APPS:
            W32kBroadcastPowerMessage(PBT_APMRESUMEAUTOMATIC);
            W32kBroadcastPowerMessage(PBT_APMRESUMESUSPEND);
            break;
        case W32_POWER_TASK_DISPLAY_OFF:
            W32kChangeConsoleDisplayState(PowerMonitorOff, TRUE);
            break;
        default:
            ASSERT(FALSE);
            break;
    }
}

static
VOID
W32kHandlePowerRequest(
    _In_ const W32K_POWER_REQUEST *Request)
{
    PAGED_CODE();

    if (Request->Event == W32_POWER_TASK)
    {
        W32kHandlePowerTask(Request->Argument);
        return;
    }
    if (Request->Event == W32K_POWER_REQUEST_SETTING)
    {
        W32kHandlePowerSetting(Request);
        return;
    }
    if (Request->Event != W32_POWER_EVENT)
        return;
    switch (Request->Argument)
    {
        case W32_POWER_EVENT_SYSTEM_TIME:
            W32kBroadcastTimeChange();
            break;
        case W32_POWER_EVENT_DISPLAY_STATE:
            W32kChangeConsoleDisplayState((ULONG)Request->Code, FALSE);
            break;
        case W32_POWER_EVENT_SHUTDOWN:
            W32kRequestShutdown(Request->Code);
            break;
        default:
            /* TODO: the remaining power events; the kernel sends none of them */
            break;
    }
}

BOOL
APIENTRY
NtUserUserPowerCalloutWorker(VOID)
{
    PW32K_PROCESS W32Process = W32kGetCurrentProcess();
    PW32K_POWER_REQUEST Request;

    PAGED_CODE();

    if (W32Process == NULL || !(W32Process->Flags & W32K_PROCESS_CSRSS))
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    while ((Request = W32kDequeuePowerRequest()) != NULL)
    {
        W32kHandlePowerRequest(Request);
        W32kCompletePowerRequest(Request);
    }
    return TRUE;
}

/* TODO: the media changes csrss is told of through the session's media change event; none is queued, so no drive changed */
DWORD
APIENTRY
NtUserGetDeviceChangeInfo(VOID)
{
    PW32K_PROCESS W32Process = W32kGetCurrentProcess();

    PAGED_CODE();

    if (W32Process == NULL || !(W32Process->Flags & W32K_PROCESS_CSRSS))
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return 0;
    }
    return 0;
}

/* TODO: what a failed system thread start releases; no request waits for the system threads to start */
BOOL
APIENTRY
NtUserHandleSystemThreadCreationFailure(VOID)
{
    PW32K_PROCESS W32Process = W32kGetCurrentProcess();

    PAGED_CODE();

    if (W32Process == NULL || !(W32Process->Flags & W32K_PROCESS_CSRSS))
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    return TRUE;
}

/* TODO: the per-user state a logoff releases before the session's windows close */
BOOL
APIENTRY
NtUserPrepareForLogoff(VOID)
{
    PAGED_CODE();
    return TRUE;
}
