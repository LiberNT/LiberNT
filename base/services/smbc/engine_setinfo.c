/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     The SET_INFO, LOCK, FLUSH and NOTIFY upcalls: the raw SMB2 commands on the
 *              open's handle, behind one dispatcher for service.c
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * SET_INFO goes in the library's passthrough mode: the driver sends the class's NT buffer,
 * whose layout is the wire layout (ops_setinfo.c), and the library forwards it untouched
 * (smb2-cmd-set-info.c:142) instead of encoding per class, which has no ALLOCATION case and
 * whose Basic encoder is the decode that crashed the engine in M1a-2. A rename's buffer is
 * built here from the share-relative UTF-16 name in the record's Path, in the wire layout of
 * FILE_RENAME_INFORMATION ([MS-SMB2] 2.2.34.1; the NT structure is packed differently). LOCK
 * is one element, or the UNLOCK_MULTIPLE list as it came (the wire element is the library's).
 * FLUSH and CHANGE_NOTIFY need no input buffer. The library's NT status is the completion's
 * status unchanged (design A2.5).
 */
#include "engine_core.h"

/* SMB2 header (64 bytes) + SET_INFO fixed part (32 bytes): where the InputBuffer starts */
#define SMBC_SET_INFO_BUFFER_OFFSET   96
/* FILE_RENAME_INFORMATION on the wire: ReplaceIfExists(1) Reserved(7) RootDirectory(8) FileNameLength(4) */
#define SMBC_RENAME_FIXED             20

/*
 * The FILE_INFORMATION_CLASS values the driver sends (the NT enum, which the PSDK of a user-mode
 * program does not define; the Win32 FILE_INFO_BY_HANDLE_CLASS numbers are different): the SMB2
 * InfoClass of SMB2_FILE_*_INFORMATION is the same number, so it is forwarded as it came.
 */
#define SMBC_FILE_BASIC_INFORMATION        4
#define SMBC_FILE_RENAME_INFORMATION      10
#define SMBC_FILE_DISPOSITION_INFORMATION 13
#define SMBC_FILE_ALLOCATION_INFORMATION  19
#define SMBC_FILE_END_OF_FILE_INFORMATION 20

static NTSTATUS
SmbcEngineSetInfo(PSMB2_UPCALL_HEADER Upcall, const SMB2_SET_INFO_PARAMS *Params)
{
    PSMBC_OPEN Open = SmbcCoreOpenById(Upcall->Handle);
    PSMBC_SESSION Session = SmbcCoreSessionById(Upcall->Session);
    struct smb2_set_info_request Request;
    struct smb2_pdu *Pdu;
    SMBC_CORE_CB Cb;
    PUCHAR Input, RenameBuffer = NULL;
    ULONG InputLength, Expected, NameBytes;
    const char *Error;
    NTSTATUS Status;

    if (Open == NULL || Session == NULL)
        return SMBC_STATUS_FILE_CLOSED;
    Input = (PUCHAR)Upcall + Upcall->Data.Offset;
    InputLength = Upcall->Data.Length;

    if (Params->FileInformationClass == SMBC_FILE_RENAME_INFORMATION)
    {
        /* the name relative to the share, as the driver reduced it, terminated */
        WCHAR *Name;

        NameBytes = Upcall->Path.Length;
        Name = malloc(NameBytes + sizeof(WCHAR));
        if (Name == NULL)
            return SMBC_STATUS_INSUFFICIENT_RESOURCES;
        Name[NameBytes / sizeof(WCHAR)] = 0;
        if (!SmbcCoreRecordString(Upcall, &Upcall->Path, Name, NameBytes / sizeof(WCHAR) + 1))
        {
            free(Name);
            return SMBC_STATUS_INVALID_PARAMETER;
        }
        RenameBuffer = calloc(1, SMBC_RENAME_FIXED + NameBytes);
        if (RenameBuffer == NULL)
        {
            free(Name);
            return SMBC_STATUS_INSUFFICIENT_RESOURCES;
        }
        RenameBuffer[0] = (Params->Flags & SMB2_SET_INFO_FLAG_REPLACE_IF_EXISTS) ? 1 : 0;
        memcpy(RenameBuffer + 16, &NameBytes, sizeof(NameBytes));
        memcpy(RenameBuffer + SMBC_RENAME_FIXED, Name, NameBytes);
        free(Name);
        Input = RenameBuffer;
        InputLength = SMBC_RENAME_FIXED + NameBytes;
    }
    else
    {
        /* the NT buffer is the wire buffer: the class says how long it must be */
        switch (Params->FileInformationClass)
        {
        case SMBC_FILE_BASIC_INFORMATION:
            Expected = 40;
            break;
        case SMBC_FILE_DISPOSITION_INFORMATION:
            Expected = 1;
            break;
        case SMBC_FILE_ALLOCATION_INFORMATION:
        case SMBC_FILE_END_OF_FILE_INFORMATION:
            Expected = 8;
            break;
        default:
            return SMBC_STATUS_NOT_SUPPORTED;
        }
        if (InputLength < Expected)
            return SMBC_STATUS_INVALID_PARAMETER;
        InputLength = Expected;
    }

    RtlZeroMemory(&Request, sizeof(Request));
    Request.info_type = SMB2_0_INFO_FILE;
    Request.file_info_class = (uint8_t)Params->FileInformationClass;
    Request.buffer_length = InputLength;
    Request.buffer_offset = SMBC_SET_INFO_BUFFER_OFFSET;
    /* AdditionalInformation is ReplaceIfExists for a rename, reserved for the rest */
    Request.additional_information = (Params->Flags & SMB2_SET_INFO_FLAG_REPLACE_IF_EXISTS) ? 1 : 0;
    memcpy(Request.file_id, Open->FileId, 16);
    Request.input_data = Input;
    RtlZeroMemory(&Cb, sizeof(Cb));

    EnterCriticalSection(&Session->Lock);
    if (smb2_select_tree_id(Session->Ctx, Open->TreeId) == 0)
    {
        smb2_set_passthrough(Session->Ctx, 1);
        Pdu = smb2_cmd_set_info_async(Session->Ctx, &Request, SmbcCoreCallback, &Cb);
        Status = SmbcCoreCommand(Session, Pdu, &Cb, Upcall->TimeoutMs ? Upcall->TimeoutMs : SMB2_RDR_BUDGET_MS);
        smb2_set_passthrough(Session->Ctx, 0);
    }
    else
        Status = SMBC_STATUS_INVALID_NETWORK_RESPONSE;
    LeaveCriticalSection(&Session->Lock);
    if (Status == SMBC_STATUS_SUCCESS)
    {
        /* the open's kept create reply follows what was set: QUERY_INFO answers from it */
        LONGLONG *Times[4];
        ULONG i;

        Times[0] = &Open->Create.CreationTime.QuadPart;
        Times[1] = &Open->Create.LastAccessTime.QuadPart;
        Times[2] = &Open->Create.LastWriteTime.QuadPart;
        Times[3] = &Open->Create.ChangeTime.QuadPart;
        switch (Params->FileInformationClass)
        {
        case SMBC_FILE_BASIC_INFORMATION:
            for (i = 0; i < 4; i++)
                if (*(LONGLONG *)(Input + 8 * i) != 0)
                    *Times[i] = *(LONGLONG *)(Input + 8 * i);
            Open->Create.FileAttributes = *(ULONG *)(Input + 32);
            break;
        case SMBC_FILE_ALLOCATION_INFORMATION:
            Open->Create.AllocationSize.QuadPart = *(LONGLONG *)Input;
            break;
        case SMBC_FILE_END_OF_FILE_INFORMATION:
            Open->Create.EndOfFile.QuadPart = *(LONGLONG *)Input;
            if (Open->Create.AllocationSize.QuadPart < Open->Create.EndOfFile.QuadPart)
                Open->Create.AllocationSize.QuadPart = (Open->Create.EndOfFile.QuadPart + 0xFFF) & ~(ULONGLONG)0xFFF;
            break;
        default:
            break;
        }
    }
    if (RenameBuffer != NULL)
        free(RenameBuffer);
    /* a refusal is logged with the library's reason: the server's status alone does not say
     * which field it objected to */
    Error = Status != SMBC_STATUS_SUCCESS ? smb2_get_error(Session->Ctx) : "";
    if (Error == NULL)
        Error = "";
    SmbcLog("smbc: SET_INFO handle %I64u class %lu length %lu -> %08lX%s%s\n", Upcall->Handle,
            Params->FileInformationClass, InputLength, (ULONG)Status,
            *Error != '\0' ? ": " : "", Error);
    return Status;
}

static NTSTATUS
SmbcEngineLock(PSMB2_UPCALL_HEADER Upcall, const SMB2_LOCK_PARAMS *Params)
{
    PSMBC_OPEN Open = SmbcCoreOpenById(Upcall->Handle);
    PSMBC_SESSION Session = SmbcCoreSessionById(Upcall->Session);
    struct smb2_lock_request Request;
    struct smb2_lock_element Element;
    struct smb2_pdu *Pdu;
    SMBC_CORE_CB Cb;
    NTSTATUS Status;

    if (Open == NULL || Session == NULL)
        return SMBC_STATUS_FILE_CLOSED;
    RtlZeroMemory(&Request, sizeof(Request));
    memcpy(Request.file_id, Open->FileId, 16);
    if (Params->Count == 0)
    {
        Element.offset = Params->ByteOffset.QuadPart;
        Element.length = (uint64_t)Params->Length;
        Element.flags = Params->Flags & SMB2_LOCK_FLAG_KNOWN;
        Element.reserved = 0;
        Request.locks = &Element;
        Request.lock_count = 1;
    }
    else
    {
        /* the UNLOCK_MULTIPLE list: the driver's wire elements are the library's */
        if (Upcall->Data.Length < Params->Count * sizeof(SMB2_LOCK_ELEMENT))
            return SMBC_STATUS_INVALID_PARAMETER;
        Request.locks = (struct smb2_lock_element *)((PUCHAR)Upcall + Upcall->Data.Offset);
        Request.lock_count = (uint16_t)Params->Count;
    }
    RtlZeroMemory(&Cb, sizeof(Cb));
    EnterCriticalSection(&Session->Lock);
    if (smb2_select_tree_id(Session->Ctx, Open->TreeId) == 0)
    {
        Pdu = smb2_cmd_lock_async(Session->Ctx, &Request, SmbcCoreCallback, &Cb);
        /* the lock waits without the session's lock (round 4b, item e): the UNLOCK upcall of another
         * handle must run and answer the server while this lock is pending */
        Status = SmbcCoreLockWait(Session, Pdu, &Cb, Upcall->TimeoutMs ? Upcall->TimeoutMs : SMB2_RDR_BUDGET_MS);
    }
    else
        Status = SMBC_STATUS_INVALID_NETWORK_RESPONSE;
    LeaveCriticalSection(&Session->Lock);
    SmbcLog("smbc: LOCK handle %I64u count %lu flags %lu -> %08lX\n", Upcall->Handle,
            (ULONG)Request.lock_count, Params->Flags, (ULONG)Status);
    return Status;
}

static NTSTATUS
SmbcEngineFlush(PSMB2_UPCALL_HEADER Upcall)
{
    PSMBC_OPEN Open = SmbcCoreOpenById(Upcall->Handle);
    PSMBC_SESSION Session = SmbcCoreSessionById(Upcall->Session);
    struct smb2_flush_request Request;
    struct smb2_pdu *Pdu;
    SMBC_CORE_CB Cb;
    NTSTATUS Status;

    if (Open == NULL || Session == NULL)
        return SMBC_STATUS_FILE_CLOSED;
    RtlZeroMemory(&Request, sizeof(Request));
    memcpy(Request.file_id, Open->FileId, 16);
    RtlZeroMemory(&Cb, sizeof(Cb));
    EnterCriticalSection(&Session->Lock);
    if (smb2_select_tree_id(Session->Ctx, Open->TreeId) == 0)
    {
        Pdu = smb2_cmd_flush_async(Session->Ctx, &Request, SmbcCoreCallback, &Cb);
        Status = SmbcCoreCommand(Session, Pdu, &Cb, Upcall->TimeoutMs ? Upcall->TimeoutMs : SMB2_RDR_BUDGET_MS);
    }
    else
        Status = SMBC_STATUS_INVALID_NETWORK_RESPONSE;
    LeaveCriticalSection(&Session->Lock);
    SmbcLog("smbc: FLUSH handle %I64u -> %08lX\n", Upcall->Handle, (ULONG)Status);
    return Status;
}

/* The library frees the reply with its PDU as soon as the callback returns (the service loop
 * frees the PDU after the callback, socket.c), so the server's list is copied into the driver's
 * output buffer inside the callback and never read from the cookie's Data after the wait: the
 * read path's copy-inside-callback rule (design section 27.1). */
typedef struct _SMBC_NOTIFY_CB {
    SMBC_CORE_CB Core;
    PUCHAR Buffer;
    ULONG Capacity;
    ULONG Returned;
    int Abandoned;               /* the engine stopped waiting: the callback frees this */
} SMBC_NOTIFY_CB, *PSMBC_NOTIFY_CB;

/* the server's CHANGE_NOTIFY has no answer until something changes: the call waits this long
 * (ms), then answers "enumerate again" and leaves the command with the library */
#define SMBC_NOTIFY_WAIT_MS  2000

static void
SmbcNotifyCallback(struct smb2_context *Ctx, int Status, void *CommandData, void *PrivateData)
{
    PSMBC_NOTIFY_CB Ncb = PrivateData;
    struct smb2_change_notify_reply *Reply = CommandData;

    UNREFERENCED_PARAMETER(Ctx);
    Ncb->Core.Status = Status;
    Ncb->Core.Data = NULL;
    Ncb->Returned = 0;
    if (Reply != NULL && Reply->output != NULL && Reply->output_buffer_length <= Ncb->Capacity)
    {
        Ncb->Returned = Reply->output_buffer_length;
        memcpy(Ncb->Buffer, Reply->output, Ncb->Returned);
    }
    Ncb->Core.Done = 1;
    if (Ncb->Abandoned)
    {
        SmbcLog("smbc: NOTIFY: an abandoned watch's callback landed (status %d, %lu bytes)\n", Status, Ncb->Returned);
        free(Ncb);   /* the wait is over: nobody reads this */
    }
}

/* the context ticked once, under the lock (the caller holds it): what is queued goes to the socket
 * now, and a reply already waiting is serviced as any other tick would */
static VOID
SmbcNotifyFlush(PSMBC_SESSION Session)
{
    const t_socket *Sockets;
    WSAPOLLFD PollFd;
    size_t Count = 0;
    int Fallback = -1;

    Sockets = smb2_get_fds(Session->Ctx, &Count, &Fallback);
    if (Count == 0)
        return;
    PollFd.fd = Sockets[0];
    PollFd.events = (short)smb2_which_events(Session->Ctx);
    PollFd.revents = 0;
    if (WSAPoll(&PollFd, 1, 0) != SOCKET_ERROR)
        smb2_service_fd(Session->Ctx, PollFd.fd, PollFd.revents);
}

/* the server's FILE_NOTIFY_INFORMATION list lands in the driver's output buffer */
static NTSTATUS
SmbcEngineNotify(PSMB2_UPCALL_HEADER Upcall, const SMB2_NOTIFY_PARAMS *Params, PUCHAR Buffer,
                 ULONG Capacity, PULONG Returned)
{
    PSMBC_OPEN Open = SmbcCoreOpenById(Upcall->Handle);
    PSMBC_SESSION Session = SmbcCoreSessionById(Upcall->Session);
    struct smb2_change_notify_request Request;
    struct smb2_pdu *Pdu;
    PSMBC_NOTIFY_CB Ncb;
    NTSTATUS Status;
    int LibStatus;
    uint64_t MessageId = 0;

    *Returned = 0;
    if (Open == NULL || Session == NULL)
        return SMBC_STATUS_FILE_CLOSED;
    RtlZeroMemory(&Request, sizeof(Request));
    Request.flags = Params->WatchTree ? SMB2_CHANGE_NOTIFY_WATCH_TREE : 0;
    Request.output_buffer_length = Capacity;
    Request.completion_filter = Params->CompletionFilter;
    memcpy(Request.file_id, Open->FileId, 16);
    Ncb = malloc(sizeof(*Ncb));
    if (Ncb == NULL)
        return SMBC_STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Ncb, sizeof(*Ncb));
    Ncb->Buffer = Buffer;
    Ncb->Capacity = Capacity;
    EnterCriticalSection(&Session->Lock);
    if (smb2_select_tree_id(Session->Ctx, Open->TreeId) == 0)
    {
        Pdu = smb2_cmd_change_notify_async(Session->Ctx, &Request, SmbcNotifyCallback, Ncb);
        if (Pdu != NULL)
        {
            smb2_queue_pdu(Session->Ctx, Pdu);
            MessageId = smb2_get_pdu_message_id(Session->Ctx, Pdu);   /* assigned at the queue */
            /* on the wire before the session's next upcall: the server must hold the watch before a
             * create in the watched directory, issued in the same millisecond, reaches it */
            SmbcNotifyFlush(Session);
            SmbcLog("smbc: NOTIFY handle %I64u filter %lu: watch %I64u on the wire\n", Upcall->Handle,
                    Params->CompletionFilter, MessageId);
        }
    }
    else
        Pdu = NULL;
    LeaveCriticalSection(&Session->Lock);
    if (Pdu == NULL)
    {
        SmbcLog("smbc: NOTIFY handle %I64u filter %lu: the command was refused\n", Upcall->Handle, Params->CompletionFilter);
        free(Ncb);
        return SMBC_STATUS_INVALID_NETWORK_RESPONSE;
    }
    /* the session's lock is free while the server holds the notify: the other upcalls of the session
     * run, and a change they make answers this one */
    LibStatus = SmbcCoreNotifyWait(Session, &Ncb->Core, SMBC_NOTIFY_WAIT_MS);
    EnterCriticalSection(&Session->Lock);
    if (LibStatus == WSAETIMEDOUT && !Ncb->Core.Done)
    {
        /* nothing changed in time: the caller is told to enumerate again. The command is cancelled on
         * the wire, so the server drops the watch and a later change answers the next notify instead of
         * landing in this one; the cancelled command's callback frees the block (the upcall's buffer is
         * gone, so nothing writes into a dead frame) */
        Ncb->Abandoned = 1;
        Ncb->Buffer = NULL;
        Ncb->Capacity = 0;
        Pdu = smb2_cmd_cancel_async(Session->Ctx, MessageId, NULL, NULL);
        if (Pdu != NULL)
        {
            smb2_queue_pdu(Session->Ctx, Pdu);
            SmbcNotifyFlush(Session);
            SmbcLog("smbc: NOTIFY handle %I64u: watch %I64u cancelled\n", Upcall->Handle, MessageId);
        }
        else
            SmbcLog("smbc: NOTIFY handle %I64u: the cancel was refused: %s\n", Upcall->Handle,
                    smb2_get_error(Session->Ctx));
        LeaveCriticalSection(&Session->Lock);
        SmbcLog("smbc: NOTIFY handle %I64u filter %lu: no change in %lu ms, enumerate again\n",
                Upcall->Handle, Params->CompletionFilter, (ULONG)SMBC_NOTIFY_WAIT_MS);
        return SMBC_STATUS_NOTIFY_ENUM_DIR;
    }
    LeaveCriticalSection(&Session->Lock);
    if (LibStatus != 0)
    {
        Status = LibStatus == WSAETIMEDOUT ? SMBC_STATUS_IO_TIMEOUT :
                 LibStatus == EIO ? SMBC_STATUS_CONNECTION_DISCONNECTED : SmbcCoreStatusFromLib(Session, LibStatus);
        SmbcLog("smbc: NOTIFY handle %I64u filter %lu -> %08lX\n", Upcall->Handle, Params->CompletionFilter, (ULONG)Status);
        free(Ncb);
        return Status;
    }
    *Returned = Ncb->Returned;
    free(Ncb);
    SmbcLog("smbc: NOTIFY handle %I64u filter %lu -> %lu bytes\n", Upcall->Handle, Params->CompletionFilter, *Returned);
    return SMBC_STATUS_SUCCESS;
}

/* service.c's switch hands every opcode of the write path here (design section 20) */
NTSTATUS
SmbcEngineWritePath(PSMB2_UPCALL_HEADER Upcall, PSMB2_UPCALL_PARAMS Params, PUCHAR Buffer, ULONG Capacity,
                    PULONG DataLength, PULONG Information, PCHAR Text, ULONG TextSize)
{
    NTSTATUS Status = SMBC_STATUS_NOT_IMPLEMENTED;

    switch (Upcall->Opcode)
    {
    case SMB2_OP_WRITE:
    {
        const SMB2_WRITE_PARAMS *Write = (const SMB2_WRITE_PARAMS *)Params;
        ULONG Written = 0;

        Status = SmbcEngineWrite(Upcall, Write, &Written);
        if (Status == SMBC_STATUS_SUCCESS)
        {
            /* the bytes the server took: the completion's data, and its Information */
            memcpy(Buffer, &Written, sizeof(Written));
            *DataLength = sizeof(Written);
            *Information = Written;
        }
        _snprintf(Text, TextSize - 1, "write handle %I64u offset %I64d length %lu",
                  Upcall->Handle, Write->ByteOffset.QuadPart, Write->Length);
        break;
    }
    case SMB2_OP_SET_INFO:
    {
        const SMB2_SET_INFO_PARAMS *SetInfo = (const SMB2_SET_INFO_PARAMS *)Params;

        Status = SmbcEngineSetInfo(Upcall, SetInfo);
        _snprintf(Text, TextSize - 1, "set info handle %I64u class %lu", Upcall->Handle, SetInfo->FileInformationClass);
        break;
    }
    case SMB2_OP_LOCK:
    {
        const SMB2_LOCK_PARAMS *Lock = (const SMB2_LOCK_PARAMS *)Params;

        Status = SmbcEngineLock(Upcall, Lock);
        _snprintf(Text, TextSize - 1, "lock handle %I64u flags %lu count %lu", Upcall->Handle, Lock->Flags, Lock->Count);
        break;
    }
    case SMB2_OP_FLUSH:
        Status = SmbcEngineFlush(Upcall);
        _snprintf(Text, TextSize - 1, "flush handle %I64u", Upcall->Handle);
        break;
    case SMB2_OP_NOTIFY:
    {
        const SMB2_NOTIFY_PARAMS *Notify = (const SMB2_NOTIFY_PARAMS *)Params;

        Status = SmbcEngineNotify(Upcall, Notify, Buffer, Capacity, Information);
        *DataLength = *Information;   /* the completion carries the notify bytes, not just their count */
        _snprintf(Text, TextSize - 1, "notify handle %I64u filter %lu", Upcall->Handle, Notify->CompletionFilter);
        break;
    }
    default:
        break;
    }
    Text[TextSize - 1] = 0;
    return Status;
}
