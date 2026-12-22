/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The shares of a server, and the console modes of the engine: --servers, --shares \\server, --probe
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <stdint.h>
#include <wchar.h>

/* winioctl.h (through windows.h) defines these two as well, with the same values */
#undef FILE_DEVICE_CD_ROM
#undef FILE_DEVICE_DISK

#include <smb2/smb2.h>
#include <smb2/libsmb2.h>
#include <smb2/libsmb2-share-enum.h>

#include "smbc.h"
#include "servers.h"
#include "creds.h"
#include "mapping_client.h"

#define SMBC_SHARES_CONNECT_MS         30000
#define SMBC_SHARES_SHARE       "ipc$"   /* the tree the share enumeration runs on */

/* a wide string as UTF-8 on a stream: the names are ASCII in practice, UTF-8 otherwise */
static VOID
SmbcConsoleWrite(FILE *Stream, const WCHAR *Text)
{
    char Utf8[SMBC_SERVER_COMMENT_MAX * 3 + 1];

    if (Text == NULL)
        return;
    if (WideCharToMultiByte(CP_UTF8, 0, Text, -1, Utf8, sizeof(Utf8), NULL, NULL) > 0)
        fputs(Utf8, Stream);
}

static int
SmbcConsoleServers(VOID)
{
    SMBC_SERVER_ENTRY Entries[64];
    ULONG Total = 0, Written, i;

    Written = SmbcServersSnapshot(Entries, ARRAYSIZE(Entries), &Total);
    for (i = 0; i < Written; i++)
    {
        SmbcConsoleWrite(stdout, Entries[i].Name);
        if (Entries[i].Comment[0] != 0)
        {
            fputc('\t', stdout);
            SmbcConsoleWrite(stdout, Entries[i].Comment);
        }
        fputc('\n', stdout);
    }
    fflush(stdout);
    fprintf(stderr, "smbc: %lu of %lu servers listed\n", Written, Total);
    return 0;
}

/* a connection of its own to the server, with the account that the session has: the library lists the shares with
 * several commands and waits for each of them itself */
static struct smb2_context *
SmbcSharesConnect(PCWSTR Target, const SMBC_CRED_RECORD *Account, BOOL Sign, NTSTATUS *Status)
{
    struct smb2_context *Ctx = smb2_init_context();
    char Host[SMBC_MAX_NAME * 3 + 1];
    SMBC_CB Cb;
    int Result;

    *Status = SMBC_STATUS_INSUFFICIENT_RESOURCES;
    if (Ctx == NULL)
        return NULL;
    RtlZeroMemory(&Cb, sizeof(Cb));
    WideCharToMultiByte(CP_UTF8, 0, Target, -1, Host, sizeof(Host), NULL, NULL);
    smb2_set_sign(Ctx, Sign);
    smb2_set_timeout(Ctx, SMBC_SHARES_CONNECT_MS / 1000);
    smb2_set_user(Ctx, Account->User);
    smb2_set_password(Ctx, Account->User[0] != 0 ? (const char *)Account->Password : NULL);
    smb2_set_domain(Ctx, Account->Domain[0] != 0 ? Account->Domain : NULL);
    smb2_set_workstation(Ctx, "LiberNT");
    Result = smb2_connect_share_async(Ctx, Host, SMBC_SHARES_SHARE, NULL, SmbcConnectionCallback, &Cb);
    if (Result == 0)
        Result = SmbcContextWait(Ctx, &Cb, SMBC_SHARES_CONNECT_MS);
    *Status = SmbcContextStatus(Ctx, &Cb, Result);
    if (*Status == SMBC_STATUS_SUCCESS)
        return Ctx;
    Cb.Done = 0;
    smb2_destroy_context(Ctx);
    return NULL;
}

static NTSTATUS
SmbcSharesList(const LUID *LogonId, PCWSTR Server, struct smb2_context **Ctx, struct smb2_share_enum_reply **Reply)
{
    WCHAR Target[SMBC_MAX_NAME + 1];
    SMBC_CRED_RECORD Account;
    PSMBC_SESSION Session;
    NTSTATUS Status;
    BOOL Sign;

    *Reply = NULL;
    *Ctx = NULL;
    Session = SmbcSessionAcquire(Server, LogonId);
    if (Session == NULL)
        return SMBC_STATUS_INSUFFICIENT_RESOURCES;
    EnterCriticalSection(&Session->Lock);
    Status = SmbcLinkConnect(Session, NULL, SMBC_SHARES_CONNECT_MS);
    Account = Session->Cred;
    Sign = Session->Sign;
    LeaveCriticalSection(&Session->Lock);
    SmbcSessionRelease(Session);
    if (Status == SMBC_STATUS_SUCCESS)
    {
        if (!SmbcServersAddress(Server, Target, ARRAYSIZE(Target)))
            lstrcpynW(Target, Server, ARRAYSIZE(Target));
        *Ctx = SmbcSharesConnect(Target, &Account, Sign, &Status);
    }
    SecureZeroMemory(&Account, sizeof(Account));
    if (*Ctx == NULL)
        return Status;
    *Reply = smb2_share_enum_sync(*Ctx, SMB2_SHARE_INFO_1);
    if (*Reply != NULL)
        return SMBC_STATUS_SUCCESS;
    Status = (NTSTATUS)smb2_get_nterror(*Ctx);
    SmbcLog("smbc: shares of %S: %s\n", Server, smb2_get_error(*Ctx));
    smb2_destroy_context(*Ctx);
    return Status < 0 ? Status : SMBC_STATUS_UNSUCCESSFUL;
}

/* The control channel's SHARES command: the reply is "<Win32 error>\n" and then a line
 * "<share>\t<type>\t<remark>\n" for each share; the error is ERROR_MORE_DATA when they do not all fit. Returns the
 * reply's length with its NUL. */
ULONG
SmbcSharesControl(const LUID *LogonId, const WCHAR *Server, WCHAR *Reply, ULONG ReplyChars)
{
    WCHAR Name[SMBC_MAX_NAME + 1], Line[2 * SMBC_MAX_NAME + 32], Share[SMBC_MAX_NAME + 1], Remark[SMBC_MAX_NAME + 1];
    struct smb2_share_enum_reply *List;
    struct smb2_context *Ctx;
    ULONG Used, Start = 6;
    DWORD Error;
    size_t Length;
    UINT32 i;

    while (Server[0] == L'\\' || Server[0] == L'/')
        Server++;
    lstrcpynW(Name, Server, ARRAYSIZE(Name));
    for (Length = wcslen(Name); Length > 0 && (Name[Length - 1] == L'\\' || Name[Length - 1] == L'/'); Length--)
        Name[Length - 1] = 0;
    Used = Start;
    Reply[Used] = 0;
    Error = Length == 0 ? ERROR_BAD_NETPATH : RtlNtStatusToDosError(SmbcSharesList(LogonId, Name, &Ctx, &List));
    if (Error == ERROR_SUCCESS)
    {
        for (i = 0; i < List->entries_read; i++)
        {
            const struct smb2_share_info_1 *Info = &List->share_info.info_1[i];
            ULONG Type = Info->type & ~(SMB2_SHARE_TYPE_TEMPORARY | SMB2_SHARE_TYPE_HIDDEN);

            Share[0] = Remark[0] = 0;
            MultiByteToWideChar(CP_UTF8, 0, Info->netname != NULL ? Info->netname : "", -1, Share, ARRAYSIZE(Share));
            MultiByteToWideChar(CP_UTF8, 0, Info->remark != NULL ? Info->remark : "", -1, Remark, ARRAYSIZE(Remark));
            _snwprintf(Line, ARRAYSIZE(Line), L"%ls\t%ls\t%ls\n", Share,
                       Type == SMB2_SHARE_TYPE_DISKTREE ? L"Disk" : Type == SMB2_SHARE_TYPE_PRINTQ ? L"Print" :
                       Type == SMB2_SHARE_TYPE_DEVICE ? L"Comm" : Type == SMB2_SHARE_TYPE_IPC ? L"IPC" : L"Unknown",
                       Remark);
            Line[ARRAYSIZE(Line) - 1] = 0;
            Length = wcslen(Line);
            if (Used + Length >= ReplyChars)
            {
                Error = ERROR_MORE_DATA;
                break;
            }
            wcscpy(Reply + Used, Line);
            Used += (ULONG)Length;
        }
        smb2_destroy_context(Ctx);
    }
    _snwprintf(Line, ARRAYSIZE(Line), L"%lu\n", Error);
    Length = wcslen(Line);
    if (Length > Start)
        return 0;
    CopyMemory(Reply, Line, Length * sizeof(WCHAR));
    MoveMemory(Reply + Length, Reply + Start, (Used - Start + 1) * sizeof(WCHAR));
    return (ULONG)Length + Used - Start + 1;
}

/* `smbc --shares \\server`: the engine's list on stdout, the reason of a failure on stderr */
static int
SmbcConsoleShares(const WCHAR *Server)
{
    WCHAR Request[SMBC_MAX_NAME + 16], Reply[SMBC_CTL_PAYLOAD_CHARS], Message[256], *Lines = Reply;
    DWORD Error;
    ULONG Chars;

    _snwprintf(Request, ARRAYSIZE(Request), L"SHARES|%ls", Server);
    Request[ARRAYSIZE(Request) - 1] = 0;
    Error = SmbcCtlExecuteWait(Request, Reply, ARRAYSIZE(Reply), &Chars, 2 * SMBC_SHARES_CONNECT_MS);
    if (Error == NO_ERROR)
    {
        Error = wcstoul(Reply, &Lines, 10);
        if (*Lines == L'\n')
            Lines++;
    }
    if (Error != NO_ERROR && Error != ERROR_MORE_DATA)
    {
        Message[0] = 0;
        FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, Error, 0, Message,
                       ARRAYSIZE(Message), NULL);
        fprintf(stderr, "System error %lu has occurred.\n\n", Error);
        SmbcConsoleWrite(stderr, Message);
        return 1;
    }
    while (*Lines != 0)
    {
        WCHAR *End = wcschr(Lines, L'\n');

        if (End == NULL)
            break;
        *End = 0;
        SmbcConsoleWrite(stdout, Lines);
        fputc('\n', stdout);
        Lines = End + 1;
    }
    fflush(stdout);
    return 0;
}

/* "\\\\server" or "//server/" into the server's name; FALSE when it is not a UNC server */
static BOOL
SmbcConsoleServerArg(const char *Arg, PWSTR Server, ULONG Chars)
{
    size_t Length, i;

    if ((Arg[0] != '\\' && Arg[0] != '/') || Arg[1] != Arg[0])
        return FALSE;
    Arg += 2;
    Length = strlen(Arg);
    if (Length > 0 && (Arg[Length - 1] == '\\' || Arg[Length - 1] == '/'))
        Length--;
    if (Length == 0 || Length >= Chars || Length > SMBC_MAX_NAME)
        return FALSE;
    for (i = 0; i < Length; i++)
        if (Arg[i] == '\\' || Arg[i] == '/')
            return FALSE;
    MultiByteToWideChar(CP_ACP, 0, Arg, (int)Length, Server, Chars);
    Server[Length] = 0;
    return TRUE;
}

BOOL
SmbcServersConsole(int argc, char **argv, int *Result)
{
    WSADATA Data;
    WCHAR Server[SMBC_MAX_NAME + 1];

    *Result = 0;
    if (argc < 2)
        return FALSE;
    if (strcmp(argv[1], "--servers") == 0)
    {
        if (argc != 2)
            goto usage;
        *Result = SmbcConsoleServers();
        return TRUE;
    }
    if (strcmp(argv[1], "--probe") == 0)
    {
        if (argc != 2)
            goto usage;
        WSAStartup(MAKEWORD(2, 2), &Data);
        fprintf(stderr, "smbc: %lu devices answered the probe\n", SmbcDiscoveryProbe());
        *Result = SmbcConsoleServers();
        WSACleanup();
        return TRUE;
    }
    if (strcmp(argv[1], "--shares") == 0)
    {
        if (argc != 3 || !SmbcConsoleServerArg(argv[2], Server, ARRAYSIZE(Server)))
            goto usage;
        *Result = SmbcConsoleShares(Server);
        return TRUE;
    }
    return FALSE;

usage:
    fputs("usage: smbc --servers | --probe | --shares \\\\server\n", stderr);
    *Result = 2;
    return TRUE;
}
