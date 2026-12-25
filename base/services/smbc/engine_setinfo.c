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
 * whose Basic encoder decodes instead. A rename's buffer is
 * built here from the share-relative UTF-16 name in the record's Path, in the wire layout of
 * FILE_RENAME_INFORMATION ([MS-SMB2] 2.2.34.1; the NT structure is packed differently). LOCK
 * is one element, or the UNLOCK_MULTIPLE list as it came (the wire element is the library's).
 * FLUSH and CHANGE_NOTIFY need no input buffer. The library's NT status is the completion's
 * status unchanged.
 */
#include <assert.h>
#include "engine_core.h"
#include "cache.h"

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
#define SMBC_FILE_LINK_INFORMATION        11
#define SMBC_FILE_DISPOSITION_INFORMATION 13
#define SMBC_FILE_ALLOCATION_INFORMATION  19
#define SMBC_FILE_END_OF_FILE_INFORMATION 20

/* the caller holds the open. The new name is relative to the share, unless the flag says that it is relative to the folder
 * the file is in: only this side knows that one after an earlier rename. NewPath is relative to the share afterwards. */
static NTSTATUS
SmbcRenameBuffer(PSMBC_OPEN Open, PSMB2_UPCALL_HEADER Upcall, ULONG Flags, PSTR *NewPath, PUCHAR *Buffer, PULONG Length)
{
    PCSTR Last = (Flags & SMB2_SET_INFO_FLAG_SAME_FOLDER) ? strrchr(Open->Path, '\\') : NULL;
    size_t Folder = Last != NULL ? Last - Open->Path + 1 : 0;
    ULONG NameBytes, FolderBytes = 0;
    PWSTR Name;
    PSTR Path;

    /* no text has more characters than bytes in UTF-8 */
    *Buffer = calloc(1, SMBC_RENAME_FIXED + (Folder + 1) * sizeof(WCHAR) + Upcall->Path.Length);
    if (*Buffer == NULL)
        return SMBC_STATUS_INSUFFICIENT_RESOURCES;
    Name = (PWSTR)(*Buffer + SMBC_RENAME_FIXED);
    if (Folder != 0)
    {
        int Chars;

        Path = malloc(Folder + strlen(*NewPath) + 1);
        if (Path == NULL)
            return SMBC_STATUS_INSUFFICIENT_RESOURCES;
        memcpy(Path, Open->Path, Folder);
        Path[Folder] = 0;
        Chars = MultiByteToWideChar(CP_UTF8, 0, Path, -1, Name, (int)Folder + 1);
        assert(Chars > 1);
        FolderBytes = (Chars - 1) * sizeof(WCHAR);
        strcpy(Path + Folder, *NewPath);
        free(*NewPath);
        *NewPath = Path;
    }
    memcpy((PUCHAR)Name + FolderBytes, (PUCHAR)Upcall + Upcall->Path.Offset, Upcall->Path.Length);
    NameBytes = FolderBytes + Upcall->Path.Length;
    (*Buffer)[0] = (Flags & SMB2_SET_INFO_FLAG_REPLACE_IF_EXISTS) ? 1 : 0;
    memcpy(*Buffer + 16, &NameBytes, sizeof(NameBytes));
    *Length = SMBC_RENAME_FIXED + NameBytes;
    return SMBC_STATUS_SUCCESS;
}

static NTSTATUS
SmbcEngineSetInfo(PSMB2_UPCALL_HEADER Upcall, const SMB2_SET_INFO_PARAMS *Params)
{
    struct smb2_set_info_request Request;
    struct smb2_pdu *Pdu;
    PSMBC_OPEN Open;
    SMBC_CB Cb;
    PUCHAR Input, RenameBuffer = NULL;
    PSTR NewPath = NULL;
    ULONG InputLength, Expected;
    BOOL Rename = FALSE;
    ULONGLONG Until;
    NTSTATUS Status;

    Input = (PUCHAR)Upcall + Upcall->Data.Offset;
    InputLength = Upcall->Data.Length;

    if (Params->InfoType == SMB2_INFO_SECURITY)
    {
        if (InputLength < sizeof(SECURITY_DESCRIPTOR_RELATIVE) || Params->FileInformationClass != 0)
            return SMBC_STATUS_INVALID_PARAMETER;
    }
    else if (Params->FileInformationClass == SMBC_FILE_RENAME_INFORMATION ||
             Params->FileInformationClass == SMBC_FILE_LINK_INFORMATION)
    {
        /* the name relative to the share, or to the file's folder, as the driver reduced it */
        Rename = TRUE;
        Status = SmbcRecordUtf8(Upcall, &Upcall->Path, &NewPath);
        if (Status != SMBC_STATUS_SUCCESS)
            return Status;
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

    Status = SmbcOpenEnter(Upcall, &Open);
    if (Status != SMBC_STATUS_SUCCESS)
        goto out;
    if (Rename)
    {
        Status = SmbcRenameBuffer(Open, Upcall, Params->Flags, &NewPath, &RenameBuffer, &InputLength);
        if (Status != SMBC_STATUS_SUCCESS)
        {
            SmbcOpenLeave(Open);
            goto out;
        }
        Input = RenameBuffer;
        /* the new name may be the one of a file that is kept open here */
        Until = GetTickCount64() + SmbcCommandBudget(Upcall);
        do
            SmbcHeldCloseAll(Open->Session);
        while (Open->Session->Closing != NULL && SmbcHeldWait(Open->Session, Until));
        Status = Open->Session->Closing != NULL ? SMBC_STATUS_IO_TIMEOUT : SmbcConnectionSelect(Open);
        if (Status != SMBC_STATUS_SUCCESS)
        {
            SmbcOpenLeave(Open);
            goto out;
        }
    }
    RtlZeroMemory(&Request, sizeof(Request));
    Request.info_type = Params->InfoType == SMB2_INFO_SECURITY ? SMB2_0_INFO_SECURITY : SMB2_0_INFO_FILE;
    Request.file_info_class = (uint8_t)Params->FileInformationClass;
    Request.buffer_length = InputLength;
    Request.buffer_offset = SMBC_SET_INFO_BUFFER_OFFSET;
    /* AdditionalInformation is ReplaceIfExists for a rename, the parts of a descriptor, and reserved for the rest */
    Request.additional_information = Params->InfoType == SMB2_INFO_SECURITY ? Params->SecurityInformation :
                                     (Params->Flags & SMB2_SET_INFO_FLAG_REPLACE_IF_EXISTS) ? 1 : 0;
    memcpy(Request.file_id, Open->FileId, 16);
    Request.input_data = Input;
    RtlZeroMemory(&Cb, sizeof(Cb));

    /* the raw buffer goes out as it is: the mode is the context's, and only this command is encoded in it */
    smb2_set_passthrough(Open->Session->Ctx, 1);
    Pdu = smb2_cmd_set_info_async(Open->Session->Ctx, &Request, SmbcConnectionCallback, &Cb);
    smb2_set_passthrough(Open->Session->Ctx, 0);
    Status = SmbcConnectionCommand(Open->Session, Pdu, &Cb, SmbcCommandBudget(Upcall), FALSE);
    SmbcReadAheadForget(Open->Session, Open->Share, Open->Path);
    if (RenameBuffer != NULL)
        SmbcNamesForget(Open->Session);
    if (Status == SMBC_STATUS_SUCCESS)
    {
        Open->Changed = TRUE;
        if (Params->FileInformationClass == SMBC_FILE_RENAME_INFORMATION)
        {
            NewPath = SmbcOpenRename(Open, NewPath);
        }
    }
    SmbcOpenLeave(Open);

out:
    free(RenameBuffer);
    free(NewPath);
    return Status;
}

static NTSTATUS
SmbcEngineLock(PSMB2_UPCALL_HEADER Upcall, const SMB2_LOCK_PARAMS *Params)
{
    struct smb2_lock_request Request;
    struct smb2_lock_element Element;
    PSMBC_LOCK Spare;
    PSMBC_OPEN Open;
    SMBC_CB Cb;
    NTSTATUS Status;
    BOOL Locks, Waits;

    C_ASSERT(sizeof(SMB2_LOCK_ELEMENT) == sizeof(struct smb2_lock_element));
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
    Spare = Params->Count == 0 && !(Element.flags & SMB2_LOCK_FLAG_UNLOCK) ? calloc(1, sizeof(*Spare)) : NULL;
    if (Spare == NULL && Params->Count == 0 && !(Element.flags & SMB2_LOCK_FLAG_UNLOCK))
        return SMBC_STATUS_INSUFFICIENT_RESOURCES;
    /* the range is free when whoever has it is done */
    Locks = Spare != NULL;
    Waits = Locks && !(Element.flags & SMB2_LOCK_FLAG_FAIL_IMMEDIATELY);
    Status = SmbcOpenEnter(Upcall, &Open);
    if (Status != SMBC_STATUS_SUCCESS)
    {
        SmbcOpenLocksFree(Spare);
        return Status;
    }
    if (!SmbcOpenLocksHere(Open, (const SMB2_LOCK_ELEMENT *)Request.locks, Request.lock_count, &Spare))
    {
        Status = SmbcLocksSend(Open, SmbcCommandBudget(Upcall));
        if (Status == SMBC_STATUS_SUCCESS)
        {
            memcpy(Request.file_id, Open->FileId, sizeof(Request.file_id));
            RtlZeroMemory(&Cb, sizeof(Cb));
            Cb.Announce = Waits;
            Open->Locking++;
            Status = SmbcConnectionCommand(Open->Session,
                                           smb2_cmd_lock_async(Open->Session->Ctx, &Request, SmbcConnectionCallback, &Cb),
                                           &Cb, Waits ? INFINITE : SmbcCommandBudget(Upcall), Locks);
            Open->Locking--;
        }
        if (Status == SMBC_STATUS_SUCCESS)
            SmbcOpenLocksDone(Open, (const SMB2_LOCK_ELEMENT *)Request.locks, Request.lock_count, &Spare);
    }
    SmbcOpenLocksFree(Spare);
    Open->Locked = TRUE;
    /* the owner of a lock reads what the file holds now */
    SmbcReadAheadForget(Open->Session, Open->Share, Open->Path);
    SmbcOpenLeave(Open);
    return Status;
}

/* a lock that came when its caller had given up goes back */
VOID
SmbcEngineTooLate(PSMB2_UPCALL_HEADER Upcall, PSMB2_UPCALL_PARAMS Params)
{
    SMB2_LOCK_PARAMS Back;

    if (Upcall->Opcode != SMB2_OP_LOCK)
        return;
    Back = *(const SMB2_LOCK_PARAMS *)Params;
    if (Back.Count != 0 || (Back.Flags & SMB2_LOCK_FLAG_UNLOCK))
        return;
    Back.Flags = SMB2_LOCK_FLAG_UNLOCK;
    SmbcEngineLock(Upcall, &Back);
}

static NTSTATUS
SmbcEngineFlush(PSMB2_UPCALL_HEADER Upcall)
{
    struct smb2_flush_request Request;
    PSMBC_OPEN Open;
    SMBC_CB Cb;
    NTSTATUS Status;

    Status = SmbcOpenEnter(Upcall, &Open);
    if (Status != SMBC_STATUS_SUCCESS)
        return Status;
    RtlZeroMemory(&Request, sizeof(Request));
    memcpy(Request.file_id, Open->FileId, sizeof(Request.file_id));
    RtlZeroMemory(&Cb, sizeof(Cb));
    Status = SmbcConnectionCommand(Open->Session,
                                   smb2_cmd_flush_async(Open->Session->Ctx, &Request, SmbcConnectionCallback, &Cb), &Cb,
                                   SmbcCommandBudget(Upcall), FALSE);
    SmbcOpenLeave(Open);
    return Status;
}

/* the server answers a CHANGE_NOTIFY when something changes, or when its folder is closed */
static NTSTATUS
SmbcEngineNotify(PSMB2_UPCALL_HEADER Upcall, const SMB2_NOTIFY_PARAMS *Params, PUCHAR Buffer, ULONG Capacity,
                 PULONG Returned)
{
    struct smb2_change_notify_request Request;
    PSMBC_OPEN Open;
    SMBC_CB Cb;
    NTSTATUS Status;

    *Returned = 0;
    Status = SmbcOpenEnter(Upcall, &Open);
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
    Cb.Announce = TRUE;
    Status = SmbcConnectionCommand(Open->Session,
                                   smb2_cmd_change_notify_async(Open->Session->Ctx, &Request, SmbcConnectionCallback, &Cb),
                                   &Cb, INFINITE, TRUE);
    /* who is told of a change looks at it next */
    if (Status == SMBC_STATUS_SUCCESS || Status == SMBC_STATUS_NOTIFY_ENUM_DIR)
        SmbcNamesForget(Open->Session);
    SmbcOpenLeave(Open);
    if (Status == SMBC_STATUS_SUCCESS)
        *Returned = Cb.CopyBufferLength;
    return Status;
}

/* service.c's switch hands every opcode of the write path here */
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
    case SMB2_OP_FSCTL:
    {
        const SMB2_FSCTL_PARAMS *Control = (const SMB2_FSCTL_PARAMS *)Params;

        Status = SmbcEngineControl(Upcall, Control, Buffer, Capacity, DataLength);
        *Information = *DataLength;
        _snprintf(Text, TextSize - 1, "control handle %I64u code 0x%lx", Upcall->Handle, Control->ControlCode);
        break;
    }
    default:
        break;
    }
    Text[TextSize - 1] = 0;
    return Status;
}
