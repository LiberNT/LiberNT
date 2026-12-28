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
VOID APIENTRY EngAcquireSemaphore(HSEMAPHORE Semaphore) { HOST_CHECK(!ListHeld); pthread_mutex_lock(&ListLock); ListHeld = TRUE; }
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
    KeInitializeEvent(&Notify->LeftDesktop, NotificationEvent, FALSE);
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

int main(void)
{
    ULONG Case;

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

    /* Nowhere to go: the device stays listed and the removal goes on */
    Start(1, FALSE);
    CanMove = FALSE;
    HOST_CHECK(Tell(&GraphicsDeviceRemoveComplete) == STATUS_SUCCESS);
    HOST_CHECK(OnDesktop && gpGraphicsDeviceFirst == Leaving && !Notify->bLeaving && Waits == 1);
    return HOST_CHECK_DONE();
}
