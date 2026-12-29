/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A monitor event that names a graphics device win32k has freed, or frees meanwhile, does not touch its memory
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "subsystems/win/win32k/gdi/eng/device.c"
#define DbgDefaultChannel CalloutDebugChannel
#include "subsystems/win/win32k/gdi/eng/videocallout.c"
#include <hostrt.h>
#include <pthread.h>
#include <semaphore.h>

#define FREED 0x5A

static MDEVOBJ Desktop;
PMDEVOBJ gpmdev = &Desktop;
PUSER_SESSION gpDisplaySession;
static GRAPHICS_DEVICE *Freed;
static ULONG Updates, Frees;
static volatile LONG Readers;
static pthread_mutex_t EventLock = PTHREAD_MUTEX_INITIALIZER;
static __thread BOOL InEvent;
static PGRAPHICS_DEVICE Named;
static pthread_t FreeThread;
static sem_t FreeReached;
static BOOL FreeMeanwhile, Raced;

VOID UserQueueDisplayConfigurationUpdate(VOID) { HOST_CHECK(Readers == 0); Updates++; }
BOOL FASTCALL UserIsEntered(VOID) { return FALSE; }
PVOID NTAPI PsGetCurrentProcessWin32Process(VOID) { return NULL; }

/* The memory stays, so that a write to it can be seen */
VOID NTAPI ExFreePoolWithTag(PVOID Memory, ULONG Tag)
{
    if (Memory != Freed)
        return;
    HOST_CHECK_MSG(Readers == 0, "the device is freed while an event marks it");
    memset(Memory, FREED, sizeof(*Freed));
    Frees++;
}

static void *FreeDevice(void *Context)
{
    EngpFreeGraphicsDevice(Freed);
    return NULL;
}

VOID NTAPI EngAcquireSemaphore(HSEMAPHORE Semaphore)
{
    if (Semaphore != ghsemMonitorEvents)
        return;
    if (!InEvent)
        sem_post(&FreeReached);
    HOST_CHECK(pthread_mutex_lock(&EventLock) == 0);
    if (!InEvent)
        return;
    InterlockedIncrement(&Readers);
    if (FreeMeanwhile)
    {
        FreeMeanwhile = FALSE;
        Raced = TRUE;
        HOST_CHECK(pthread_create(&FreeThread, NULL, FreeDevice, NULL) == 0);
        sem_wait(&FreeReached);
    }
}

VOID NTAPI EngReleaseSemaphore(HSEMAPHORE Semaphore)
{
    if (Semaphore != ghsemMonitorEvents)
        return;
    if (InEvent)
        InterlockedDecrement(&Readers);
    HOST_CHECK(pthread_mutex_unlock(&EventLock) == 0);
}

/* A device that cannot be registered: the memory for its strings is missing, after dxgkrnl already knows it */
static DEVICE_OBJECT NewDeviceObject;
static FILE_OBJECT NewFile;
static BOOL Registering;
static ULONG FileReferences;
static BOOL InUse;

VOID NTAPI RtlAssert(PVOID Assertion, PVOID FileName, ULONG Line, PCHAR Message)
{
    HOST_CHECK_MSG(Registering && strcmp(Assertion, "FALSE") == 0, "%s", (char *)Assertion);
}

NTSTATUS NTAPI IoGetDeviceObjectPointer(PUNICODE_STRING Name, ACCESS_MASK Access, PFILE_OBJECT *File, PDEVICE_OBJECT *Device)
{
    *File = &NewFile;
    FileReferences++;
    *Device = &NewDeviceObject;
    return STATUS_SUCCESS;
}

LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object)
{
    if (Object == &NewFile)
        FileReferences--;
    return 1;
}

PUSER_SESSION FASTCALL UserGetCurrentSession(VOID) { return NULL; }
BOOLEAN WddmHandOverIsActive(VOID) { return FALSE; }

static NTSTATUS QueryStatus;
static ULONG QueryMonitor, QuerySize;

/* The request and its buffer stand for the driver that answers it */
PIRP NTAPI IoBuildDeviceIoControlRequest(ULONG Code, PDEVICE_OBJECT Device, PVOID In, ULONG InSize, PVOID Out, ULONG OutSize,
                                         BOOLEAN Internal, PKEVENT Event, PIO_STATUS_BLOCK Iosb)
{
    static IRP Irp;

    HOST_CHECK(Device == &NewDeviceObject);
    if (Code == IOCTL_VIDEO_DXGK_QUERY_SOURCE_MONITOR)
    {
        HOST_CHECK(OutSize == sizeof(ULONG));
        *(PULONG)Out = QueryMonitor;
        Iosb->Information = QuerySize;
        return &Irp;
    }
    if (Code == IOCTL_VIDEO_USE_DEVICE_IN_SESSION)
    {
        HOST_CHECK(FileReferences == 1);
        InUse = ((PVIDEO_DEVICE_SESSION_STATUS)In)->bEnable != 0;
        ((PVIDEO_DEVICE_SESSION_STATUS)Out)->bSuccess = TRUE;
    }
    else
        Named = ((PVIDEO_WIN32K_CALLBACKS)In)->PhysDisp;
    Iosb->Information = OutSize;
    return &Irp;
}

NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT Device, PIRP Irp) { return QueryStatus; }

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE Type, SIZE_T Size, ULONG Tag)
{
    return Tag == GDITAG_DRVSUP ? NULL : calloc(1, Size);
}

static PGRAPHICS_DEVICE NewDevice(PFILE_OBJECT File)
{
    PGRAPHICS_DEVICE Device = calloc(1, sizeof(*Device));

    Device->FileObject = File;
    Device->DeviceObject = &NewDeviceObject;
    EngpAllowMonitorEvents(Device);
    return Device;
}

static VOID Event(PGRAPHICS_DEVICE Device)
{
    VIDEO_WIN32K_CALLBACKS_PARAMS Params = { VideoDxgkMonitorEventCallout, Device, 0, STATUS_PENDING };

    Updates = 0;
    InEvent = TRUE;
    VideoPortCallout(&Params);
    InEvent = FALSE;
    HOST_CHECK(Params.Status == STATUS_SUCCESS);
    HOST_CHECK_MSG(Updates == 1, "an event asks for %u display updates", Updates);
}

static VOID CheckFreed(const char *Case)
{
    ULONG i, Changed = 0;

    HOST_CHECK(Frees == 1);
    for (i = 0; i < sizeof(*Freed); i++)
        Changed += ((PUCHAR)Freed)[i] != FREED;
    HOST_CHECK_MSG(Changed == 0, "%s: %u bytes of the freed device changed", Case, Changed);
    Frees = 0;
}

/* A driver that does not know the query, or answers it with less, says nothing about the monitor */
static VOID TestMonitorQuery(VOID)
{
    static const struct { NTSTATUS Status; ULONG Monitor, Size; BOOL Answers; } Cases[] =
    {
        { STATUS_SUCCESS, 1, sizeof(ULONG), TRUE },
        { STATUS_SUCCESS, 0, sizeof(ULONG), TRUE },
        { STATUS_SUCCESS, 0, 0, FALSE },
        { STATUS_NOT_IMPLEMENTED, 0, sizeof(ULONG), FALSE },
    };
    static GRAPHICS_DEVICE Device;
    ULONG i;

    Device.DeviceObject = &NewDeviceObject;
    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        QueryStatus = Cases[i].Status;
        QueryMonitor = Cases[i].Monitor;
        QuerySize = Cases[i].Size;
        HOST_CHECK_MSG(EngpAnswersMonitorQuery(&Device) == Cases[i].Answers, "monitor query %u: answered", i);
    }
}

int main(void)
{
    static FILE_OBJECT File;
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\Video9"), Drivers = RTL_CONSTANT_STRING(L"cdd");
    PGRAPHICS_DEVICE First, Last;

    InitializeListHead(&gGraphicsDeviceNotifyList);
    InitializeListHead(&gGraphicsDeviceNotifyRetired);
    InitializeListHead(&gGraphicsDeviceNotifyAgreed);
    sem_init(&FreeReached, 0, 0);
    ghsemMonitorEvents = (HSEMAPHORE)&EventLock;

    First = NewDevice(&File);
    Freed = NewDevice(&File);
    Last = NewDevice(&File);
    Event(First);
    Event(Freed);
    HOST_CHECK(First->lMonitorEvent == 1 && Freed->lMonitorEvent == 1 && Last->lMonitorEvent == 0);
    Event(NULL);
    HOST_CHECK(Last->lMonitorEvent == 0);

    EngpFreeGraphicsDevice(Freed);
    Event(Freed);
    CheckFreed("an event after the device was freed");
    First->lMonitorEvent = 0;
    Event(First);
    Event(Last);
    HOST_CHECK(First->lMonitorEvent == 1 && Last->lMonitorEvent == 1);

    /* The device is freed while an event marks it */
    while (sem_trywait(&FreeReached) == 0);
    Freed = First;
    FreeMeanwhile = TRUE;
    Event(Freed);
    HOST_CHECK_MSG(Raced, "an event marks a device without the lock that keeps it");
    if (Raced)
    {
        HOST_CHECK(pthread_join(FreeThread, NULL) == 0);
        CheckFreed("an event while the device is freed");
    }
    FreeMeanwhile = FALSE;
    Last->lMonitorEvent = 0;
    Event(Last);
    HOST_CHECK(Last->lMonitorEvent == 1);
    Freed = Last;
    EngpFreeGraphicsDevice(Last);
    HOST_CHECK(gpMonitorEventDevices == NULL);

    gpDisplaySession = (PUSER_SESSION)&Desktop;
    Registering = TRUE;
    HOST_CHECK(EngpRegisterGraphicsDevice(&Name, &Drivers, &Name) == NULL);
    Registering = FALSE;
    HOST_CHECK_MSG(Named != NULL && gpMonitorEventDevices == NULL, "a device that was not registered can still be named");
    HOST_CHECK_MSG(!InUse, "a device that was not registered stays with the session");
    HOST_CHECK_MSG(FileReferences == 0, "%u references to the file of a device that was not registered", FileReferences);
    TestMonitorQuery();
    return HOST_CHECK_DONE();
}
