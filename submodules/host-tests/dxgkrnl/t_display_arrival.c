/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A display that arrives when win32k has no other one open is announced to win32k, once and when it can be opened
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/directx/dxgkrnl/display.c"
#include "drivers/directx/dxgkrnl/adapter.c"
#include <hostrt.h>

#define SESSIONS 3

PDEVICE_OBJECT GDxgControlDeviceObject;

LIST_ENTRY DxgkAdapterGlobalListHead = { &DxgkAdapterGlobalListHead, &DxgkAdapterGlobalListHead };
KSPIN_LOCK DxgkAdapterGlobalListLock;

static EPROCESS Processes[SESSIONS];
static ULONG SessionIds[SESSIONS] = { 0, 1, 2 };
static ULONG Notices[SESSIONS], Named, Current;
static DXGKRNL_ADAPTER Old, Card, Second;
static DEVICE_OBJECT Fdos[3];
static DXGKRNL_MINIPORT_CONTEXT Miniport;
static BOOLEAN EnterNotice, TakesOver;
static PDXGKRNL_ADAPTER StoppedMeanwhile;
static DRIVER_OBJECT Driver;
static DEVICE_OBJECT ControlDevice;

static LONG FdoReferences;

LONG_PTR FASTCALL ObfReferenceObject(PVOID Object)
{
    FdoReferences += Object == &Fdos[0] || Object == &Fdos[1] || Object == &Fdos[2];
    return 1;
}

LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object)
{
    FdoReferences -= Object == &Fdos[0] || Object == &Fdos[1] || Object == &Fdos[2];
    return 1;
}

VOID DxgkpSharedPowerArmInterfaceLocked(PDXGKRNL_ADAPTER Target) { }

/* The start has already completed here, so another thread can stop the adapter */
NTSTATUS DxgkPnpEnumerateStartedAdapter(PDXGKRNL_ADAPTER Target)
{
    if (Target == StoppedMeanwhile)
    {
        StoppedMeanwhile = NULL;
        DxgkpSourceDisplayUnregisterAll(Target);
        Target->State = DxgkAdapterStateStopped;
    }
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwCreateKey(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, ULONG TitleIndex, PUNICODE_STRING Class,
                           ULONG Options, PULONG Disposition)
{
    *Key = (HANDLE)&Driver;
    if (Disposition != NULL)
        *Disposition = REG_CREATED_NEW_KEY;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwOpenKey(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes) { return STATUS_OBJECT_NAME_NOT_FOUND; }
NTSTATUS NTAPI IoGetDeviceProperty(PDEVICE_OBJECT Device, DEVICE_REGISTRY_PROPERTY Property, ULONG Length, PVOID Buffer, PULONG ResultLength)
{
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS NTAPI RtlDeleteRegistryValue(ULONG RelativeTo, PCWSTR Path, PCWSTR Name) { return STATUS_SUCCESS; }
NTSTATUS NTAPI ZwClose(HANDLE Key) { return STATUS_SUCCESS; }
NTSTATUS NTAPI ZwSetValueKey(HANDLE Key, PUNICODE_STRING Name, ULONG TitleIndex, ULONG Type, PVOID Data, ULONG Size) { return STATUS_SUCCESS; }
NTSTATUS NTAPI RtlWriteRegistryValue(ULONG RelativeTo, PCWSTR Path, PCWSTR Name, ULONG Type, PVOID Data, ULONG Size) { return STATUS_SUCCESS; }
BOOLEAN DxgkPnpHasConnectedMonitor(PDXGKRNL_ADAPTER Target) { return TRUE; }
ULONG DxgkVidPnGetSourceOrientation(PDXGKRNL_ADAPTER Target, D3DDDI_VIDEO_PRESENT_SOURCE_ID Source) { return 0; }
NTSTATUS DxgkVidPnQueueHotPlugRebuild(PDXGKRNL_ADAPTER Target) { return STATUS_SUCCESS; }
BOOLEAN DxgkVidPnHasHotPlugWork(PDXGKRNL_ADAPTER Target) { return FALSE; }
VOID DxgkpSharedPowerEnableInterface(PDXGKRNL_ADAPTER Target) { }
ULONG NTAPI PsGetProcessSessionId(PEPROCESS Process) { return SessionIds[Process - Processes]; }
NTSTATUS NTAPI PsGetProcessExitStatus(PEPROCESS Process) { return STATUS_PENDING; }
VOID NTAPI KeStackAttachProcess(PRKPROCESS Process, PRKAPC_STATE ApcState) { Current = (ULONG)((PEPROCESS)Process - Processes); }
VOID NTAPI KeUnstackDetachProcess(PRKAPC_STATE ApcState) { Current = MAXULONG; }
PEPROCESS NTAPI PsGetCurrentProcess(VOID) { return Current == MAXULONG ? NULL : &Processes[Current]; }

/* Runs where win32k's callback runs: in a process of its session, with nothing held that win32k can wait for */
static VOID NTAPI
Win32kCallout(PVOID Context)
{
    PVIDEO_WIN32K_CALLBACKS_PARAMS Params = Context;
    ULONG i;

    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL && Current < SESSIONS);
    HOST_CHECK(Params->CalloutType == VideoDxgkMonitorEventCallout);
    HOST_CHECK(KeReadStateMutex(&g_SourceDisplayTableMutex) == 1);
    HOST_CHECK(g_DisplayWin32kProcessLock == 0 && g_DisplayBridgeLock == 0 && g_PostDisplayOwnerLock == 0);
    for (i = 0; i < RTL_NUMBER_OF(g_SourceDisplayDevices); i++)
    {
        if (g_SourceDisplayDevices[i] != NULL)
            HOST_CHECK(KeReadStateMutex(&((PDXGKP_SOURCE_DISPLAY)g_SourceDisplayDevices[i]->DeviceExtension)->Mutex) == 1);
    }
    HOST_CHECK_MSG(TakesOver || Card.State != DxgkAdapterStateStarting, "win32k is told before the adapter has started");
    if (Params->PhysDisp != NULL)
        Named++;
    Notices[Current]++;
    if (EnterNotice)
    {
        /* Another adapter arrives while win32k is told of this one */
        EnterNotice = FALSE;
        i = Current;
        Current = MAXULONG;
        DxgkNotifyDesktopDisplaysAdded();
        Current = i;
    }
}

static VOID
CheckNotices(const char *Case, ULONG First, ULONG Next, ULONG Last)
{
    HOST_CHECK_MSG(Notices[0] == First && Notices[1] == Next && Notices[2] == Last && Named == 0,
                   "%s: the sessions are told %u, %u and %u times, %u with a device", Case, Notices[0], Notices[1], Notices[2], Named);
    RtlZeroMemory(Notices, sizeof(Notices));
    Named = 0;
}

static VOID
SetUpAdapter(PDXGKRNL_ADAPTER Adapter, PDXGKP_DISPLAY_BRIDGE Bridge, PDEVICE_OBJECT Device, PDEVICE_OBJECT Fdo)
{
    RtlZeroMemory(Bridge, sizeof(*Bridge));
    Bridge->Signature = DXGKP_DISPLAY_BRIDGE_SIGNATURE;
    Bridge->DeviceObject = Device;
    Bridge->Adapter = Adapter;
    ExInitializeRundownProtection(&Bridge->Rundown);
    Device->DeviceType = FILE_DEVICE_VIDEO;
    Device->DeviceExtension = Bridge;
    Adapter->DisplayBridge = Bridge;
    Adapter->MiniportContext = &Miniport;
    Adapter->FunctionalDeviceObject = Fdo;
    KeInitializeMutex(&Adapter->AdapterMutex, 0);
    KeInitializeEvent(&Adapter->AdapterStartCompletedEvent, NotificationEvent, FALSE);
}

static VOID
OpenIn(PDXGKP_DISPLAY_BRIDGE Bridge, ULONG Session)
{
    VIDEO_WIN32K_CALLBACKS Callbacks = { 0 };

    Callbacks.PhysDisp = &Processes[Session];
    Callbacks.Callout = Win32kCallout;
    HOST_CHECK(DxgkpBindWin32kSession(Bridge, &Processes[Session], &Callbacks) == STATUS_SUCCESS);
}

/* The end of a start in which the adapter registered displays */
static VOID
FinishStart(PDXGKRNL_ADAPTER Adapter, NTSTATUS Status, BOOLEAN Added)
{
    Adapter->State = DxgkAdapterStateStarting;
    if (Added)
        DxgkpDisplaysAdded(Adapter);
    HOST_CHECK(Notices[0] + Notices[1] + Notices[2] == 0);
    if (!NT_SUCCESS(Status))
        DxgkpSourceDisplayUnregisterAll(Adapter);
    DxgkpCompleteAdapterStart(Adapter, Adapter->AdapterStartGeneration, Status, TRUE);
}

/* The adapter registers the display of the desktop as in a start, on a new device or on the one it takes over */
static VOID
TestRegister(VOID)
{
    PDXGKP_DISPLAY_BRIDGE Bridge;
    ULONG Session;

    GDxgControlDeviceObject = &ControlDevice;
    ControlDevice.DriverObject = &Driver;
    Miniport.IsDisplayOnlyDriver = TRUE;
    Card.VidPnCommitted = TRUE;
    Card.DisplayBridge = NULL;
    KeInitializeMutex(&Card.VidPnMutex, 0);
    g_PostDisplayOwnerAdapter = &Card;

    HOST_CHECK(DxgkDisplayRegister(&Card) == STATUS_SUCCESS && Card.DisplayBridge != NULL);
    CheckNotices("registered, but not started", 0, 0, 0);
    FinishStart(&Card, STATUS_SUCCESS, FALSE);
    CheckNotices("the display of the desktop is new", 0, 1, 0);
    Bridge = Card.DisplayBridge;

    /* A session has the device open or not when the adapter takes it over */
    for (Session = 0; Session < 2; Session++)
    {
        if (Session == 1)
            OpenIn(Bridge, 1);
        Card.DisplayBridge = NULL;
        Bridge->Adapter = NULL;
        Bridge->DetachOwner = &Card;
        Bridge->DetachPending = TRUE;
        Bridge->DetachedFb = ExAllocatePoolZero(NonPagedPoolNx, 16, TAG_DXGK_DISPLAY);
        g_DisplayParkedBridge = g_DisplayDetachBridge = Bridge;
        TakesOver = TRUE;
        Card.State = DxgkAdapterStateStarting;
        HOST_CHECK(DxgkDisplayRegister(&Card) == STATUS_SUCCESS && Card.DisplayBridge == Bridge);
        TakesOver = FALSE;
        HOST_CHECK_MSG(Named == Session, "the takeover names the device %u times", Named);
        Named = 0;
        CheckNotices("taken over", 0, Session, 0);
        FinishStart(&Card, STATUS_SUCCESS, FALSE);
        CheckNotices("started after the takeover", 0, 1 - Session, 0);
    }
    Card.DisplayBridge = NULL;
}

/* The outputs of a card that does not show the desktop are displays of their own, which are new only once */
static VOID
TestSources(VOID)
{
    ULONG Round;

    Miniport.IsDisplayOnlyDriver = FALSE;
    Card.DisplayBridge = NULL;
    Card.NumberOfVideoPresentSources = 3;
    for (Round = 0; Round < 2; Round++)
    {
        DxgkDisplayRegisterSourceDisplays(&Card);
        HOST_CHECK(g_SourceDisplayDevices[0] != NULL && g_SourceDisplayDevices[1] != NULL);
        FinishStart(&Card, STATUS_SUCCESS, FALSE);
        CheckNotices("outputs of a second card", 0, Round == 0, 0);
    }
    DxgkDisplayUnregisterSourceDisplays(&Card);
    Card.NumberOfVideoPresentSources = 0;
    Miniport.IsDisplayOnlyDriver = TRUE;
}

/* A card that started without a monitor takes the desktop when it gets one, and has no start left that could announce it */
static VOID
TestLateMonitor(VOID)
{
    Card.DisplayBridge = NULL;
    Card.State = DxgkAdapterStateStarted;
    Card.PostDisplayTakeOverDeferred = 1;
    g_PostDisplayOwnerAdapter = &Card;
    DxgkpDisplaysAdded(&Card);
    DxgkpCompleteDeferredTakeOver(&Card);
    HOST_CHECK(Card.PostDisplayTakeOverDeferred == 0);
    CheckNotices("a late monitor", 0, 1, 0);
}

int
main(void)
{
    static DXGKP_DISPLAY_BRIDGE OldBridge, CardBridge, SecondBridge;
    static DEVICE_OBJECT OldDevice, CardDevice, SecondDevice;

    Current = MAXULONG;
    DxgkDisplayInitializeGlobals();
    KeInitializeMutex(&g_PostDisplayOwnershipMutex, 0);
    SetUpAdapter(&Old, &OldBridge, &OldDevice, &Fdos[0]);
    SetUpAdapter(&Card, &CardBridge, &CardDevice, &Fdos[1]);
    SetUpAdapter(&Second, &SecondBridge, &SecondDevice, &Fdos[2]);

    /* During boot no session exists, and win32k looks for displays itself when it starts */
    g_PostDisplayOwnerAdapter = &Card;
    FinishStart(&Card, STATUS_SUCCESS, TRUE);
    CheckNotices("no session", 0, 0, 0);

    /* The only card went: win32k has nothing open when it returns, but its session is still registered */
    g_PostDisplayOwnerAdapter = &Old;
    OpenIn(&OldBridge, 1);
    g_PostDisplayOwnerAdapter = NULL;
    Old.DisplayBridge = NULL;
    g_PostDisplayOwnerAdapter = &Card;
    FinishStart(&Card, STATUS_SUCCESS, TRUE);
    CheckNotices("the only card returns", 0, 1, 0);
    FinishStart(&Card, STATUS_SUCCESS, FALSE);
    CheckNotices("a start that adds no display", 0, 0, 0);
    FinishStart(&Card, STATUS_UNSUCCESSFUL, TRUE);
    CheckNotices("a failed start", 0, 0, 0);
    FinishStart(&Card, STATUS_SUCCESS, FALSE);
    CheckNotices("a start after a failed one", 0, 0, 0);

    StoppedMeanwhile = &Card;
    FinishStart(&Card, STATUS_SUCCESS, TRUE);
    CheckNotices("stopped right after the start", 0, 0, 0);
    TestRegister();
    TestSources();
    TestLateMonitor();
    Card.DisplayBridge = &CardBridge;
    Card.State = DxgkAdapterStateStarted;

    /* Without an owner of the boot display */
    g_PostDisplayOwnerAdapter = NULL;
    FinishStart(&Card, STATUS_SUCCESS, TRUE);
    CheckNotices("no owner", 0, 1, 0);

    /* Two cards arrive, and one during the notice of the other */
    g_PostDisplayOwnerAdapter = &Card;
    FinishStart(&Card, STATUS_SUCCESS, TRUE);
    CheckNotices("the first of two", 0, 1, 0);
    FinishStart(&Second, STATUS_SUCCESS, TRUE);
    CheckNotices("the second of two", 0, 1, 0);
    EnterNotice = TRUE;
    FinishStart(&Card, STATUS_SUCCESS, TRUE);
    CheckNotices("one during the notice of the other", 0, 2, 0);

    /* Several sessions: each looks for itself, and dxgkrnl lets it open only its own cards */
    OpenIn(&SecondBridge, 2);
    FinishStart(&Card, STATUS_SUCCESS, TRUE);
    CheckNotices("two sessions", 0, 1, 1);
    HOST_CHECK(IsListEmpty(&g_DisplayWin32kSessions) == FALSE);
    OpenIn(&CardBridge, 1);
    FinishStart(&Second, STATUS_SUCCESS, TRUE);
    CheckNotices("the session that shows the desktop is told alone", 0, 1, 0);

    /* A session that ends hears nothing more */
    DxgkDisplayWin32kProcessCleanup(&Processes[2]);
    FinishStart(&Card, STATUS_SUCCESS, TRUE);
    CheckNotices("a session has ended", 0, 1, 0);

    /* The desktop's display carries the notice, and nobody gets a second one */
    OpenIn(&CardBridge, 1);
    FinishStart(&Second, STATUS_SUCCESS, TRUE);
    CheckNotices("another display is open", 0, 1, 0);

    DxgkDisplayWin32kProcessCleanup(&Processes[1]);
    FinishStart(&Second, STATUS_SUCCESS, TRUE);
    CheckNotices("no session is left", 0, 0, 0);
    HOST_CHECK(IsListEmpty(&g_DisplayWin32kSessions));
    HOST_CHECK(Current == MAXULONG);
    FdoReferences = 0;
    DxgkNotifyDesktopDisplaysAdded();
    HOST_CHECK_MSG(FdoReferences == 0, "%d references to an adapter are left", (int)FdoReferences);
    return HOST_CHECK_DONE();
}
