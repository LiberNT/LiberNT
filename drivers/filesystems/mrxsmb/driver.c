/*
 * PROJECT:     LiberNT SMB client redirector
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DriverEntry, the mini-redirector dispatch table, the name parser and the
 *              server connection (CONNECT in MRxCreateSrvCall)
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * Registration follows the NFSv4.1 client (nfs41_driver.c:7125-7213). Every
 * mini-redirector callback the read path does not need is NULL (RDBSS answers
 * STATUS_NOT_IMPLEMENTED for a NULL entry, rxcontx.h:389-395) or MrxsmbUnimplemented;
 * only the entries RDBSS calls without a NULL check, MRxCreateVNetRoot (which must
 * answer STATUS_PENDING after its callback, rxce.c:1215-1258) and the open path of
 * ops.c are real. Design: M1a-channel-design.md, sections 2, 2.1 and 8.
 */
#define MINIRDR__NAME "Value is ignored, only fact of definition"
#include <rx.h>
#include <windef.h>
#include <winerror.h>

#define MRXSMB_KERNEL
#include "mrxsmb.h"
#include "mrxsmb_write.h" /* Integration hook: the write path's opcodes and callbacks */

#define NTC_SMB2_DEVICE_EXTENSION ((NODE_TYPE_CODE)0xFC10)

DRIVER_INITIALIZE DriverEntry;
DRIVER_UNLOAD MrxsmbUnload;

static NTSTATUS NTAPI MrxsmbFsdDispatch(PDEVICE_OBJECT DeviceObject, PIRP Irp);

struct _MINIRDR_DISPATCH MrxsmbDispatch;
PRDBSS_DEVICE_OBJECT MrxsmbDevice;

static NTSTATUS NTAPI
MrxsmbUnimplemented(PRX_CONTEXT RxContext)
{
    UNREFERENCED_PARAMETER(RxContext);
    return STATUS_NOT_IMPLEMENTED;
}

NTSTATUS NTAPI MrxsmbQueryVolumeInfo(PRX_CONTEXT RxContext); /* ops_query.c */

static NTSTATUS NTAPI
MrxsmbStart(PRX_CONTEXT RxContext, PRDBSS_DEVICE_OBJECT Device)
{
    PSMB2_DEVICE_EXTENSION DevExt;

    UNREFERENCED_PARAMETER(RxContext);
    DevExt = (PSMB2_DEVICE_EXTENSION)((PBYTE)Device + sizeof(RDBSS_DEVICE_OBJECT));
    if (DevExt->State == SMB2_RDR_STATE_STARTING)
        DevExt->State = SMB2_RDR_STATE_STARTED;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
MrxsmbStop(PRX_CONTEXT RxContext, PRDBSS_DEVICE_OBJECT Device)
{
    UNREFERENCED_PARAMETER(RxContext);
    UNREFERENCED_PARAMETER(Device);
    return STATUS_SUCCESS;
}

/*
 * The CONNECT upcall of MRxCreateSrvCall (design section 8): the server and the
 * create's logon LUID go to the engine, which builds the session; the result
 * is the session handle every later upcall of this server is stamped with. RDBSS
 * waits for the callback (rxce.c:1352-1356) and hands the callback status to the
 * caller when nobody claimed the name (rxce.c:4134-4137), so a failed connect
 * fails the create with the engine's status.
 */
typedef struct _MRXSMB_CONNECT_WORK {
    PMRX_SRVCALL_CALLBACK_CONTEXT CallbackContext;
    PSMB2_SRVCALL SrvCtx;
} MRXSMB_CONNECT_WORK, *PMRXSMB_CONNECT_WORK;

static VOID NTAPI
MrxsmbConnectWorker(PVOID Context)
{
    PMRXSMB_CONNECT_WORK Work = Context;
    PMRX_SRVCALL_CALLBACK_CONTEXT CallbackContext = Work->CallbackContext;
    PSMB2_SRVCALL SrvCtx = Work->SrvCtx;
    MrxsmbGetDeviceExtensionOf(CallbackContext->RxDeviceObject, DevExt);
    SMB2_UPCALL_REQUEST Request;
    SMB2_CONNECT_RESULT Result;
    NTSTATUS status;
    ULONG Returned;

    RtlZeroMemory(&Request, sizeof(Request));
    Request.Opcode = SMB2_OP_CONNECT;
    Request.LogonId = &SrvCtx->LogonId;
    Request.Server = &SrvCtx->Server;
    Request.DataCapacity = sizeof(Result);
    status = Smb2ChannelUpcall(&DevExt->Channel, &Request, &Result, sizeof(Result), &Returned);
    if (status == STATUS_SUCCESS)
    {
        if (Returned == sizeof(Result) && Result.Session != 0)
            SrvCtx->Session = Result.Session;
        else
            status = STATUS_INVALID_NETWORK_RESPONSE;
    }

    if (NT_SUCCESS(status))
        CallbackContext->RecommunicateContext = SrvCtx;
    else
    {
        CallbackContext->RecommunicateContext = NULL;
        RxFreePool(SrvCtx);
    }
    CallbackContext->Status = status;
    CallbackContext->SrvCalldownStructure->CallBack(CallbackContext);
    RxFreePool(Work);
}

/* the create's logon LUID, as RDBSS derives it for the V_NET_ROOT (rxce.c:5001-5009) */
static NTSTATUS
MrxsmbGetCreateLogonId(PRX_CONTEXT RxContext, PLUID LogonId)
{
    PIO_SECURITY_CONTEXT SecurityContext;
    PACCESS_TOKEN Token;

    if (RxContext == NULL || RxContext->MajorFunction != IRP_MJ_CREATE)
        return STATUS_INVALID_PARAMETER;
    SecurityContext = RxContext->Create.NtCreateParameters.SecurityContext;
    if (SecurityContext == NULL || SecurityContext->AccessState == NULL)
        return STATUS_INVALID_PARAMETER;
    Token = SeQuerySubjectContextToken(&SecurityContext->AccessState->SubjectSecurityContext);
    return SeQueryAuthenticationIdToken(Token, LogonId);
}

static NTSTATUS NTAPI
MrxsmbCreateSrvCall(PMRX_SRV_CALL SrvCall, PMRX_SRVCALL_CALLBACK_CONTEXT CallbackContext)
{
    PMRXSMB_CONNECT_WORK Work;
    PSMB2_SRVCALL SrvCtx;
    PRX_CONTEXT RxContext;
    NTSTATUS status;

    ASSERT(NodeType(SrvCall) == RDBSS_NTC_SRVCALL);
    ASSERT(SrvCall->pSrvCallName != NULL);

    SrvCtx = RxAllocatePoolWithTag(PagedPool, sizeof(SMB2_SRVCALL), SMB2_POOL_TAG);
    Work = RxAllocatePoolWithTag(NonPagedPool, sizeof(MRXSMB_CONNECT_WORK), SMB2_POOL_TAG);
    if (SrvCtx == NULL || Work == NULL)
    {
        if (SrvCtx != NULL)
            RxFreePool(SrvCtx);
        if (Work != NULL)
            RxFreePool(Work);
        CallbackContext->Status = STATUS_INSUFFICIENT_RESOURCES;
        CallbackContext->SrvCalldownStructure->CallBack(CallbackContext);
        return STATUS_PENDING;
    }
    RtlZeroMemory(SrvCtx, sizeof(SMB2_SRVCALL));

    /* '\server' (pSrvCallName, rxce.c:2477-2489) becomes 'server' */
    status = MrxsmbCopyName(SrvCall->pSrvCallName, &SrvCtx->Server, SrvCtx->ServerBuffer, SMB2_MAX_NAME);
    if (status == STATUS_SUCCESS)
    {
        /* the calldown carries the create (rxce.c:1338): its security context has the logon */
        RxContext = CallbackContext->SrvCalldownStructure->RxContext;
        status = MrxsmbGetCreateLogonId(RxContext, &SrvCtx->LogonId);
        if (status != STATUS_SUCCESS)
            status = Smb2GetLogonId(&SrvCtx->LogonId);
    }
    if (status != STATUS_SUCCESS)
    {
        RxFreePool(SrvCtx);
        RxFreePool(Work);
        CallbackContext->Status = status;
        CallbackContext->SrvCalldownStructure->CallBack(CallbackContext);
        return STATUS_PENDING;
    }

    Work->CallbackContext = CallbackContext;
    Work->SrvCtx = SrvCtx;
    CallbackContext->RecommunicateContext = NULL;
    if (IoGetCurrentProcess() == RxGetRDBSSProcess())
    {
        MrxsmbConnectWorker(Work);
    }
    else
    {
        /* RDBSS wants the callback from one of its own threads (nfs41_driver.c:2667-2689) */
        status = RxDispatchToWorkerThread(MrxsmbDevice, DelayedWorkQueue, MrxsmbConnectWorker, Work);
        if (status != STATUS_SUCCESS)
        {
            RxFreePool(SrvCtx);
            RxFreePool(Work);
            CallbackContext->Status = status;
            CallbackContext->SrvCalldownStructure->CallBack(CallbackContext);
        }
    }
    /* RDBSS expects STATUS_PENDING (rxce.c:1344-1346) */
    return STATUS_PENDING;
}

/* the winner keeps the CONNECT result as SrvCall->Context (nfs41_driver.c:2695-2716) */
static NTSTATUS NTAPI
MrxsmbSrvCallWinnerNotify(PMRX_SRV_CALL SrvCall, BOOLEAN ThisMinirdrIsTheWinner, PVOID RecommunicateContext)
{
    ASSERT(NodeType(SrvCall) == RDBSS_NTC_SRVCALL);
    if (ThisMinirdrIsTheWinner)
        SrvCall->Context = RecommunicateContext;
    else if (RecommunicateContext != NULL)
        RxFreePool(RecommunicateContext);
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
MrxsmbDeallocateForFcb(PMRX_FCB Fcb)
{
    UNREFERENCED_PARAMETER(Fcb);
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
MrxsmbDeallocateForFobx(PMRX_FOBX Fobx)
{
    UNREFERENCED_PARAMETER(Fobx);
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
MrxsmbFinalizeSrvCall(PMRX_SRV_CALL SrvCall, BOOLEAN Force)
{
    UNREFERENCED_PARAMETER(Force);
    ASSERT(NodeType(SrvCall) == RDBSS_NTC_SRVCALL);
    if (SrvCall->Context != NULL)
    {
        RxFreePool(SrvCall->Context);
        SrvCall->Context = NULL;
    }
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
MrxsmbFinalizeNetRoot(PMRX_NET_ROOT NetRoot, PBOOLEAN Force)
{
    UNREFERENCED_PARAMETER(NetRoot);
    UNREFERENCED_PARAMETER(Force);
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
MrxsmbFinalizeVNetRoot(PMRX_V_NET_ROOT VirtualNetRoot, PBOOLEAN Force)
{
    UNREFERENCED_PARAMETER(VirtualNetRoot);
    UNREFERENCED_PARAMETER(Force);
    return STATUS_SUCCESS;
}

/*
 * RDBSS calls this for every V_NET_ROOT and insists on STATUS_PENDING after the
 * callback ran (rxce.c:1215-1258); the V_NET_ROOT takes the server's session.
 */
static NTSTATUS NTAPI
MrxsmbCreateVNetRoot(PMRX_CREATENETROOT_CONTEXT Context)
{
    PMRX_V_NET_ROOT VNetRoot = (PMRX_V_NET_ROOT)Context->pVNetRoot;
    PMRX_NET_ROOT NetRoot = VNetRoot->pNetRoot;
    PMRX_SRV_CALL SrvCall = NetRoot->pSrvCall;
    MrxsmbGetVNetRoot(VNetRoot, VNetCtx);
    MrxsmbGetSrvCall(SrvCall, SrvCtx);
    NTSTATUS status = STATUS_SUCCESS;
    UNICODE_STRING Share;

    ASSERT(NodeType(NetRoot) == RDBSS_NTC_NETROOT);
    ASSERT(NodeType(SrvCall) == RDBSS_NTC_SRVCALL);
    Share = *NetRoot->pNetRootName;
    while (Share.Length != 0 && Share.Buffer[Share.Length / sizeof(WCHAR) - 1] != L'\\')
        Share.Length -= sizeof(WCHAR);
    Share.Buffer += Share.Length / sizeof(WCHAR);
    Share.Length = NetRoot->pNetRootName->Length - Share.Length;
    Share.MaximumLength = Share.Length;
    if (MrxsmbIsPipeName(&Share))
    {
        NetRoot->Type = NET_ROOT_PIPE;
        NetRoot->DeviceType = FILE_DEVICE_NAMED_PIPE;
    }
    if (NetRoot->Type != NET_ROOT_DISK && NetRoot->Type != NET_ROOT_WILD && NetRoot->Type != NET_ROOT_PIPE)
        status = STATUS_NOT_SUPPORTED;
    else if (SrvCtx == NULL || SrvCtx->Session == 0)
        status = STATUS_CONNECTION_DISCONNECTED;
    else
        VNetCtx->Session = SrvCtx->Session;

    Context->VirtualNetRootStatus = status;
    Context->NetRootStatus = status;
    Context->Callback(Context);
    return STATUS_PENDING;
}

static NTSTATUS NTAPI
MrxsmbCleanupFobx(PRX_CONTEXT RxContext)
{
    UNREFERENCED_PARAMETER(RxContext);
    return STATUS_SUCCESS;
}

/* design section 2.2: '\\share' out of [\;X:<id>][\][\]server[\share[\path]] */
static VOID NTAPI
MrxsmbExtractNetRootName(IN PUNICODE_STRING FilePathName,
                         IN PMRX_SRV_CALL SrvCall,
                         OUT PUNICODE_STRING NetRootName,
                         OUT PUNICODE_STRING RestOfName OPTIONAL)
{
    UNICODE_STRING Given, Known;
    PWCH w, wend, s, send, share;

    RtlZeroMemory(NetRootName, sizeof(UNICODE_STRING));
    if (RestOfName != NULL)
        RtlZeroMemory(RestOfName, sizeof(UNICODE_STRING));
    w = FilePathName->Buffer;
    if (w == NULL)
        return;
    wend = w + FilePathName->Length / sizeof(WCHAR);

    /* 1. a provider prefix '\;...' ends at its closing separator */
    if (wend - w >= 2 && w[0] == OBJ_NAME_PATH_SEPARATOR && w[1] == L';')
    {
        w += 2;
        while (w < wend && *w != OBJ_NAME_PATH_SEPARATOR)
            w++;
    }
    /* 2. leading separators: \\server\share, \server\share and server\share alike */
    while (w < wend && *w == OBJ_NAME_PATH_SEPARATOR)
        w++;
    /* 3. the server: the SRVCALL's own name when it is there, else the first component */
    s = NULL;
    send = NULL;
    if (SrvCall->pSrvCallName != NULL)
    {
        s = SrvCall->pSrvCallName->Buffer;
        send = s + SrvCall->pSrvCallName->Length / sizeof(WCHAR);
        while (s < send && *s == OBJ_NAME_PATH_SEPARATOR)
            s++;
    }
    if (s < send)
    {
        Given.Length = Given.MaximumLength = (USHORT)((PBYTE)send - (PBYTE)s);
        Known.Length = Known.MaximumLength = Given.Length;
        Given.Buffer = w;
        Known.Buffer = s;
        if ((ULONG)(wend - w) * sizeof(WCHAR) >= Given.Length &&
            RtlCompareUnicodeString(&Given, &Known, TRUE) == 0)
            w += send - s;
    }
    if (w < wend && *w != OBJ_NAME_PATH_SEPARATOR)
        while (w < wend && *w != OBJ_NAME_PATH_SEPARATOR)
            w++;
    /* 4. the share: one separator plus the next component; empty for a bare server */
    share = w;
    if (w < wend && *w == OBJ_NAME_PATH_SEPARATOR)
        w++;
    while (w < wend && *w != OBJ_NAME_PATH_SEPARATOR)
        w++;
    NetRootName->Buffer = share;
    NetRootName->Length = NetRootName->MaximumLength = (USHORT)((PBYTE)w - (PBYTE)share);
    if (RestOfName != NULL)
    {
        RestOfName->Buffer = w;
        RestOfName->Length = RestOfName->MaximumLength = (USHORT)((PBYTE)wend - (PBYTE)w);
    }
}

static VOID
MrxsmbInitDispatch(VOID)
{
    ULONG i;

    RtlZeroMemory(&MrxsmbDispatch, sizeof(MINIRDR_DISPATCH));
    MrxsmbDispatch.NodeTypeCode = RDBSS_NTC_MINIRDR_DISPATCH;
    MrxsmbDispatch.NodeByteSize = sizeof(MINIRDR_DISPATCH);

    /* the extensions the open path keeps: the V_NET_ROOT session, the SRV_OPEN handle */
    MrxsmbDispatch.MRxFlags = RDBSS_MANAGE_V_NET_ROOT_EXTENSION | RDBSS_MANAGE_SRV_OPEN_EXTENSION;
    MrxsmbDispatch.MRxSrvCallSize = 0;   /* the CONNECT result is SrvCall->Context (nfs41_driver.c:6928) */
    MrxsmbDispatch.MRxNetRootSize = 0;
    MrxsmbDispatch.MRxVNetRootSize = sizeof(SMB2_V_NET_ROOT);
    MrxsmbDispatch.MRxFcbSize = 0;
    MrxsmbDispatch.MRxSrvOpenSize = sizeof(SMB2_SRV_OPEN);
    MrxsmbDispatch.MRxFobxSize = 0;

    /* start/stop and the control device */
    MrxsmbDispatch.MRxStart = MrxsmbStart;
    MrxsmbDispatch.MRxStop = MrxsmbStop;
    MrxsmbDispatch.MRxDevFcbXXXControlFile = MrxsmbDeviceControl;

    /* name resolution: RDBSS calls these without a NULL check (rxce.c:1343, 3971) */
    MrxsmbDispatch.MRxCreateSrvCall = MrxsmbCreateSrvCall;
    MrxsmbDispatch.MRxSrvCallWinnerNotify = MrxsmbSrvCallWinnerNotify;
    MrxsmbDispatch.MRxExtractNetRootName = MrxsmbExtractNetRootName;
    MrxsmbDispatch.MRxFinalizeSrvCall = MrxsmbFinalizeSrvCall;
    MrxsmbDispatch.MRxFinalizeNetRoot = MrxsmbFinalizeNetRoot;
    MrxsmbDispatch.MRxFinalizeVNetRoot = MrxsmbFinalizeVNetRoot;
    MrxsmbDispatch.MRxDeallocateForFcb = MrxsmbDeallocateForFcb;
    MrxsmbDispatch.MRxDeallocateForFobx = MrxsmbDeallocateForFobx;
    /* RDBSS asserts on anything but STATUS_PENDING here (rxce.c:1215-1258) */
    MrxsmbDispatch.MRxCreateVNetRoot = MrxsmbCreateVNetRoot;

    /* the read path of this round: CREATE, CLOSE, READ and QUERY_INFO through the channel (ops.c) */
    MrxsmbDispatch.MRxCreate = MrxsmbCreate;
    MrxsmbDispatch.MRxCleanupFobx = MrxsmbCleanupFobx;
    MrxsmbDispatch.MRxCloseSrvOpen = MrxsmbCloseSrvOpen;
    MrxsmbDispatch.MRxQueryFileInfo = MrxsmbQueryFileInfo;
    MrxsmbDispatch.MRxQueryDirectory = MrxsmbQueryDirectory;
    MrxsmbDispatch.MRxLowIOSubmit[LOWIO_OP_READ] = MrxsmbRead;

    /* everything else a create or an I/O could reach answers STATUS_NOT_IMPLEMENTED */
    MrxsmbDispatch.MRxCollapseOpen = MrxsmbUnimplemented;
    MrxsmbDispatch.MRxShouldTryToCollapseThisOpen = MrxsmbUnimplemented;
    MrxsmbDispatch.MRxFlush = MrxsmbUnimplemented;
    MrxsmbDispatch.MRxZeroExtend = MrxsmbUnimplemented;
    MrxsmbDispatch.MRxTruncate = MrxsmbUnimplemented;
    MrxsmbDispatch.MRxSetFileInfo = MrxsmbUnimplemented;
    MrxsmbDispatch.MRxSetFileInfoAtCleanup = MrxsmbUnimplemented;
    MrxsmbDispatch.MRxQueryEaInfo = MrxsmbUnimplemented;
    MrxsmbDispatch.MRxSetEaInfo = MrxsmbUnimplemented;
    MrxsmbDispatch.MRxQuerySdInfo = MrxsmbQuerySdInfo;
    MrxsmbDispatch.MRxSetSdInfo = MrxsmbSetSdInfo;
    MrxsmbDispatch.MRxQueryQuotaInfo = MrxsmbUnimplemented;
    MrxsmbDispatch.MRxSetQuotaInfo = MrxsmbUnimplemented;
    MrxsmbDispatch.MRxQueryVolumeInfo = MrxsmbQueryVolumeInfo;
    MrxsmbDispatch.MRxSetVolumeInfo = MrxsmbUnimplemented;
    for (i = 0; i <= LOWIO_OP_MAXIMUM; i++)
        if (MrxsmbDispatch.MRxLowIOSubmit[i] == NULL)
            MrxsmbDispatch.MRxLowIOSubmit[i] = MrxsmbUnimplemented;
    MrxsmbInitWritePathDispatch(); /* Integration hook: the write path (the tail of this file) */

    /* the rest stays NULL: every caller is a guarded MINIRDR_CALL (rxcontx.h:389-395) */
}

static NTSTATUS NTAPI
MrxsmbFsdDispatch(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION IrpSp = IoGetCurrentIrpStackLocation(Irp);
    PSMB2_DEVICE_EXTENSION DevExt;

    if (DeviceObject != (PDEVICE_OBJECT)MrxsmbDevice)
    {
        Irp->IoStatus.Status = STATUS_INVALID_DEVICE_REQUEST;
        Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_INVALID_DEVICE_REQUEST;
    }

    /* the engine's handle went away without STOP: fail what it left pending */
    if (IrpSp->MajorFunction == IRP_MJ_CLEANUP && IrpSp->FileObject != NULL)
    {
        DevExt = (PSMB2_DEVICE_EXTENSION)((PBYTE)DeviceObject + sizeof(RDBSS_DEVICE_OBJECT));
        if (DevExt->EngineFileObject == IrpSp->FileObject)
        {
            DevExt->EngineFileObject = NULL;
            Smb2ChannelEngineGone(&DevExt->Channel);
        }
    }

    return RxFsdDispatch((PRDBSS_DEVICE_OBJECT)DeviceObject, Irp);
}

NTSTATUS NTAPI
DriverEntry(IN PDRIVER_OBJECT DriverObject, IN PUNICODE_STRING RegistryPath)
{
    NTSTATUS status;
    UNICODE_STRING DeviceName, ShadowName;
    PSMB2_DEVICE_EXTENSION DevExt;
    ULONG i;

    status = RxDriverEntry(DriverObject, RegistryPath);
    if (status != STATUS_SUCCESS)
        return status;

    MrxsmbInitDispatch();
    RtlInitUnicodeString(&DeviceName, SMB2_RDR_DEVICE_NAME);

    MrxsmbPipeStart();
    status = RxRegisterMinirdr(&MrxsmbDevice, DriverObject, &MrxsmbDispatch,
                               RX_REGISTERMINI_FLAG_DONT_PROVIDE_MAILSLOTS, &DeviceName,
                               sizeof(SMB2_DEVICE_EXTENSION),
                               FILE_DEVICE_NETWORK_FILE_SYSTEM, FILE_REMOTE_DEVICE);
    if (status != STATUS_SUCCESS)
        return status;

    DevExt = (PSMB2_DEVICE_EXTENSION)((PBYTE)MrxsmbDevice + sizeof(RDBSS_DEVICE_OBJECT));
    DevExt->NodeTypeCode = NTC_SMB2_DEVICE_EXTENSION;
    DevExt->NodeByteSize = sizeof(SMB2_DEVICE_EXTENSION);
    DevExt->DeviceObject = MrxsmbDevice;
    DevExt->State = SMB2_RDR_STATE_NOT_STARTED;
    Smb2ChannelInitialize(&DevExt->Channel);

    RtlInitUnicodeString(&ShadowName, SMB2_RDR_SHADOW_DEVICE_NAME);
    status = IoCreateSymbolicLink(&ShadowName, &DeviceName);
    if (status != STATUS_SUCCESS)
        goto out_unregister;

    DriverObject->DriverUnload = MrxsmbUnload;
    for (i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; i++)
        DriverObject->MajorFunction[i] = MrxsmbFsdDispatch;
    return STATUS_SUCCESS;

out_unregister:
    RxUnregisterMinirdr(MrxsmbDevice);
    return status;
}

VOID NTAPI
MrxsmbUnload(IN PDRIVER_OBJECT DriverObject)
{
    PSMB2_DEVICE_EXTENSION DevExt;
    PRX_CONTEXT RxContext;
    UNICODE_STRING ShadowName;

    DevExt = (PSMB2_DEVICE_EXTENSION)((PBYTE)MrxsmbDevice + sizeof(RDBSS_DEVICE_OBJECT));
    /* a reader blocked in IOCTL_SMB2_READ must not wait past the driver */
    Smb2ChannelEngineGone(&DevExt->Channel);
    DevExt->Channel.Stopping = TRUE;
    KeSetEvent(&DevExt->Channel.UpcallEvent, IO_NO_INCREMENT, FALSE);

    RxContext = RxCreateRxContext(NULL, MrxsmbDevice, RX_CONTEXT_FLAG_IN_FSP);
    if (RxContext != NULL)
    {
        RxStopMinirdr(RxContext, &RxContext->PostRequest);
        RxDereferenceAndDeleteRxContext(RxContext);
    }

    RtlInitUnicodeString(&ShadowName, SMB2_RDR_SHADOW_DEVICE_NAME);
    IoDeleteSymbolicLink(&ShadowName);
    RxUnload(DriverObject);
}

/*
 * The write path's entries of the dispatch table (ops_write.c, ops_setinfo.c, ops_lock.c,
 * ops_flush.c, ops_notify.c): WRITE and the lock and notify operations, FLUSH, the set-file
 * callbacks. Called from MrxsmbInitDispatch after the read path's entries and the defaults
 * (Integration hook: the call is the one line this adds there).
 */
VOID
MrxsmbInitWritePathDispatch(VOID)
{
    MrxsmbDispatch.MRxLowIOSubmit[LOWIO_OP_WRITE] = MrxsmbWrite;
    MrxsmbDispatch.MRxLowIOSubmit[LOWIO_OP_SHAREDLOCK] = MrxsmbLock;
    MrxsmbDispatch.MRxLowIOSubmit[LOWIO_OP_EXCLUSIVELOCK] = MrxsmbLock;
    MrxsmbDispatch.MRxLowIOSubmit[LOWIO_OP_UNLOCK] = MrxsmbLock;
    MrxsmbDispatch.MRxLowIOSubmit[LOWIO_OP_UNLOCK_MULTIPLE] = MrxsmbLock;
    MrxsmbDispatch.MRxLowIOSubmit[LOWIO_OP_FSCTL] = MrxsmbFsCtl;
    MrxsmbDispatch.MRxLowIOSubmit[LOWIO_OP_NOTIFY_CHANGE_DIRECTORY] = MrxsmbNotifyChangeDirectory;
    MrxsmbDispatch.MRxExtendForNonCache = MrxsmbExtendForNonCache;
    MrxsmbDispatch.MRxFlush = MrxsmbFlush;
    MrxsmbDispatch.MRxSetFileInfo = MrxsmbSetFileInfo;
    MrxsmbDispatch.MRxSetFileInfoAtCleanup = MrxsmbSetFileInfoAtCleanup;
    MrxsmbDispatch.MRxTruncate = MrxsmbTruncate;
    MrxsmbDispatch.MRxZeroExtend = MrxsmbZeroExtend;
}
