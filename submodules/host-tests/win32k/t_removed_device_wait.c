/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The removal of a graphics device goes on only once the desktop has left the device
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "subsystems/win/win32k/gdi/eng/device.c"
#include <hostrt.h>
#include <pthread.h>
#include <semaphore.h>

static union { MDEVOBJ Mdev; UCHAR Space[sizeof(MDEVOBJ) + 2 * sizeof(MDEVDISPLAY)]; } Desktop;
static PDEVOBJ GlobalPdev, ParkedPdev;
static GRAPHICS_DEVICE OtherDevice;
static PGRAPHICS_DEVICE Leaving;
static PGRAPHICS_DEVICE_NOTIFY Notify;
static BOOL OnDesktop, CanMove, DetachQueued, UpdateQueued;
static ULONG Waits, TimedOut, Unregistered;
static pthread_mutex_t UserLock = PTHREAD_MUTEX_INITIALIZER, ListLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_t DesktopThread;
static sem_t Woken, NotificationDone;
static __thread BOOL UserHeld, ListHeld, IsDesktopThread;

PMDEVOBJ gpmdev = &Desktop.Mdev;
PPDEVOBJ gppdevDetached;

PVOID NTAPI PsGetCurrentProcessWin32Process(VOID) { return NULL; }
VOID FASTCALL UserEnterExclusive(VOID) { HOST_CHECK(!UserHeld && !ListHeld); pthread_mutex_lock(&UserLock); UserHeld = TRUE; }
VOID FASTCALL UserLeave(VOID) { HOST_CHECK(UserHeld && !ListHeld); UserHeld = FALSE; pthread_mutex_unlock(&UserLock); }
BOOL FASTCALL UserIsEntered(VOID) { return UserHeld; }
BOOL FASTCALL UserIsEnteredExclusive(VOID) { return UserHeld; }
static ULONG Semaphores, FailSemaphore;
HSEMAPHORE APIENTRY EngCreateSemaphore(VOID) { return --FailSemaphore == 0 ? NULL : (HSEMAPHORE)(ULONG_PTR)++Semaphores; }
VOID APIENTRY EngDeleteSemaphore(HSEMAPHORE Semaphore) { HOST_CHECK(Semaphore != NULL && !ListHeld); Semaphores--; }
VOID APIENTRY EngAcquireSemaphore(HSEMAPHORE Semaphore) { HOST_CHECK(Semaphore != NULL && !ListHeld); pthread_mutex_lock(&ListLock); ListHeld = TRUE; }
VOID NTAPI EngAcquireSemaphoreShared(HSEMAPHORE Semaphore) { EngAcquireSemaphore(Semaphore); }
VOID APIENTRY EngReleaseSemaphore(HSEMAPHORE Semaphore) { HOST_CHECK(ListHeld); ListHeld = FALSE; pthread_mutex_unlock(&ListLock); }
VOID NTAPI UserQueueDisplayDetach(VOID) { DetachQueued = TRUE; }
VOID NTAPI UserQueueDisplayConfigurationUpdate(VOID) { UpdateQueued = TRUE; }
BOOL NTAPI PDEVOBJ_bGraphicsDeviceInUse(PGRAPHICS_DEVICE pGraphicsDevice) { return pGraphicsDevice == Leaving && OnDesktop; }

/* Another thread's unregistration ends only after the notification routine has returned */
NTSTATUS NTAPI IoUnregisterPlugPlayNotificationEx(PVOID Entry)
{
    HOST_CHECK(!UserHeld && !ListHeld);
    if (IsDesktopThread)
    {
        sem_post(&Woken);
        sem_wait(&NotificationDone);
    }
    Unregistered++;
    return STATUS_SUCCESS;
}

LONG NTAPI KeSetEvent(PRKEVENT Event, KPRIORITY Increment, BOOLEAN Wait)
{
    LONG Old = InterlockedExchange(&Event->Header.SignalState, 1);

    sem_post(&Woken);
    return Old;
}

/* What the desktop thread does with the events queued so far */
static void *DesktopPass(void *Context)
{
    PGRAPHICS_DEVICE pGraphicsDevice;

    IsDesktopThread = TRUE;
    UserEnterExclusive();
    if ((DetachQueued || (UpdateQueued && gpmdev->cDev > 1)) && CanMove && OnDesktop)
    {
        OnDesktop = FALSE;
        gpmdev->cDev = 1;
        GlobalPdev.pGraphicsDevice = &OtherDevice;
        gppdevDetached = NULL;
        Leaving->StateFlags = 0;
    }
    DetachQueued = FALSE;
    EngpReleaseRemovedGraphicsDevices();
    if (UpdateQueued)
    {
        UpdateQueued = FALSE;
        for (pGraphicsDevice = gpGraphicsDeviceFirst; pGraphicsDevice != NULL; pGraphicsDevice = pGraphicsDevice->pNextGraphicsDevice)
            InterlockedExchange(&pGraphicsDevice->lMonitorEvent, 0);
        EngpAnswerRemovalQueries();
    }
    UserLeave();
    sem_post(&Woken);
    return NULL;
}

/* The desktop thread runs only while the removal waits for it; a wait it ends without the event would time out */
NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    HOST_CHECK(Object == &Notify->LeftDesktop && Timeout != NULL && !UserHeld && !ListHeld);
    HOST_CHECK(Timeout->QuadPart == -100000000);
    HOST_CHECK_MSG(((PKEVENT)Object)->Header.SignalState == 0, "the wait takes the answer of the one before");
    HOST_CHECK(Leaving->lMonitorEvent != 0);
    Waits++;
    HOST_CHECK(pthread_create(&DesktopThread, NULL, DesktopPass, NULL) == 0);
    sem_wait(&Woken);
    if (InterlockedCompareExchange(&((PKEVENT)Object)->Header.SignalState, 0, 0) != 0)
        return STATUS_SUCCESS;
    TimedOut++;
    return STATUS_TIMEOUT;
}

static VOID Start(ULONG Displays, BOOL Parked)
{
    static DEVICE_OBJECT Device;
    static FILE_OBJECT File;

    static DRIVER_OBJECT Driver;

    if (ghsemMonitorEvents == NULL)
        HOST_CHECK(InitDeviceImpl(&Driver) == STATUS_SUCCESS && Semaphores == 2);
    InitializeListHead(&gGraphicsDeviceNotifyList);
    InitializeListHead(&gGraphicsDeviceNotifyRetired);
    Leaving = ExAllocatePoolZero(PagedPool, sizeof(*Leaving), GDITAG_GDEVICE);
    Leaving->pDiplayDrivers = ExAllocatePoolZero(PagedPool, sizeof(WCHAR), GDITAG_DRVSUP);
    Leaving->DeviceObject = &Device;
    Leaving->FileObject = &File;
    Leaving->StateFlags = DISPLAY_DEVICE_ATTACHED_TO_DESKTOP | (Displays == 1 ? DISPLAY_DEVICE_PRIMARY_DEVICE : 0);
    gpGraphicsDeviceFirst = gpGraphicsDeviceLast = Leaving;
    Notify = ExAllocatePoolZero(NonPagedPool, sizeof(*Notify), GDITAG_GDEVICE);
    Notify->pGraphicsDevice = Leaving;
    /* An earlier query left it signaled */
    KeInitializeEvent(&Notify->LeftDesktop, NotificationEvent, TRUE);
    InsertTailList(&gGraphicsDeviceNotifyList, &Notify->ListEntry);
    gpmdev->cDev = Displays;
    gpmdev->ppdevGlobal = &GlobalPdev;
    GlobalPdev.pGraphicsDevice = Displays == 1 ? Leaving : NULL;
    ParkedPdev.pGraphicsDevice = &OtherDevice;
    gppdevDetached = Parked ? &ParkedPdev : NULL;
    OnDesktop = CanMove = TRUE;
    DetachQueued = UpdateQueued = FALSE;
    Waits = TimedOut = Unregistered = 0;
    sem_init(&Woken, 0, 0);
    sem_init(&NotificationDone, 0, 0);
}

static NTSTATUS Tell(const GUID *Event)
{
    TARGET_DEVICE_REMOVAL_NOTIFICATION Notification = { 1, sizeof(Notification), *Event };
    NTSTATUS Status = EngpGraphicsDeviceNotification(&Notification, Notify);

    HOST_CHECK(!UserHeld && !ListHeld);
    sem_post(&NotificationDone);
    if (Waits != 0)
        HOST_CHECK(pthread_join(DesktopThread, NULL) == 0);
    return Status;
}

static VOID RunRemoved(const char *Case, ULONG Displays, BOOL Parked)
{
    Start(Displays, Parked);
    HOST_CHECK(Tell(&GraphicsDeviceRemoveComplete) == STATUS_SUCCESS);
    HOST_CHECK_MSG(!OnDesktop, "%s: the desktop is still on the removed device", Case);
    HOST_CHECK_MSG(Waits == 1 && TimedOut == 0, "%s: %u waits, %u timed out", Case, Waits, TimedOut);
    HOST_CHECK_MSG(gpGraphicsDeviceFirst == NULL, "%s: the removed device is still listed", Case);
    HOST_CHECK_MSG(Unregistered == 1, "%s: %u notifications unregistered", Case, Unregistered);
}

/* After the console changed hands a device without the desktop can still be the primary one */
static VOID TestReleasedPrimary(BOOL Disconnected, BOOL Primary, BOOL InUse)
{
    static DEVICE_OBJECT OtherObject;
    ULONG Allocated = HostPoolAllocations - HostPoolFrees;

    Start(1, FALSE);
    OnDesktop = InUse;
    Leaving->StateFlags = Primary ? DISPLAY_DEVICE_PRIMARY_DEVICE : 0;
    if (Disconnected)
    {
        Leaving->DeviceObject = NULL;
        Leaving->FileObject = NULL;
    }
    OtherDevice.DeviceObject = &OtherObject;
    OtherDevice.pNextGraphicsDevice = NULL;
    Leaving->pNextGraphicsDevice = &OtherDevice;
    gpGraphicsDeviceLast = &OtherDevice;
    gpPrimaryGraphicsDevice = Primary ? Leaving : &OtherDevice;
    Leaving->bRemoved = !Disconnected;
    UserEnterExclusive();
    if (Disconnected)
        EngpReleaseDisconnectedGraphicsDevice();
    else
        EngpReleaseRemovedGraphicsDevices();
    UserLeave();
    if (InUse)
    {
        HOST_CHECK(gpGraphicsDeviceFirst == Leaving && gpPrimaryGraphicsDevice == (Primary ? Leaving : &OtherDevice));
    }
    else
    {
        HOST_CHECK(gpGraphicsDeviceFirst == &OtherDevice && gpGraphicsDeviceLast == &OtherDevice);
        HOST_CHECK_MSG(gpPrimaryGraphicsDevice == (Primary ? NULL : &OtherDevice), "the primary device was freed");
        /* The notification waits for a thread without the user lock */
        HOST_CHECK_MSG(HostPoolAllocations - HostPoolFrees == Allocated + (Disconnected ? 1 : 0), "the released device leaks memory");

        /* No disconnected display is left */
        UserEnterExclusive();
        EngpReleaseDisconnectedGraphicsDevice();
        UserLeave();
        HOST_CHECK(gpGraphicsDeviceFirst == &OtherDevice);
    }
    gpPrimaryGraphicsDevice = NULL;
    gpGraphicsDeviceFirst = gpGraphicsDeviceLast = NULL;
}

/* A program still draws to the display when its device goes, and lets go of it later; the last use asks for an update.
 * Nobody lets go of a device that only the list still names, so its removal has to ask. */
static VOID TestRemovedInUse(BOOL Vga, BOOL InUse)
{
    Start(2, FALSE);
    OnDesktop = InUse;
    Leaving->StateFlags = 0;
    gpVgaGraphicsDevice = Vga ? Leaving : NULL;
    OtherDevice.pVgaDevice = Vga ? Leaving : NULL;
    OtherDevice.pNextGraphicsDevice = NULL;
    Leaving->pNextGraphicsDevice = &OtherDevice;
    gpGraphicsDeviceLast = &OtherDevice;
    HOST_CHECK(Tell(&GraphicsDeviceRemoveComplete) == STATUS_SUCCESS);
    HOST_CHECK(gpGraphicsDeviceFirst == Leaving && Waits == 0);
    HOST_CHECK(Leaving->bRemoved);
    HOST_CHECK_MSG(InUse || UpdateQueued, "nothing asks for the update that frees the removed device");
    OnDesktop = FALSE;
    UserEnterExclusive();
    EngpReleaseRemovedGraphicsDevices();
    UserLeave();
    HOST_CHECK_MSG(gpGraphicsDeviceFirst == &OtherDevice, "the removed device is listed although nothing uses it");
    HOST_CHECK_MSG(gpVgaGraphicsDevice == NULL && OtherDevice.pVgaDevice == NULL, "the VGA device was freed");
    HOST_CHECK(Unregistered == 1);
    gpVgaGraphicsDevice = OtherDevice.pVgaDevice = NULL;
    gpGraphicsDeviceFirst = gpGraphicsDeviceLast = NULL;
}

PUSER_SESSION gpDisplaySession;
BOOL gbBaseVideo;
static USER_SESSION Session;
static ULONG Opened;

PUSER_SESSION NTAPI UserGetCurrentSession(VOID) { return &Session; }
NTSTATUS NTAPI RegOpenKey(LPCWSTR Name, PHKEY Key) { *Key = (HKEY)&Session; return STATUS_SUCCESS; }
BOOL NTAPI RegReadDWORD(HKEY Key, PCWSTR Name, PDWORD Value) { *Value = 0; return TRUE; }
NTSTATUS NTAPI ZwClose(HANDLE Handle) { return STATUS_SUCCESS; }
ULONG NTAPI RtlGetActiveConsoleId(VOID) { return 0; }

NTSTATUS NTAPI RegQueryValue(HKEY Key, PCWSTR Name, ULONG Type, PVOID Data, PULONG Size)
{
    HOST_CHECK(_wcsicmp(Name, L"\\Device\\Video0") == 0);
    return STATUS_SUCCESS;
}

PGRAPHICS_DEVICE NTAPI InitDisplayDriver(PWSTR DeviceName, PWSTR RegKey)
{
    HOST_CHECK(!ListHeld);
    Opened++;
    return NULL;
}

/* The adapter starts again, with an output of the same name, before the last user of the removed one lets go */
static VOID TestReturnsWhileInUse(BOOL IsRemoved, BOOL AsVga)
{
    Start(2, FALSE);
    gpDisplaySession = &Session;
    Leaving->StateFlags = 0;
    RtlStringCbCopyW(Leaving->szNtDeviceName, sizeof(Leaving->szNtDeviceName), L"\\Device\\Video0");
    OtherDevice.pNextGraphicsDevice = NULL;
    OtherDevice.pDiplayDrivers = Leaving->pDiplayDrivers;
    OtherDevice.pVgaDevice = AsVga ? Leaving : NULL;
    Leaving->pNextGraphicsDevice = &OtherDevice;
    gpGraphicsDeviceLast = &OtherDevice;
    gpPrimaryGraphicsDevice = &OtherDevice;
    if (IsRemoved)
        HOST_CHECK(Tell(&GraphicsDeviceRemoveComplete) == STATUS_SUCCESS);
    HOST_CHECK(gpGraphicsDeviceFirst == Leaving);
    Opened = 0;
    UserEnterExclusive();
    HOST_CHECK(EngpUpdateGraphicsDeviceList() == STATUS_SUCCESS);
    UserLeave();
    if (AsVga && !IsRemoved)
    {
        /* The VGA device that belongs to another one is not in the list itself */
        gpGraphicsDeviceFirst = &OtherDevice;
        UserEnterExclusive();
        HOST_CHECK(EngpUpdateGraphicsDeviceList() == STATUS_SUCCESS);
        UserLeave();
    }
    HOST_CHECK_MSG(Opened == IsRemoved, "the output was opened %u times, its old device is %s", Opened, IsRemoved ? "gone" : "there");
    OtherDevice.pVgaDevice = NULL;
    OtherDevice.pDiplayDrivers = NULL;
    gpPrimaryGraphicsDevice = NULL;
    gpGraphicsDeviceFirst = gpGraphicsDeviceLast = NULL;
}

/* The question before a removal, for one display of two and for the only one while another is parked */
static VOID TestAsked(VOID)
{
    Start(2, FALSE);
    HOST_CHECK(Tell(&GraphicsDeviceQueryRemove) == STATUS_SUCCESS);
    HOST_CHECK_MSG(!OnDesktop && Waits == 1 && TimedOut == 0, "one of two displays does not leave when asked");
    HOST_CHECK(gpGraphicsDeviceFirst == NULL && Unregistered == 0);

    Start(1, TRUE);
    HOST_CHECK(Tell(&GraphicsDeviceQueryRemove) == STATUS_UNSUCCESSFUL);
    HOST_CHECK_MSG(DetachQueued && Waits == 0 && OnDesktop, "the parked display is not asked for");
}

/* The device was freed before the notification comes, or there is no desktop, or the display is not on it */
static VOID TestNothingToLeave(VOID)
{
    static const GUID *Events[] = { &GraphicsDeviceQueryRemove, &GraphicsDeviceRemoveComplete };
    PMDEVOBJ Mdev = gpmdev;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Events); i++)
    {
        Start(1, TRUE);
        GlobalPdev.pGraphicsDevice = NULL;
        Notify->pGraphicsDevice = NULL;
        HOST_CHECK(Tell(Events[i]) == STATUS_SUCCESS);
        HOST_CHECK(Waits == 0 && !DetachQueued && !UpdateQueued);

        Start(1, FALSE);
        gpmdev = NULL;
        HOST_CHECK(Tell(Events[i]) == (i == 0 ? STATUS_UNSUCCESSFUL : STATUS_SUCCESS));
        HOST_CHECK(Waits == 0 && !DetachQueued && UpdateQueued == (i == 1));
        gpmdev = Mdev;

        Start(1, FALSE);
        GlobalPdev.pGraphicsDevice = &OtherDevice;
        Leaving->StateFlags = 0;
        OnDesktop = FALSE;
        HOST_CHECK(Tell(Events[i]) == STATUS_SUCCESS);
        HOST_CHECK_MSG(Waits == 0 && !DetachQueued && gpGraphicsDeviceFirst == NULL, "a display that is not on the desktop moves it");
    }
}

/* The disconnected display is on the desktop, whose PDEV is not listed yet */
static VOID TestDisconnectedAttached(VOID)
{
    Start(1, FALSE);
    Leaving->DeviceObject = NULL;
    Leaving->FileObject = NULL;
    OnDesktop = FALSE;
    UserEnterExclusive();
    EngpReleaseDisconnectedGraphicsDevice();
    UserLeave();
    HOST_CHECK_MSG(gpGraphicsDeviceFirst == Leaving, "the disconnected display is freed on the desktop");
}

/* Only a removed device that nothing uses is freed */
static VOID TestReleaseKeeps(VOID)
{
    ULONG Case;

    for (Case = 0; Case < 8; Case++)
    {
        Start(2, FALSE);
        Leaving->bRemoved = (Case & 1) == 0;
        Leaving->StateFlags = Case & 2 ? DISPLAY_DEVICE_ATTACHED_TO_DESKTOP : 0;
        OnDesktop = (Case & 4) != 0;
        UserEnterExclusive();
        EngpReleaseRemovedGraphicsDevices();
        UserLeave();
        HOST_CHECK_MSG((gpGraphicsDeviceFirst == NULL) == (Case == 0), "case %u: the device is %s", Case, gpGraphicsDeviceFirst ? "kept" : "freed");
        HOST_CHECK(Unregistered == (Case == 0));
    }
}

static VOID TestRemovedState(VOID)
{
    ULONG Case;

    for (Case = 0; Case < 4; Case++)
    {
        Start(1, FALSE);
        Leaving->bRemoved = Case & 1;
        Notify->bLeaving = (Case & 2) != 0;
        HOST_CHECK(EngpGraphicsDeviceRemoved(Leaving) == (Case != 0));
        HOST_CHECK(!EngpGraphicsDeviceRemoved(&OtherDevice));
    }
}

static VOID Release(VOID)
{
    IsDesktopThread = FALSE;
    UserEnterExclusive();
    EngpReleaseRemovedGraphicsDevices();
    UserLeave();
}

/* A display that let its device go for a removal hears how the removal ended, and does not open the device before that:
 * Plug and Play refuses a removal while the device is open */
static VOID TestOutcome(BOOL Cancelled, BOOL ReleaseBefore)
{
    static const WCHAR Name[] = L"\\Device\\Video7";

    Start(2, FALSE);
    RtlCopyMemory(Leaving->szNtDeviceName, Name, sizeof(Name));
    HOST_CHECK(EngpIsGraphicsDeviceRegistered(Name));
    HOST_CHECK(Tell(&GraphicsDeviceQueryRemove) == STATUS_SUCCESS);
    HOST_CHECK(!OnDesktop && Waits == 1 && TimedOut == 0 && gpGraphicsDeviceFirst == NULL);
    if (ReleaseBefore)
        Release();
    HOST_CHECK_MSG(Unregistered == 0, "the end of the removal, cancelled %u, is not heard", Cancelled);
    HOST_CHECK_MSG(EngpIsGraphicsDeviceRegistered(Name), "an update would open the device before the removal, cancelled %u", Cancelled);
    HOST_CHECK(!EngpIsGraphicsDeviceRegistered(L"\\Device\\Video8"));
    if (Unregistered != 0)
        return;

    /* The same question again changes nothing */
    UpdateQueued = FALSE;
    Waits = 0;
    HOST_CHECK(Tell(&GraphicsDeviceQueryRemove) == STATUS_SUCCESS && Waits == 0 && !UpdateQueued);
    HOST_CHECK(EngpIsGraphicsDeviceRegistered(Name));

    HOST_CHECK(Tell(Cancelled ? &GraphicsDeviceRemoveCancelled : &GraphicsDeviceRemoveComplete) == STATUS_SUCCESS);
    HOST_CHECK_MSG(UpdateQueued, "nothing looks for the display after the removal, cancelled %u", Cancelled);
    HOST_CHECK_MSG(!EngpIsGraphicsDeviceRegistered(Name), "the device cannot come back after the removal, cancelled %u", Cancelled);
    HOST_CHECK(Unregistered == 0 && Waits == 0);
    Release();
    HOST_CHECK(Unregistered == 1 && IsListEmpty(&gGraphicsDeviceNotifyRetired) && IsListEmpty(&gGraphicsDeviceNotifyList));
}

/* The session ends between the question and the removal */
static VOID TestSessionEnds(VOID)
{
    Start(2, FALSE);
    HOST_CHECK(Tell(&GraphicsDeviceQueryRemove) == STATUS_SUCCESS);
    EngpReleaseAllGraphicsDevices();
    HOST_CHECK_MSG(Unregistered == 1, "%u registrations ended with the session", Unregistered);
}

/* A device that comes back under its name is skipped while the removed one is listed, so another update has to look for it */
static VOID TestReturnsBeforeRelease(BOOL InUse)
{
    Start(2, FALSE);
    OnDesktop = InUse;
    Leaving->StateFlags = 0;
    Leaving->bRemoved = TRUE;
    Release();
    HOST_CHECK((gpGraphicsDeviceFirst == NULL) == !InUse);
    HOST_CHECK_MSG(UpdateQueued == !InUse, "in use %u: an update was asked for: %u", InUse, UpdateQueued);
    UpdateQueued = FALSE;
    OnDesktop = FALSE;
    Release();
    HOST_CHECK(gpGraphicsDeviceFirst == NULL && UpdateQueued == InUse);
    UpdateQueued = FALSE;
    Release();
    HOST_CHECK(!UpdateQueued);
}

/* win32k starts without one of its semaphores, or with both, and leaves none behind */
static VOID TestLoad(VOID)
{
    static DRIVER_OBJECT Driver;
    ULONG Fail;

    for (Fail = 1; Fail <= 3; Fail++)
    {
        FailSemaphore = Fail;
        HOST_CHECK_MSG(InitDeviceImpl(&Driver) == (Fail == 3 ? STATUS_SUCCESS : STATUS_INSUFFICIENT_RESOURCES), "semaphore %u failed", Fail);
        FailSemaphore = 0;
        InitializeListHead(&gGraphicsDeviceNotifyList);
        FreeDeviceImpl();
        HOST_CHECK_MSG(Semaphores == 0 && ghsemMonitorEvents == NULL && ghsemGraphicsDeviceList == NULL, "%u semaphores are left", Semaphores);
    }
}

/* Only a device that win32k still knows gets an event, and a notification without a device does nothing */
static VOID TestEvents(VOID)
{
    TARGET_DEVICE_REMOVAL_NOTIFICATION Notification = { 1, sizeof(Notification), GraphicsDeviceRemoveComplete };

    Start(2, FALSE);
    HOST_CHECK(EngpGraphicsDeviceNotification(&Notification, NULL) == STATUS_SUCCESS && !UpdateQueued);
    EngpNoteMonitorEvent(Leaving);
    HOST_CHECK(Leaving->lMonitorEvent == 0);
    EngpAllowMonitorEvents(Leaving);
    HOST_CHECK(!ListHeld);
    EngpNoteMonitorEvent(Leaving);
    HOST_CHECK(Leaving->lMonitorEvent == 1);
    EngpReleaseAllGraphicsDevices();
    HOST_CHECK(gpMonitorEventDevices == NULL);
}

int main(void)
{
    ULONG Case;

    TestLoad();
    TestEvents();
    for (Case = 0; Case < 4; Case++)
        TestReturnsWhileInUse(Case & 1, (Case & 2) != 0);
    for (Case = 0; Case < 4; Case++)
        TestOutcome(Case & 1, (Case & 2) != 0);
    TestSessionEnds();
    TestReturnsBeforeRelease(FALSE);
    TestReturnsBeforeRelease(TRUE);

    for (Case = 0; Case < 8; Case++)
        TestReleasedPrimary(Case & 1, (Case & 2) != 0, (Case & 4) != 0);

    TestRemovedInUse(FALSE, TRUE);
    TestRemovedInUse(TRUE, TRUE);
    TestRemovedInUse(TRUE, FALSE);
    RunRemoved("the only display", 1, FALSE);
    RunRemoved("the only display, another is parked", 1, TRUE);
    RunRemoved("one display of two", 2, FALSE);

    /* The question before a removal still moves no desktop that has only this display */
    Start(1, FALSE);
    HOST_CHECK(Tell(&GraphicsDeviceQueryRemove) == STATUS_UNSUCCESSFUL);
    HOST_CHECK(OnDesktop && Waits == 0 && !DetachQueued && !UpdateQueued && !Leaving->bRemoved);

    /* Another driver, or another output of the same adapter, refused: a display that left for the removal can come back */
    Start(2, FALSE);
    HOST_CHECK(Tell(&GraphicsDeviceRemoveCancelled) == STATUS_SUCCESS);
    HOST_CHECK(OnDesktop && Waits == 0 && !DetachQueued && !Leaving->bRemoved && gpGraphicsDeviceFirst == Leaving);
    HOST_CHECK_MSG(UpdateQueued, "nothing looks for the displays that left for the cancelled removal");

    /* Nowhere to go: the device stays listed and the removal goes on */
    Start(1, FALSE);
    CanMove = FALSE;
    HOST_CHECK(Tell(&GraphicsDeviceRemoveComplete) == STATUS_SUCCESS);
    HOST_CHECK(OnDesktop && gpGraphicsDeviceFirst == Leaving && !Notify->bLeaving && Waits == 1);

    TestAsked();
    TestNothingToLeave();
    TestReleaseKeeps();
    TestDisconnectedAttached();
    TestRemovedState();
    return HOST_CHECK_DONE();
}
