/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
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
    struct smb2_set_info_request Request;
    struct smb2_pdu *Pdu;
    PSMBC_OPEN Open;
    SMBC_CB Cb;
    PUCHAR Input, RenameBuffer = NULL;
    PSTR NewPath = NULL;
    ULONG InputLength, Expected, NameBytes;
    NTSTATUS Status;

    Input = (PUCHAR)Upcall + Upcall->Data.Offset;
    InputLength = Upcall->Data.Length;

    if (Params->FileInformationClass == SMBC_FILE_RENAME_INFORMATION)
    {
        /* the name relative to the share, as the driver reduced it */
        NameBytes = Upcall->Path.Length;
        Status = SmbcRecordUtf8(Upcall, &Upcall->Path, &NewPath);
        if (Status != SMBC_STATUS_SUCCESS)
            return Status;
        RenameBuffer = calloc(1, SMBC_RENAME_FIXED + NameBytes);
        if (RenameBuffer == NULL)
        {
            free(NewPath);
            return SMBC_STATUS_INSUFFICIENT_RESOURCES;
        }
        RenameBuffer[0] = (Params->Flags & SMB2_SET_INFO_FLAG_REPLACE_IF_EXISTS) ? 1 : 0;
        memcpy(RenameBuffer + 16, &NameBytes, sizeof(NameBytes));
        memcpy(RenameBuffer + SMBC_RENAME_FIXED, (PUCHAR)Upcall + Upcall->Path.Offset, NameBytes);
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

    Status = SmbcOpenEnter(Upcall->Handle, &Open);
    if (Status != SMBC_STATUS_SUCCESS)
        goto out;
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

    /* the raw buffer goes out as it is: the mode is the context's, and only this command is encoded in it */
    smb2_set_passthrough(Open->Session->Ctx, 1);
    Pdu = smb2_cmd_set_info_async(Open->Session->Ctx, &Request, SmbcConnectionCallback, &Cb);
    smb2_set_passthrough(Open->Session->Ctx, 0);
    Status = SmbcConnectionCommand(Open->Session, Pdu, &Cb, SmbcCommandBudget(Upcall), FALSE);
    SmbcReadAheadForget(Open->Session, Open->TreeId, Open->Path);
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
        case SMBC_FILE_RENAME_INFORMATION:
            free(Open->Path);
            Open->Path = NewPath;
            NewPath = NULL;
            Open->IndexKnown = FALSE;
            break;
        default:
            break;
        }
    }
    SmbcOpenLeave(Open);

out:
    free(RenameBuffer);
    free(NewPath);
    SmbcLog("smbc: SET_INFO handle %I64u class %lu length %lu -> %08lX\n", Upcall->Handle,
            Params->FileInformationClass, InputLength, (ULONG)Status);
    return Status;
}

static NTSTATUS
SmbcEngineLock(PSMB2_UPCALL_HEADER Upcall, const SMB2_LOCK_PARAMS *Params)
{
    struct smb2_lock_request Request;
    struct smb2_lock_element Element;
    PSMBC_OPEN Open;
    SMBC_CB Cb;
    NTSTATUS Status;

    RtlZeroMemory(&Request, sizeof(Request));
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
    Status = SmbcOpenEnter(Upcall->Handle, &Open);
    if (Status != SMBC_STATUS_SUCCESS)
        return Status;
    memcpy(Request.file_id, Open->FileId, sizeof(Request.file_id));
    RtlZeroMemory(&Cb, sizeof(Cb));
    Status = SmbcConnectionCommand(Open->Session,
                                   smb2_cmd_lock_async(Open->Session->Ctx, &Request, SmbcConnectionCallback, &Cb), &Cb,
                                   SmbcCommandBudget(Upcall), TRUE);
    /* the owner of a lock reads what the file holds now */
    SmbcReadAheadForget(Open->Session, Open->TreeId, Open->Path);
    SmbcOpenLeave(Open);
    SmbcLog("smbc: LOCK handle %I64u count %lu flags %lu -> %08lX\n", Upcall->Handle,
            (ULONG)Request.lock_count, Params->Flags, (ULONG)Status);
    return Status;
}

static NTSTATUS
SmbcEngineFlush(PSMB2_UPCALL_HEADER Upcall)
{
    struct smb2_flush_request Request;
    PSMBC_OPEN Open;
    SMBC_CB Cb;
    NTSTATUS Status;

    Status = SmbcOpenEnter(Upcall->Handle, &Open);
    if (Status != SMBC_STATUS_SUCCESS)
        return Status;
    RtlZeroMemory(&Request, sizeof(Request));
    memcpy(Request.file_id, Open->FileId, sizeof(Request.file_id));
    RtlZeroMemory(&Cb, sizeof(Cb));
    Status = SmbcConnectionCommand(Open->Session,
                                   smb2_cmd_flush_async(Open->Session->Ctx, &Request, SmbcConnectionCallback, &Cb), &Cb,
                                   SmbcCommandBudget(Upcall), FALSE);
    SmbcOpenLeave(Open);
    SmbcLog("smbc: FLUSH handle %I64u -> %08lX\n", Upcall->Handle, (ULONG)Status);
    return Status;
}

/* the server answers a CHANGE_NOTIFY when something changes: the call waits this long, then answers "enumerate
 * again" and takes its question back */
#define SMBC_NOTIFY_WAIT_MS 2000

static NTSTATUS
SmbcEngineNotify(PSMB2_UPCALL_HEADER Upcall, const SMB2_NOTIFY_PARAMS *Params, PUCHAR Buffer, ULONG Capacity,
                 PULONG Returned)
{
    struct smb2_change_notify_request Request;
    PSMBC_OPEN Open;
    SMBC_CB Cb;
    NTSTATUS Status;

    *Returned = 0;
    Status = SmbcOpenEnter(Upcall->Handle, &Open);
    if (Status != SMBC_STATUS_SUCCESS)
        return Status;
    RtlZeroMemory(&Request, sizeof(Request));
    Request.flags = Params->WatchTree ? SMB2_CHANGE_NOTIFY_WATCH_TREE : 0;
    Request.output_buffer_length = Capacity;
    Request.completion_filter = Params->CompletionFilter;
    memcpy(Request.file_id, Open->FileId, sizeof(Request.file_id));
    RtlZeroMemory(&Cb, sizeof(Cb));
    Cb.CopyBuffer = Buffer;
    Cb.CopyBufferCapacity = Capacity;
    Status = SmbcConnectionCommand(Open->Session,
                                   smb2_cmd_change_notify_async(Open->Session->Ctx, &Request, SmbcConnectionCallback, &Cb),
                                   &Cb, SMBC_NOTIFY_WAIT_MS, TRUE);
    SmbcOpenLeave(Open);
    if (Status == SMBC_STATUS_IO_TIMEOUT)
        Status = SMBC_STATUS_NOTIFY_ENUM_DIR;
    else if (Status == SMBC_STATUS_SUCCESS)
        *Returned = Cb.CopyBufferLength;
    return Status;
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
