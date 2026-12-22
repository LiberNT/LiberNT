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
        Elements = RxAllocatePoolWithTag(NonPagedPool, Count * sizeof(SMB2_LOCK_ELEMENT), SMB2_POOL_TAG);
        if (Elements == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
        Element = Elements;
        for (Entry = LowIo->ParamsFor.Locks.LockList; Entry != NULL; Entry = Entry->Next, Element++)
        {
            Element->Offset = (ULONGLONG)Entry->ByteOffset;
            Element->Length = (ULONGLONG)Entry->Length;
            Element->Flags = SMB2_LOCK_FLAG_UNLOCK;
            Element->Reserved = 0;
        }
        Lock.Count = Count;
    }

    if (SrvOpen == NULL || !MrxsmbUpcallForOpen(&Request, SrvOpen, SMB2_OP_LOCK, &Lock, sizeof(Lock)))
    {
        status = STATUS_CONNECTION_DISCONNECTED;
    }
    else
    {
        Request.Data = Elements;
        Request.DataLength = Count * sizeof(SMB2_LOCK_ELEMENT);
        Request.DataCapacity = Request.DataLength;
        status = Smb2ChannelUpcall(&DevExt->Channel, &Request, NULL, 0, &Returned);
    }
    if (Elements != NULL)
        RxFreePool(Elements);
    RxContext->IoStatusBlock.Information = 0;
    return status;
}
