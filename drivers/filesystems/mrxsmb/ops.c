/*
 * PROJECT:     LiberNT SMB client redirector
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The open, close, read and query callbacks of the mini-redirector
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * Every callback raises one upcall through the channel and waits for it with the
 * bounded wait of channel.c: the NT parameters travel 1:1 in the
 * record's parameters section, the path relative to the share in the Path string,
 * and the completion's data section carries the result.
 * Modelled on nfs41_Create, nfs41_CloseSrvCall, nfs41_Read and
 * nfs41_QueryFileInformation (nfs41_driver.c:3747, 4210, 6048, 5470).
 */
#define MINIRDR__NAME "Value is ignored, only fact of definition"
#include <rx.h>
#include <windef.h>
#include <winerror.h>
#include <debug.h>

#define MRXSMB_KERNEL
#include "mrxsmb.h"
#include "mrxsmb_write.h"

/* rxce.c: the system address of the user buffer of the current IRP (its MDL mapped) */
PVOID RxNewMapUserBuffer(PRX_CONTEXT RxContext);

/* a name copied without its leading separators into a buffer of BufferChars WCHARs */
NTSTATUS
MrxsmbCopyName(PCUNICODE_STRING Name, PUNICODE_STRING Copy, PWCH Buffer, ULONG BufferChars)
{
    ULONG Length;
    PCWCH Start = Name->Buffer, End = Name->Buffer + Name->Length / sizeof(WCHAR);

    while (Start < End && *Start == OBJ_NAME_PATH_SEPARATOR)
        Start++;
    Length = (ULONG)((PBYTE)End - (PBYTE)Start);
    if (Length > BufferChars * sizeof(WCHAR))
        return STATUS_NAME_TOO_LONG;
    Copy->Buffer = Buffer;
    Copy->Length = Copy->MaximumLength = (USHORT)Length;
    if (Length != 0)
        RtlCopyMemory(Buffer, Start, Length);
    return STATUS_SUCCESS;
}

/*
 * Start an upcall record for an open: the session and the logon of the open's V_NET_ROOT.
 * RDBSS keeps one SRV_CALL for all the users of a server, and a V_NET_ROOT for each of them.
 * With NeedHandle the open must hold an engine handle, which is then stamped on the record;
 * CREATE, which has none yet, passes FALSE.
 * Returns FALSE when the open has no session (a server the engine never connected).
 */
static BOOLEAN
MrxsmbBeginOpenUpcall(SMB2_UPCALL_REQUEST *Request, PMRX_SRV_OPEN SrvOpen, ULONG Opcode,
                      PVOID Params, ULONG ParamsLength, BOOLEAN NeedHandle)
{
    PMRX_V_NET_ROOT VNetRoot = SrvOpen->pVNetRoot;
    PSMB2_V_NET_ROOT VNetCtx;
    PSMB2_SRVCALL SrvCtx;

    RtlZeroMemory(Request, sizeof(SMB2_UPCALL_REQUEST));
    Request->Opcode = Opcode;
    Request->Params = Params;
    Request->ParamsLength = ParamsLength;
    if (VNetRoot == NULL || VNetRoot->pNetRoot == NULL || VNetRoot->pNetRoot->pSrvCall == NULL)
    {
        DPRINT1("mrxsmb: %lu refused: no V_NET_ROOT or server\n", Opcode);
        return FALSE;
    }
    VNetCtx = (PSMB2_V_NET_ROOT)VNetRoot->Context;
    SrvCtx = (PSMB2_SRVCALL)VNetRoot->pNetRoot->pSrvCall->Context;
    if (VNetCtx == NULL || SrvCtx == NULL || VNetCtx->Session == 0)
    {
        DPRINT1("mrxsmb: %lu refused: no session (vnet %p srv %p session %I64x)\n", Opcode,
                VNetCtx, SrvCtx, VNetCtx != NULL ? VNetCtx->Session : 0);
        return FALSE;
    }
    Request->LogonId = &VNetRoot->LogonId;
    Request->Session = VNetCtx->Session;
    Request->Server = &SrvCtx->Server;
    if (NeedHandle)
    {
        PSMB2_SRV_OPEN Open = (PSMB2_SRV_OPEN)SrvOpen->Context;

        if (Open == NULL || Open->Handle == 0)
        {
            DPRINT1("mrxsmb: %lu refused: no engine handle (srvopen %p context %p)\n", Opcode,
                    SrvOpen, Open);
            return FALSE;
        }
        Request->Session = Open->Session;
        Request->Handle = Open->Handle;
    }
    return TRUE;
}

/* the share of an open and its path relative to it */
static NTSTATUS
MrxsmbOpenNames(PMRX_SRV_OPEN SrvOpen, PUNICODE_STRING Share, PWCH ShareBuffer, PUNICODE_STRING Path,
                PWCH PathBuffer, ULONG PathChars)
{
    PMRX_NET_ROOT NetRoot = SrvOpen->pVNetRoot->pNetRoot;
    PMRX_SRV_CALL SrvCall = NetRoot->pSrvCall;
    UNICODE_STRING ShareName;
    NTSTATUS status;

    /* pNetRootName is the verbatim concatenation of the server's prefix and the share
     * ('\server\share', rxce.c:1739-1759, as nfs41 skips the server at nfs41_driver.c:3281) */
    ShareName = *NetRoot->pNetRootName;
    if (ShareName.Length > SrvCall->pSrvCallName->Length)
    {
        ShareName.Buffer = (PWCH)((PCHAR)ShareName.Buffer + SrvCall->pSrvCallName->Length);
        ShareName.Length -= (USHORT)SrvCall->pSrvCallName->Length;
    }
    status = MrxsmbCopyName(&ShareName, Share, ShareBuffer, SMB2_MAX_NAME);
    if (status != STATUS_SUCCESS)
        return status;
    /* pAlreadyPrefixedName is the NET_ROOT's inner prefix (empty in this tree, rxce.c:1549-1551)
     * followed by the remaining name: the path relative to the share */
    return MrxsmbCopyName(SrvOpen->pAlreadyPrefixedName, Path, PathBuffer, PathChars);
}

/* a server has its pipes in the share IPC$, which programs call "pipe" */
BOOLEAN
MrxsmbIsPipeName(PUNICODE_STRING Share)
{
    static const UNICODE_STRING PipeShare = RTL_CONSTANT_STRING(L"pipe");
    static const UNICODE_STRING IpcShare = RTL_CONSTANT_STRING(L"IPC$");

    return RtlEqualUnicodeString(Share, (PUNICODE_STRING)&PipeShare, TRUE) ||
           RtlEqualUnicodeString(Share, (PUNICODE_STRING)&IpcShare, TRUE);
}

/* the CLOSE upcall of a record whose session and handle are set; its names may be gone, and its caller cannot cancel this */
static NTSTATUS
MrxsmbCloseUpcall(PSMB2_CHANNEL Channel, const SMB2_UPCALL_REQUEST *Open)
{
    SMB2_UPCALL_REQUEST Request;
    SMB2_CLOSE_PARAMS Params;
    ULONG Returned;

    RtlZeroMemory(&Params, sizeof(Params));
    RtlZeroMemory(&Request, sizeof(Request));
    Request.Opcode = SMB2_OP_CLOSE;
    Request.LogonId = Open->LogonId;
    Request.Session = Open->Session;
    Request.Handle = Open->Handle;
    Request.Server = Open->Server;
    Request.Params = &Params;
    Request.ParamsLength = sizeof(Params);
    return Smb2ChannelUpcall(Channel, &Request, NULL, 0, &Returned);
}

/* the user's logon again: the engine was restarted and keeps no session, so the one RDBSS
 * stamped at MRxCreateSrvCall is unknown to it; a create reconnects once */
static NTSTATUS
MrxsmbReconnect(PSMB2_CHANNEL Channel, PMRX_V_NET_ROOT VNetRoot)
{
    PSMB2_SRVCALL SrvCtx = (PSMB2_SRVCALL)VNetRoot->pNetRoot->pSrvCall->Context;
    PSMB2_V_NET_ROOT VNetCtx = (PSMB2_V_NET_ROOT)VNetRoot->Context;
    SMB2_UPCALL_REQUEST Request;
    SMB2_CONNECT_RESULT Result;
    ULONG Returned;
    NTSTATUS status;

    RtlZeroMemory(&Request, sizeof(Request));
    Request.Opcode = SMB2_OP_CONNECT;
    Request.LogonId = &VNetRoot->LogonId;
    Request.Server = &SrvCtx->Server;
    Request.DataCapacity = sizeof(Result);
    status = Smb2ChannelUpcall(Channel, &Request, &Result, sizeof(Result), &Returned);
    if (status != STATUS_SUCCESS)
        return status;
    if (Returned != sizeof(Result) || Result.Session == 0)
        return STATUS_INVALID_NETWORK_RESPONSE;
    DPRINT1("mrxsmb: CONNECT again for %wZ: session %I64x -> %I64x\n", &SrvCtx->Server, VNetCtx->Session,
            Result.Session);
    SrvCtx->Session = Result.Session;
    VNetCtx->Session = Result.Session;
    return STATUS_SUCCESS;
}

/* MRxCreate: the CREATE upcall */
static NTSTATUS
MrxsmbAskCreate(PSMB2_CHANNEL Channel, PMRX_SRV_OPEN SrvOpen, SMB2_UPCALL_REQUEST *Request, PVOID Answer, ULONG Capacity,
                PULONG Returned)
{
    NTSTATUS Status;

    C_ASSERT(sizeof(SMB2_CREATE_RESULT) <= SMB2_RDR_LINK_DATA);
    ASSERT(Capacity >= SMB2_RDR_LINK_DATA);
    Request->DataCapacity = max(Request->DataLength, Capacity);
    Status = Smb2ChannelUpcall(Channel, Request, Answer, Capacity, Returned);
    /* the engine answered for a session it does not know (it was restarted): one reconnect;
     * the names are still the ones of this call */
    if (Status == STATUS_CONNECTION_DISCONNECTED && MrxsmbReconnect(Channel, SrvOpen->pVNetRoot) == STATUS_SUCCESS)
    {
        Request->Session = ((PSMB2_V_NET_ROOT)SrvOpen->pVNetRoot->Context)->Session;
        Status = Smb2ChannelUpcall(Channel, Request, Answer, Capacity, Returned);
    }
    return Status;
}

NTSTATUS NTAPI
MrxsmbCreate(PRX_CONTEXT RxContext)
{
    PNT_CREATE_PARAMETERS Params = &RxContext->Create.NtCreateParameters;
    PCUNICODE_STRING Prefix = &((PV_NET_ROOT)RxContext->pRelevantSrvOpen->pVNetRoot)->PrefixEntry.Prefix;
    PMRX_SRV_OPEN SrvOpen = RxContext->pRelevantSrvOpen;
    PMRX_FCB Fcb = RxContext->pFcb;
    MrxsmbGetDeviceExtension(RxContext, DevExt);
    SMB2_UPCALL_REQUEST Request;
    SMB2_CREATE_PARAMS Create;
    SMB2_CREATE_RESULT Result;
    UNICODE_STRING Share, Path;
    WCHAR ShareBuffer[SMB2_MAX_NAME];
    PSECURITY_DESCRIPTOR Descriptor = NULL;
    PVOID Security = NULL, Answer;
    PWCH PathBuffer;
    ULONG PathChars;
    NTSTATUS status;
    ULONG Returned;

    if (SrvOpen == NULL || Fcb == NULL || SrvOpen->pAlreadyPrefixedName == NULL ||
        SrvOpen->Context == NULL)
        return STATUS_INVALID_PARAMETER;
    if (BooleanFlagOn(RxContext->CurrentIrpSp->Flags, SL_OPEN_PAGING_FILE))
        return STATUS_NOT_IMPLEMENTED;
    /* the NT parameters, 1:1 */
    RtlZeroMemory(&Create, sizeof(Create));
    Create.DesiredAccess = Params->DesiredAccess;
    Create.FileAttributes = Params->FileAttributes;
    Create.ShareAccess = Params->ShareAccess;
    Create.CreateDisposition = Params->Disposition;
    Create.CreateOptions = Params->CreateOptions;
    Create.ImpersonationLevel = Params->ImpersonationLevel;
    Create.AllocationSize = Params->AllocationSize;
    Create.EaLength = RxContext->Create.EaLength;
    Create.EaErrorOffset = 0;
    Create.Drive = MrxsmbGetDrive(Prefix);
    Create.Reserved = 0;

    if (!MrxsmbBeginOpenUpcall(&Request, SrvOpen, SMB2_OP_CREATE, &Create, sizeof(Create), FALSE))
        return STATUS_CONNECTION_DISCONNECTED;

    PathChars = SrvOpen->pAlreadyPrefixedName->Length / sizeof(WCHAR);
    PathBuffer = RxAllocatePoolWithTag(NonPagedPool, (PathChars + 1) * sizeof(WCHAR), SMB2_POOL_TAG);
    if (PathBuffer == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    status = MrxsmbOpenNames(SrvOpen, &Share, ShareBuffer, &Path, PathBuffer, PathChars);
    if (status != STATUS_SUCCESS)
    {
        RxFreePool(PathBuffer);
        return status;
    }
    if (MrxsmbIsPipeName(&Share))
        RtlInitUnicodeString(&Share, L"IPC$");

    Request.Share = &Share;
    Request.Path = &Path;
    MrxsmbCancelWithCaller(&Request, RxContext);
    if (Params->SecurityContext != NULL && Params->SecurityContext->AccessState != NULL)
        Descriptor = Params->SecurityContext->AccessState->SecurityDescriptor;
    if (Descriptor != NULL && Params->Disposition != FILE_OPEN && Params->Disposition != FILE_OVERWRITE)
    {
        status = MrxsmbCopyDescriptor(Descriptor, &Security, &Request.DataLength);
        if (!NT_SUCCESS(status))
        {
            RxFreePool(PathBuffer);
            return status;
        }
        Request.Data = Security;
    }
    Answer = RxAllocatePoolWithTag(PagedPool, SMB2_RDR_LINK_DATA, SMB2_POOL_TAG);
    status = Answer == NULL ? STATUS_INSUFFICIENT_RESOURCES :
             MrxsmbAskCreate(&DevExt->Channel, SrvOpen, &Request, Answer, SMB2_RDR_LINK_DATA, &Returned);
    if (status == STATUS_STOPPED_ON_SYMLINK && Returned == 0)
    {
        RxFreePool(Answer);
        Answer = RxAllocatePoolWithTag(PagedPool, MAXIMUM_REPARSE_DATA_BUFFER_SIZE, SMB2_POOL_TAG);
        status = Answer == NULL ? STATUS_INSUFFICIENT_RESOURCES :
                 MrxsmbAskCreate(&DevExt->Channel, SrvOpen, &Request, Answer, MAXIMUM_REPARSE_DATA_BUFFER_SIZE, &Returned);
    }
    if (status == STATUS_STOPPED_ON_SYMLINK)
        status = MrxsmbFollowLink(RxContext, Answer, Returned);
    if (status == STATUS_SUCCESS && Returned == sizeof(Result))
        RtlCopyMemory(&Result, Answer, sizeof(Result));
    if (Answer != NULL)
        RxFreePool(Answer);
    MrxsmbFreeDescriptor(Security);
    RxFreePool(PathBuffer);
    if (status != STATUS_SUCCESS)
        return status;
    if (Returned != sizeof(Result) || Result.Handle == 0 || Result.Session == 0)
        return STATUS_INVALID_NETWORK_RESPONSE;

    if (!RxIsFcbAcquiredExclusive(Fcb))
        RxAcquireExclusiveFcbResourceInMRx(Fcb);

    RxContext->pFobx = RxCreateNetFobx(RxContext, SrvOpen);
    if (RxContext->pFobx == NULL)
    {
        /* the server's open goes away again; the create fails */
        Request.Session = Result.Session;
        Request.Handle = Result.Handle;
        MrxsmbCloseUpcall(&DevExt->Channel, &Request);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    ((PSMB2_SRV_OPEN)SrvOpen->Context)->Session = Result.Session;
    ((PSMB2_SRV_OPEN)SrvOpen->Context)->Handle = Result.Handle;
    ((PSMB2_SRV_OPEN)SrvOpen->Context)->IsDirectory = Result.IsDirectory;
    InitializeListHead(&((PSMB2_SRV_OPEN)SrvOpen->Context)->PipeReads);
    InitializeListHead(&((PSMB2_SRV_OPEN)SrvOpen->Context)->PipeWrites);
    /* Windows 11 opens a pipe of a server for whole messages, unlike one of its own */
    RxContext->Create.PipeType = FILE_PIPE_MESSAGE_TYPE;
    RxContext->Create.PipeReadMode = FILE_PIPE_MESSAGE_MODE;
    RxContext->Create.PipeCompletionMode = FILE_PIPE_QUEUE_OPERATION;

    /* the FCB takes the sizes and times of the create reply (nfs41_driver.c:3941-3969) */
    if (Fcb->OpenCount == 0)
    {
        FCB_INIT_PACKET InitPacket;
        ULONG NumberOfLinks = 1;

        RxFormInitPacket(InitPacket, &Result.FileAttributes, &NumberOfLinks,
                         &Result.CreationTime, &Result.LastAccessTime,
                         &Result.LastWriteTime, &Result.ChangeTime,
                         &Result.AllocationSize, &Result.EndOfFile, &Result.EndOfFile);
        RxFinishFcbInitialization(Fcb, RDBSS_STORAGE_NTC(Result.IsDirectory ? FileTypeDirectory : FileTypeFile),
                                  &InitPacket);
    }

    /* every file uncached (plan v2 3.3): no cache manager, one upcall per read */
    SrvOpen->BufferingFlags = FCB_STATE_DISABLE_LOCAL_BUFFERING;
    SrvOpen->Flags |= SRVOPEN_FLAG_DONTUSE_READ_CACHING | SRVOPEN_FLAG_DONTUSE_WRITE_CACHING;
    SetFlag(RxContext->CurrentIrpSp->FileObject->Flags, FO_NO_INTERMEDIATE_BUFFERING);

    /* RDBSS moves this to IoStatus.Information (rdbss.c:1862); IoStatus is its cookie until then */
    RxContext->Create.ReturnedCreateInformation = Result.CreateAction;
    return STATUS_SUCCESS;
}

/* MRxCloseSrvOpen: the CLOSE upcall */
NTSTATUS NTAPI
MrxsmbCloseSrvOpen(PRX_CONTEXT RxContext)
{
    PMRX_SRV_OPEN SrvOpen = RxContext->pRelevantSrvOpen;
    MrxsmbGetDeviceExtension(RxContext, DevExt);
    SMB2_UPCALL_REQUEST Request;
    NTSTATUS status;

    if (SrvOpen == NULL)
        return STATUS_SUCCESS;
    if (!MrxsmbBeginOpenUpcall(&Request, SrvOpen, SMB2_OP_CLOSE, NULL, 0, TRUE))
        return STATUS_SUCCESS; /* never opened, or already closed */
    ((PSMB2_SRV_OPEN)SrvOpen->Context)->Handle = 0;
    status = MrxsmbCloseUpcall(&DevExt->Channel, &Request);
    return status;
}

/* MRxLowIOSubmit[LOWIO_OP_READ]: READ upcalls of at most the record's data section */
NTSTATUS NTAPI
MrxsmbRead(PRX_CONTEXT RxContext)
{
    PLOWIO_CONTEXT LowIo = &RxContext->LowIoContext;
    PMRX_SRV_OPEN SrvOpen = RxContext->pRelevantSrvOpen;
    MrxsmbGetDeviceExtension(RxContext, DevExt);
    SMB2_UPCALL_REQUEST Request;
    SMB2_READ_PARAMS Read;
    PUCHAR Buffer;
    ULONGLONG Offset;
    ULONG Remaining, Total = 0, Length, Returned;
    NTSTATUS status;

    Remaining = LowIo->ParamsFor.ReadWrite.ByteCount;
    Offset = LowIo->ParamsFor.ReadWrite.ByteOffset;
    RtlZeroMemory(&Read, sizeof(Read));
    if (Remaining == 0)
        return STATUS_SUCCESS;
    if (MrxsmbIsPipe(RxContext))
        return MrxsmbPipeIo(RxContext);
    Buffer = RxNewMapUserBuffer(RxContext);
    if (Buffer == NULL)
        return STATUS_INVALID_PARAMETER;
    if (SrvOpen == NULL ||
        !MrxsmbBeginOpenUpcall(&Request, SrvOpen, SMB2_OP_READ, &Read, sizeof(Read), TRUE))
        return STATUS_CONNECTION_DISCONNECTED;
    Request.PagingIo = BooleanFlagOn(LowIo->ParamsFor.ReadWrite.Flags, LOWIO_READWRITEFLAG_PAGING_IO);

    /* one upcall per chunk of the data section (SMB2_RDR_MAX_DATA); a short chunk ends the read */
    while (Remaining > 0)
    {
        Length = Remaining > SMB2_RDR_MAX_DATA ? SMB2_RDR_MAX_DATA : Remaining;
        RtlZeroMemory(&Read, sizeof(Read));
        Read.ByteOffset.QuadPart = Offset;
        Read.Length = Length;
        Read.Key = 0;
        Request.DataCapacity = Length;
        status = Smb2ChannelUpcall(&DevExt->Channel, &Request, Buffer + Total, Length, &Returned);
        if (status == STATUS_END_OF_FILE || (status == STATUS_SUCCESS && Returned == 0))
        {
            /* the engine's end of file: a read that starts there is STATUS_END_OF_FILE with no byte
             * (kernel32 makes that TRUE and 0 for a synchronous handle, ERROR_HANDLE_EOF for an
             * overlapped one); what arrived before it is a short read */
            status = Total == 0 ? STATUS_END_OF_FILE : STATUS_SUCCESS;
            break;
        }
        if (status != STATUS_SUCCESS)
        {
            /* what arrived before the failure is a short read, as a lost connection leaves it; the memory
             * manager would take the rest of its pages for zeros */
            if (Total != 0 && !Request.PagingIo)
                status = STATUS_SUCCESS;
            break;
        }
        if (Returned > Length)
            Returned = Length;
        Total += Returned;
        Offset += Returned;
        Remaining -= Returned;
        if (Returned < Length)
            break;
    }

    /* RxLowIoSubmit hands this to RxLowIoReadShellCompletion (rxce.c:5586, rdbss.c:7345) */
    RxContext->IoStatusBlock.Information = Total;
    return status;
}

/* MRxQueryFileInfo: QUERY_INFO with the NT class passed through */
NTSTATUS NTAPI
MrxsmbQueryFileInfo(PRX_CONTEXT RxContext)
{
    PMRX_SRV_OPEN SrvOpen = RxContext->pRelevantSrvOpen;
    MrxsmbGetDeviceExtension(RxContext, DevExt);
    SMB2_UPCALL_REQUEST Request;
    SMB2_QUERY_INFO_PARAMS Query;
    ULONG Length, Capacity, Returned;
    NTSTATUS status;

    Length = RxContext->Info.Length;
    if (Length > SMB2_RDR_MAX_DATA)
        Length = SMB2_RDR_MAX_DATA;
    RtlZeroMemory(&Query, sizeof(Query));
    if (SrvOpen == NULL ||
        !MrxsmbBeginOpenUpcall(&Request, SrvOpen, SMB2_OP_QUERY_INFO, &Query, sizeof(Query), TRUE))
        return STATUS_CONNECTION_DISCONNECTED;

    Query.FileInformationClass = (ULONG)RxContext->Info.FileInformationClass;
    Capacity = Length;
    Request.DataCapacity = Capacity;
    MrxsmbCancelWithCaller(&Request, RxContext);
    status = Smb2ChannelUpcall(&DevExt->Channel, &Request, RxContext->Info.Buffer, Capacity, &Returned);
    if (status == STATUS_SUCCESS)
        RxContext->Info.Length -= Returned; /* what is left, as RDBSS counts it (rdbss.c:3147) */
    else if (status == STATUS_BUFFER_TOO_SMALL)
        RxContext->InformationToReturn = Returned;
    return status;
}

/* MRxQueryDirectory: QUERY_DIRECTORY with the NT class and the filter passed through */
NTSTATUS NTAPI
MrxsmbQueryDirectory(PRX_CONTEXT RxContext)
{
    PMRX_SRV_OPEN SrvOpen = RxContext->pRelevantSrvOpen;
    MrxsmbGetDeviceExtension(RxContext, DevExt);
    SMB2_UPCALL_REQUEST Request;
    SMB2_QUERY_DIRECTORY_PARAMS Query;
    UNICODE_STRING Filter;
    ULONG Length, Capacity, Returned;
    NTSTATUS status;

    Length = RxContext->Info.Length;
    if (Length > SMB2_RDR_MAX_DATA)
        Length = SMB2_RDR_MAX_DATA;
    RtlZeroMemory(&Query, sizeof(Query));
    if (SrvOpen == NULL ||
        !MrxsmbBeginOpenUpcall(&Request, SrvOpen, SMB2_OP_QUERY_DIRECTORY, &Query, sizeof(Query), TRUE))
        return STATUS_CONNECTION_DISCONNECTED;

    Query.FileInformationClass = (ULONG)RxContext->Info.FileInformationClass;
    if (RxContext->QueryDirectory.RestartScan)
        Query.Flags |= SL_RESTART_SCAN;
    if (RxContext->QueryDirectory.ReturnSingleEntry)
        Query.Flags |= SL_RETURN_SINGLE_ENTRY;
    if (RxContext->QueryDirectory.IndexSpecified)
        Query.Flags |= SL_INDEX_SPECIFIED;
    Query.FileIndex = RxContext->QueryDirectory.FileIndex;
    RtlInitEmptyUnicodeString(&Filter, NULL, 0);
    if (RxContext->pFobx != NULL && RxContext->pFobx->UnicodeQueryTemplate.Buffer != NULL)
        Filter = RxContext->pFobx->UnicodeQueryTemplate;
    Request.Path = &Filter;
    Capacity = Length;
    Request.DataCapacity = Capacity;
    MrxsmbCancelWithCaller(&Request, RxContext);
    status = Smb2ChannelUpcall(&DevExt->Channel, &Request, RxContext->Info.Buffer, Capacity, &Returned);
    if (status == STATUS_SUCCESS)
        RxContext->Info.Length -= Returned;
    else if (status == STATUS_BUFFER_TOO_SMALL)
        RxContext->InformationToReturn = Returned;
    return status;
}

/* What the write path's callbacks need to reach
 * this file's static helpers (ops_core.inc holds the wrappers) */
#include "ops_core.inc"
