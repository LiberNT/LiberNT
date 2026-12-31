/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The control channel of the engine: text commands in the payload of the redirector's ECHO request
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * MAP|<local>|<remote>|<user>|<flags>  -> OK|0 or ERR|<win32 error>
 * UNMAP|<name>|<force>                 -> OK|0 or ERR|<win32 error>
 * GET|<name>                           -> a record or ERR|2250
 * LIST|<index>                         -> records, then NEXT|<index>
 *
 * A record is <local>|<remote>|<user>|<flags>|<status>|<opens>|<connections>; <local> is "X:" or empty, <name> is a local
 * or a remote name, a line ends in \r\n. The structures are those of mrxsmb.h, which needs the kernel's NTSTATUS.
 */

#ifndef _MAPPING_CONTROL_H_
#define _MAPPING_CONTROL_H_

#include <windef.h>
#include <winbase.h>
#include <winerror.h>
#include <winioctl.h>
#include <wchar.h>

#define SMBC_CTL_CODE(code, method) \
    CTL_CODE(FILE_DEVICE_NETWORK_REDIRECTOR, 0x800 | (code), method, FILE_ANY_ACCESS)
#define SMBC_CTL_VERSION     SMBC_CTL_CODE(0, METHOD_BUFFERED)   /* IOCTL_SMB2_VERSION */
#define SMBC_CTL_ECHO        SMBC_CTL_CODE(6, METHOD_BUFFERED)   /* IOCTL_SMB2_ECHO */

#define SMBC_CTL_PROTOCOL_VERSION   1                          /* SMB2_RDR_PROTOCOL_VERSION */
#define SMBC_CTL_ENGINE_ATTACHED    0x00000001                 /* SMB2_VERSION_FLAG_ENGINE_ATTACHED */
#define SMBC_CTL_MAX_PAYLOAD        4096                       /* SMB2_RDR_MAX_ECHO_PAYLOAD, bytes */
#define SMBC_CTL_TIMEOUT_MS         10000                      /* a command is answered in-loop: ms */

typedef struct _SMBC_CTL_VERSION_QUERY {
    ULONG Size;
    ULONG Reserved;
} SMBC_CTL_VERSION_QUERY;

typedef struct _SMBC_CTL_VERSION_INFO {
    ULONG Size;
    ULONG Version;
    ULONG State;
    ULONG Flags;
} SMBC_CTL_VERSION_INFO;

typedef struct _SMBC_CTL_ECHO_REQUEST {
    ULONG Size;
    ULONG TimeoutMs;
    ULONG PayloadLength;
    ULONG Reserved;
    /* WCHAR Payload[]; */
} SMBC_CTL_ECHO_REQUEST;

typedef struct _SMBC_CTL_ECHO_REPLY {
    ULONG Size;
    ULONG PayloadLength;
    ULONGLONG Xid;
    /* WCHAR Payload[]; */
} SMBC_CTL_ECHO_REPLY;

#define SMBC_CTL_PAYLOAD_CHARS  (SMBC_CTL_MAX_PAYLOAD / sizeof(WCHAR))

#define SMBC_CTL_DEVICE_NAME      L"\\\\.\\smb2_rdr"
#define SMBC_CTL_CMD_MAP          L"MAP"
#define SMBC_CTL_CMD_UNMAP        L"UNMAP"
#define SMBC_CTL_CMD_GET          L"GET"
#define SMBC_CTL_CMD_LIST         L"LIST"
#define SMBC_CTL_CMD_ACCOUNT      L"ACCOUNT"   /* |server: the account in use there */
#define SMBC_CTL_CMD_TRAFFIC      L"TRAFFIC"   /* |server: the bytes received and sent */
#define SMBC_CTL_CMD_SEARCH       L"SEARCH"    /* the known servers are to be up to date */
#define SMBC_CTL_REPLY_OK         L"OK"
#define SMBC_CTL_REPLY_ERR        L"ERR"
#define SMBC_CTL_REPLY_NEXT       L"NEXT"
#define SMBC_CTL_SEPARATOR        L"|"
#define SMBC_CTL_LINE_END         L"\r\n"

/* splits Text on '|' in place, dropping a trailing "\r\n"; returns the field count */
static inline
ULONG
SmbcCtlSplit(WCHAR *Text, WCHAR **Fields, ULONG MaxFields)
{
    ULONG Count = 0, Index, Length;

    Length = (ULONG)wcslen(Text);
    if (Length >= 2 && Text[Length - 1] == L'\n' && Text[Length - 2] == L'\r')
        Text[Length - 2] = 0;
    else if (Length >= 1 && (Text[Length - 1] == L'\n' || Text[Length - 1] == L'\r'))
        Text[Length - 1] = 0;

    Fields[Count++] = Text;
    for (Index = 0; Text[Index] != 0; Index++)
    {
        if (Text[Index] == L'|')
        {
            Text[Index] = 0;
            if (Count < MaxFields)
                Fields[Count++] = Text + Index + 1;
        }
    }
    return Count;
}

/* a status reply (MAP, UNMAP, a failed GET): the engine writes "OK|0" or "ERR|<win32>"; an
 * older engine may write a bare "OK". TRUE when the text is a status reply, *Error is its code */
static inline
BOOL
SmbcCtlParseStatus(PCWSTR Reply, DWORD *Error)
{
    WCHAR Text[64], *Fields[3];
    ULONG Count, Code = 0, Index;
    BOOL Digits;
    wcsncpy(Text, Reply, sizeof(Text) / sizeof(Text[0]) - 1);
    Text[sizeof(Text) / sizeof(Text[0]) - 1] = 0;
    Count = SmbcCtlSplit(Text, Fields, 3);
    if (Count == 1 && wcscmp(Fields[0], SMBC_CTL_REPLY_OK) == 0)
    {
        *Error = ERROR_SUCCESS;
        return TRUE;
    }
    if (Count != 2)
        return FALSE;
    Digits = Fields[1][0] != 0;
    for (Index = 0; Fields[1][Index] != 0; Index++)
    {
        if (Fields[1][Index] < L'0' || Fields[1][Index] > L'9' ||
            Code > 0xFFFFFFFFu / 10 ||
            (Code == 0xFFFFFFFFu / 10 && (ULONG)(Fields[1][Index] - L'0') > 0xFFFFFFFFu % 10))
        {
            Digits = FALSE;
            break;
        }
        Code = Code * 10 + (ULONG)(Fields[1][Index] - L'0');
    }
    if (!Digits)
        return FALSE;
    if (wcscmp(Fields[0], SMBC_CTL_REPLY_OK) == 0 && Code == 0)
    {
        *Error = ERROR_SUCCESS;
        return TRUE;
    }
    if (wcscmp(Fields[0], SMBC_CTL_REPLY_ERR) == 0)
    {
        *Error = Code;
        return TRUE;
    }
    return FALSE;
}

#endif /* _MAPPING_CONTROL_H_ */
