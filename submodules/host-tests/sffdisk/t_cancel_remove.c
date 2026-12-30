/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An SD storage driver succeeds a cancelled remove even when its bus interface cannot be reopened
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifdef SFFP_SD
#include "drivers/storage/class/sffp_sd/sffp_sd.c"
#define EXTENSION SFFP_SD_EXTENSION
#define Pnp SffpSdPnp
#else
#include "drivers/storage/class/sffdisk/sffdisk.c"
#include "drivers/storage/class/sffdisk/readwrite.c"
#include <pthread.h>
#define EXTENSION SFFDISK_DEVICE_EXTENSION
#define Pnp SffdiskPnp
#endif
#include <hostrt.h>

static ULONG Completions;
static NTSTATUS OpenStatus, Completed = -1;

static NTSTATUS NTAPI InitializeInterface(PVOID Context, PSDBUS_INTERFACE_PARAMETERS InterfaceParameters)
{
    return STATUS_SUCCESS;
}

static VOID NTAPI InterfaceDereference(PVOID Context)
{
}

NTSTATUS SdBusOpenInterface(PDEVICE_OBJECT Pdo, PSDBUS_INTERFACE_STANDARD InterfaceStandard, USHORT Size, USHORT Version)
{
    InterfaceStandard->InitializeInterface = InitializeInterface;
    InterfaceStandard->InterfaceDereference = InterfaceDereference;
    return OpenStatus;
}

#ifndef SFFP_SD
static pthread_mutex_t Gate = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t Changed = PTHREAD_COND_INITIALIZER;
static __thread ULONG Reader;
static ULONG Returned, Order[24], Transfers;
static PKEVENT Waiting[5];
static BOOLEAN ReleaseFirst;

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode,
                                     BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    PKEVENT Event = Object;

    HOST_CHECK(!Timeout && Mode == KernelMode && !Alertable && KeGetCurrentIrql() <= APC_LEVEL);
    if (!Reader)
        return Event->Header.SignalState ? STATUS_SUCCESS : STATUS_TIMEOUT;
    Waiting[Reader] = Event;
    pthread_cond_broadcast(&Changed);
    while (!Event->Header.SignalState)
        pthread_cond_wait(&Changed, &Gate);
    Waiting[Reader] = NULL;
    return STATUS_SUCCESS;
}
#endif

NTSTATUS SdBusSubmitRequest(PVOID InterfaceContext, PSDBUS_REQUEST_PACKET Packet)
{
#ifndef SFFP_SD
    Order[Transfers++] = Reader;
    pthread_cond_broadcast(&Changed);
    while (Reader == 1 && !ReleaseFirst)
        pthread_cond_wait(&Changed, &Gate);
#endif
    return STATUS_SUCCESS;
}

/* The lower drivers complete the IRP at once with the status it carries */
NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    return Irp->IoStatus.Status;
}

VOID FASTCALL IofCompleteRequest(PIRP Irp, CCHAR PriorityBoost)
{
    Completions++;
    Completed = Irp->IoStatus.Status;
}

static NTSTATUS Send(EXTENSION *Extension)
{
    static DEVICE_OBJECT Device, Lower;
    static IO_STACK_LOCATION Stack[3];
    IRP Irp;

    RtlZeroMemory(&Irp, sizeof(Irp));
    RtlZeroMemory(Stack, sizeof(Stack));
    Device.DeviceExtension = Extension;
    Extension->LowerDevice = &Lower;
    Irp.Tail.Overlay.CurrentStackLocation = &Stack[2];
    Irp.CurrentLocation = 3;
    Irp.StackCount = 3;
    Irp.IoStatus.Status = STATUS_NOT_SUPPORTED;
    Stack[2].MajorFunction = IRP_MJ_PNP;
    Stack[2].MinorFunction = IRP_MN_CANCEL_REMOVE_DEVICE;
    Completed = -1;
    return Pnp(&Device, &Irp);
}

#ifndef SFFP_SD
static DEVICE_OBJECT Disk;
static PIRP LowerPower;
static POWER_STATE Target;
static PREQUEST_POWER_COMPLETE Finish;
static PVOID Cookie;
static NTSTATUS RequestStatus;
static ULONG Requests;

POWER_STATE NTAPI PoSetPowerState(PDEVICE_OBJECT Device, POWER_STATE_TYPE Type, POWER_STATE State)
{
    HOST_CHECK(Device == &Disk && Type == DevicePowerState);
    return State;
}

NTSTATUS NTAPI PoRequestPowerIrp(PDEVICE_OBJECT Device, UCHAR Minor, POWER_STATE State, PREQUEST_POWER_COMPLETE Done,
                                 PVOID Context, PIRP *Out)
{
    HOST_CHECK(Device == &Disk && Minor == IRP_MN_SET_POWER && !Out);
    HOST_CHECK(!LowerPower && !Finish && Done);
    if (Requests)
        HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL && State.DeviceState == PowerDeviceD0);
    Requests++;
    if (RequestStatus == STATUS_PENDING)
    {
        Target = State;
        Finish = Done;
        Cookie = Context;
    }
    return RequestStatus;
}

NTSTATUS NTAPI PoCallDriver(PDEVICE_OBJECT Device, PIRP Irp)
{
    HOST_CHECK(!LowerPower && Device == ((EXTENSION *)Disk.DeviceExtension)->LowerDevice);
    IoSetNextIrpStackLocation(Irp);
    IoMarkIrpPending(Irp);
    LowerPower = Irp;
    return STATUS_PENDING;
}

static VOID Answer(NTSTATUS Status)
{
    PIRP Irp = LowerPower;
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    LowerPower = NULL;
    Irp->IoStatus.Status = Status;
    Irp->PendingReturned = TRUE;
    Irp->CurrentLocation++;
    Irp->Tail.Overlay.CurrentStackLocation++;
    if (!Stack->CompletionRoutine || Stack->CompletionRoutine(&Disk, Irp, Stack->Context) != STATUS_MORE_PROCESSING_REQUIRED)
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

static VOID Cycle(EXTENSION *Ext, SYSTEM_POWER_STATE State, NTSTATUS Bus, NTSTATUS Request, NTSTATUS Result)
{
    PIRP System = HostAllocateIrp(2);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(System);
    ULONG Waits = HostWaitCalls;
    DEVICE_POWER_STATE D = State == PowerSystemWorking ? PowerDeviceD0 : PowerDeviceD3;

    Requests = Completions = 0;
    RequestStatus = Request;
    Stack->DeviceObject = &Disk;
    Stack->MajorFunction = IRP_MJ_POWER;
    Stack->MinorFunction = IRP_MN_SET_POWER;
    Stack->Parameters.Power.Type = SystemPowerState;
    Stack->Parameters.Power.State.SystemState = State;
    HOST_CHECK(SffdiskPower(&Disk, System) == STATUS_PENDING);
    HOST_CHECK(!Requests && !Completions && LowerPower == System);
    Answer(Bus);
    HOST_CHECK(Requests == NT_SUCCESS(Bus));
    if (NT_SUCCESS(Bus) && Request == STATUS_INSUFFICIENT_RESOURCES && D == PowerDeviceD0)
    {
        KIRQL Saved = HostIrql;

        HOST_CHECK(!Completions && HostQueuedWorkItems() == 1);
        HostIrql = PASSIVE_LEVEL;
        HOST_CHECK(HostRunWorkItems() == 1);
        HostIrql = Saved;
        HOST_CHECK(Requests == 2 && !HostQueuedWorkItems());
    }
    if (NT_SUCCESS(Bus) && Request == STATUS_PENDING)
    {
        HOST_CHECK(Finish && Target.DeviceState == D && !Completions);
        if (Finish)
        {
            PIRP Device = HostAllocateIrp(2);
            PIO_STACK_LOCATION Location = IoGetCurrentIrpStackLocation(Device);
            PREQUEST_POWER_COMPLETE Callback = Finish;

            Finish = NULL;
            Location->DeviceObject = &Disk;
            Location->MajorFunction = IRP_MJ_POWER;
            Location->MinorFunction = IRP_MN_SET_POWER;
            Location->Parameters.Power.Type = DevicePowerState;
            Location->Parameters.Power.State = Target;
            Ext->RemoveLock.Common.Removed = Result == STATUS_DELETE_PENDING;
            SffdiskPower(&Disk, Device);
            if (LowerPower)
            {
                HOST_CHECK(Ext->RemoveLock.Common.IoCount == 3 && !Completions);
                if (D == PowerDeviceD0)
                {
                    HOST_CHECK(Ext->DevicePowerState == PowerDeviceD3);
                }
                Answer(Result);
            }
            HOST_CHECK(Completions == 1 && Device->IoStatus.Status == Result);
            HOST_CHECK(Ext->RemoveLock.Common.IoCount == 2);
            Callback(&Disk, IRP_MN_SET_POWER, Target, Cookie, &Device->IoStatus);
            HOST_CHECK(Completions == 2);
            free(Device);
        }
    }
    else
        HOST_CHECK(Completions == 1);
    HOST_CHECK(System->IoStatus.Status == STATUS_SUCCESS && Ext->RemoveLock.Common.IoCount == 1);
    HOST_CHECK(HostWaitCalls == Waits);
    free(System);
}

static PIRP Read[5];
static pthread_t Threads[5];

static void *ReadSector(void *Context)
{
    pthread_mutex_lock(&Gate);
    Reader = (ULONG)(ULONG_PTR)Context;
    SffdiskReadWrite(&Disk, Read[Reader]);
    Returned |= 1u << Reader;
    pthread_cond_broadcast(&Changed);
    pthread_mutex_unlock(&Gate);
    return NULL;
}

static VOID LaunchRead(ULONG Index)
{
    static UCHAR Data[5][512];
    PIRP Irp = Read[Index] = HostAllocateIrp(2);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    Irp->Flags = IRP_PAGING_IO;
    IoAllocateMdl(Data[Index], 512, FALSE, FALSE, Irp);
    Stack->DeviceObject = &Disk;
    Stack->MajorFunction = IRP_MJ_READ;
    Stack->Parameters.Read.Length = 512;
    HOST_CHECK(!pthread_create(&Threads[Index], NULL, ReadSector, (void *)(ULONG_PTR)Index));
    while (!Waiting[Index] && !(Returned & (1u << Index)) && !(Index == 1 && Transfers))
        pthread_cond_wait(&Changed, &Gate);
}

static VOID StartRead(ULONG Index)
{
    LaunchRead(Index);
    HOST_CHECK(!(Returned & (1u << Index)));
}

static VOID DeviceSet(DEVICE_POWER_STATE State)
{
    PIRP Irp = HostAllocateIrp(2);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    Stack->DeviceObject = &Disk;
    Stack->MajorFunction = IRP_MJ_POWER;
    Stack->MinorFunction = IRP_MN_SET_POWER;
    Stack->Parameters.Power.Type = DevicePowerState;
    Stack->Parameters.Power.State.DeviceState = State;
    HOST_CHECK(SffdiskPower(&Disk, Irp) == STATUS_PENDING);
}

static VOID WaitRead(ULONG Index, NTSTATUS Expected)
{
    pthread_cond_broadcast(&Changed);
    while (!(Returned & (1u << Index)))
        pthread_cond_wait(&Changed, &Gate);
    pthread_join(Threads[Index], NULL);
    HOST_CHECK(Read[Index]->IoStatus.Status == Expected);
    HOST_CHECK(Read[Index]->IoStatus.Information == (NT_SUCCESS(Expected) ? 512 : 0));
    HOST_CHECK(!Read[Index]->CancelRoutine);
    IoFreeMdl(Read[Index]->MdlAddress);
    free(Read[Index]);
}

static VOID TestMissedDown(EXTENSION *Ext)
{
    PIRP System = HostAllocateIrp(2);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(System);

    StartRead(1);
    Requests = Completions = 0;
    RequestStatus = STATUS_INSUFFICIENT_RESOURCES;
    Stack->DeviceObject = &Disk;
    Stack->MajorFunction = IRP_MJ_POWER;
    Stack->MinorFunction = IRP_MN_SET_POWER;
    Stack->Parameters.Power.Type = SystemPowerState;
    Stack->Parameters.Power.State.SystemState = PowerSystemSleeping3;
    HOST_CHECK(SffdiskPower(&Disk, System) == STATUS_PENDING);
    Answer(STATUS_SUCCESS);
    HOST_CHECK(Requests == 1 && !Completions && !LowerPower);
    HOST_CHECK(Ext->OutstandingBusRequests == 1 && Ext->RemoveLock.Common.IoCount == 3);
    ReleaseFirst = TRUE;
    WaitRead(1, STATUS_SUCCESS);
    HOST_CHECK(Completions == 2 && !LowerPower && System->IoStatus.Status == STATUS_SUCCESS);
    HOST_CHECK(Ext->RemoveLock.Common.IoCount == 1);
    free(System);

    StartRead(2);
    HOST_CHECK(Transfers == 1 && !Ext->OutstandingBusRequests);
    DeviceSet(PowerDeviceD0);
    Answer(STATUS_SUCCESS);
    WaitRead(2, STATUS_SUCCESS);
    HOST_CHECK(Transfers == 2 && Order[0] == 1 && Order[1] == 2);
    HOST_CHECK(Ext->RemoveLock.Common.IoCount == 1);
    Returned = Transfers = 0;
    ReleaseFirst = FALSE;
}

static VOID TestMissedWake(EXTENSION *Ext, BOOLEAN Persistent, BOOLEAN Remove)
{
    PIRP System = HostAllocateIrp(2);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(System);
    NTSTATUS Expected = Persistent || Remove ? STATUS_NO_MEDIA_IN_DEVICE : STATUS_SUCCESS;

    DeviceSet(PowerDeviceD3);
    Answer(STATUS_SUCCESS);
    StartRead(2);
    Requests = Completions = 0;
    RequestStatus = STATUS_INSUFFICIENT_RESOURCES;
    Stack->DeviceObject = &Disk;
    Stack->MajorFunction = IRP_MJ_POWER;
    Stack->MinorFunction = IRP_MN_SET_POWER;
    Stack->Parameters.Power.Type = SystemPowerState;
    Stack->Parameters.Power.State.SystemState = PowerSystemWorking;
    HOST_CHECK(SffdiskPower(&Disk, System) == STATUS_PENDING);
    Answer(STATUS_SUCCESS);
    HOST_CHECK(Requests == 1 && !Completions && !LowerPower && !Finish);
    HOST_CHECK(HostQueuedWorkItems() == 1 && Ext->RemoveLock.Common.IoCount == 3);
    if (!Persistent)
        RequestStatus = STATUS_PENDING;
    if (Remove)
        SffdiskBlockBusRequests(Ext);
    HOST_CHECK(HostRunWorkItems() == 1);
    HOST_CHECK(Requests == (Remove ? 1 : 2) && !HostQueuedWorkItems());
    HOST_CHECK(!!Finish == NT_SUCCESS(Expected));
    if (Finish)
    {
        IO_STATUS_BLOCK Result = {0};
        PREQUEST_POWER_COMPLETE Callback = Finish;

        HOST_CHECK(!Completions && Target.DeviceState == PowerDeviceD0 && Cookie == System);
        Finish = NULL;
        DeviceSet(PowerDeviceD0);
        Answer(STATUS_SUCCESS);
        Callback(&Disk, IRP_MN_SET_POWER, Target, Cookie, &Result);
    }
    HOST_CHECK(Completions == (NT_SUCCESS(Expected) ? 2 : 1) && System->IoStatus.Status == STATUS_SUCCESS);
    WaitRead(2, Expected);
    LaunchRead(3);
    WaitRead(3, Expected);
    HOST_CHECK(Transfers == (NT_SUCCESS(Expected) ? 2 : 0));
    if (NT_SUCCESS(Expected))
        HOST_CHECK(Order[0] == 2 && Order[1] == 3);
    HOST_CHECK(!Ext->OutstandingBusRequests && Ext->RemoveLock.Common.IoCount == 1);
    free(System);

    if (Remove)
        SffdiskUnblockBusRequests(Ext);
    if (Ext->DevicePowerState != PowerDeviceD0)
    {
        DeviceSet(PowerDeviceD0);
        Answer(STATUS_SUCCESS);
    }
    Returned = Transfers = 0;
}

static VOID TestDrain(EXTENSION *Ext)
{
    Ext->Present = Ext->MediaPresent = TRUE;
    Ext->TotalSectors = 16;
    Ext->BytesPerSector = 512;
    Ext->RemoveLock.Common.Removed = FALSE;
    pthread_mutex_lock(&Gate);
    TestMissedDown(Ext);
    TestMissedWake(Ext, FALSE, FALSE);
    TestMissedWake(Ext, TRUE, FALSE);
    TestMissedWake(Ext, FALSE, TRUE);
    StartRead(1);
    DeviceSet(PowerDeviceD3);
    HOST_CHECK(!LowerPower && Ext->OutstandingBusRequests == 1);
    StartRead(2);
    StartRead(3);
    ReleaseFirst = TRUE;
    WaitRead(1, STATUS_SUCCESS);
    HOST_CHECK(LowerPower && Transfers == 1);
    Answer(STATUS_SUCCESS);
    HOST_CHECK(IoCancelIrp(Read[3]));
    WaitRead(3, STATUS_CANCELLED);
    DeviceSet(PowerDeviceD3);
    Answer(STATUS_SUCCESS);
    DeviceSet(PowerDeviceD0);
    StartRead(4);
    HOST_CHECK(Transfers == 1 && !Ext->OutstandingBusRequests);
    Answer(STATUS_SUCCESS);
    WaitRead(2, STATUS_SUCCESS);
    WaitRead(4, STATUS_SUCCESS);
    HOST_CHECK(Transfers == 3 && Order[0] == 1 && Order[1] == 2 && Order[2] == 4);
    Returned = 0;
    DeviceSet(PowerDeviceD3);
    Answer(STATUS_SUCCESS);
    StartRead(2);
    DeviceSet(PowerDeviceD0);
    Answer(STATUS_NO_SUCH_DEVICE);
    WaitRead(2, STATUS_NO_MEDIA_IN_DEVICE);
    DeviceSet(PowerDeviceD0);
    Answer(STATUS_SUCCESS);
    DeviceSet(PowerDeviceD3);
    Answer(STATUS_SUCCESS);
    StartRead(3);
    SffdiskBlockBusRequests(Ext);
    WaitRead(3, STATUS_NO_MEDIA_IN_DEVICE);
    HOST_CHECK(!Ext->OutstandingBusRequests && Ext->RemoveLock.Common.IoCount == 1 && Transfers == 3);
    pthread_mutex_unlock(&Gate);
}

static VOID TestPower(EXTENSION *Ext)
{
    KIRQL Old;
    FILE_OBJECT Owner = {0};

    Disk.DeviceExtension = Ext;
    Ext->Self = &Disk;
    Ext->WakeWork = IoAllocateWorkItem(&Disk);
    HOST_CHECK(Ext->WakeWork != NULL);
    Ext->DevicePowerState = PowerDeviceD0;
    Ext->ChannelOwner = &Owner;
    IoInitializeRemoveLock(&Ext->RemoveLock, TAG_SFFDISK, 0, 0);
    KeRaiseIrql(DISPATCH_LEVEL, &Old);
    Cycle(Ext, PowerSystemSleeping3, STATUS_UNSUCCESSFUL, STATUS_PENDING, STATUS_UNSUCCESSFUL);
    Cycle(Ext, PowerSystemSleeping3, STATUS_SUCCESS, STATUS_PENDING, STATUS_UNSUCCESSFUL);
    HOST_CHECK(Ext->DevicePowerState == PowerDeviceD0);
    Cycle(Ext, PowerSystemSleeping3, STATUS_SUCCESS, STATUS_PENDING, STATUS_SUCCESS);
    HOST_CHECK(Ext->DevicePowerState == PowerDeviceD3);
    Cycle(Ext, PowerSystemWorking, STATUS_SUCCESS, STATUS_INSUFFICIENT_RESOURCES, STATUS_INSUFFICIENT_RESOURCES);
    Cycle(Ext, PowerSystemWorking, STATUS_SUCCESS, STATUS_PENDING, STATUS_NO_SUCH_DEVICE);
    HOST_CHECK(Ext->DevicePowerState == PowerDeviceD3);
    Cycle(Ext, PowerSystemWorking, STATUS_SUCCESS, STATUS_PENDING, STATUS_SUCCESS);
    HOST_CHECK(Ext->DevicePowerState == PowerDeviceD0);
    Cycle(Ext, PowerSystemHibernate, STATUS_SUCCESS, STATUS_PENDING, STATUS_DELETE_PENDING);
    HOST_CHECK(Ext->ChannelOwner == &Owner);
    Ext->ChannelOwner = NULL;
    KeLowerIrql(Old);
    TestDrain(Ext);
    IoFreeWorkItem(Ext->WakeWork);
}
#endif

int main(void)
{
    static EXTENSION Extension;

#ifndef SFFP_SD
    InitializeListHead(&Extension.ChannelAvailable);
#endif
    Extension.BusRequestsBlocked = TRUE;
    OpenStatus = STATUS_INSUFFICIENT_RESOURCES;
    HOST_CHECK_MSG(Send(&Extension) == STATUS_SUCCESS, "a cancelled remove whose bus interface cannot be reopened failed");
    HOST_CHECK_MSG(Completed == STATUS_SUCCESS, "a cancelled remove whose bus interface cannot be reopened completed with 0x%08x",
                   Completed);
    HOST_CHECK_MSG(Extension.BusRequestsBlocked && !Extension.InterfaceOpen,
                   "bus requests were let through without a bus interface");
    OpenStatus = STATUS_SUCCESS;
    HOST_CHECK_MSG(Send(&Extension) == STATUS_SUCCESS && Completed == STATUS_SUCCESS, "a cancelled remove failed");
    HOST_CHECK_MSG(!Extension.BusRequestsBlocked && Extension.InterfaceOpen,
                   "a cancelled remove did not reopen the bus interface and let bus requests through");
#ifndef SFFP_SD
    TestPower(&Extension);
#endif
    return HOST_CHECK_DONE();
}
