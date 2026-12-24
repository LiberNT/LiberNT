/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A display removed while its PDEV is in use gives its device name back once the PDEV is gone
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/gdi/eng/device.c"
#include <hostrt.h>

static ULONG Updates, Detaches, Unregistered, Dereferenced;
static BOOL InUse;
static MDEVOBJ Desktop;
static PDEVOBJ Global;

PMDEVOBJ gpmdev;
PPDEVOBJ gppdevDetached;

PVOID NTAPI PsGetCurrentProcessWin32Process(VOID) { return NULL; }
VOID NTAPI UserQueueDisplayConfigurationUpdate(VOID) { Updates++; }
VOID NTAPI UserQueueDisplayDetach(VOID) { Detaches++; }
VOID FASTCALL UserEnterExclusive(VOID) { }
VOID FASTCALL UserLeave(VOID) { }
BOOL FASTCALL UserIsEntered(VOID) { return FALSE; }
BOOL FASTCALL UserIsEnteredExclusive(VOID) { return TRUE; }
VOID APIENTRY EngAcquireSemaphore(HSEMAPHORE Semaphore) { }
VOID NTAPI EngAcquireSemaphoreShared(HSEMAPHORE Semaphore) { }
VOID APIENTRY EngReleaseSemaphore(HSEMAPHORE Semaphore) { }
BOOL NTAPI PDEVOBJ_bGraphicsDeviceInUse(PGRAPHICS_DEVICE pGraphicsDevice) { return InUse; }
NTSTATUS NTAPI IoUnregisterPlugPlayNotificationEx(PVOID Entry) { Unregistered++; return STATUS_SUCCESS; }
LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object) { Dereferenced++; return 1; }

static PGRAPHICS_DEVICE AddDevice(PCWSTR NtName)
{
    PGRAPHICS_DEVICE Device = ExAllocatePoolZero(PagedPool, sizeof(*Device), GDITAG_GDEVICE);
    PGRAPHICS_DEVICE_NOTIFY Notify = ExAllocatePoolZero(NonPagedPool, sizeof(*Notify), GDITAG_GDEVICE);

    wcscpy(Device->szNtDeviceName, NtName);
    wcscpy(Device->szWinDeviceName, L"\\\\.\\DISPLAY9");
    Device->DeviceObject = (PDEVICE_OBJECT)Device;
    Device->FileObject = (PFILE_OBJECT)Device;
    Device->pDiplayDrivers = ExAllocatePoolZero(PagedPool, sizeof(WCHAR), GDITAG_DRVSUP);
    EngpLinkGraphicsDevice(Device);
    Notify->pGraphicsDevice = Device;
    InsertTailList(&gGraphicsDeviceNotifyList, &Notify->ListEntry);
    return Device;
}

static VOID Run(const char *Case, BOOL InUseAtRemoval, BOOL Primary)
{
    TARGET_DEVICE_REMOVAL_NOTIFICATION Notification = { 0 };
    PGRAPHICS_DEVICE Device;
    NTSTATUS Status;

    Updates = Detaches = Unregistered = Dereferenced = 0;
    InitializeListHead(&gGraphicsDeviceNotifyList);
    InitializeListHead(&gGraphicsDeviceNotifyRetired);
    gpGraphicsDeviceFirst = gpGraphicsDeviceLast = NULL;
    gpmdev = &Desktop;
    Desktop.cDev = 1;
    Desktop.ppdevGlobal = &Global;
    Device = AddDevice(L"\\Device\\Video1");
    gpPrimaryGraphicsDevice = Primary ? Device : NULL;
    InUse = InUseAtRemoval;

    Notification.Event = GraphicsDeviceRemoveComplete;
    Status = EngpGraphicsDeviceNotification(&Notification,
                                            CONTAINING_RECORD(gGraphicsDeviceNotifyList.Flink, GRAPHICS_DEVICE_NOTIFY, ListEntry));
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s: the notification returned 0x%x", Case, Status);
    HOST_CHECK_MSG(EngpIsGraphicsDeviceRegistered(L"\\Device\\Video1") == (InUseAtRemoval || Primary),
                   "%s: wrong registration right after the removal", Case);
    HOST_CHECK_MSG(Updates == (InUseAtRemoval && !Primary), "%s: %u updates were queued", Case, Updates);

    EngpReleaseRemovedGraphicsDevices();
    HOST_CHECK_MSG(EngpIsGraphicsDeviceRegistered(L"\\Device\\Video1") == (InUseAtRemoval || Primary),
                   "%s: a device in use was released", Case);

    InUse = FALSE;
    EngpReleaseRemovedGraphicsDevices();
    HOST_CHECK_MSG(EngpIsGraphicsDeviceRegistered(L"\\Device\\Video1") == Primary, "%s: the removed device keeps its name", Case);
    HOST_CHECK_MSG(Unregistered == !Primary && Dereferenced == !Primary, "%s: %u notifications and %u files were released", Case,
                   Unregistered, Dereferenced);
    HOST_CHECK(Detaches == 0);
}

int main(void)
{
    Run("idle", FALSE, FALSE);
    Run("in use", TRUE, FALSE);
    Run("primary", FALSE, TRUE);
    return HOST_CHECK_DONE();
}
