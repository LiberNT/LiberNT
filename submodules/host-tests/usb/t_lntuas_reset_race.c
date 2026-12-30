/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A reset or a removal that comes while a USB Attached SCSI command is being started stops that command
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/lntuas/uas.c"
#include <hostrt.h>

#define TASKS 2

static UAS_ADAPTER Adapter;
static DEVICE_OBJECT Device;
static SCSI_REQUEST_BLOCK Command[TASKS], Reset[2];
static PIRP Sent[UAS_PHASES * (TASKS + 1)];
static ULONG SentCount, Commands, Managements, StatusReads, Releases, OtherAt;
static VOID (*OtherThread)(VOID);

/* The other thread runs when the lock has been released for the chosen time, before the first one goes on */
VOID KeReleaseSpinLock(PKSPIN_LOCK SpinLock, KIRQL NewIrql)
{
    VOID (*Run)(VOID) = OtherThread;

    KeReleaseSpinLockFromDpcLevel(SpinLock);
    KeLowerIrql(NewIrql);
    if (SpinLock == &Adapter.Lock && Run && ++Releases == OtherAt)
    {
        OtherThread = NULL;
        Run();
    }
}

VOID StorPortNotification(SCSI_NOTIFICATION_TYPE Type, PVOID Extension, ...)
{
    PSCSI_REQUEST_BLOCK Srb;
    va_list Arguments;

    HOST_CHECK(Type == RequestComplete && Extension == &Adapter && Adapter.Lock == 0);
    va_start(Arguments, Extension);
    Srb = va_arg(Arguments, PSCSI_REQUEST_BLOCK);
    va_end(Arguments);
    HOST_CHECK(Srb->SrbStatus != SRB_STATUS_PENDING && Srb->OriginalRequest == NULL);
    Srb->OriginalRequest = Srb;
}

NTSTATUS IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    struct _URB_BULK_OR_INTERRUPT_TRANSFER *Urb = IoGetNextIrpStackLocation(Irp)->Parameters.Others.Argument1;

    HOST_CHECK(DeviceObject == &Device && SentCount < RTL_NUMBER_OF(Sent));
    Sent[SentCount++] = Irp;
    if (Urb->TransferFlags & USBD_TRANSFER_DIRECTION_IN)
        StatusReads++;
    else if (*(PUCHAR)Urb->TransferBuffer == UAS_IU_TASK_MANAGEMENT)
        Managements++;
    else
        Commands++;
    return STATUS_PENDING;
}

static BOOLEAN Complete(PIRP Irp, NTSTATUS Status)
{
    PIO_STACK_LOCATION Next = IoGetNextIrpStackLocation(Irp);
    ULONG Index;

    for (Index = 0; Index < SentCount && Sent[Index] != Irp; Index++);
    if (Index == SentCount)
        return FALSE;
    Sent[Index] = Sent[--SentCount];
    Irp->IoStatus.Status = Status;
    HOST_CHECK(Next->CompletionRoutine(NULL, Irp, Next->Context) == STATUS_MORE_PROCESSING_REQUIRED);
    return TRUE;
}

BOOLEAN IoCancelIrp(PIRP Irp)
{
    return Complete(Irp, STATUS_CANCELLED);
}

static VOID SetUpTask(PUAS_TASK Task, USHORT Tag)
{
    ULONG Phase;

    Task->Adapter = &Adapter;
    Task->Tag = Tag;
    for (Phase = 0; Phase < UAS_PHASES; Phase++)
        Task->Irp[Phase] = HostAllocateIrp(1);
    Task->CommandIu = calloc(1, UAS_COMMAND_IU_SIZE);
    Task->StatusIu = calloc(1, UAS_STATUS_IU_SIZE);
}

static VOID SetUp(BOOLEAN Streams)
{
    ULONG Index, Pipe;

    HOST_CHECK(SentCount == 0 && KeGetCurrentIrql() == PASSIVE_LEVEL);
    memset(&Adapter, 0, sizeof(Adapter));
    memset(Command, 0, sizeof(Command));
    memset(Reset, 0, sizeof(Reset));
    Commands = Managements = StatusReads = Releases = 0;
    OtherThread = NULL;
    OtherAt = 1;
    KeInitializeSpinLock(&Adapter.Lock);
    KeInitializeEvent(&Adapter.Quiesced, NotificationEvent, FALSE);
    KeInitializeEvent(&Adapter.PortResetIdle, NotificationEvent, TRUE);
    KeInitializeTimer(&Adapter.TmfTimer);
    KeInitializeDpc(&Adapter.TmfDpc, UasTmfTimeoutDpc, &Adapter);
    Adapter.LowerDevice = &Device;
    Adapter.Streams = Streams;
    Adapter.StreamCount = Streams ? UAS_MAX_STREAMS : 0;
    for (Pipe = 0; Pipe < UAS_PIPES; Pipe++)
    {
        for (Index = 0; Index < UAS_MAX_STREAMS; Index++)
            Adapter.StreamInfo[Pipe][Index].StreamID = Index + 1;
    }
    Adapter.TaskCount = TASKS;
    for (Index = 0; Index < TASKS; Index++)
    {
        SetUpTask(&Adapter.Task[Index], (USHORT)(Index + 1));
        Command[Index].Function = SRB_FUNCTION_EXECUTE_SCSI;
        Command[Index].CdbLength = 6;
    }
    SetUpTask(&Adapter.ManagementTask, TASKS + 1);
}

static BOOLEAN Done(PSCSI_REQUEST_BLOCK Srb)
{
    return Srb->OriginalRequest != NULL;
}

/* The disk takes the information unit and answers it */
static VOID Answer(PUAS_TASK Task, UCHAR Type)
{
    PUCHAR Iu = Task->StatusIu;

    HOST_CHECK(Complete(Task->Irp[UAS_PHASE_COMMAND], STATUS_SUCCESS));
    Iu[0] = Type;
    Iu[2] = (UCHAR)(Task->Tag >> 8);
    Iu[3] = (UCHAR)Task->Tag;
    Task->Urb[UAS_PHASE_STATUS].TransferBufferLength = Type == UAS_IU_SENSE ? UAS_SENSE_IU_HEADER : UAS_RESPONSE_IU_SIZE;
    HOST_CHECK(Complete(Task->Irp[UAS_PHASE_STATUS], STATUS_SUCCESS));
}

static BOOLEAN Idle(VOID)
{
    ULONG Index;

    for (Index = 0; Index < TASKS; Index++)
    {
        if (Adapter.Task[Index].State != UasTaskFree)
            return FALSE;
    }
    return SentCount == 0 && Adapter.ActiveTasks == 0 && Adapter.DrainingTasks == 0 && !Adapter.Resetting &&
           Adapter.ManagementTask.State == UasTaskFree && Adapter.ResetSrb == NULL;
}

static VOID ResetUnit(VOID)
{
    UasResetLogicalUnit(&Adapter, &Reset[0]);
}

static VOID ResetUnitAgain(VOID)
{
    UasResetLogicalUnit(&Adapter, &Reset[1]);
}

static VOID Stop(VOID)
{
    UasStopAdapter(&Adapter);
}

static VOID TestInTurn(BOOLEAN Streams)
{
    SetUp(Streams);
    UasStartSrb(&Adapter, &Command[0]);
    HOST_CHECK(Commands == 1 && Adapter.ActiveTasks == 1 && !Done(&Command[0]));
    Answer(&Adapter.Task[0], UAS_IU_SENSE);
    HOST_CHECK(Done(&Command[0]) && Command[0].SrbStatus == SRB_STATUS_SUCCESS && Idle());

    UasStartSrb(&Adapter, &Command[1]);
    HOST_CHECK(Commands == 2 && !Done(&Command[1]));
    ResetUnit();
    HOST_CHECK(Done(&Command[1]) && Command[1].SrbStatus == SRB_STATUS_BUS_RESET && Managements == 1);
    Answer(&Adapter.ManagementTask, UAS_IU_RESPONSE);
    HOST_CHECK(Done(&Reset[0]) && Reset[0].SrbStatus == SRB_STATUS_SUCCESS && Idle());
}

static VOID TestResetDuringStart(BOOLEAN Streams)
{
    SetUp(Streams);
    OtherThread = ResetUnit;
    UasStartSrb(&Adapter, &Command[0]);
    HOST_CHECK(OtherThread == NULL && Adapter.Lock == 0);
    HOST_CHECK_MSG(Commands == 0, "streams %u: the command went out after the reset had cancelled it", Streams);
    HOST_CHECK_MSG(Done(&Command[0]) && Command[0].SrbStatus == SRB_STATUS_BUS_RESET, "streams %u: the command is still active", Streams);
    HOST_CHECK_MSG(Managements == 1, "streams %u: the reset waits for the command", Streams);
    if (Managements == 1)
    {
        Answer(&Adapter.ManagementTask, UAS_IU_RESPONSE);
        HOST_CHECK(Done(&Reset[0]) && Reset[0].SrbStatus == SRB_STATUS_SUCCESS && Idle());
    }
    SentCount = 0;
}

/* Commands that waited for a reset are started when it ends, and the next reset can come right then */
static VOID TestResetDuringRestart(VOID)
{
    SetUp(FALSE);
    ResetUnit();
    UasStartSrb(&Adapter, &Command[0]);
    UasStartSrb(&Adapter, &Command[1]);
    HOST_CHECK(Managements == 1 && Commands == 0 && Adapter.Task[0].State == UasTaskParked && Adapter.Task[1].State == UasTaskParked);
    Releases = 0;
    OtherThread = ResetUnitAgain;
    Answer(&Adapter.ManagementTask, UAS_IU_RESPONSE);
    HOST_CHECK(OtherThread == NULL && Done(&Reset[0]));
    HOST_CHECK_MSG(Commands == 0, "%u waiting commands went out after the second reset", Commands);
    HOST_CHECK(Done(&Command[0]) && Done(&Command[1]) && Managements == 2);
    if (Managements == 2)
    {
        Answer(&Adapter.ManagementTask, UAS_IU_RESPONSE);
        HOST_CHECK(Done(&Reset[1]) && Reset[1].SrbStatus == SRB_STATUS_SUCCESS && Idle());
    }
    SentCount = 0;
}

static VOID TestStopDuringStart(VOID)
{
    SetUp(FALSE);
    OtherThread = Stop;
    UasStartSrb(&Adapter, &Command[0]);
    HOST_CHECK_MSG(Commands == 0, "a command went out to a stopped adapter");
    HOST_CHECK(Done(&Command[0]) && Command[0].SrbStatus == SRB_STATUS_NO_DEVICE);
    HOST_CHECK_MSG(KeReadStateEvent(&Adapter.Quiesced), "the removal waits for the command");
    SentCount = 0;
}

int main(void)
{
    TestInTurn(FALSE);
    TestInTurn(TRUE);
    TestResetDuringStart(FALSE);
    TestResetDuringStart(TRUE);
    TestResetDuringRestart();
    TestStopDuringStart();
    return HOST_CHECK_DONE();
}
