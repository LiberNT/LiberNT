/*
 * PROJECT:     LiberNT SMB client
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The network provider: connections to shares, their drive letters and the servers of the network
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * The engine (base/services/smbc) keeps the connections and is reached through the control channel of the
 * redirector (mapping_control.h).
 */

#define WIN32_NO_STATUS
#include <windef.h>
#include <winnetwk.h>
#include <winbase.h>
#include <winerror.h>
#include <npapi.h>
#include <wincred.h>
#define SECURITY_WIN32
#include <security.h>
#include <lmcons.h>
#include <lmerr.h>
#include <lmapibuf.h>
#include <lmjoin.h>
#include <lmshare.h>
#include <wchar.h>
#include <libernt/logonprompt.h>

#include "mapping_control.h"
#include "mapping_client.h"
#include "mapping_record.h"
#include "logon.h"

#include "servers.h"

#include <wine/debug.h>

WINE_DEFAULT_DEBUG_CHANNEL(ntlanman);

#define NP_PROVIDER_NAME  L"Microsoft Windows Network"
#define NP_REPLY_CHARS    (SMBC_CTL_PAYLOAD_CHARS + 1)
#define NP_MAPPING_FIELDS 8
#define NP_COMMENT_CHARS  256
#define NP_SERVER_LIMIT   64

typedef struct _NP_ENUM {
    BOOL Servers;                     /* RESOURCE_GLOBALNET: the known servers, not the mappings */
    DWORD Next;                      /* the first record the engine has not sent */
    BOOL Done;                       /* the engine sent no record with its last NEXT line */
    BOOL HaveCurrent;                /* Current* holds a record not returned yet */
    ULONG ChunkRecords;              /* record lines in Reply */
    WCHAR Local[SMBC_MAPPING_LOCAL_CHARS];
    WCHAR Remote[SMBC_MAPPING_REMOTE_CHARS];
    WCHAR User[SMBC_MAPPING_USER_CHARS];
    WCHAR Comment[NP_COMMENT_CHARS];  /* servers and shares only */
    PSHARE_INFO_1 Shares;            /* RESOURCE_GLOBALNET below a server: its shares */
    DWORD ShareCount, ShareIndex, ShareType, Type;
    WCHAR Container[SMBC_LOGON_SERVER_CHARS + 2];
    WCHAR *Cursor;                   /* the next line of Reply, NULL when the chunk is spent */
    WCHAR Reply[NP_REPLY_CHARS];
    SMBC_SERVER_ENTRY ServerList[NP_SERVER_LIMIT];
    ULONG ServerCount, ServerIndex;
} NP_ENUM, *PNP_ENUM;

/* a status reply of the engine: OK|0, or ERR|<code> as the Win32 code (WN_BAD_VALUE for a
 * request the engine rejected, WN_BAD_PROVIDER for anything else) */
static
DWORD
NpReplyStatus(PCWSTR Reply)
{
    DWORD Error;

    if (!SmbcCtlParseStatus(Reply, &Error))
        return WN_BAD_PROVIDER;
    return Error == ERROR_INVALID_PARAMETER ? WN_BAD_VALUE : Error;
}

/* one command; Reply receives the engine's text when Reply is not NULL */
static
DWORD
NpExecute(PCWSTR Request, PWSTR Reply)
{
    WCHAR Text[NP_REPLY_CHARS], *ReplyBuffer = Reply != NULL ? Reply : Text;
    DWORD Error, ReplyChars;

    Error = SmbcCtlExecute(Request, ReplyBuffer, NP_REPLY_CHARS, &ReplyChars);
    if (Error != NO_ERROR)
        TRACE("%s: %lu\n", debugstr_w(Request), Error);
    return Error == NO_ERROR ? WN_SUCCESS : (Error == ERROR_NO_NETWORK ? WN_NO_NETWORK : Error);
}

/* the engine made or removed the letter; the windows of the caller's logon hear of it */
static
VOID
NpAnnounceLetter(PCWSTR Local, BOOL Removed)
{
    if (!DefineDosDeviceW(DDD_LUID_BROADCAST_DRIVE | (Removed ? DDD_REMOVE_DEFINITION : 0), Local, NULL))
        WARN("%s: %lu\n", debugstr_w(Local), GetLastError());
}

/* the share is opened once the mapping exists, as the redirector does: a share that cannot be
 * reached (missing, wrong account) undoes the mapping and its error is the answer */
static
DWORD
NpCheckShare(PCWSTR Remote, PCWSTR Local)
{
    WCHAR Request[SMBC_CTL_PAYLOAD_CHARS], Reply[NP_REPLY_CHARS];
    DWORD Error;

    /* a server's IPC$ is no folder: the logon has said all there is to say */
    if (_wcsicmp(Remote + wcslen(Remote) - 5, L"\\IPC$") == 0 || GetFileAttributesW(Remote) != INVALID_FILE_ATTRIBUTES)
        return WN_SUCCESS;
    Error = GetLastError();
    _snwprintf(Request, ARRAYSIZE(Request) - 1, L"%s|%s|1", SMBC_CTL_CMD_UNMAP, Local[0] != 0 ? Local : Remote);
    Request[ARRAYSIZE(Request) - 1] = 0;
    if (NpExecute(Request, Reply) == WN_SUCCESS)
        NpReplyStatus(Reply);
    switch (Error)
    {
        case ERROR_BAD_NET_NAME:
        case ERROR_BAD_NETPATH:
        case ERROR_BAD_PATHNAME:
            return WN_BAD_NETNAME;
        case ERROR_INVALID_PARAMETER:
            return WN_BAD_VALUE;
        default:
            return Error;
    }
}

/* one line of a reply in place: the line is NUL-terminated, *Cursor moves past it; FALSE
 * when the chunk has no line left (Cursor becomes NULL) or text is left without its line end
 * (Cursor stays: the chunk is malformed) */
static
BOOL
NpNextLine(PNP_ENUM Enum, WCHAR **Line)
{
    WCHAR *End;

    if (Enum->Cursor == NULL)
        return FALSE;
    if (*Enum->Cursor == 0)
    {
        Enum->Cursor = NULL;
        return FALSE;
    }
    End = wcsstr(Enum->Cursor, SMBC_CTL_LINE_END);
    if (End == NULL)
        return FALSE;
    *End = 0;
    *Line = Enum->Cursor;
    Enum->Cursor = End + 2;
    return TRUE;
}

/* the next record of the table into Enum; WN_SUCCESS, WN_NO_MORE_ENTRIES or an error */
static
DWORD
NpEnumFetch(PNP_ENUM Enum)
{
    WCHAR Request[32], *Line, *Fields[6], *End;
    DWORD Error, ReplyChars;
    ULONG Count;

    if (Enum->HaveCurrent)
        return WN_SUCCESS;

    if (Enum->Container[0] != 0)
    {
        for (; Enum->ShareIndex < Enum->ShareCount; Enum->ShareIndex++)
        {
            PSHARE_INFO_1 Share = &Enum->Shares[Enum->ShareIndex];
            size_t Length = wcslen(Share->shi1_netname);

            if (Length == 0 || Share->shi1_netname[Length - 1] == L'$')
                continue;
            if (Share->shi1_type != STYPE_DISKTREE && Share->shi1_type != STYPE_PRINTQ)
                continue;
            Enum->ShareType = Share->shi1_type == STYPE_PRINTQ ? RESOURCETYPE_PRINT : RESOURCETYPE_DISK;
            if (Enum->Type != RESOURCETYPE_ANY && Enum->Type != Enum->ShareType)
                continue;
            _snwprintf(Enum->Remote, SMBC_MAPPING_REMOTE_CHARS - 1, L"%s\\%s", Enum->Container, Share->shi1_netname);
            Enum->Remote[SMBC_MAPPING_REMOTE_CHARS - 1] = 0;
            _snwprintf(Enum->Comment, NP_COMMENT_CHARS - 1, L"%s", Share->shi1_remark);
            Enum->Comment[NP_COMMENT_CHARS - 1] = 0;
            Enum->ShareIndex++;
            Enum->HaveCurrent = TRUE;
            return WN_SUCCESS;
        }
        return WN_NO_MORE_ENTRIES;
    }

    if (Enum->Servers)
    {
        if (Enum->ServerIndex >= Enum->ServerCount)
            return WN_NO_MORE_ENTRIES;
        Enum->Local[0] = 0;
        Enum->User[0] = 0;
        _snwprintf(Enum->Remote, SMBC_MAPPING_REMOTE_CHARS - 1, L"\\\\%s", Enum->ServerList[Enum->ServerIndex].Name);
        Enum->Remote[SMBC_MAPPING_REMOTE_CHARS - 1] = 0;
        SmbcMappingCopy(Enum->Comment, NP_COMMENT_CHARS, Enum->ServerList[Enum->ServerIndex].Comment);
        Enum->ServerIndex++;
        Enum->HaveCurrent = TRUE;
        return WN_SUCCESS;
    }

    for (;;)
    {
        while (NpNextLine(Enum, &Line))
        {
            if (wcsncmp(Line, SMBC_CTL_REPLY_NEXT L"|", 5) == 0)
            {
                Count = SmbcCtlSplit(Line, Fields, ARRAYSIZE(Fields));
                if (Count == 2)
                    SmbcMappingGetDecimal(Fields[1], &Enum->Next);
                if (Enum->ChunkRecords == 0)
                    Enum->Done = TRUE;   /* the engine had nothing more to send */
                Enum->Cursor = NULL;
                break;
            }
            Count = SmbcCtlSplit(Line, Fields, ARRAYSIZE(Fields));
            if (Count >= 5 && SmbcMappingIsLocalName(Fields[0]) && SmbcMappingIsRemoteName(Fields[1]) &&
                SmbcMappingCopy(Enum->Local, ARRAYSIZE(Enum->Local), Fields[0]) &&
                SmbcMappingCopy(Enum->Remote, ARRAYSIZE(Enum->Remote), Fields[1]) &&
                SmbcMappingCopy(Enum->User, ARRAYSIZE(Enum->User), Fields[2]))
            {
                Enum->HaveCurrent = TRUE;
                return WN_SUCCESS;
            }
        }
        if (Enum->Done)
            return WN_NO_MORE_ENTRIES;

        /* the next chunk of the table: from the first record the engine has not sent */
        _snwprintf(Request, ARRAYSIZE(Request) - 1, L"%s|%lu", SMBC_CTL_CMD_LIST, Enum->Next);
        Request[ARRAYSIZE(Request) - 1] = 0;
        Error = SmbcCtlExecute(Request, Enum->Reply, NP_REPLY_CHARS, &ReplyChars);
        if (Error != NO_ERROR)
            return Error == ERROR_NO_NETWORK ? WN_NO_NETWORK : WN_BAD_PROVIDER;
        Enum->ChunkRecords = 0;
        for (Line = Enum->Reply; (End = wcsstr(Line, SMBC_CTL_LINE_END)) != NULL; Line = End + 2)
        {
            if (wcsncmp(Line, SMBC_CTL_REPLY_NEXT L"|", 5) == 0)
                break;
            Enum->ChunkRecords++;
        }
        Enum->Cursor = Enum->Reply;
    }
}

/* the bytes one NETRESOURCEW with its strings needs (a comment for the servers) */
static
DWORD
NpRecordBytes(const NP_ENUM *Enum)
{
    DWORD Chars = (DWORD)wcslen(Enum->Local) + (DWORD)wcslen(Enum->Remote) + (DWORD)wcslen(NP_PROVIDER_NAME) + 3;

    if (Enum->Comment[0] != 0 || Enum->Container[0] != 0)
        Chars += (DWORD)wcslen(Enum->Comment) + 1;
    return sizeof(NETRESOURCEW) + Chars * sizeof(WCHAR);
}

/* the current record into Resource, its strings at the end of the buffer */
static
VOID
NpFillResource(PNP_ENUM Enum, LPNETRESOURCEW Resource, PUCHAR *Strings)
{
    PUCHAR End = *Strings;
    ULONG Chars;

    ZeroMemory(Resource, sizeof(*Resource));
    Resource->dwScope = Enum->Servers || Enum->Container[0] != 0 ? RESOURCE_GLOBALNET : RESOURCE_CONNECTED;
    Resource->dwType = Enum->Container[0] != 0 ? Enum->ShareType : RESOURCETYPE_DISK;
    Resource->dwDisplayType = Enum->Servers ? RESOURCEDISPLAYTYPE_SERVER : RESOURCEDISPLAYTYPE_SHARE;
    Resource->dwUsage = Enum->Servers ? RESOURCEUSAGE_CONTAINER : RESOURCEUSAGE_CONNECTABLE;

    if (Enum->Comment[0] != 0 || Enum->Container[0] != 0)
    {
        Chars = (DWORD)wcslen(Enum->Comment) + 1;
        End -= Chars * sizeof(WCHAR);
        CopyMemory(End, Enum->Comment, Chars * sizeof(WCHAR));
        Resource->lpComment = (LPWSTR)End;
    }

    Chars = (ULONG)wcslen(NP_PROVIDER_NAME) + 1;
    End -= Chars * sizeof(WCHAR);
    CopyMemory(End, NP_PROVIDER_NAME, Chars * sizeof(WCHAR));
    Resource->lpProvider = (LPWSTR)End;

    Chars = (ULONG)wcslen(Enum->Remote) + 1;
    End -= Chars * sizeof(WCHAR);
    CopyMemory(End, Enum->Remote, Chars * sizeof(WCHAR));
    Resource->lpRemoteName = (LPWSTR)End;

    if (Enum->Container[0] != 0)
    {
        *Strings = End;
        return;
    }

    /* an empty local name is an empty string, never NULL: mpr measures it */
    Chars = (ULONG)wcslen(Enum->Local) + 1;
    End -= Chars * sizeof(WCHAR);
    CopyMemory(End, Enum->Local, Chars * sizeof(WCHAR));
    Resource->lpLocalName = (LPWSTR)End;

    *Strings = End;
}

DWORD
WINAPI
NPGetCaps(DWORD nIndex)
{
    switch (nIndex)
    {
        case WNNC_SPEC_VERSION:
            return WNNC_SPEC_VERSION51;

        case WNNC_NET_TYPE:
            return WNNC_NET_LANMAN;

        case WNNC_DRIVER_VERSION:
            return 0x00010000;

        case WNNC_CONNECTION:
            return WNNC_CON_ADDCONNECTION | WNNC_CON_ADDCONNECTION3 |
                   WNNC_CON_CANCELCONNECTION | WNNC_CON_GETCONNECTIONS | WNNC_CON_DEFER;

        case WNNC_USER:
            return WNNC_USR_GETUSER;

        case WNNC_DIALOG:
            return WNNC_DLG_GETRESOURCEPARENT;

        case WNNC_ENUMERATION:
            return WNNC_ENUM_LOCAL | WNNC_ENUM_GLOBAL;

        default:
            return 0;
    }
}

/* the errors another account can cure */
static
BOOL
NpIsLogonError(DWORD Error)
{
    switch (Error)
    {
        case ERROR_ACCESS_DENIED:
        case ERROR_INVALID_PASSWORD:
        case ERROR_SMB_GUEST_LOGON_BLOCKED:
        case ERROR_LOGON_FAILURE:
        case ERROR_ACCOUNT_RESTRICTION:
        case ERROR_INVALID_LOGON_HOURS:
        case ERROR_INVALID_WORKSTATION:
        case ERROR_PASSWORD_EXPIRED:
        case ERROR_ACCOUNT_DISABLED:
        case ERROR_LOGON_TYPE_NOT_GRANTED:
        case ERROR_ACCOUNT_EXPIRED:
        case ERROR_PASSWORD_MUST_CHANGE:
        case ERROR_ACCOUNT_LOCKED_OUT:
        case ERROR_BAD_USERNAME:
            return TRUE;
        default:
            return FALSE;
    }
}

static
DWORD
NpPromptReason(DWORD Error)
{
    return Error == ERROR_INVALID_PASSWORD ? ERROR_LOGON_FAILURE : Error;
}

/* the server is asked before the share is mapped, so that its reason is the answer and not that of the first open */
static
DWORD
NpLogOn(PCWSTR Remote, PCWSTR User, PCWSTR Password)
{
    WCHAR Target[SMBC_LOGON_TARGET_CHARS], Request[SMBC_LOGON_TARGET_CHARS + SMBC_LOGON_USER_CHARS + SMBC_LOGON_PASSWORD_CHARS + 32];
    WCHAR Reply[NP_REPLY_CHARS];
    PCWSTR End = wcschr(Remote + 2, L'\\');
    DWORD Error, ReplyChars;

    if (End != NULL)
        End = wcschr(End + 1, L'\\');
    if (End == NULL)
        End = Remote + wcslen(Remote);
    if (End - (Remote + 2) >= ARRAYSIZE(Target))
        return WN_BAD_NETNAME;
    CopyMemory(Target, Remote + 2, (End - (Remote + 2)) * sizeof(WCHAR));
    Target[End - (Remote + 2)] = 0;
    if (SmbcLogonEncode(Target, User, Password, Request, ARRAYSIZE(Request)) == 0)
        return WN_BAD_VALUE;
    Error = SmbcCtlExecuteWait(Request, Reply, ARRAYSIZE(Reply), &ReplyChars, SMBC_LOGON_TIMEOUT_MS);
    SecureZeroMemory(Request, sizeof(Request));
    if (Error != NO_ERROR)
        return Error == ERROR_NO_NETWORK ? WN_NO_NETWORK : Error;
    Error = NpReplyStatus(Reply);
    return Error == ERROR_BAD_NETPATH ? WN_BAD_NETNAME : Error;
}

static
DWORD
NpConnect(PCWSTR Local, PCWSTR Remote, PCWSTR User, PCWSTR Password, DWORD Flags)
{
    WCHAR Request[SMBC_CTL_PAYLOAD_CHARS], Reply[NP_REPLY_CHARS];
    BOOL Deferred = (Flags & CONNECT_DEFERRED) != 0;
    DWORD Error = Deferred ? WN_SUCCESS : NpLogOn(Remote, User, Password);

    if (Error != WN_SUCCESS)
        return Error;
    _snwprintf(Request, ARRAYSIZE(Request) - 1, L"%s|%s|%s|%s|%lu", SMBC_CTL_CMD_MAP, Local, Remote,
               User != NULL ? User : L"",
               (ULONG)((Flags & CONNECT_UPDATE_PROFILE) ? SMBC_MAPPING_FLAG_PERSISTENT : 0));
    Request[ARRAYSIZE(Request) - 1] = 0;
    Error = NpExecute(Request, Reply);
    if (Error == WN_SUCCESS)
        Error = NpReplyStatus(Reply);
    if (Error == WN_SUCCESS && !Deferred)
        Error = NpCheckShare(Remote, Local);
    if (Error == WN_SUCCESS && Local[0] != 0)
        NpAnnounceLetter(Local, FALSE);
    return Error;
}

static
VOID
NpSaveAccount(PWSTR Server, PWSTR User, PWSTR Password)
{
    CREDENTIALW Credential;

    ZeroMemory(&Credential, sizeof(Credential));
    Credential.Type = CRED_TYPE_DOMAIN_PASSWORD;
    Credential.TargetName = Server;
    Credential.UserName = User;
    Credential.CredentialBlob = (LPBYTE)Password;
    Credential.CredentialBlobSize = (DWORD)(wcslen(Password) * sizeof(WCHAR));
    Credential.Persist = CRED_PERSIST_LOCAL_MACHINE;
    if (!CredWriteW(&Credential, 0))
        ERR("the account for %s was not saved: %lu\n", debugstr_w(Server), GetLastError());
}

static
BOOL
NpSavedUser(PCWSTR Server, PWSTR User)
{
    PCREDENTIALW Credential;
    BOOL Found;

    if (!CredReadW(Server, CRED_TYPE_DOMAIN_PASSWORD, 0, &Credential))
        return FALSE;
    Found = Credential->UserName != NULL && wcslen(Credential->UserName) < SMBC_LOGON_USER_CHARS;
    if (Found)
        wcscpy(User, Credential->UserName);
    CredFree(Credential);
    return Found;
}

typedef struct _NP_ATTEMPT
{
    PWSTR Server;
    PCWSTR Local;
    PCWSTR Remote;
    DWORD Flags;
    BOOL Connected;
    BOOL Save;
    WCHAR User[SMBC_LOGON_USER_CHARS];
    WCHAR Password[SMBC_LOGON_PASSWORD_CHARS];
} NP_ATTEMPT, *PNP_ATTEMPT;

static
DWORD
CALLBACK
NpAttempt(PVOID Context, PCWSTR User, PCWSTR Password, BOOL Save, BOOL *Retry)
{
    PNP_ATTEMPT Attempt = Context;
    DWORD Error;

    if (wcslen(User) >= SMBC_MAPPING_USER_CHARS || wcslen(Password) >= ARRAYSIZE(Attempt->Password) ||
        wcschr(User, L'|') != NULL)
    {
        *Retry = TRUE;
        return ERROR_LOGON_FAILURE;
    }
    Error = NpConnect(Attempt->Local, Attempt->Remote, User, Password, Attempt->Flags);
    *Retry = NpIsLogonError(Error);
    if (Error == WN_SUCCESS)
    {
        wcscpy(Attempt->User, User);
        wcscpy(Attempt->Password, Password);
        Attempt->Save = Save;
        Attempt->Connected = TRUE;
    }
    return Error;
}

/* the window has the same text for a wrong password and a failed logon */
static
DWORD
CALLBACK
NpWindowAttempt(PVOID Context, PCWSTR User, PCWSTR Password, BOOL Save, BOOL *Retry)
{
    return NpPromptReason(NpAttempt(Context, User, Password, Save, Retry));
}

static
DWORD
NpPrompt(HWND Owner, BOOL Console, DWORD Reason, PCWSTR User, PNP_ATTEMPT Attempt)
{
    typedef DWORD (WINAPI *CONSOLE_PROMPT)(PCWSTR, PCtxtHandle, DWORD, PWSTR, ULONG, PWSTR, ULONG, BOOL *, DWORD);
    WCHAR Account[SMBC_LOGON_USER_CHARS], Password[SMBC_LOGON_PASSWORD_CHARS] = L"";
    HMODULE CredUi = LoadLibraryW(L"credui.dll");
    CONSOLE_PROMPT ConsolePrompt;
    PLNT_LOGON_PROMPT Window;
    BOOL Save = FALSE, Retry;
    DWORD Error = ERROR_PROC_NOT_FOUND;

    if (CredUi == NULL)
        return GetLastError();
    if (Console)
    {
        ConsolePrompt = (CONSOLE_PROMPT)GetProcAddress(CredUi, "CredUICmdLinePromptForCredentialsW");
        wcscpy(Account, User);
        if (ConsolePrompt != NULL)
            Error = ConsolePrompt(Attempt->Server, NULL, Reason, Account, ARRAYSIZE(Account) - 1, Password,
                                  ARRAYSIZE(Password) - 1, &Save,
                                  CREDUI_FLAGS_GENERIC_CREDENTIALS | CREDUI_FLAGS_DO_NOT_PERSIST |
                                  CREDUI_FLAGS_EXCLUDE_CERTIFICATES);
        if (Error == NO_ERROR)
            Error = NpAttempt(Attempt, Account, Password, Save, &Retry);
        SecureZeroMemory(Password, sizeof(Password));
    }
    else
    {
        Window = (PLNT_LOGON_PROMPT)GetProcAddress(CredUi, LNT_LOGON_PROMPT_ENTRY);
        if (Window != NULL)
            Error = Window(Owner, Attempt->Server, User, Reason, FALSE, NpWindowAttempt, Attempt);
    }
    FreeLibrary(CredUi);
    return Error;
}

DWORD
WINAPI
NPAddConnection3(HWND hwndOwner,
                 LPNETRESOURCE lpNetResource,
                 LPWSTR lpPassword,
                 LPWSTR lpUserName,
                 DWORD dwFlags)
{
    WCHAR Local[SMBC_MAPPING_LOCAL_CHARS], Remote[SMBC_MAPPING_REMOTE_CHARS], Server[SMBC_LOGON_SERVER_CHARS];
    WCHAR User[SMBC_LOGON_USER_CHARS] = L"";
    NP_ATTEMPT Attempt;
    BOOL Interactive = (dwFlags & CONNECT_INTERACTIVE) != 0, Console = Interactive && (dwFlags & CONNECT_COMMANDLINE);
    DWORD Error, Reason = NO_ERROR;
    size_t Length;

    if (lpNetResource == NULL || lpNetResource->lpRemoteName == NULL)
        return WN_BAD_NETNAME;
    if (lpNetResource->dwType != RESOURCETYPE_DISK && lpNetResource->dwType != RESOURCETYPE_ANY)
        return WN_BAD_VALUE;
    if (!SmbcMappingIsRemoteName(lpNetResource->lpRemoteName))
        return WN_BAD_NETNAME;
    if (lpNetResource->lpLocalName != NULL && !SmbcMappingIsLocalName(lpNetResource->lpLocalName))
        return WN_BAD_LOCALNAME;
    if (lpUserName != NULL && lpUserName[0] == 0)
        lpUserName = NULL;
    if (lpUserName != NULL && (wcslen(lpUserName) >= SMBC_MAPPING_USER_CHARS || wcschr(lpUserName, L'|') != NULL))
        return WN_BAD_VALUE;

    SmbcMappingNormalizeLocal(lpNetResource->lpLocalName != NULL ? lpNetResource->lpLocalName : L"", Local);
    SmbcMappingNormalizeRemote(lpNetResource->lpRemoteName, Remote);
    if (Remote[0] == 0)
        return WN_BAD_NETNAME;
    for (Length = 0; Remote[2 + Length] != 0 && Remote[2 + Length] != L'\\'; Length++)
        ;
    if (Length == 0 || Length >= ARRAYSIZE(Server))
        return WN_BAD_NETNAME;
    CopyMemory(Server, Remote + 2, Length * sizeof(WCHAR));
    Server[Length] = 0;

    if (!Interactive || !(dwFlags & CONNECT_PROMPT))
    {
        Error = NpConnect(Local, Remote, lpUserName, lpPassword, dwFlags);
        if (!Interactive || !NpIsLogonError(Error) || (Console && lpPassword != NULL))
            return Error;
        Reason = NpPromptReason(Error);
    }
    /* The window is about the account it shows: a refusal of the sign-in account, tried unasked, is not mentioned */
    if (lpUserName == NULL && !Console && !NpSavedUser(Server, User) && Reason == ERROR_LOGON_FAILURE)
        Reason = NO_ERROR;
    ZeroMemory(&Attempt, sizeof(Attempt));
    Attempt.Server = Server;
    Attempt.Local = Local;
    Attempt.Remote = Remote;
    Attempt.Flags = dwFlags;
    Error = NpPrompt(hwndOwner, Console, Reason, lpUserName != NULL ? lpUserName : User, &Attempt);
    if (Error == WN_SUCCESS && (Attempt.Save || (dwFlags & CONNECT_CMD_SAVECRED)))
        NpSaveAccount(Server, Attempt.User, Attempt.Password);
    if (Error != WN_SUCCESS && Attempt.Connected)
        NPCancelConnection(Local[0] != 0 ? Local : Remote, TRUE);
    SecureZeroMemory(&Attempt, sizeof(Attempt));
    return Error == ERROR_CANCELLED ? WN_CANCEL : Error;
}

DWORD
WINAPI
NPAddConnection(LPNETRESOURCE lpNetResource,
                LPWSTR lpPassword,
                LPWSTR lpUserName)
{
    return NPAddConnection3(NULL, lpNetResource, lpPassword, lpUserName, 0);
}

DWORD
WINAPI
NPCancelConnection(LPWSTR lpName,
                   BOOL fForce)
{
    WCHAR Request[SMBC_MAPPING_REMOTE_CHARS + 32], Reply[NP_REPLY_CHARS], Local[SMBC_MAPPING_LOCAL_CHARS] = L"";
    DWORD Error;

    if (lpName == NULL || lpName[0] == 0)
        return WN_BAD_POINTER;
    if (SmbcMappingIsLocalName(lpName) && lpName[0] != 0)
    {
        SmbcMappingNormalizeLocal(lpName, Local);
        _snwprintf(Request, ARRAYSIZE(Request) - 1, L"%s|%s|%u", SMBC_CTL_CMD_UNMAP, Local, fForce ? 1 : 0);
    }
    else if (SmbcMappingIsRemoteName(lpName))
        _snwprintf(Request, ARRAYSIZE(Request) - 1, L"%s|%s|%u", SMBC_CTL_CMD_UNMAP, lpName, fForce ? 1 : 0);
    else
        return WN_BAD_NETNAME;
    Request[ARRAYSIZE(Request) - 1] = 0;

    Error = NpExecute(Request, Reply);
    if (Error != WN_SUCCESS)
        return Error;
    Error = NpReplyStatus(Reply);
    if (Error == WN_SUCCESS && Local[0] != 0)
        NpAnnounceLetter(Local, TRUE);
    return Error;
}

/* the engine's record of a drive letter, or of a share that is connected without one; Fields point into Reply */
static DWORD
NpGetMapping(LPCWSTR Name, PWSTR Reply, PWSTR *Fields)
{
    WCHAR Request[SMBC_MAPPING_REMOTE_CHARS + 16], Local[SMBC_MAPPING_LOCAL_CHARS];
    DWORD Error;
    ULONG Count;

    if (SmbcMappingIsLocalName(Name))
    {
        SmbcMappingNormalizeLocal(Name, Local);
        Name = Local;
    }
    _snwprintf(Request, ARRAYSIZE(Request) - 1, L"%s|%s", SMBC_CTL_CMD_GET, Name);
    Request[ARRAYSIZE(Request) - 1] = 0;
    Error = NpExecute(Request, Reply);
    if (Error != WN_SUCCESS)
        return Error;

    if (wcsncmp(Reply, SMBC_CTL_REPLY_ERR L"|", ARRAYSIZE(SMBC_CTL_REPLY_ERR)) == 0)
        return NpReplyStatus(Reply);
    Count = SmbcCtlSplit(Reply, Fields, NP_MAPPING_FIELDS);
    return Count < 5 ? WN_BAD_PROVIDER : WN_SUCCESS;
}

DWORD
WINAPI
NPGetConnection(LPWSTR lpLocalName,
                LPWSTR lpRemoteName,
                LPDWORD lpBufferSize)
{
    WCHAR Reply[NP_REPLY_CHARS], *Fields[NP_MAPPING_FIELDS];
    DWORD Error, Chars;

    if (lpLocalName == NULL || lpBufferSize == NULL)
        return WN_BAD_POINTER;
    if (!SmbcMappingIsLocalName(lpLocalName) || lpLocalName[0] == 0)
        return WN_BAD_LOCALNAME;

    Error = NpGetMapping(lpLocalName, Reply, Fields);
    if (Error != WN_SUCCESS)
        return Error;

    Chars = (DWORD)wcslen(Fields[1]) + 1;
    if (lpRemoteName == NULL)
    {
        *lpBufferSize = Chars;
        return WN_SUCCESS;
    }
    if (*lpBufferSize < Chars)
    {
        *lpBufferSize = Chars;
        return WN_MORE_DATA;
    }
    CopyMemory(lpRemoteName, Fields[1], Chars * sizeof(WCHAR));
    *lpBufferSize = Chars;
    return WN_SUCCESS;
}

DWORD
WINAPI
NPOpenEnum(DWORD dwScope,
           DWORD dwType,
           DWORD dwUsage,
           LPNETRESOURCE lpNetResource,
           LPHANDLE lphEnum)
{
    PNP_ENUM Enum;
    BOOL Servers = FALSE;
    PCWSTR Container = lpNetResource != NULL ? lpNetResource->lpRemoteName : NULL;
    DWORD Error, Total, Resume = 0;

    if (lphEnum == NULL)
        return WN_BAD_POINTER;
    if (dwScope == RESOURCE_GLOBALNET)
    {
        Servers = TRUE;
    }
    else if (dwScope != RESOURCE_CONNECTED)
        return WN_NOT_SUPPORTED;
    if (dwType != RESOURCETYPE_DISK && dwType != RESOURCETYPE_ANY && !(Servers && dwType == RESOURCETYPE_PRINT))
        return WN_BAD_VALUE;
    if (!Servers && dwUsage != 0 && (dwUsage & RESOURCEUSAGE_CONNECTABLE) == 0)
        return WN_BAD_VALUE;

    Enum = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Enum));
    if (Enum == NULL)
        return WN_OUT_OF_MEMORY;
    if (Servers && Container != NULL && Container[0] != 0)
    {
        if (Container[0] != L'\\' || Container[1] != L'\\' || Container[2] == 0 || Container[2] == L'\\' ||
            wcschr(Container + 2, L'\\') != NULL || wcslen(Container) >= ARRAYSIZE(Enum->Container))
        {
            HeapFree(GetProcessHeap(), 0, Enum);
            return WN_BAD_NETNAME;
        }
        Error = NetShareEnum((LMSTR)Container, 1, (LPBYTE *)&Enum->Shares, MAX_PREFERRED_LENGTH, &Enum->ShareCount,
                             &Total, &Resume);
        if (Error != NERR_Success)
        {
            HeapFree(GetProcessHeap(), 0, Enum);
            return Error;
        }
        wcscpy(Enum->Container, Container);
        Enum->Type = dwType;
        *lphEnum = (HANDLE)Enum;
        return WN_SUCCESS;
    }
    Enum->Servers = Servers;
    if (Servers)
        Enum->ServerCount = SmbcServersSnapshot(Enum->ServerList, NP_SERVER_LIMIT, &Enum->ServerCount);
    *lphEnum = (HANDLE)Enum;
    return WN_SUCCESS;
}

DWORD
WINAPI
NPEnumResource(HANDLE hEnum,
               LPDWORD lpcCount,
               LPVOID lpBuffer,
               LPDWORD lpBufferSize)
{
    PNP_ENUM Enum = (PNP_ENUM)hEnum;
    LPNETRESOURCEW Resource;
    PUCHAR Strings;
    DWORD Error, Filled = 0, Need;

    if (Enum == NULL || lpcCount == NULL || lpBuffer == NULL || lpBufferSize == NULL)
        return WN_BAD_POINTER;
    Resource = (LPNETRESOURCEW)lpBuffer;
    Strings = (PUCHAR)lpBuffer + *lpBufferSize;

    while (*lpcCount == (DWORD)-1 || Filled < *lpcCount)
    {
        Error = NpEnumFetch(Enum);
        if (Error == WN_NO_MORE_ENTRIES)
            break;
        if (Error != WN_SUCCESS)
        {
            if (Filled == 0)
                return Error;
            break;
        }
        Need = NpRecordBytes(Enum);
        if ((ULONG)(Strings - (PUCHAR)Resource) < Need)
        {
            if (Filled == 0)
            {
                *lpBufferSize = Need;
                return WN_MORE_DATA;
            }
            break;
        }
        NpFillResource(Enum, Resource, &Strings);
        Resource++;
        Filled++;
        Enum->HaveCurrent = FALSE;
    }

    *lpcCount = Filled;
    return Filled != 0 ? WN_SUCCESS : WN_NO_MORE_ENTRIES;
}

DWORD
WINAPI
NPCloseEnum(HANDLE hEnum)
{
    PNP_ENUM Enum = (PNP_ENUM)hEnum;

    if (Enum == NULL)
        return WN_BAD_HANDLE;
    if (Enum->Shares != NULL)
        NetApiBufferFree(Enum->Shares);
    HeapFree(GetProcessHeap(), 0, Enum);
    return WN_SUCCESS;
}

DWORD
WINAPI
NPGetUniversalName(LPCWSTR lpLocalPath,
                   DWORD dwInfoLevel,
                   LPVOID lpBuffer,
                   LPDWORD lpBufferSize)
{
    UNIVERSAL_NAME_INFOW *Info = (UNIVERSAL_NAME_INFOW *)lpBuffer;
    WCHAR Local[SMBC_MAPPING_LOCAL_CHARS], Remote[SMBC_MAPPING_REMOTE_CHARS];
    WCHAR Request[64], Reply[NP_REPLY_CHARS], Text[NP_REPLY_CHARS], Universal[MAX_PATH + 1];
    WCHAR *Fields[6];
    PCWSTR Rest;
    DWORD Error, Chars;
    ULONG Count;

    if (lpLocalPath == NULL || lpBufferSize == NULL)
        return WN_BAD_POINTER;
    if (dwInfoLevel != UNIVERSAL_NAME_INFO_LEVEL)
        return WN_NOT_SUPPORTED;
    if (!SmbcMappingIsLocalName(lpLocalPath) || lpLocalPath[0] == 0)
        return WN_NOT_CONNECTED;

    SmbcMappingNormalizeLocal(lpLocalPath, Local);
    _snwprintf(Request, ARRAYSIZE(Request) - 1, L"%s|%s", SMBC_CTL_CMD_GET, Local);
    Request[ARRAYSIZE(Request) - 1] = 0;
    Error = NpExecute(Request, Reply);
    if (Error != WN_SUCCESS)
        return Error;
    wcsncpy(Text, Reply, ARRAYSIZE(Text) - 1);
    Text[ARRAYSIZE(Text) - 1] = 0;
    Count = SmbcCtlSplit(Text, Fields, ARRAYSIZE(Fields));
    if (Count == 2 && wcscmp(Fields[0], SMBC_CTL_REPLY_ERR) == 0)
        return NpReplyStatus(Reply);
    if (Count < 5 || !SmbcMappingCopy(Remote, ARRAYSIZE(Remote), Fields[1]))
        return WN_BAD_PROVIDER;

    Rest = lpLocalPath + 2;
    if (*Rest == L'\\')
        Rest++;
    if (*Rest == 0)
        wcsncpy(Universal, Remote, ARRAYSIZE(Universal));
    else
        _snwprintf(Universal, ARRAYSIZE(Universal) - 1, L"%s\\%s", Remote, Rest);
    Universal[ARRAYSIZE(Universal) - 1] = 0;

    Chars = sizeof(UNIVERSAL_NAME_INFOW) + ((DWORD)wcslen(Universal) + 1) * sizeof(WCHAR);
    if (lpBuffer == NULL || *lpBufferSize < Chars)
    {
        *lpBufferSize = Chars;
        return WN_MORE_DATA;
    }
    Info->lpUniversalName = (LPWSTR)(Info + 1);
    wcscpy(Info->lpUniversalName, Universal);
    *lpBufferSize = Chars;
    return WN_SUCCESS;
}

DWORD
WINAPI
NPFormatNetworkName(LPWSTR lpRemoteName,
                    LPWSTR lpFormattedName,
                    LPDWORD lpBufferSize,
                    DWORD dwFlags,
                    DWORD dwAveCharPerLine)
{
    DWORD Chars;

    UNREFERENCED_PARAMETER(dwFlags);
    UNREFERENCED_PARAMETER(dwAveCharPerLine);
    if (lpRemoteName == NULL || lpBufferSize == NULL)
        return WN_BAD_POINTER;
    Chars = (DWORD)wcslen(lpRemoteName) + 1;
    if (lpFormattedName == NULL)
    {
        *lpBufferSize = Chars;
        return WN_SUCCESS;
    }
    if (*lpBufferSize < Chars)
    {
        *lpBufferSize = Chars;
        return WN_MORE_DATA;
    }
    CopyMemory(lpFormattedName, lpRemoteName, Chars * sizeof(WCHAR));
    return WN_SUCCESS;
}

DWORD
WINAPI
NPGetUser(LPWSTR lpName,
          LPWSTR lpUserName,
          LPDWORD lpBufferSize)
{
    WCHAR Reply[NP_REPLY_CHARS], Own[DNLEN + UNLEN + 2], *Fields[NP_MAPPING_FIELDS];
    PCWSTR User;
    DWORD Error, Chars = ARRAYSIZE(Own);

    if (lpName == NULL || lpBufferSize == NULL)
        return WN_BAD_POINTER;
    if (lpName[0] == 0 || (!SmbcMappingIsLocalName(lpName) && !SmbcMappingIsRemoteName(lpName)))
        return WN_NOT_CONNECTED;

    Error = NpGetMapping(lpName, Reply, Fields);
    if (Error != WN_SUCCESS)
        return Error;
    if (!SmbcMappingIsLocalName(lpName) && _wcsicmp(Fields[1], lpName) != 0)
        return WN_NOT_CONNECTED;
    User = Fields[2];
    if (User[0] == 0)
    {
        if (!GetUserNameExW(NameSamCompatible, Own, &Chars))
            return GetLastError();
        User = Own;
    }

    Chars = (DWORD)wcslen(User) + 1;
    if (*lpBufferSize < Chars)
    {
        *lpBufferSize = Chars;
        return WN_MORE_DATA;
    }
    if (lpUserName != NULL)
        CopyMemory(lpUserName, User, Chars * sizeof(WCHAR));
    return WN_SUCCESS;
}

DWORD
WINAPI
NPGetResourceParent(LPNETRESOURCE lpNetResource,
                    LPVOID lpBuffer,
                    LPDWORD lpcbBuffer)
{
    LPNETRESOURCEW Parent = lpBuffer;
    NETSETUP_JOIN_STATUS Joined;
    LPWSTR Group = NULL;
    PCWSTR Name, End, Share, Below, Remote = NULL;
    DWORD Display, Usage = RESOURCEUSAGE_CONTAINER, Error = WN_SUCCESS;
    SIZE_T Chars = 0, Need;
    PWSTR Text;

    if (lpNetResource == NULL || lpNetResource->lpRemoteName == NULL || lpcbBuffer == NULL)
        return WN_BAD_POINTER;
    Name = lpNetResource->lpRemoteName;
    End = Name + wcslen(Name);
    if (Name[0] != L'\\')
    {
        if (Name[0] == 0 || wcspbrk(Name, L"\\:/") != NULL)
            return WN_BAD_NETNAME;
        Display = RESOURCEDISPLAYTYPE_NETWORK;
    }
    else
    {
        if (Name[1] != L'\\' || Name[2] == 0 || Name[2] == L'\\')
            return WN_BAD_NETNAME;
        if (End[-1] == L'\\')
            End--;
        Share = wcschr(Name + 2, L'\\');
        if (Share == NULL || Share == End)
        {
            Error = NetGetJoinInformation(NULL, &Group, &Joined);
            if (Error != NERR_Success)
                return Error;
            Display = RESOURCEDISPLAYTYPE_DOMAIN;
            Remote = Group;
            Chars = wcslen(Group);
        }
        else
        {
            Below = wcschr(Share + 1, L'\\');
            Remote = Name;
            for (End--; *End != L'\\'; End--)
                ;
            Chars = End - Name;
            if (End == Share)
                Display = RESOURCEDISPLAYTYPE_SERVER;
            else if (End == Below)
            {
                Display = RESOURCEDISPLAYTYPE_SHARE;
                Usage = RESOURCEUSAGE_CONNECTABLE | RESOURCEUSAGE_NOLOCALDEVICE;
            }
            else
            {
                Display = RESOURCEDISPLAYTYPE_DIRECTORY;
                Usage = 0;
            }
        }
    }

    Need = sizeof(*Parent) + sizeof(NP_PROVIDER_NAME) + (Remote != NULL ? (Chars + 1) * sizeof(WCHAR) : 0);
    if (Parent == NULL || *lpcbBuffer < Need)
    {
        *lpcbBuffer = (DWORD)Need;
        Error = WN_MORE_DATA;
    }
    else
    {
        ZeroMemory(Parent, sizeof(*Parent));
        Parent->dwDisplayType = Display;
        Parent->dwUsage = Usage;
        Text = (PWSTR)(Parent + 1);
        Parent->lpProvider = Text;
        CopyMemory(Text, NP_PROVIDER_NAME, sizeof(NP_PROVIDER_NAME));
        if (Remote != NULL)
        {
            Text += ARRAYSIZE(NP_PROVIDER_NAME);
            Parent->lpRemoteName = Text;
            CopyMemory(Text, Remote, Chars * sizeof(WCHAR));
            Text[Chars] = 0;
        }
    }
    if (Group != NULL)
        NetApiBufferFree(Group);
    return Error;
}

DWORD
WINAPI
NPPropertyDialog(HWND hwndParent,
                 DWORD iButtonDlgId,
                 DWORD nPropSel,
                 LPWSTR lpObjectName,
                 DWORD dwFlags)
{
    UNREFERENCED_PARAMETER(hwndParent);
    UNREFERENCED_PARAMETER(iButtonDlgId);
    UNREFERENCED_PARAMETER(nPropSel);
    UNREFERENCED_PARAMETER(lpObjectName);
    UNREFERENCED_PARAMETER(dwFlags);
    return WN_NOT_SUPPORTED;
}

DWORD
WINAPI
NPGetDirectoryType(LPWSTR lpDirectoryName,
                   LPINT lpType,
                   BOOL bFlushCache)
{
    UNREFERENCED_PARAMETER(lpDirectoryName);
    UNREFERENCED_PARAMETER(lpType);
    UNREFERENCED_PARAMETER(bFlushCache);
    return WN_NOT_SUPPORTED;
}

DWORD
WINAPI
NPDirectoryNotify(HWND hwnd,
                  LPWSTR lpDir,
                  DWORD dwOper)
{
    UNREFERENCED_PARAMETER(hwnd);
    UNREFERENCED_PARAMETER(lpDir);
    UNREFERENCED_PARAMETER(dwOper);
    return WN_NOT_SUPPORTED;
}

DWORD
WINAPI
NPGetPropertyText(DWORD iButton,
                  DWORD nPropSel,
                  LPWSTR lpObjectName,
                  LPWSTR lpButtonName,
                  DWORD nButtonNameLen,
                  DWORD nType)
{
    UNREFERENCED_PARAMETER(iButton);
    UNREFERENCED_PARAMETER(nPropSel);
    UNREFERENCED_PARAMETER(lpObjectName);
    UNREFERENCED_PARAMETER(lpButtonName);
    UNREFERENCED_PARAMETER(nButtonNameLen);
    UNREFERENCED_PARAMETER(nType);
    return WN_NOT_SUPPORTED;
}

BOOL
WINAPI
DllMain(IN HINSTANCE hinstDLL,
        IN DWORD dwReason,
        IN LPVOID lpvReserved)
{
    switch (dwReason)
    {
        case DLL_PROCESS_ATTACH:
            break;
    }

    return TRUE;
}
