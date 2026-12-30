/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Control requests for a file of the server, and the links the server meets on the way to one
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include "engine_core.h"
#include "cache.h"

#define SMBC_FILE_SYSTEM_KEY L"SYSTEM\\CurrentControlSet\\Control\\FileSystem"
#define SMBC_SYMLINK_ERROR_TAG 0x4C4D5953
#ifndef SYMLINK_FLAG_RELATIVE
#define SYMLINK_FLAG_RELATIVE 1
#endif
/* MS-SMB2 2.2.2.2.1: the length and the tag, then a reparse data buffer whose Reserved is the unparsed length */
#define SMBC_SYMLINK_ERROR_HEAD 8
#define SMBC_REPARSE_HEAD 8
/* the offsets and lengths of the two names, and the flags */
#define SMBC_REPARSE_NAMES 12

/* a link that a server holds and that leads out of its share is followed only when the administrator says so */
static BOOL
SmbcLinkAllowed(BOOL Remote)
{
    PCWSTR Name = Remote ? L"SymlinkRemoteToRemoteEvaluation" : L"SymlinkRemoteToLocalEvaluation";
    DWORD Type, Data, Size = sizeof(Data);
    BOOL Allowed;
    HKEY Key;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, SMBC_FILE_SYSTEM_KEY, 0, KEY_QUERY_VALUE, &Key) != ERROR_SUCCESS)
        return FALSE;
    Allowed = RegQueryValueExW(Key, Name, NULL, &Type, (LPBYTE)&Data, &Size) == ERROR_SUCCESS && Type == REG_DWORD &&
              Size == sizeof(Data) && Data != 0;
    RegCloseKey(Key);
    return Allowed;
}

/* the reparse data of the link that stopped a CREATE; *Length is what it needs, also when it does not fit */
NTSTATUS
SmbcLinkData(const struct smb2_error_reply *Error, PUCHAR Buffer, ULONG Capacity, PULONG Length)
{
    static const WCHAR Prefix[] = { '\\', '?', '?', '\\', 'U', 'N', 'C', '\\' };
    const UCHAR *Data = Error->error_data;
    ULONG Bytes = Error->byte_count, Tag, Flags, Needed, i;
    USHORT NameOffset, NameLength, Reparse, Unparsed;
    WCHAR Char;
    BOOL Remote = TRUE;

    *Length = 0;
    if (Data == NULL)
        return SMBC_STATUS_INVALID_NETWORK_RESPONSE;
    if (Error->error_context_count != 0)
    {
        if (Bytes < 8)
            return SMBC_STATUS_INVALID_NETWORK_RESPONSE;
        Data += 8;
        Bytes -= 8;
    }
    if (Bytes < SMBC_SYMLINK_ERROR_HEAD + SMBC_REPARSE_HEAD + SMBC_REPARSE_NAMES)
        return SMBC_STATUS_INVALID_NETWORK_RESPONSE;
    memcpy(&Tag, Data + 4, sizeof(Tag));
    if (Tag != SMBC_SYMLINK_ERROR_TAG)
        return SMBC_STATUS_INVALID_NETWORK_RESPONSE;
    Data += SMBC_SYMLINK_ERROR_HEAD;
    Bytes -= SMBC_SYMLINK_ERROR_HEAD;
    memcpy(&Tag, Data, sizeof(Tag));
    memcpy(&Reparse, Data + 4, sizeof(Reparse));
    memcpy(&Unparsed, Data + 6, sizeof(Unparsed));
    memcpy(&NameOffset, Data + 8, sizeof(NameOffset));
    memcpy(&NameLength, Data + 10, sizeof(NameLength));
    memcpy(&Flags, Data + 16, sizeof(Flags));
    Needed = SMBC_REPARSE_HEAD + Reparse;
    if (Tag != IO_REPARSE_TAG_SYMLINK || Needed > Bytes || Reparse < SMBC_REPARSE_NAMES || NameLength == 0 ||
        ((NameOffset | NameLength | Unparsed) & 1) != 0 ||
        (ULONG)NameOffset + NameLength > (ULONG)Reparse - SMBC_REPARSE_NAMES)
        return SMBC_STATUS_INVALID_NETWORK_RESPONSE;

    if (!(Flags & SYMLINK_FLAG_RELATIVE))
    {
        Remote = NameLength >= sizeof(Prefix);
        for (i = 0; Remote && i < ARRAYSIZE(Prefix); i++)
        {
            memcpy(&Char, Data + SMBC_REPARSE_HEAD + SMBC_REPARSE_NAMES + NameOffset + i * sizeof(WCHAR), sizeof(Char));
            Remote = (Char >= 'a' && Char <= 'z' ? Char - 'a' + 'A' : Char) == Prefix[i];
        }
    }
    /* Windows counts a relative link on a share as one from remote to remote, and tells the two refusals of that apart */
    if (!SmbcLinkAllowed(Remote))
        return Remote && SmbcLinkAllowed(FALSE) ? SMBC_STATUS_NETWORK_ACCESS_DENIED : SMBC_STATUS_SYMLINK_CLASS_DISABLED;
    *Length = Needed;
    if (Needed <= Capacity)
        memcpy(Buffer, Data, Needed);
    return SMBC_STATUS_STOPPED_ON_SYMLINK;
}

/* a reply that did not fit whole carries what did */
void
SmbcControlCallback(struct smb2_context *Ctx, int Status, void *CommandData, void *PrivateData)
{
    const struct smb2_ioctl_reply *Reply = CommandData;
    SMBC_CONTROL_CB *Cb = PrivateData;

    UNREFERENCED_PARAMETER(Ctx);
    if ((Status == SMBC_STATUS_SUCCESS || Status == (int)SMBC_STATUS_BUFFER_OVERFLOW) && Reply != NULL &&
        Reply->output != NULL)
    {
        Cb->Length = min(Reply->output_count, Cb->Capacity);
        memcpy(Cb->Buffer, Reply->output, Cb->Length);
    }
    SmbcConnectionComplete(&Cb->Core, Status);
}

typedef struct _SMBC_PIPE_CONTROL {
    SMBC_CONTROL_CB Cb;           /* first: the connection frees the block with it */
    UCHAR Data[ANYSIZE_ARRAY];    /* what goes to the server, then what comes from it */
} SMBC_PIPE_CONTROL, *PSMBC_PIPE_CONTROL;

/* a pipe answers when its other end does, which may be never */
static NTSTATUS
SmbcPipeControl(PSMBC_OPEN Open, struct smb2_ioctl_request *Request, PUCHAR Buffer, PULONG Returned)
{
    ULONG Capacity = Request->max_output_response;
    PSMBC_PIPE_CONTROL Control;
    NTSTATUS Status;

    Control = calloc(1, FIELD_OFFSET(SMBC_PIPE_CONTROL, Data) + (SIZE_T)Request->input_count + Capacity);
    if (Control == NULL)
        return SMBC_STATUS_INSUFFICIENT_RESOURCES;
    memcpy(Control->Data, Request->input, Request->input_count);
    Request->input = Control->Data;
    Control->Cb.Core.Owned = TRUE;
    Control->Cb.Buffer = Control->Data + Request->input_count;
    Control->Cb.Capacity = Capacity;
    Status = SmbcConnectionCommand(Open->Session,
                                   smb2_cmd_ioctl_raw_async(Open->Session->Ctx, Request, SmbcControlCallback, &Control->Cb),
                                   &Control->Cb.Core, INFINITE, TRUE);
    if (Control->Cb.Core.Left)
        return Status;
    if (Status == SMBC_STATUS_SUCCESS || Status == (NTSTATUS)SMBC_STATUS_BUFFER_OVERFLOW)
    {
        *Returned = Control->Cb.Length;
        memcpy(Buffer, Control->Cb.Buffer, Control->Cb.Length);
    }
    free(Control);
    return Status;
}

NTSTATUS
SmbcEngineControl(PSMB2_UPCALL_HEADER Upcall, const SMB2_FSCTL_PARAMS *Params, PUCHAR Buffer, ULONG Capacity,
                  PULONG Returned)
{
    struct smb2_ioctl_request Request;
    SMBC_CONTROL_CB Cb;
    PSMBC_OPEN Open;
    NTSTATUS Status;

    *Returned = 0;
    if (Params->OutputLength > Capacity)
        return SMBC_STATUS_INVALID_PARAMETER;
    Status = SmbcOpenEnter(Upcall, &Open);
    if (Status != SMBC_STATUS_SUCCESS)
        return Status;
    RtlZeroMemory(&Request, sizeof(Request));
    Request.ctl_code = Params->ControlCode;
    memcpy(Request.file_id, Open->FileId, sizeof(Request.file_id));
    Request.input = (PUCHAR)Upcall + Upcall->Data.Offset;
    Request.input_count = Upcall->Data.Length;
    Request.max_output_response = Params->OutputLength;
    Request.flags = SMB2_0_IOCTL_IS_FSCTL;
    if (Open->Pipe)
    {
        Status = SmbcPipeControl(Open, &Request, Buffer, Returned);
        SmbcOpenLeave(Open);
        return Status;
    }
    RtlZeroMemory(&Cb, sizeof(Cb));
    Cb.Buffer = Buffer;
    Cb.Capacity = Params->OutputLength;
    /* the request may use the file's data */
    if (Open->Locks != NULL)
        Status = SmbcLocksSend(Open, SmbcCommandBudget(Upcall));
    if (Status != SMBC_STATUS_SUCCESS)
    {
        SmbcOpenLeave(Open);
        return Status;
    }
    Status = SmbcConnectionCommand(Open->Session,
                                   smb2_cmd_ioctl_raw_async(Open->Session->Ctx, &Request, SmbcControlCallback, &Cb),
                                   &Cb.Core, SmbcCommandBudget(Upcall), TRUE);
    /* only the server knows what the request did to the file */
    SmbcReadAheadForget(Open->Session, Open->Share, Open->Path);
    Open->Changed = TRUE;
    SmbcOpenLeave(Open);
    if (Status == SMBC_STATUS_SUCCESS || Status == (NTSTATUS)SMBC_STATUS_BUFFER_OVERFLOW)
        *Returned = Cb.Length;
    return Status;
}
