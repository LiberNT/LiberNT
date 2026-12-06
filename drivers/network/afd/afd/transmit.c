/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Stream file and memory elements through the connected send queue
 * COPYRIGHT:   Copyright 2026 Igor Zateryukin <xor2003@users.noreply.github.com>
 */

#include "afd.h"

#define AFD_TP_MEMORY 1
#define AFD_TP_FILE   2
#define AFD_TP_EOP    4
#define AFD_TP_DISCONNECT  0x01
#define AFD_TP_REUSE        0x02
#define AFD_TP_WRITE_BEHIND 0x04
#define AFD_TP_SYSTEM       0x10
#define AFD_TP_APC          0x20
#define AFD_TP_MAX_LENGTH   (MAXLONG - 1)
#define AFD_TP_CHUNK        16384

typedef struct {
    ULONG Flags;
    ULONG Length;
    union {
        struct {
            LARGE_INTEGER Offset;
            HANDLE File;
        };
        PVOID Buffer;
    };
} AFD_TP_ELEMENT;

typedef struct {
    PMDL Mdl;
    HANDLE Section;
    LARGE_INTEGER Offset;
    ULONG Length;
} AFD_TRANSMIT_SEGMENT;

typedef struct {
    PIRP Irp;
    PAFD_FCB Fcb;
    PIO_WORKITEM Work;
    BOOLEAN Scheduled, WriteBehind;
    NTSTATUS Status;
    ULONG Count, Index, Position, ChunkSize, Sent;
    ULONG Buffered, Consumed;
    PUCHAR Buffer;
    AFD_TRANSMIT_SEGMENT Segment[ANYSIZE_ARRAY];
} AFD_TRANSMIT;

C_ASSERT(sizeof(AFD_TP_ELEMENT) == 24);
C_ASSERT(FIELD_OFFSET(AFD_TP_ELEMENT, Buffer) == 8);
C_ASSERT(FIELD_OFFSET(AFD_TP_ELEMENT, File) == 16);

static IO_WORKITEM_ROUTINE AfdTransmitWorker;

BOOLEAN
AfdIsTransmitIrp(PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    return Stack->MajorFunction == IRP_MJ_DEVICE_CONTROL &&
           Stack->Parameters.DeviceIoControl.IoControlCode == IOCTL_AFD_TRANSMIT_PACKETS;
}

static VOID
AfdScheduleTransmit(AFD_TRANSMIT *Transfer)
{
    if (!Transfer->Scheduled)
    {
        Transfer->Scheduled = TRUE;
        IoQueueWorkItem(Transfer->Work, AfdTransmitWorker, DelayedWorkQueue, Transfer);
    }
}

VOID
AfdWakeTransmit(PIRP Irp, NTSTATUS Status)
{
    AFD_TRANSMIT *Transfer = Irp->Tail.Overlay.DriverContext[0];
    KIRQL OldIrql;
    if (!NT_SUCCESS(Status))
        Transfer->Status = Status;
    IoAcquireCancelSpinLock(&OldIrql);
    AfdScheduleTransmit(Transfer);
    IoReleaseCancelSpinLock(OldIrql);
}

static VOID NTAPI
AfdCancelTransmit(PDEVICE_OBJECT Device, PIRP Irp)
{
    UNREFERENCED_PARAMETER(Device);
    AfdScheduleTransmit(Irp->Tail.Overlay.DriverContext[0]);
    IoReleaseCancelSpinLock(Irp->CancelIrql);
}

static VOID
AfdFreeTransmit(AFD_TRANSMIT *Transfer)
{
    ULONG i;
    for (i = 0; i < Transfer->Count; ++i)
    {
        if (Transfer->Segment[i].Section)
            ZwClose(Transfer->Segment[i].Section);
        if (Transfer->Segment[i].Mdl)
        {
            MmUnlockPages(Transfer->Segment[i].Mdl);
            IoFreeMdl(Transfer->Segment[i].Mdl);
        }
    }
    if (Transfer->Buffer)
        ExFreePoolWithTag(Transfer->Buffer, TAG_AFD_DATA_BUFFER);
    if (Transfer->Work)
        IoFreeWorkItem(Transfer->Work);
    ExFreePoolWithTag(Transfer, TAG_AFD_DATA_BUFFER);
}

static NTSTATUS
AfdCaptureTransmitFile(AFD_TRANSMIT_SEGMENT *Segment, HANDLE UserHandle, LONGLONG Offset,
                       ULONG Length, KPROCESSOR_MODE Mode)
{
    FILE_STANDARD_INFORMATION Standard;
    FILE_POSITION_INFORMATION Position;
    PFILE_OBJECT File;
    ULONG Returned;
    LONGLONG Available;
    HANDLE FileHandle;
    OBJECT_ATTRIBUTES Attributes;
    NTSTATUS Status;

    Status = ObReferenceObjectByHandle(UserHandle, FILE_READ_DATA, *IoFileObjectType,
                                       Mode, (PVOID *)&File, NULL);
    if (!NT_SUCCESS(Status))
        return Status;
    if (File->Flags & (FO_VOLUME_OPEN | FO_DIRECT_DEVICE_OPEN) ||
        (IoGetRelatedDeviceObject(File)->DeviceType != FILE_DEVICE_DISK_FILE_SYSTEM &&
         IoGetRelatedDeviceObject(File)->DeviceType != FILE_DEVICE_CD_ROM_FILE_SYSTEM &&
         IoGetRelatedDeviceObject(File)->DeviceType != FILE_DEVICE_NETWORK_FILE_SYSTEM))
    {
        Status = STATUS_INVALID_PARAMETER;
        goto Done;
    }
    Status = IoQueryFileInformation(File, FileStandardInformation, sizeof(Standard), &Standard, &Returned);
    if (!NT_SUCCESS(Status))
        goto Done;
    if (Standard.Directory)
    {
        Status = STATUS_FILE_IS_A_DIRECTORY;
        goto Done;
    }
    if (Offset == -1)
    {
        Status = IoQueryFileInformation(File, FilePositionInformation, sizeof(Position), &Position, &Returned);
        if (!NT_SUCCESS(Status))
            goto Done;
        Offset = Position.CurrentByteOffset.QuadPart;
    }
    if (Offset < 0 || Offset > Standard.EndOfFile.QuadPart)
    {
        Status = STATUS_INVALID_PARAMETER;
        goto Done;
    }
    Available = Standard.EndOfFile.QuadPart - Offset;
    if (Length ? Length > Available : Available > AFD_TP_MAX_LENGTH)
    {
        Status = STATUS_INVALID_PARAMETER;
        goto Done;
    }
    Segment->Offset.QuadPart = Offset;
    Segment->Length = Length ? Length : (ULONG)Available;
    if (!Segment->Length)
        goto Done;
    Status = ObOpenObjectByPointer(File, OBJ_KERNEL_HANDLE, NULL, FILE_READ_DATA,
                                   *IoFileObjectType, KernelMode, &FileHandle);
    if (!NT_SUCCESS(Status))
        goto Done;
    InitializeObjectAttributes(&Attributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateSection(&Segment->Section, SECTION_MAP_READ, &Attributes,
                             NULL, PAGE_READONLY, SEC_COMMIT, FileHandle);
    ZwClose(FileHandle);
Done:
    ObDereferenceObject(File);
    return Status;
}

static NTSTATUS
AfdCaptureTransmitMemory(AFD_TRANSMIT_SEGMENT *Segment, PVOID Buffer, ULONG Length, KPROCESSOR_MODE Mode)
{
    PMDL Mdl;
    NTSTATUS Status = STATUS_SUCCESS;
    if (!Length)
        return STATUS_SUCCESS;
    Mdl = IoAllocateMdl(Buffer, Length, FALSE, FALSE, NULL);
    if (!Mdl)
        return STATUS_INSUFFICIENT_RESOURCES;
    _SEH2_TRY
    {
        MmProbeAndLockPages(Mdl, Mode, IoReadAccess);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (NT_SUCCESS(Status))
    {
        Segment->Mdl = Mdl;
        Segment->Length = Length;
    }
    else
        IoFreeMdl(Mdl);
    return Status;
}

static NTSTATUS
AfdReadTransmitChunk(AFD_TRANSMIT *Transfer, ULONG Want)
{
    AFD_TRANSMIT_SEGMENT *Segment = &Transfer->Segment[Transfer->Index];
    ULONG Delta;
    LARGE_INTEGER Offset;
    SIZE_T ViewSize;
    PVOID View = NULL;
    NTSTATUS Status;

    if (!Transfer->Buffer)
    {
        Transfer->Buffer = ExAllocatePoolWithTag(PagedPool, Transfer->ChunkSize, TAG_AFD_DATA_BUFFER);
        if (!Transfer->Buffer)
            return STATUS_INSUFFICIENT_RESOURCES;
    }
    if (Segment->Mdl)
    {
        PUCHAR Address = MmGetSystemAddressForMdlSafe(Segment->Mdl, NormalPagePriority);
        if (!Address)
            return STATUS_INSUFFICIENT_RESOURCES;
        RtlCopyMemory(Transfer->Buffer, Address + Transfer->Position, Want);
        return STATUS_SUCCESS;
    }
    Offset.QuadPart = Segment->Offset.QuadPart + Transfer->Position;
    Delta = Offset.LowPart & 0xffff;
    Offset.QuadPart -= Delta;
    ViewSize = (SIZE_T)Delta + Want;
    Status = ZwMapViewOfSection(Segment->Section, ZwCurrentProcess(), &View, 0, 0,
                                &Offset, &ViewSize, ViewUnmap, 0, PAGE_READONLY);
    if (!NT_SUCCESS(Status))
        return Status;
    _SEH2_TRY
    {
        RtlCopyMemory(Transfer->Buffer, (PUCHAR)View + Delta, Want);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    ZwUnmapViewOfSection(ZwCurrentProcess(), View);
    return Status;
}

static VOID NTAPI
AfdTransmitWorker(PDEVICE_OBJECT Device, PVOID Context)
{
    AFD_TRANSMIT *Transfer = Context;
    PAFD_FCB Fcb = Transfer->Fcb;
    PIRP Irp = Transfer->Irp;
    KIRQL OldIrql;
    ULONG Space, Bytes, Left;
    NTSTATUS Status = STATUS_SUCCESS;
    BOOLEAN AtHead;

    UNREFERENCED_PARAMETER(Device);
    SocketAcquireStateLock(Fcb);
    for (;;)
    {
        if (Irp->Cancel || Fcb->CleanedUp)
            Status = STATUS_CANCELLED;
        else if (!NT_SUCCESS(Transfer->Status))
            Status = Transfer->Status;
        else if (Fcb->SendClosed)
            Status = STATUS_END_OF_FILE;
        else if (Fcb->SharedData.State != SOCKET_STATE_CONNECTED)
            Status = STATUS_INVALID_CONNECTION;
        if (!NT_SUCCESS(Status))
            break;
        AtHead = Fcb->PendingIrpList[FUNCTION_SEND].Flink == &Irp->Tail.Overlay.ListEntry;
        if (AtHead)
        {
            while (Transfer->Index < Transfer->Count &&
                   Transfer->Position == Transfer->Segment[Transfer->Index].Length)
            {
                ++Transfer->Index;
                Transfer->Position = 0;
            }
            if (Transfer->Index == Transfer->Count && (Transfer->WriteBehind || !Fcb->Send.BytesUsed))
                break;
        }
        Space = Fcb->Send.BytesUsed < Fcb->Send.Size ? Fcb->Send.Size - Fcb->Send.BytesUsed : 0;
        if (!AtHead || Transfer->Index == Transfer->Count || !Space)
        {
            IoAcquireCancelSpinLock(&OldIrql);
            if (Irp->Cancel)
            {
                IoReleaseCancelSpinLock(OldIrql);
                continue;
            }
            Transfer->Scheduled = FALSE;
            IoReleaseCancelSpinLock(OldIrql);
            SocketStateUnlock(Fcb);
            return;
        }
        if (Transfer->Buffered == Transfer->Consumed)
        {
            Left = Transfer->Segment[Transfer->Index].Length - Transfer->Position;
            Bytes = min(Transfer->ChunkSize, Left);
            SocketStateUnlock(Fcb);
            Status = AfdReadTransmitChunk(Transfer, Bytes);
            SocketAcquireStateLock(Fcb);
            Transfer->Buffered = Bytes;
            Transfer->Consumed = 0;
            continue;
        }
        Bytes = min(Space, Transfer->Buffered - Transfer->Consumed);
        RtlCopyMemory(Fcb->Send.Window + Fcb->Send.BytesUsed, Transfer->Buffer + Transfer->Consumed, Bytes);
        Fcb->Send.BytesUsed += Bytes;
        Transfer->Consumed += Bytes;
        Transfer->Position += Bytes;
        Transfer->Sent += Bytes;
        Status = AfdStartBufferedSend(Fcb);
        if (!NT_SUCCESS(Status))
            AfdFailSendQueue(Fcb, Status);
        else
            Status = STATUS_SUCCESS;
    }

    IoAcquireCancelSpinLock(&OldIrql);
    IoSetCancelRoutine(Irp, NULL);
    if (Irp->Cancel)
        Status = STATUS_CANCELLED;
    IoReleaseCancelSpinLock(OldIrql);
    AtHead = Fcb->PendingIrpList[FUNCTION_SEND].Flink == &Irp->Tail.Overlay.ListEntry;
    if (!IsListEmpty(&Irp->Tail.Overlay.ListEntry))
        RemoveEntryList(&Irp->Tail.Overlay.ListEntry);
    if (AtHead)
        AfdAdvanceSendQueue(Fcb, 0);
    SocketStateUnlock(Fcb);
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = NT_SUCCESS(Status) ? Transfer->Sent : 0;
    AfdFreeTransmit(Transfer);
    IoCompleteRequest(Irp, IO_NETWORK_INCREMENT);
}

NTSTATUS
AfdTransmitPackets(PDEVICE_OBJECT Device, PIRP Irp, PIO_STACK_LOCATION Stack)
{
    PAFD_FCB Fcb = Stack->FileObject->FsContext;
    AFD_TPACKETS_INFO Info;
    AFD_TP_ELEMENT Element;
    AFD_TRANSMIT *Transfer = NULL;
    AFD_TRANSMIT_SEGMENT *Segment;
    PVOID Input = Stack->Parameters.DeviceIoControl.Type3InputBuffer;
    ULONG InputLength = Stack->Parameters.DeviceIoControl.InputBufferLength;
    ULONG i, Total = 0;
    SIZE_T Size;
    KIRQL OldIrql;
    NTSTATUS Status = STATUS_SUCCESS;
#ifdef _WIN64
    BOOLEAN Wow64 = AfdIs32bitIoctl(Irp);
#endif

    if (!Fcb)
        return LostSocket(Irp);
    _SEH2_TRY
    {
#ifdef _WIN64
        if (Wow64)
        {
            struct { ULONG Array, Count, Size, Flags; } Info32;
            if (InputLength < sizeof(Info32)) ExRaiseStatus(STATUS_INVALID_PARAMETER);
            if (Irp->RequestorMode != KernelMode) ProbeForRead(Input, sizeof(Info32), sizeof(ULONG));
            RtlCopyMemory(&Info32, Input, sizeof(Info32));
            Info.ElementArray = ULongToPtr(Info32.Array);
            Info.ElementCount = Info32.Count;
            Info.SendSize = Info32.Size;
            Info.Flags = Info32.Flags;
        }
        else
#endif
        {
            if (InputLength < sizeof(Info)) ExRaiseStatus(STATUS_INVALID_PARAMETER);
            if (Irp->RequestorMode != KernelMode) ProbeForRead(Input, sizeof(Info), TYPE_ALIGNMENT(AFD_TPACKETS_INFO));
            RtlCopyMemory(&Info, Input, sizeof(Info));
        }
        if (Info.ElementCount > (MAXULONG - FIELD_OFFSET(AFD_TRANSMIT, Segment)) / sizeof(*Segment) ||
            Info.ElementCount > MAXULONG / sizeof(Element) ||
            (Info.Flags & ~(AFD_TP_DISCONNECT | AFD_TP_REUSE | AFD_TP_WRITE_BEHIND | AFD_TP_SYSTEM | AFD_TP_APC)) ||
            ((Info.Flags & AFD_TP_REUSE) && !(Info.Flags & AFD_TP_DISCONNECT)) ||
            ((Info.Flags & AFD_TP_WRITE_BEHIND) && (Info.Flags & AFD_TP_DISCONNECT)))
            ExRaiseStatus(STATUS_INVALID_PARAMETER);
        /* TF_USE_SYSTEM_THREAD and TF_USE_KERNEL_APC only name the thread the
         * provider prefers for long transfers; every worker-driven transfer
         * already satisfies them, so they change nothing here. */
        if (Info.Flags & AFD_TP_DISCONNECT)
            ExRaiseStatus(STATUS_NOT_IMPLEMENTED);
        if (Irp->RequestorMode != KernelMode && Info.ElementCount)
            ProbeForRead(Info.ElementArray, (SIZE_T)Info.ElementCount * sizeof(Element), sizeof(ULONG));
        Size = FIELD_OFFSET(AFD_TRANSMIT, Segment) + (SIZE_T)Info.ElementCount * sizeof(*Segment);
        Transfer = ExAllocatePoolWithQuotaTag(NonPagedPoolNx | POOL_QUOTA_FAIL_INSTEAD_OF_RAISE,
                                               Size, TAG_AFD_DATA_BUFFER);
        if (!Transfer)
            ExRaiseStatus(STATUS_INSUFFICIENT_RESOURCES);
        RtlZeroMemory(Transfer, Size);
        Transfer->Fcb = Fcb;
        Transfer->Irp = Irp;
        Transfer->Count = Info.ElementCount;
        Transfer->WriteBehind = !!(Info.Flags & AFD_TP_WRITE_BEHIND);
        Transfer->ChunkSize = Info.SendSize ? min(Info.SendSize, AFD_TP_CHUNK) : AFD_TP_CHUNK;
        for (i = 0; i < Info.ElementCount; ++i)
        {
            RtlCopyMemory(&Element, (AFD_TP_ELEMENT *)Info.ElementArray + i, sizeof(Element));
            Segment = &Transfer->Segment[i];
            if (Element.Flags & ~(AFD_TP_MEMORY | AFD_TP_FILE | AFD_TP_EOP) ||
                Element.Length > AFD_TP_MAX_LENGTH - Total)
                ExRaiseStatus(STATUS_INVALID_PARAMETER);
            switch (Element.Flags & ~AFD_TP_EOP)
            {
                case AFD_TP_MEMORY:
#ifdef _WIN64
                    if (Wow64) Element.Buffer = ULongToPtr(PtrToUlong(Element.Buffer));
#endif
                    Status = AfdCaptureTransmitMemory(Segment, Element.Buffer, Element.Length, Irp->RequestorMode);
                    break;
                case AFD_TP_FILE:
#ifdef _WIN64
                    if (Wow64) Element.File = LongToHandle(HandleToLong(Element.File));
#endif
                    Status = AfdCaptureTransmitFile(Segment, Element.File, Element.Offset.QuadPart,
                                                    Element.Length, Irp->RequestorMode);
                    break;
                default:
                    Status = STATUS_INVALID_PARAMETER;
            }
            if (!NT_SUCCESS(Status)) break;
            if (Segment->Length > AFD_TP_MAX_LENGTH - Total) ExRaiseStatus(STATUS_INVALID_PARAMETER);
            Total += Segment->Length;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        goto Fail;
    Transfer->Work = IoAllocateWorkItem(Device);
    if (!Transfer->Work)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Fail;
    }
    if (!SocketAcquireStateLock(Fcb))
    {
        Status = STATUS_FILE_CLOSED;
        goto Fail;
    }
    if ((Fcb->Flags & AFD_ENDPOINT_CONNECTIONLESS) || Fcb->SharedData.State != SOCKET_STATE_CONNECTED ||
        Fcb->CleanedUp || Fcb->SendClosed)
    {
        SocketStateUnlock(Fcb);
        Status = STATUS_INVALID_CONNECTION;
        goto Fail;
    }
    if (Fcb->PollState & (AFD_EVENT_CLOSE | AFD_EVENT_ABORT))
    {
        Status = Fcb->PollStatus[FD_CLOSE_BIT];
        SocketStateUnlock(Fcb);
        if (NT_SUCCESS(Status))
            Status = STATUS_CONNECTION_RESET;
        goto Fail;
    }
    Irp->Tail.Overlay.DriverContext[0] = Transfer;
    IoMarkIrpPending(Irp);
    InsertTailList(&Fcb->PendingIrpList[FUNCTION_SEND], &Irp->Tail.Overlay.ListEntry);
    Fcb->PollState &= ~AFD_EVENT_SEND;
    IoAcquireCancelSpinLock(&OldIrql);
    if (!Irp->Cancel)
        IoSetCancelRoutine(Irp, AfdCancelTransmit);
    AfdScheduleTransmit(Transfer);
    IoReleaseCancelSpinLock(OldIrql);
    SocketStateUnlock(Fcb);
    return STATUS_PENDING;
Fail:
    if (Transfer) AfdFreeTransmit(Transfer);
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NETWORK_INCREMENT);
    return Status;
}
