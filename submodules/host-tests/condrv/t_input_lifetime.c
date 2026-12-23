/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Console input lifetime across read delivery and mirror changes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/base/condrv/condrv.c"
#include <hostrt.h>

static CD_CONSOLE Console;
static CD_SERVER Server;
static PCD_FILE File;
static FILE_OBJECT Object;
static KEVENT Completion;
static KSPIN_LOCK Lock;

KIRQL NTAPI ExAcquireSpinLockShared(PEX_SPIN_LOCK SpinLock)
{
    HOST_CHECK(SpinLock == &CdLock);
    return KeAcquireSpinLockRaiseToDpc(&Lock);
}

VOID NTAPI ExReleaseSpinLockShared(PEX_SPIN_LOCK SpinLock, KIRQL OldIrql)
{
    HOST_CHECK(SpinLock == &CdLock);
    KeReleaseSpinLock(&Lock, OldIrql);
}

KIRQL NTAPI ExAcquireSpinLockExclusive(PEX_SPIN_LOCK SpinLock)
{
    return ExAcquireSpinLockShared(SpinLock);
}

VOID NTAPI ExReleaseSpinLockExclusive(PEX_SPIN_LOCK SpinLock, KIRQL OldIrql)
{
    ExReleaseSpinLockShared(SpinLock, OldIrql);
}

static VOID Mirror(PCD_CONSOLE Target)
{
    KIRQL Irql = ExAcquireSpinLockExclusive(&CdLock);

    CdSetMirror(File, Target);
    ExReleaseSpinLockExclusive(&CdLock, Irql);
}

static VOID Start(VOID)
{
    IO_SECURITY_CONTEXT Security = {0};
    PIRP Create = HostAllocateIrp(1);

    RtlZeroMemory(&Console, sizeof(Console));
    RtlZeroMemory(&Server, sizeof(Server));
    RtlZeroMemory(&Object, sizeof(Object));
    KeInitializeEvent(&Object.Event, NotificationEvent, FALSE);
    KeInitializeEvent(&Completion, NotificationEvent, FALSE);
    InitializeListHead(&Server.Queue);
    InitializeListHead(&Server.ReadQueue);
    InitializeListHead(&Server.ReadIoIrps);
    InitializeListHead(&Server.Pending);
    InitializeListHead(&Console.Files);
    InitializeListHead(&Console.Screens);
    Server.Legacy = TRUE;
    Server.Console = &Console;
    Console.Server = &Server;
    Console.RefCount = 2;
    Object.FileName = CdNameInput;
    Security.DesiredAccess = GENERIC_READ;
    IoGetCurrentIrpStackLocation(Create)->FileObject = &Object;
    IoGetCurrentIrpStackLocation(Create)->Parameters.Create.SecurityContext = &Security;
    HOST_CHECK(CdDispatchCreate(NULL, Create) == STATUS_PENDING);
    HOST_CHECK(Create->IoStatus.Status == STATUS_SUCCESS);
    File = Object.FsContext;
    HOST_CHECK(File && File->Type == CdFileInput);
    free(Create);
    Mirror(&Console);
}

static VOID Stop(VOID)
{
    CD_DEFERRED Deferred;
    KIRQL Irql;

    CdInitDeferred(&Deferred);
    Irql = ExAcquireSpinLockExclusive(&CdLock);
    CdDisconnectServer(&Server, &Deferred);
    CdSetMirror(File, NULL);
    ExReleaseSpinLockExclusive(&CdLock, Irql);
    CdRunDeferred(&Deferred);
    CdFreeFile(File);
    HOST_CHECK(IsListEmpty(&Server.Queue));
    HOST_CHECK(IsListEmpty(&Server.ReadQueue));
    HOST_CHECK(IsListEmpty(&Console.Files));
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
}

static PIRP Queue(ULONG Code, NTSTATUS Expected)
{
    PIRP Irp = HostAllocateIrp(1);
    KIRQL Irql;
    NTSTATUS Status;

    IoGetCurrentIrpStackLocation(Irp)->FileObject = &Object;
    Irp->UserEvent = &Completion;
    Irql = ExAcquireSpinLockShared(&CdLock);
    KeAcquireSpinLockAtDpcLevel(&Console.Lock);
    Status = CdQueueIrp(&Server, File, Irp, Code, 0, NULL, 0, Code == IOCTL_CONDRV_READ_CONSOLE ? sizeof(WCHAR) : 0);
    KeReleaseSpinLockFromDpcLevel(&Console.Lock);
    ExReleaseSpinLockShared(&CdLock, Irql);
    HOST_CHECK(Status == Expected);
    return Irp;
}

static PIRP Read(NTSTATUS Expected)
{
    return Queue(IOCTL_CONDRV_READ_CONSOLE, Expected);
}

static ULONG Next(BOOLEAN CompleteRead, ULONG ExpectedCode, BOOLEAN Legacy)
{
    union
    {
        CONDRV_NEXT_REQUEST_PARAMS Params;
        CONDRV_NEXT_REQUEST_REPLY Reply;
    } Message = {0};
    ULONG_PTR Size;
    NTSTATUS Status;

    Message.Params.Read = CompleteRead;
    Message.Params.Reserved = Legacy ? 0 : 1;
    Status = CdServerGetNext(&Server, (PUCHAR)&Message, sizeof(Message.Params),
                             Legacy ? 16 : sizeof(Message.Reply), &Size);
    HOST_CHECK(Status == STATUS_SUCCESS);
    HOST_CHECK(Size == 16);
    HOST_CHECK(Message.Reply.Status == (ULONG)((ExpectedCode || CompleteRead) ? STATUS_SUCCESS : STATUS_PENDING));
    HOST_CHECK(Message.Reply.Code == ExpectedCode);
    return Message.Reply.Output;
}

static VOID CloseUnderPressure(VOID)
{
    PIRP Irp;
    ULONG Id;

    Start();
    HostPoolFailAfter = 1;
    Irp = Read(STATUS_NO_MEMORY);
    HostPoolFailAfter = -1;
    HOST_CHECK(IsListEmpty(&Server.Queue));
    HOST_CHECK(Irp->CancelRoutine == NULL);
    Stop();
    free(Irp);

    Start();
    Irp = Read(STATUS_PENDING);
    Id = Next(FALSE, IOCTL_CONDRV_READ_CONSOLE, FALSE);
    HOST_CHECK(Id != 0);
    Next(TRUE, 0, FALSE);
    HostPoolFailAfter = 0;
    Mirror(NULL);
    HOST_CHECK(HostPoolFailAfter == 0);
    HostPoolFailAfter = -1;
    HOST_CHECK(Next(FALSE, IOCTL_CONDRV_CLOSE_INPUT, FALSE) == Id);
    Next(FALSE, 0, FALSE);
    Stop();
    free(Irp);
}

static VOID DeferredRead(BOOLEAN Cancel)
{
    PIRP First, Second, Third;
    ULONG OldId, NewId;

    Start();
    First = Read(STATUS_PENDING);
    OldId = Next(FALSE, IOCTL_CONDRV_READ_CONSOLE, FALSE);
    HOST_CHECK(OldId != 0);
    Second = Read(STATUS_PENDING);
    Next(FALSE, 0, FALSE);
    HOST_CHECK(!IsListEmpty(&Server.ReadQueue));
    Mirror(NULL);
    Next(FALSE, 0, FALSE);
    if (Cancel)
    {
        HOST_CHECK(IoCancelIrp(Second));
        HOST_CHECK(IoCancelIrp(First));
        HOST_CHECK(Second->IoStatus.Status == STATUS_CANCELLED);
        HOST_CHECK(First->IoStatus.Status == STATUS_CANCELLED);
        HOST_CHECK(Next(FALSE, IOCTL_CONDRV_CANCEL_READ, FALSE) == 0);
        Next(FALSE, 0, FALSE);
    }
    Next(TRUE, 0, FALSE);
    if (!Cancel)
    {
        HOST_CHECK(Next(FALSE, IOCTL_CONDRV_READ_CONSOLE, FALSE) == OldId);
        Next(TRUE, 0, FALSE);
    }
    HOST_CHECK(Next(FALSE, IOCTL_CONDRV_CLOSE_INPUT, FALSE) == OldId);
    Next(FALSE, 0, FALSE);
    Mirror(&Console);
    Third = Read(STATUS_PENDING);
    NewId = Next(FALSE, IOCTL_CONDRV_READ_CONSOLE, FALSE);
    HOST_CHECK(NewId != 0 && NewId != OldId);
    Mirror(NULL);
    Next(FALSE, 0, FALSE);
    Next(TRUE, 0, FALSE);
    HOST_CHECK(Next(FALSE, IOCTL_CONDRV_CLOSE_INPUT, FALSE) == NewId);
    Next(FALSE, 0, FALSE);
    Stop();
    free(Third);
    free(Second);
    free(First);
}

static VOID CancelDeliveredRead(VOID)
{
    PIRP First, Second;
    FILE_OBJECT Host = {0};

    Start();
    KeInitializeEvent(&Host.Event, NotificationEvent, FALSE);
    Server.FileObject = &Host;
    First = Read(STATUS_PENDING);
    Next(FALSE, IOCTL_CONDRV_READ_CONSOLE, FALSE);
    Next(FALSE, 0, FALSE);
    HOST_CHECK(!KeReadStateEvent(&Host.Event));
    HOST_CHECK(IoCancelIrp(First));
    HOST_CHECK(First->IoStatus.Status == STATUS_CANCELLED);
    HOST_CHECK(KeReadStateEvent(&Host.Event));
    Second = Read(STATUS_PENDING);
    HOST_CHECK(Next(FALSE, IOCTL_CONDRV_CANCEL_READ, FALSE) == 0);
    Next(FALSE, 0, FALSE);
    HOST_CHECK(!KeReadStateEvent(&Host.Event));
    Next(TRUE, 0, FALSE);
    HOST_CHECK(KeReadStateEvent(&Host.Event));
    Next(FALSE, IOCTL_CONDRV_READ_CONSOLE, FALSE);
    Next(TRUE, 0, FALSE);
    HOST_CHECK(Second->IoStatus.Status == STATUS_SUCCESS);
    Next(FALSE, 0, FALSE);
    Server.FileObject = NULL;
    Stop();
    free(Second);
    free(First);
}

static VOID CancelWithoutNotice(BOOLEAN Delivered)
{
    PIRP Irp;

    Start();
    Irp = Read(STATUS_PENDING);
    if (Delivered)
        Next(FALSE, IOCTL_CONDRV_READ_CONSOLE, FALSE);
    HOST_CHECK(IoCancelIrp(Irp));
    HOST_CHECK(Irp->IoStatus.Status == STATUS_CANCELLED);
    if (Delivered)
        Next(TRUE, 0, FALSE);
    Next(FALSE, 0, FALSE);
    Stop();
    free(Irp);
}

static VOID RebindDuringRead(VOID)
{
    PIRP First, Second;
    ULONG OldId, NewId;

    Start();
    First = Read(STATUS_PENDING);
    OldId = Next(FALSE, IOCTL_CONDRV_READ_CONSOLE, FALSE);
    Mirror(NULL);
    Mirror(&Console);
    Second = Read(STATUS_PENDING);
    Next(FALSE, 0, FALSE);
    Next(TRUE, 0, FALSE);
    NewId = Next(FALSE, IOCTL_CONDRV_READ_CONSOLE, FALSE);
    HOST_CHECK(NewId != 0 && NewId != OldId);
    HOST_CHECK(Next(FALSE, IOCTL_CONDRV_CLOSE_INPUT, FALSE) == OldId);
    Next(FALSE, 0, FALSE);
    Next(TRUE, 0, FALSE);
    Mirror(NULL);
    HOST_CHECK(Next(FALSE, IOCTL_CONDRV_CLOSE_INPUT, FALSE) == NewId);
    Next(FALSE, 0, FALSE);
    Stop();
    free(Second);
    free(First);
}

static VOID PrivateNotice(VOID)
{
    PIRP Irp;

    Start();
    Irp = Queue(IOCTL_CONDRV_CLOSE_INPUT, STATUS_INVALID_DEVICE_REQUEST);
    HOST_CHECK(IsListEmpty(&Server.Queue));
    free(Irp);
    Irp = Queue(IOCTL_CONDRV_CANCEL_READ, STATUS_INVALID_DEVICE_REQUEST);
    HOST_CHECK(IsListEmpty(&Server.Queue));
    Stop();
    free(Irp);
}

static VOID Disconnect(VOID)
{
    PIRP First, Second;

    Start();
    First = Read(STATUS_PENDING);
    Next(FALSE, IOCTL_CONDRV_READ_CONSOLE, FALSE);
    Second = Read(STATUS_PENDING);
    Next(FALSE, 0, FALSE);
    Mirror(NULL);
    Stop();
    HOST_CHECK(First->IoStatus.Status == STATUS_CANCELLED);
    HOST_CHECK(Second->IoStatus.Status == STATUS_CANCELLED);
    free(Second);
    free(First);
}

static VOID LegacyHost(VOID)
{
    PIRP Irp;

    Start();
    Irp = Read(STATUS_PENDING);
    HOST_CHECK(Next(FALSE, IOCTL_CONDRV_READ_CONSOLE, TRUE) == 0);
    Next(TRUE, 0, TRUE);
    Mirror(NULL);
    Next(FALSE, 0, TRUE);
    Stop();
    free(Irp);
}

int main(void)
{
    ULONG Index;

    for (Index = 0; Index < CD_PROCESS_BUCKETS; ++Index)
        InitializeListHead(&CdProcessHash[Index]);
    HOST_CHECK(sizeof(CONDRV_NEXT_REQUEST_REPLY) == 16);
    CloseUnderPressure();
    DeferredRead(FALSE);
    DeferredRead(TRUE);
    CancelDeliveredRead();
    CancelWithoutNotice(FALSE);
    CancelWithoutNotice(TRUE);
    RebindDuringRead();
    PrivateNotice();
    Disconnect();
    LegacyHost();
    return HOST_CHECK_DONE();
}
