/*
 * PROJECT:     LiberNT SMB client redirector
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     MRxLowIOSubmit[SHAREDLOCK / EXCLUSIVELOCK / UNLOCK / UNLOCK_MULTIPLE]: one
 *              LOCK upcall with the element RDBSS saved for the request
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * The server's NT status is the IRP's: STATUS_LOCK_NOT_GRANTED and STATUS_FILE_LOCK_CONFLICT
 * are what LockFileEx reports for a conflicting range ([MS-SMB2] 2.2.26.1, 3.3.5.9). An
 * UNLOCK_MULTIPLE carries the list RDBSS saved when the open asked for it
 * (LOWIO_CONTEXT_FLAG_SAVEUNLOCKS, mrx.h:321, rdbss.c:2093-2101) as one LOCK whose every
 * element is an unlock ([MS-SMB2] 2.2.26.1: one LockElementList for one request). Modelled on
 * nfs41_Lock (nfs41_driver.c:6325). RDBSS calls this from RxLowIoLockControlShell (rdbss.c:7267).
 */
#define MINIRDR__NAME "Value is ignored, only fact of definition"
#include <rx.h>
#include <windef.h>
#include <winerror.h>
#include <debug.h>

#define MRXSMB_KERNEL
#include "mrxsmb.h"
#include "mrxsmb_write.h"

/* one upcall carries no more data than this many ranges are */
#define MRXSMB_MAX_UNLOCKS (SMB2_RDR_MAX_DATA / sizeof(SMB2_LOCK_ELEMENT))

static VOID
MrxsmbLockComplete(PVOID Context, NTSTATUS Status, ULONG Information, const VOID *Data, ULONG DataLength)
{
    PRX_CONTEXT RxContext = Context;

    UNREFERENCED_PARAMETER(Information);
    UNREFERENCED_PARAMETER(Data);
    UNREFERENCED_PARAMETER(DataLength);
    RxContext->IoStatusBlock.Status = Status;
    RxContext->IoStatusBlock.Information = 0;
    RxLowIoCompletion(RxContext);
}

NTSTATUS NTAPI
MrxsmbLock(PRX_CONTEXT RxContext)
{
    PLOWIO_CONTEXT LowIo = &RxContext->LowIoContext;
    PMRX_SRV_OPEN SrvOpen = RxContext->pRelevantSrvOpen;
    MrxsmbGetDeviceExtension(RxContext, DevExt);
    SMB2_UPCALL_REQUEST Request;
    SMB2_LOCK_PARAMS Lock;
    SMB2_LOCK_ELEMENT *Elements = NULL, *Element;
    PLOWIO_LOCK_LIST Entry;
    ULONG Count = 0, Returned;
    BOOLEAN Waits = FALSE;
    KEVENT Started;
    NTSTATUS status;

    RtlZeroMemory(&Lock, sizeof(Lock));
    switch (LowIo->Operation)
    {
    case LOWIO_OP_SHAREDLOCK:
        Lock.Flags = SMB2_LOCK_FLAG_SHARED;
        break;
    case LOWIO_OP_EXCLUSIVELOCK:
        Lock.Flags = SMB2_LOCK_FLAG_EXCLUSIVE;
        break;
    case LOWIO_OP_UNLOCK:
        Lock.Flags = SMB2_LOCK_FLAG_UNLOCK;
        break;
    case LOWIO_OP_UNLOCK_MULTIPLE:
        Lock.Flags = SMB2_LOCK_FLAG_UNLOCK;
        break;
    default:
        return STATUS_INVALID_PARAMETER;
    }
    Lock.Key = LowIo->ParamsFor.Locks.Key;

    if (LowIo->Operation != LOWIO_OP_UNLOCK_MULTIPLE)
    {
        if (BooleanFlagOn(LowIo->ParamsFor.Locks.Flags, LOWIO_LOCKSFLAG_FAIL_IMMEDIATELY))
            Lock.Flags |= SMB2_LOCK_FLAG_FAIL_IMMEDIATELY;
        else
            Waits = LowIo->Operation != LOWIO_OP_UNLOCK;
        Lock.ByteOffset.QuadPart = LowIo->ParamsFor.Locks.ByteOffset;
        Lock.Length = LowIo->ParamsFor.Locks.Length;
    }
    else
    {
        /* the saved list: one wire element per range, every one an unlock */
        for (Entry = LowIo->ParamsFor.Locks.LockList; Entry != NULL; Entry = Entry->Next)
            Count++;
        if (Count == 0)
            return STATUS_SUCCESS;
        Elements = RxAllocatePoolWithTag(NonPagedPool, min(Count, MRXSMB_MAX_UNLOCKS) * sizeof(SMB2_LOCK_ELEMENT), SMB2_POOL_TAG);
        if (Elements == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
    }

    if (SrvOpen == NULL || !MrxsmbUpcallForOpen(&Request, SrvOpen, SMB2_OP_LOCK, &Lock, sizeof(Lock)))
    {
        status = STATUS_CONNECTION_DISCONNECTED;
    }
    else if (Waits)
    {
        /* the range is free when whoever has it is done, or never */
        Request.TimeoutMs = SMB2_RDR_NO_TIMEOUT;
        MrxsmbCancelWithCaller(&Request, RxContext);
        /* the caller may unlock the range next, and the server must not give it to a lock that is over */
        Request.EngineCancels = TRUE;
        if (BooleanFlagOn(RxContext->Flags, RX_CONTEXT_FLAG_ASYNC_OPERATION))
        {
            KeInitializeEvent(&Started, NotificationEvent, FALSE);
            Request.Started = &Started;
            status = Smb2ChannelSend(&DevExt->Channel, &Request, MrxsmbLockComplete, RxContext);
            if (status != STATUS_SUCCESS)
                return status;
            KeWaitForSingleObject(&Started, Executive, KernelMode, FALSE, NULL);
            return STATUS_PENDING;
        }
        status = Smb2ChannelUpcall(&DevExt->Channel, &Request, NULL, 0, &Returned);
    }
    else if (Elements == NULL)
    {
        status = Smb2ChannelUpcall(&DevExt->Channel, &Request, NULL, 0, &Returned);
    }
    else
    {
        status = STATUS_SUCCESS;
        for (Entry = LowIo->ParamsFor.Locks.LockList; Entry != NULL && status == STATUS_SUCCESS;)
        {
            for (Lock.Count = 0; Entry != NULL && Lock.Count < MRXSMB_MAX_UNLOCKS; Entry = Entry->Next, Lock.Count++)
            {
                Element = &Elements[Lock.Count];
                Element->Offset = (ULONGLONG)Entry->ByteOffset;
                Element->Length = (ULONGLONG)Entry->Length;
                Element->Flags = SMB2_LOCK_FLAG_UNLOCK;
                Element->Reserved = 0;
            }
            Request.Data = Elements;
            Request.DataLength = Lock.Count * sizeof(SMB2_LOCK_ELEMENT);
            Request.DataCapacity = Request.DataLength;
            status = Smb2ChannelUpcall(&DevExt->Channel, &Request, NULL, 0, &Returned);
        }
    }
    if (Elements != NULL)
        RxFreePool(Elements);
    RxContext->IoStatusBlock.Information = 0;
    return status;
}
