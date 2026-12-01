/*
 * PROJECT:     LiberNT SMB client engine
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     The console modes of the engine: --servers, --shares \\server, --probe
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * `smbc --servers` lists the known-servers cache (the snapshot WNetEnumResource lists), one
 * "name<TAB>comment" per line, the most recently seen first; `smbc --shares \\server` lists a
 * server's shares as SRVSVC reports them through the library (smb2_share_enum_sync), one
 * "share<TAB>type<TAB>remark" per line; `smbc --probe` runs one WS-Discovery cycle and lists
 * the cache after it. `net view` reads the first and the third, `net view \\server` the second.
 * The account is the guest account: the console connects on its own, without the engine's store.
 */
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <stdint.h>

/* winioctl.h (through windows.h) defines these two as well, with the same values */
#undef FILE_DEVICE_CD_ROM
#undef FILE_DEVICE_DISK

#include <smb2/smb2.h>
#include <smb2/libsmb2.h>
#include <smb2/libsmb2-share-enum.h>

#include "smbc.h"
#include "servers.h"

#define SMBC_SHARES_CONNECT_MS  15000
#define SMBC_CONSOLE_PROMPT_MS   30000   /* no driver budget here: the connect budget of a session */
#define SMBC_SHARES_SHARE       "ipc$"   /* the tree the share enumeration runs on */

typedef struct _SMBC_SHARES_CB
{
    int Done;
    int Status;
} SMBC_SHARES_CB, *PSMBC_SHARES_CB;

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

static void
SmbcSharesCallback(struct smb2_context *Ctx, int Status, void *CommandData, void *PrivateData)
{
    PSMBC_SHARES_CB Cb = (PSMBC_SHARES_CB)PrivateData;

    UNREFERENCED_PARAMETER(Ctx);
    UNREFERENCED_PARAMETER(CommandData);
    Cb->Status = Status;
    Cb->Done = 1;
}

/* the engine's own wait loop (smb-tools' smb_wait_for_connection), bounded by a deadline */
static int
SmbcSharesWait(struct smb2_context *Ctx, PSMBC_SHARES_CB Cb, DWORD TimeoutMs)
{
    ULONGLONG Deadline = GetTickCount64() + TimeoutMs;

    while (!Cb->Done)
    {
        WSAPOLLFD PollFds[8];
        const t_socket *Sockets;
        size_t Count = 0, i;
        int Fallback = -1, Wait, Ready;
        ULONGLONG Now = GetTickCount64();

        if (Now >= Deadline)
            return -ETIMEDOUT;
        Sockets = smb2_get_fds(Ctx, &Count, &Fallback);
        if (Count == 0 || Count > ARRAYSIZE(PollFds))
            return -EIO;
        for (i = 0; i < Count; i++)
        {
            PollFds[i].fd = Sockets[i];
            PollFds[i].events = (short)smb2_which_events(Ctx);
            PollFds[i].revents = 0;
        }
        Wait = (int)(Deadline - Now);
        if (Wait > 1000)
            Wait = 1000;
        if (Fallback >= 0 && Fallback < Wait)
            Wait = Fallback;
        Ready = WSAPoll(PollFds, (ULONG)Count, Wait);
        if (Ready == SOCKET_ERROR)
            return -WSAGetLastError();
        if (Ready == 0)
        {
            if (smb2_service_fd(Ctx, Fallback >= 0 ? INVALID_SOCKET : PollFds[0].fd, 0) < 0 && !Cb->Done)
                return -EIO;
        }
        else
        {
            for (i = 0; i < Count; i++)
            {
                if (PollFds[i].revents == 0)
                    continue;
                if (smb2_service_fd(Ctx, PollFds[i].fd, PollFds[i].revents) < 0 && !Cb->Done)
                    return -EIO;
                break;
            }
        }
    }
    return Cb->Status;
}

/* the context set up as the engine sets up a session, connected to the server's IPC$ tree */
static struct smb2_context *
SmbcSharesConnect(const WCHAR *Server, const SMBC_SETTINGS *Settings, char *Error, size_t ErrorSize)
{
    struct smb2_context *Ctx = smb2_init_context();
    SMBC_SHARES_CB Cb;
    char Host[SMBC_MAX_NAME * 3 + 1];
    int Status = -ENOMEM;

    memset(&Cb, 0, sizeof(Cb));
    if (Ctx == NULL)
    {
        snprintf(Error, ErrorSize, "out of memory");
        return NULL;
    }
    WideCharToMultiByte(CP_UTF8, 0, Server, -1, Host, sizeof(Host), NULL, NULL);
    smb2_set_sign(Ctx, Settings->Sign);
    smb2_set_timeout(Ctx, (int)Settings->TimeoutS);
    smb2_set_user(Ctx, Settings->User[0] != 0 ? Settings->User : "Guest");
    smb2_set_password(Ctx, Settings->Password);
    if (Settings->Domain[0] != 0)
        smb2_set_domain(Ctx, Settings->Domain);
    smb2_set_workstation(Ctx, "LiberNT");
    if (smb2_connect_share_async(Ctx, Host, SMBC_SHARES_SHARE, NULL, SmbcSharesCallback, &Cb) >= 0)
        Status = SmbcSharesWait(Ctx, &Cb, SMBC_SHARES_CONNECT_MS);
    if (Status == 0 && Cb.Status != 0)
        Status = Cb.Status;
    if (Status != 0)
    {
        snprintf(Error, ErrorSize, "%s", smb2_get_error(Ctx));
        smb2_destroy_context(Ctx);
        return NULL;
    }
    return Ctx;
}

static int
SmbcConsoleShares(const WCHAR *Server)
{
    SMBC_SETTINGS Settings;
    struct smb2_context *Ctx;
    struct smb2_share_enum_reply *Reply;
    char Error[256], SourceText[96], Host[SMBC_MAX_NAME * 3 + 1];
    const char *Source;
    SMBC_CRED_RECORD Record;
    BOOL ViaStore, Found;
    UINT32 i;

    memset(&Settings, 0, sizeof(Settings));
    Settings.Sign = TRUE;
    Settings.TimeoutS = 30;
    /* the account the engine's CONNECT would use (round 4b, item b): the stored record, then the
     * prompt in this session, then the guest account */
    Source = "as the guest account";
    WideCharToMultiByte(CP_UTF8, 0, Server, -1, Host, sizeof(Host), NULL, NULL);
    ViaStore = SmbcCredsLookup(Host, &Record);
    Found = ViaStore || SmbcCredsPromptSelf(Host, SMBC_CONSOLE_PROMPT_MS, &Record) == SMBC_PROMPT_ANSWERED;
    if (Found)
    {
        ULONG Length = Record.PasswordLength < sizeof(Settings.Password) ? (ULONG)Record.PasswordLength : sizeof(Settings.Password) - 1;

        lstrcpynA(Settings.User, Record.User, sizeof(Settings.User));
        memcpy(Settings.Password, Record.Password, Length);
        lstrcpynA(Settings.Domain, Record.Domain, sizeof(Settings.Domain));
        _snprintf(SourceText, sizeof(SourceText) - 1, "as %s %s", ViaStore ? "the stored account" : "the prompt's account", Record.User);
        SourceText[sizeof(SourceText) - 1] = 0;
        Source = SourceText;
        RtlZeroMemory(&Record, sizeof(Record));
    }
    fprintf(stderr, "smbc: \\%ws: %s\n", Server, Source);
    Ctx = SmbcSharesConnect(Server, &Settings, Error, sizeof(Error));
    if (Ctx == NULL)
    {
        SmbcConsoleWrite(stderr, L"smbc: \\\\");
        SmbcConsoleWrite(stderr, Server);
        SmbcConsoleWrite(stderr, L": ");
        fprintf(stderr, "%s\n", Error);
        return 1;
    }
    Reply = smb2_share_enum_sync(Ctx, SMB2_SHARE_INFO_1);
    if (Reply == NULL)
    {
        SmbcConsoleWrite(stderr, L"smbc: \\\\");
        SmbcConsoleWrite(stderr, Server);
        fprintf(stderr, ": %s\n", smb2_get_error(Ctx));
        smb2_destroy_context(Ctx);
        return 1;
    }
    for (i = 0; i < Reply->entries_read; i++)
    {
        struct smb2_share_info_1 *Info = &Reply->share_info.info_1[i];
        ULONG Type = Info->type & ~(SMB2_SHARE_TYPE_TEMPORARY | SMB2_SHARE_TYPE_HIDDEN);
        const char *TypeText = Type == SMB2_SHARE_TYPE_DISKTREE ? "Disk" :
                               Type == SMB2_SHARE_TYPE_PRINTQ ? "Print" :
                               Type == SMB2_SHARE_TYPE_DEVICE ? "Comm" :
                               Type == SMB2_SHARE_TYPE_IPC ? "IPC" : "Unknown";

        printf("%s\t%s\t%s\n", Info->netname ? Info->netname : "", TypeText, Info->remark ? Info->remark : "");
    }
    fflush(stdout);
    smb2_destroy_context(Ctx);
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
        WSAStartup(MAKEWORD(2, 2), &Data);
        *Result = SmbcConsoleShares(Server);
        WSACleanup();
        return TRUE;
    }
    return FALSE;

usage:
    fputs("usage: smbc --servers | --probe | --shares \\\\server\n", stderr);
    *Result = 2;
    return TRUE;
}
