/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A keyboard or mouse that arrives after the raw input thread started reaches its queue from any thread
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/rit.c"
#include <hostrt.h>
#include <setjmp.h>
#include "session.h"

static const PCW32K_SESSION_PART HostFullParts[] = { &W32kRawDeviceSessionPart };

static W32K_PROCESS FakeProcess;
static W32K_THREAD FakeThread;
static DRIVER_OBJECT FakeDriver;
static LONG LockDepth;
static jmp_buf LeaveThread;
static ULONG Registrations;
static PDRIVER_NOTIFICATION_CALLBACK_ROUTINE Callbacks[3];
static PVOID Contexts[3];
static const GUID *Classes[3];
static ULONG Waits;
static BOOLEAN OwnsConsole;

static UNICODE_STRING KeyboardLink = RTL_CONSTANT_STRING(L"\\??\\HID#VID_0627&PID_0001#1&0#{884b96c3-56ef-11d1-bc8c-00a0c91405dd}");
static UNICODE_STRING MouseLink = RTL_CONSTANT_STRING(L"\\??\\HID#VID_0627&PID_0001#2&0#{378de44c-56ef-11d1-bc8c-00a0c91405dd}");

BOOLEAN NTAPI W32kSessionOwnsConsole(VOID) { return OwnsConsole; }
PW32K_PROCESS NTAPI W32kGetCurrentProcess(VOID) { return &FakeProcess; }
PW32K_THREAD NTAPI W32kGetCurrentThread(VOID) { return &FakeThread; }
NTSTATUS W32kEnsureThreadState(PW32K_THREAD Thread)
{
    HOST_CHECK(Thread == &FakeThread);
    return STATUS_SUCCESS;
}
VOID NTAPI W32kEnterUserExclusive(VOID) { LockDepth++; }
VOID NTAPI W32kEnterUserShared(VOID) { LockDepth++; }
VOID NTAPI W32kLeaveUser(VOID)
{
    HOST_CHECK_MSG(LockDepth > 0, "the user lock is released while not held");
    LockDepth--;
}
BOOLEAN NTAPI W32kIsUserLockedExclusive(VOID) { return LockDepth > 0; }
BOOLEAN NTAPI W32kIsUserLocked(VOID) { return LockDepth > 0; }
VOID NTAPI W32kRegisterUserCleanup(W32K_USER_TYPE Type, PW32K_USER_CLEANUP Cleanup)
{
    HOST_CHECK(Type == W32kUserRawDevice);
    HOST_CHECK(Cleanup == W32kRawDeviceCleanup);
}

static VOID
Notify(
    _In_ ULONG Index,
    _In_ const GUID *Event,
    _In_ PUNICODE_STRING Link)
{
    DEVICE_INTERFACE_CHANGE_NOTIFICATION Notification;

    RtlZeroMemory(&Notification, sizeof(Notification));
    Notification.Version = 1;
    Notification.Size = sizeof(Notification);
    Notification.Event = *Event;
    Notification.InterfaceClassGuid = *Classes[Index];
    Notification.SymbolicLinkName = Link;
    HOST_CHECK(Callbacks[Index](&Notification, Contexts[Index]) == STATUS_SUCCESS);
}

NTSTATUS NTAPI IoRegisterPlugPlayNotification(IO_NOTIFICATION_EVENT_CATEGORY Category, ULONG Flags, PVOID Data,
                                              PDRIVER_OBJECT Driver, PDRIVER_NOTIFICATION_CALLBACK_ROUTINE Callback,
                                              PVOID Context, PVOID *Entry)
{
    HOST_CHECK(Category == EventCategoryDeviceInterfaceChange);
    HOST_CHECK(Flags & PNPNOTIFY_DEVICE_INTERFACE_INCLUDE_EXISTING_INTERFACES);
    HOST_CHECK(Driver == &FakeDriver);
    HOST_CHECK(Registrations < RTL_NUMBER_OF(Callbacks));
    Callbacks[Registrations] = Callback;
    Contexts[Registrations] = Context;
    Classes[Registrations] = Data;
    *Entry = &Callbacks[Registrations];
    Registrations++;
    /* The interfaces that exist are reported on the registering thread */
    if (IsEqualGUID(Data, &GUID_DEVINTERFACE_KEYBOARD))
        Notify(Registrations - 1, &GUID_DEVICE_INTERFACE_ARRIVAL, &KeyboardLink);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI KeWaitForMultipleObjects(ULONG Count, PVOID Object[], WAIT_TYPE WaitType, KWAIT_REASON WaitReason,
                                        KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Timeout,
                                        PKWAIT_BLOCK WaitBlockArray)
{
    (VOID)Count;
    (VOID)Object;
    (VOID)WaitType;
    (VOID)WaitReason;
    (VOID)WaitMode;
    (VOID)Alertable;
    (VOID)Timeout;
    (VOID)WaitBlockArray;
    Waits++;
    longjmp(LeaveThread, 1);
}

static ULONG
QueuedChanges(
    _In_ DWORD Type,
    _In_ BOOLEAN Arrival,
    _In_ PCUNICODE_STRING Link)
{
    PW32K_RAW_SIGNALS Signals = W32kRawSignals;
    PW32K_RAW_CHANGE Change;
    PLIST_ENTRY Entry;
    ULONG Found = 0;

    for (Entry = Signals->Changes.Flink; Entry != &Signals->Changes; Entry = Entry->Flink)
    {
        Change = CONTAINING_RECORD(Entry, W32K_RAW_CHANGE, Link);
        if (Change->Type == Type && Change->Arrival == Arrival && RtlEqualUnicodeString(&Change->SymbolicLink, Link, FALSE))
            Found++;
    }
    return Found;
}

USHORT NTAPI W32kGetKeyboardIndicators(VOID) { return 0; }

static KTIMER PointerTimer;
PKTIMER W32kScreenPointerTimer(VOID) { return &PointerTimer; }

static KEVENT DisplayChange;

PKEVENT NTAPI W32kDisplayChangeEvent(VOID) { return &DisplayChange; }
VOID NTAPI W32kProcessDisplayChanges(VOID) { HOST_CHECK_MSG(FALSE, "a raw input change is taken for one of a display"); }

int main(void)
{
    PW32K_RAW_SIGNALS Signals;

    HostSessionState.FullState = HOST_SESSION_AREA(HostFullParts);
    FakeProcess.Flags = W32K_PROCESS_CSRSS;
    W32kEnterUserExclusive();
    W32kInitializeRawDevices(&FakeDriver);
    W32kLeaveUser();

    /* A report goes to one reader only, so a session without the console leaves the devices alone */
    if (setjmp(LeaveThread) == 0)
        NtUserCreateSystemThreads();
    HOST_CHECK(Waits == 1);
    HOST_CHECK(Registrations == 0);
    HOST_CHECK(W32kRawSignals != NULL);
    HOST_CHECK(QueuedChanges(RIM_TYPEKEYBOARD, TRUE, &KeyboardLink) == 0);

    ExFreePoolWithTag(W32kRawSignals, W32K_TAG_RAW_DEVICE);
    W32kRawSignals = NULL;
    InterlockedExchange(&W32kRawThreadStarted, 0);
    Registrations = 0;
    OwnsConsole = TRUE;
    if (setjmp(LeaveThread) == 0)
        NtUserCreateSystemThreads();
    HOST_CHECK(Waits == 2);
    HOST_CHECK(Registrations == 3);
    HOST_CHECK(IsEqualGUID(Classes[0], &GUID_DEVINTERFACE_KEYBOARD));
    HOST_CHECK(IsEqualGUID(Classes[1], &GUID_DEVINTERFACE_MOUSE));
    HOST_CHECK(IsEqualGUID(Classes[2], &GUID_DEVINTERFACE_HID));
    Signals = W32kRawSignals;
    HOST_CHECK(Signals != NULL);
    HOST_CHECK(QueuedChanges(RIM_TYPEKEYBOARD, TRUE, &KeyboardLink) == 1);

    /* A device that arrives later is reported on a system worker, outside every session */
    KeClearEvent(&Signals->Changed);
    HostSessionDetached = TRUE;
    Notify(1, &GUID_DEVICE_INTERFACE_ARRIVAL, &MouseLink);
    Notify(0, &GUID_DEVICE_INTERFACE_REMOVAL, &KeyboardLink);
    HostSessionDetached = FALSE;

    HOST_CHECK(KeReadStateEvent(&Signals->Changed) != 0);
    HOST_CHECK(QueuedChanges(RIM_TYPEMOUSE, TRUE, &MouseLink) == 1);
    HOST_CHECK(QueuedChanges(RIM_TYPEKEYBOARD, FALSE, &KeyboardLink) == 1);
    HOST_CHECK(QueuedChanges(RIM_TYPEKEYBOARD, TRUE, &KeyboardLink) == 1);
    HOST_CHECK(LockDepth == 0);
    return HOST_CHECK_DONE();
}
