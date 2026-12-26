/*
 * PROJECT:     LiberNT SMB client redirector
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The permissions of files and folders: asked of the server, set there, and given at creation
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#define MINIRDR__NAME "Value is ignored, only fact of definition"
#include <rx.h>
#include <windef.h>
#include <winerror.h>
#include <debug.h>

#define MRXSMB_KERNEL
#include "mrxsmb.h"
#include "mrxsmb_write.h"

#define MRXSMB_SECURITY_TAG 'sbmS'

NTSTATUS NTAPI
MrxsmbQuerySdInfo(PRX_CONTEXT RxContext)
{
    /* the second is the most a server of the first dialect answers with */
    static const ULONG Sizes[] = { 4096, 65536 };
    PMRX_SRV_OPEN SrvOpen = RxContext->pRelevantSrvOpen;
    MrxsmbGetDeviceExtension(RxContext, DevExt);
    SMB2_UPCALL_REQUEST Request;
    SMB2_QUERY_INFO_PARAMS Query;
    ULONG Returned = 0, i;
    PVOID Answer = NULL;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    ASSERT(RxContext->MajorFunction == IRP_MJ_QUERY_SECURITY);
    RtlZeroMemory(&Query, sizeof(Query));
    Query.InfoType = SMB2_INFO_SECURITY;
    Query.SecurityInformation = RxContext->QuerySecurity.SecurityInformation;
    if (SrvOpen == NULL || !MrxsmbUpcallForOpen(&Request, SrvOpen, SMB2_OP_QUERY_INFO, &Query, sizeof(Query)))
        return STATUS_CONNECTION_DISCONNECTED;
    for (i = 0; i < RTL_NUMBER_OF(Sizes); i++)
    {
        Answer = ExAllocatePoolWithTag(PagedPool, Sizes[i], MRXSMB_SECURITY_TAG);
        if (Answer == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
        Request.DataCapacity = Sizes[i];
        Status = Smb2ChannelUpcall(&DevExt->Channel, &Request, Answer, Sizes[i], &Returned);
        if (Status != STATUS_BUFFER_TOO_SMALL || i == RTL_NUMBER_OF(Sizes) - 1)
            break;
        ExFreePoolWithTag(Answer, MRXSMB_SECURITY_TAG);
    }

    ASSERT(Answer != NULL);
    if (Status == STATUS_SUCCESS)
    {
        ASSERT(Returned <= Request.DataCapacity);
        if (!RtlValidRelativeSecurityDescriptor(Answer, Returned, 0))
        {
            Status = STATUS_INVALID_NETWORK_RESPONSE;
        }
        else if (Returned > RxContext->QuerySecurity.Length)
        {
            RxContext->InformationToReturn = Returned;
            Status = STATUS_BUFFER_OVERFLOW;
        }
        else
        {
            _SEH2_TRY
            {
                RtlCopyMemory(RxContext->CurrentIrp->UserBuffer, Answer, Returned);
            }
            _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
            {
                Status = _SEH2_GetExceptionCode();
            }
            _SEH2_END;
        }
    }
    ExFreePoolWithTag(Answer, MRXSMB_SECURITY_TAG);
    return Status;
}

/* the descriptor in the one form a server knows; the caller frees it with MrxsmbFreeDescriptor */
NTSTATUS
MrxsmbCopyDescriptor(PSECURITY_DESCRIPTOR Descriptor, PVOID *Copy, PULONG Length)
{
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT(Descriptor != NULL);
    *Copy = NULL;
    if (!RtlValidSecurityDescriptor(Descriptor))
        return STATUS_INVALID_SECURITY_DESCR;
    *Length = RtlLengthSecurityDescriptor(Descriptor);
    *Copy = ExAllocatePoolWithTag(PagedPool, *Length, MRXSMB_SECURITY_TAG);
    if (*Copy == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    if (((PISECURITY_DESCRIPTOR)Descriptor)->Control & SE_SELF_RELATIVE)
        RtlCopyMemory(*Copy, Descriptor, *Length);
    else
        Status = RtlAbsoluteToSelfRelativeSD(Descriptor, *Copy, Length);
    if (NT_SUCCESS(Status) && !RtlValidRelativeSecurityDescriptor(*Copy, *Length, 0))
        Status = STATUS_INVALID_SECURITY_DESCR;
    if (!NT_SUCCESS(Status))
    {
        MrxsmbFreeDescriptor(*Copy);
        *Copy = NULL;
    }
    return Status;
}

VOID
MrxsmbFreeDescriptor(PVOID Copy)
{
    if (Copy != NULL)
        ExFreePoolWithTag(Copy, MRXSMB_SECURITY_TAG);
}

NTSTATUS NTAPI
MrxsmbSetSdInfo(PRX_CONTEXT RxContext)
{
    PMRX_SRV_OPEN SrvOpen = RxContext->pRelevantSrvOpen;
    MrxsmbGetDeviceExtension(RxContext, DevExt);
    SMB2_UPCALL_REQUEST Request;
    SMB2_SET_INFO_PARAMS SetInfo;
    ULONG Returned, Length;
    NTSTATUS Status;
    PVOID Copy;

    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    ASSERT(RxContext->MajorFunction == IRP_MJ_SET_SECURITY);
    RtlZeroMemory(&SetInfo, sizeof(SetInfo));
    SetInfo.InfoType = SMB2_INFO_SECURITY;
    SetInfo.SecurityInformation = RxContext->SetSecurity.SecurityInformation;
    if (SrvOpen == NULL || !MrxsmbUpcallForOpen(&Request, SrvOpen, SMB2_OP_SET_INFO, &SetInfo, sizeof(SetInfo)))
        return STATUS_CONNECTION_DISCONNECTED;
    Status = MrxsmbCopyDescriptor(RxContext->SetSecurity.SecurityDescriptor, &Copy, &Length);
    if (!NT_SUCCESS(Status))
        return Status;
    Request.Data = Copy;
    Request.DataLength = Length;
    Request.DataCapacity = Length;
    Status = Smb2ChannelUpcall(&DevExt->Channel, &Request, NULL, 0, &Returned);
    MrxsmbFreeDescriptor(Copy);
    return Status;
}
