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
#include "mapping_control.h"   /* the control channel's payload: SmbcSharesControl */

#define SMBC_SHARES_CONNECT_MS          9000   /* the control channel's command is answered within 10 s */
#define SMBC_SHARES_CONNECT_CONSOLE_MS 15000   /* no driver budget in a console: the connect budget of a session */
#define SMBC_CONSOLE_PROMPT_MS         30000
#define SMBC_SHARES_SHARE       "ipc$"   /* the tree the share enumeration runs on */
#define SMBC_SHARES_TEXT_MAX  65536    /* the console's listing, bytes of UTF-8 */
#ifndef ERROR_BAD_NET_PATH               /* this tree's winerror.h does not define it */
#define ERROR_BAD_NET_PATH  53
#endif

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

/* the context set up as the engine sets up a session, connected to Target's IPC$ tree */
static struct smb2_context *
SmbcSharesConnect(const WCHAR *Target, const SMBC_SETTINGS *Settings, DWORD TimeoutMs, char *Error, size_t ErrorSize)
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
    WideCharToMultiByte(CP_UTF8, 0, Target, -1, Host, sizeof(Host), NULL, NULL);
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

/* the server's shares as "share<TAB>type<TAB>remark\n" lines (UTF-8) in Text: 0 with the lines
 * written, else a Win32 error (5 the server refused the account, 53 it was not reached or not
        Status = SmbcSharesWait(Ctx, &Cb, TimeoutMs);
 * the engine's CONNECT would use (round 4b, item b): the stored record (`net use /user:`,
 * `smbc --cred-add`; inside the engine the session account `net use` left is among them), then - a
 * console only, never the service's control channel - the prompt in this session, then the guest */
static DWORD
SmbcSharesLines(const WCHAR *Server, char *Text, size_t TextSize, char *Error, size_t ErrorSize, BOOL Prompt)
{
    SMBC_SETTINGS Settings;
    struct smb2_context *Ctx;
    struct smb2_share_enum_reply *Reply;
    WCHAR Target[SMBC_MAX_NAME + 1], Name[SMBC_MAX_NAME + 1];
    char SourceText[96], Host[SMBC_MAX_NAME * 3 + 1];
    const char *Source;
    SMBC_CRED_RECORD Record;
    BOOL ViaStore, Found;
    UINT32 i;
    ULONG Listed;
    size_t Used = 0, NameLength;
    DWORD Status = 0;
    INT Length;

    /* the server's name as a UNC names it: without the leading separators and a trailing one */
    Text[0] = 0;
    Error[0] = 0;
    while (Server[0] == L'\\' || Server[0] == L'/')
        Server++;
    NameLength = wcslen(Server);
    while (NameLength > 0 && (Server[NameLength - 1] == L'\\' || Server[NameLength - 1] == L'/'))
        NameLength--;
    if (NameLength == 0 || NameLength >= ARRAYSIZE(Name))
        return ERROR_BAD_NET_PATH;
    CopyMemory(Name, Server, NameLength * sizeof(WCHAR));
    Name[NameLength] = 0;
    Server = Name;

    memset(&Settings, 0, sizeof(Settings));
    Settings.Sign = TRUE;
    Settings.TimeoutS = Prompt ? 30 : 8;   /* a control channel's command is answered within 10 s */
    Source = "as the guest account";
    WideCharToMultiByte(CP_UTF8, 0, Server, -1, Host, sizeof(Host), NULL, NULL);
    ViaStore = SmbcCredsLookup(Host, &Record);
    Found = ViaStore || (Prompt && SmbcCredsPromptSelf(Host, SMBC_CONSOLE_PROMPT_MS, &Record) == SMBC_PROMPT_ANSWERED);
    if (Found)
    {
        ULONG SecretLength = Record.PasswordLength < sizeof(Settings.Password) ? (ULONG)Record.PasswordLength : sizeof(Settings.Password) - 1;

        lstrcpynA(Settings.User, Record.User, sizeof(Settings.User));
        memcpy(Settings.Password, Record.Password, SecretLength);
        Settings.Password[SecretLength] = 0;
        lstrcpynA(Settings.Domain, Record.Domain, sizeof(Settings.Domain));
        _snprintf(SourceText, sizeof(SourceText) - 1, "as %s %s", ViaStore ? "the stored account" : "the prompt's account", Record.User);
        SourceText[sizeof(SourceText) - 1] = 0;
        Source = SourceText;
        RtlZeroMemory(&Record, sizeof(Record));
    }
    if (Prompt)
        fprintf(stderr, "smbc: \\%ws: %s\n", Server, Source);
    /* the resolver and the known-servers cache name the server, as the engine's CONNECT does */
    SmbcResolveServer(Server);
    if (!SmbcServersAddress(Server, Target, ARRAYSIZE(Target)))
        lstrcpynW(Target, Server, ARRAYSIZE(Target));
    Ctx = SmbcSharesConnect(Target, &Settings, Prompt ? SMBC_SHARES_CONNECT_CONSOLE_MS : SMBC_SHARES_CONNECT_MS,
                            Error, ErrorSize);
    if (Ctx == NULL)
    {
        Status = strstr(Error, "LOGON_FAILURE") != NULL ? ERROR_ACCESS_DENIED : ERROR_BAD_NET_PATH;
        RtlZeroMemory(&Settings, sizeof(Settings));
        return Status;
    }
    Reply = smb2_share_enum_sync(Ctx, SMB2_SHARE_INFO_1);
    if (Reply == NULL)
    {
        snprintf(Error, ErrorSize, "%s", smb2_get_error(Ctx));
        smb2_destroy_context(Ctx);
        RtlZeroMemory(&Settings, sizeof(Settings));
        return strstr(Error, "LOGON_FAILURE") != NULL ? ERROR_ACCESS_DENIED : ERROR_BAD_NET_PATH;
    }
    Listed = Reply->entries_read;
    for (i = 0; i < Listed; i++)
    {
        struct smb2_share_info_1 *Info = &Reply->share_info.info_1[i];
        ULONG Type = Info->type & ~(SMB2_SHARE_TYPE_TEMPORARY | SMB2_SHARE_TYPE_HIDDEN);
        const char *TypeText = Type == SMB2_SHARE_TYPE_DISKTREE ? "Disk" :
                               Type == SMB2_SHARE_TYPE_PRINTQ ? "Print" :
                               Type == SMB2_SHARE_TYPE_DEVICE ? "Comm" :
                               Type == SMB2_SHARE_TYPE_IPC ? "IPC" : "Unknown";

        Length = _snprintf(Text + Used, TextSize - Used, "%s\t%s\t%s\n", Info->netname ? Info->netname : "",
                           TypeText, Info->remark ? Info->remark : "");
        if (Length < 0 || (size_t)Length >= TextSize - Used)
        {
            Text[Used] = 0;
            Status = ERROR_MORE_DATA;
            break;
        }
        Used += (size_t)Length;
    }
    smb2_destroy_context(Ctx);
    SmbcLog("smbc: shares \\\\%S: %lu listed, %s%s%s\n", Server, Listed, Source,
            Status == ERROR_MORE_DATA ? " (truncated)" : "",
            wcscmp(Target, Server) != 0 ? " (reached by the known-servers cache)" : "");
    RtlZeroMemory(&Settings, sizeof(Settings));
    return Status;
}

/* `smbc --shares \\server`: the lines on stdout, the failure on stderr; the exit code is the command's */
static int
SmbcConsoleShares(const WCHAR *Server)
{
    char *Text = HeapAlloc(GetProcessHeap(), 0, SMBC_SHARES_TEXT_MAX), Error[256];
    DWORD Status;

    if (Text == NULL)
        return 1;
    Status = SmbcSharesLines(Server, Text, SMBC_SHARES_TEXT_MAX, Error, sizeof(Error), TRUE);
    if (Status != 0 && Text[0] == 0)
    {
        SmbcConsoleWrite(stderr, L"smbc: \\\\");
        SmbcConsoleWrite(stderr, Server);
        fprintf(stderr, ": %s\n", Error);
        HeapFree(GetProcessHeap(), 0, Text);
        return 1;
    }
    fputs(Text, stdout);
    fflush(stdout);
    HeapFree(GetProcessHeap(), 0, Text);
    return 0;
}

/* The control channel's SHARES command (netapi32 asks it through the redirector, as the provider
 * asks the mapping commands): the reply is "<status>\\n" and then the lines, or the status alone:
 * 0 listed, 5 the server refused the account, 53 not reached or not listed, 234 not every line
 * fit the channel's payload. Returns the reply's length with its NUL, 0 when it does not fit. */
ULONG
SmbcSharesControl(const WCHAR *Server, WCHAR *Reply, ULONG ReplyChars)
{
    char Text[SMBC_CTL_MAX_PAYLOAD], Error[128];
    WCHAR Lines[SMBC_CTL_MAX_PAYLOAD];
    DWORD Status;
    INT Chars, Used = 4;      /* the verdict line is at most "234\n" */
    WCHAR *Line;

    if (ReplyChars < 8)
        return 0;
    Status = SmbcSharesLines(Server, Text, sizeof(Text), Error, sizeof(Error), FALSE);
    Chars = MultiByteToWideChar(CP_UTF8, 0, Text, -1, Lines, ARRAYSIZE(Lines));
    if (Chars <= 0)
        Lines[0] = 0;
    /* whole lines only: the listing is cut before the first line that does not fit (234) */
    for (Line = Lines; *Line != 0; )
    {
        size_t Length = wcscspn(Line, L"\n");
        BOOL Last = Line[Length] == 0;

        if (Used + (INT)Length + 1 >= (INT)ReplyChars)
        {
            Status = ERROR_MORE_DATA;
            Line[0] = 0;
            break;
        }
        Used += (INT)Length + 1;
        Line += Length + (Last ? 0 : 1);
    }
    Chars = _snwprintf(Reply, ReplyChars - 1, L"%lu\n%ls", Status, Lines);
    if (Chars < 0 || Chars >= (INT)ReplyChars - 1)
    {
        Reply[0] = 0;
        return 0;
    }
    return (ULONG)Chars + 1;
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
