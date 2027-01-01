/*
 * PROJECT:     LiberNT Ancillary Function Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The data buffers of a program: the requests and lists that name them, and their pages
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "afd.h"
#include "usermemory.h"

#define MOST_BUFFERS (MAXULONG / sizeof(AFD_WSABUF))

typedef struct _AFD_WSABUF32
{
    ULONG Length;
    ULONG Address;
} AFD_WSABUF32;

typedef struct _AFD_STREAM_REQUEST32
{
    ULONG Buffers;
    ULONG BufferCount;
    ULONG AfdFlags;
    ULONG TdiFlags;
} AFD_STREAM_REQUEST32;

C_ASSERT(sizeof(AFD_WSABUF32) == 8);
C_ASSERT(sizeof(AFD_STREAM_REQUEST32) == 16);
C_ASSERT(FIELD_OFFSET(AFD_SEND_INFO, BufferArray) == FIELD_OFFSET(AFD_RECV_INFO, BufferArray));
C_ASSERT(FIELD_OFFSET(AFD_SEND_INFO, BufferCount) == FIELD_OFFSET(AFD_RECV_INFO, BufferCount));
C_ASSERT(FIELD_OFFSET(AFD_SEND_INFO, AfdFlags) == FIELD_OFFSET(AFD_RECV_INFO, AfdFlags));
C_ASSERT(FIELD_OFFSET(AFD_SEND_INFO, TdiFlags) == FIELD_OFFSET(AFD_RECV_INFO, TdiFlags));

NTSTATUS
AfdReadStreamRequest(const VOID *Input, ULONG Length, KPROCESSOR_MODE Mode, BOOLEAN Is32Bit, PAFD_RECV_INFO Request)
{
    AFD_STREAM_REQUEST32 Request32;
    NTSTATUS Status;

    if (Length < (Is32Bit ? sizeof(Request32) : sizeof(*Request)))
        return STATUS_INVALID_PARAMETER;
    if (!Is32Bit)
        return AfdReadMemory(Request, Input, sizeof(*Request), Mode);

    Status = AfdReadMemory(&Request32, Input, sizeof(Request32), Mode);
    if (NT_SUCCESS(Status))
    {
        Request->BufferArray = ULongToPtr(Request32.Buffers);
        Request->BufferCount = Request32.BufferCount;
        Request->AfdFlags = Request32.AfdFlags;
        Request->TdiFlags = Request32.TdiFlags;
    }
    return Status;
}

NTSTATUS
AfdReadBuffers(PAFD_WSABUF Buffers, ULONG Index, ULONG Count, KPROCESSOR_MODE Mode, BOOLEAN Is32Bit, PAFD_WSABUF Copy)
{
    const AFD_WSABUF32 *Buffers32 = (const AFD_WSABUF32 *)Buffers;
    NTSTATUS Status = STATUS_SUCCESS;
    AFD_WSABUF32 Buffer32;

    if (!Is32Bit)
        return AfdReadMemory(Copy, Buffers + Index, Count * sizeof(*Copy), Mode);
    while (NT_SUCCESS(Status) && Count--)
    {
        Status = AfdReadMemory(&Buffer32, Buffers32 + Index++, sizeof(Buffer32), Mode);
        if (NT_SUCCESS(Status))
        {
            Copy->len = Buffer32.Length;
            Copy->buf = ULongToPtr(Buffer32.Address);
            Copy++;
        }
    }
    return Status;
}

NTSTATUS
AfdLockMemory(PVOID Address, ULONG Length, KPROCESSOR_MODE Mode, LOCK_OPERATION Operation, PMDL *Mdl)
{
    const ULONG Priority = NormalPagePriority | MdlMappingNoExecute | (Operation == IoReadAccess ? MdlMappingNoWrite : 0);
    NTSTATUS Status = STATUS_SUCCESS;
    PMDL New;

    if (!Address)
        return STATUS_ACCESS_VIOLATION;
    New = IoAllocateMdl(Address, Length, FALSE, TRUE, NULL);
    if (!New)
        return STATUS_INSUFFICIENT_RESOURCES;

    _SEH2_TRY
    {
        MmProbeAndLockPages(New, Mode, Operation);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = AfdMemoryError(_SEH2_GetExceptionCode());
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        IoFreeMdl(New);
        return Status;
    }

    *Mdl = New;
    if (!MmGetSystemAddressForMdlSafe(New, Priority))
    {
        AfdUnlockMemory(Mdl);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    return STATUS_SUCCESS;
}

VOID
AfdUnlockMemory(PMDL *First)
{
    PMDL Mdl;

    while ((Mdl = *First) != NULL)
    {
        *First = Mdl->Next;
        if (Mdl->MdlFlags & MDL_PAGES_LOCKED)
            MmUnlockPages(Mdl);
        IoFreeMdl(Mdl);
    }
}

/* The address of an empty buffer does not matter */
NTSTATUS
AfdLockBuffers(PAFD_WSABUF Buffers, ULONG Count, KPROCESSOR_MODE Mode, BOOLEAN Is32Bit, LOCK_OPERATION Operation, PMDL *First,
               PULONG Length)
{
    NTSTATUS Status = STATUS_SUCCESS;
    PMDL *Next = First;
    AFD_WSABUF Buffer;
    ULONG Index;

    if (!Buffers || !Count || Count > MOST_BUFFERS)
        return STATUS_INVALID_PARAMETER;

    for (Index = 0; NT_SUCCESS(Status) && Index < Count; Index++)
    {
        Status = AfdReadBuffers(Buffers, Index, 1, Mode, Is32Bit, &Buffer);
        if (!NT_SUCCESS(Status) || !Buffer.len)
            continue;
        if (Buffer.len > MAXULONG - *Length)
            Status = STATUS_INVALID_PARAMETER;
        else
            Status = AfdLockMemory(Buffer.buf, Buffer.len, Mode, Operation, Next);
        if (NT_SUCCESS(Status))
        {
            *Length += Buffer.len;
            Next = &(*Next)->Next;
        }
    }
    if (!NT_SUCCESS(Status))
        AfdUnlockMemory(First);
    return Status;
}
