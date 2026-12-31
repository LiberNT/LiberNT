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
#include "shares_page.h"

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
SmbcSharesConnect(PCSTR Host, const SMBC_CRED_RECORD *Account, BOOL Sign, NTSTATUS *Status)
{
    struct smb2_context *Ctx = smb2_init_context();
    SMBC_CB Cb;
    int Result;

    *Status = SMBC_STATUS_INSUFFICIENT_RESOURCES;
    if (Ctx == NULL)
        return NULL;
    RtlZeroMemory(&Cb, sizeof(Cb));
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
    char Host[SMBC_MAX_NAME * 3 + 1];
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
        if (SmbcResolveServer(Server, Host, sizeof(Host)))
            *Ctx = SmbcSharesConnect(Host, &Account, Sign, &Status);
        else
            Status = SMBC_STATUS_BAD_NETWORK_PATH;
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

/* The control channel's SHARES command: a page of the server's shares from the share Start on */
ULONG
SmbcSharesControl(const LUID *LogonId, const WCHAR *Server, ULONG Start, WCHAR *Reply, ULONG ReplyChars)
{
    WCHAR Name[SMBC_MAX_NAME + 1];
    struct smb2_share_enum_reply *List = NULL;
    struct smb2_context *Ctx = NULL;
    DWORD Error = ERROR_BAD_NETPATH;
    size_t Length;
    ULONG Used;

    while (Server[0] == L'\\' || Server[0] == L'/')
        Server++;
    lstrcpynW(Name, Server, ARRAYSIZE(Name));
    for (Length = wcslen(Name); Length > 0 && (Name[Length - 1] == L'\\' || Name[Length - 1] == L'/'); Length--)
        Name[Length - 1] = 0;
    if (Length != 0)
        Error = RtlNtStatusToDosError(SmbcSharesList(LogonId, Name, &Ctx, &List));
    Used = SmbcSharesPage(Error == ERROR_SUCCESS ? List->share_info.info_1 : NULL,
                          Error == ERROR_SUCCESS ? List->entries_read : 0, Start, Error, Reply, ReplyChars);
    if (Error == ERROR_SUCCESS)
        smb2_destroy_context(Ctx);
    return Used;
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
    SMBC_DISCOVERY_REPORT Report;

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
        SmbcLogToConsole();
        SmbcDiscoveryProbe(&Report);
        fprintf(stderr, "smbc: %lu questions sent, %lu could not be sent\n", Report.Questions, Report.Unsent);
        fprintf(stderr, "smbc: %lu answers taken, %lu refused\n", Report.Answers, Report.Refused);
        fprintf(stderr, "smbc: %lu devices found, %lu more answered without giving a name\n", Report.Devices, Report.Nameless);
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
