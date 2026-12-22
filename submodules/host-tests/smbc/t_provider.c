/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A connection to a share asks for an account when, and only when, another account can help
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <windef.h>
#include <winbase.h>
#include <winnetwk.h>
#include "base/services/smbc/mapping_control.h"

/* the engine's end of the control channel */
#define _MAPPING_CLIENT_H_
static DWORD SmbcCtlExecuteWait(PCWSTR Request, PWSTR Reply, ULONG ReplySize, PULONG ReplyChars, ULONG TimeoutMs);
static DWORD SmbcCtlExecute(PCWSTR Request, PWSTR Reply, ULONG ReplySize, PULONG ReplyChars)
{
    return SmbcCtlExecuteWait(Request, Reply, ReplySize, ReplyChars, SMBC_CTL_TIMEOUT_MS);
}
#include "dll/win32/ntlanman/ntlanman.c"
#include <hostcheck.h>

typedef struct { PCWSTR User, Password; BOOL Save; } TYPED;

static const TYPED *Typed;                  /* what the user types into each prompt; then Cancel */
static ULONG TypedCount, Prompts, Logons, Maps, Saves, Unmaps;
static DWORD Reasons[8], ServerError, ShareError, LastError;
static WCHAR PromptServer[64], MapRequest[256], SavedUser[64], SavedPassword[64], SavedTarget[64];
static BOOL LastHadUser, LastHadPassword, EngineAttached;

/* the server knows nasuser with the password "right" */
static DWORD SmbcCtlExecuteWait(PCWSTR Request, PWSTR Reply, ULONG ReplySize, PULONG ReplyChars, ULONG TimeoutMs)
{
    static SMBC_LOGON Logon;
    DWORD Error = NO_ERROR;

    if (!EngineAttached)
        return ERROR_NO_NETWORK;
    if (SmbcLogonIsCommand(Request))
    {
        Logons++;
        HOST_CHECK(TimeoutMs == SMBC_LOGON_TIMEOUT_MS && SmbcLogonDecode(Request, &Logon));
        LastHadUser = Logon.HaveUser;
        LastHadPassword = Logon.HavePassword;
        if (ServerError != NO_ERROR)
            Error = ServerError;
        else if (wcscmp(Logon.User, L"nasuser") || wcscmp(Logon.Password, L"right"))
            Error = ERROR_LOGON_FAILURE;
    }
    else if (!wcsncmp(Request, L"MAP|", 4))
    {
        Maps++;
        wcscpy(MapRequest, Request);
    }
    else if (!wcsncmp(Request, L"UNMAP|", 6))
        Unmaps++;
    else
        HOST_CHECK(FALSE);
    if (Error == NO_ERROR)
        wcscpy(Reply, L"OK|0");
    else
        _snwprintf(Reply, ReplySize, L"ERR|%u", (unsigned)Error);
    *ReplyChars = (ULONG)wcslen(Reply) + 1;
    return NO_ERROR;
}

DWORD WINAPI GetFileAttributesW(LPCWSTR Name)
{
    LastError = ShareError;
    return ShareError == NO_ERROR ? FILE_ATTRIBUTE_DIRECTORY : INVALID_FILE_ATTRIBUTES;
}

DWORD WINAPI GetLastError(VOID) { return LastError; }

static DWORD WINAPI Prompt(PCREDUI_INFOW Info, PCWSTR Target, PCtxtHandle Reserved, DWORD Error, PWSTR User, ULONG UserChars,
                           PWSTR Password, ULONG PasswordChars, BOOL *Save, DWORD Flags)
{
    HOST_CHECK(Info->cbSize == sizeof(*Info) && Info->hwndParent == (HWND)0x1234);
    HOST_CHECK(Password[0] == 0 && Prompts < ARRAYSIZE(Reasons));
    wcscpy(PromptServer, Target);
    Reasons[Prompts] = Error;
    if (Prompts >= TypedCount)
    {
        Prompts++;
        return ERROR_CANCELLED;
    }
    wcscpy(User, Typed[Prompts].User);
    wcscpy(Password, Typed[Prompts].Password);
    *Save = Typed[Prompts].Save;
    Prompts++;
    return NO_ERROR;
}

HMODULE WINAPI LoadLibraryW(LPCWSTR Name) { HOST_CHECK(!wcscmp(Name, L"credui.dll")); return (HMODULE)1; }
BOOL WINAPI FreeLibrary(HMODULE Module) { return TRUE; }
FARPROC WINAPI GetProcAddress(HMODULE Module, LPCSTR Name) { return (FARPROC)Prompt; }

BOOL WINAPI CredWriteW(PCREDENTIALW Credential, DWORD Flags)
{
    Saves++;
    HOST_CHECK(Credential->Type == CRED_TYPE_DOMAIN_PASSWORD && Credential->Persist == CRED_PERSIST_LOCAL_MACHINE);
    wcscpy(SavedTarget, Credential->TargetName);
    wcscpy(SavedUser, Credential->UserName);
    memcpy(SavedPassword, Credential->CredentialBlob, Credential->CredentialBlobSize);
    SavedPassword[Credential->CredentialBlobSize / sizeof(WCHAR)] = 0;
    return TRUE;
}

static DWORD Connect(PWSTR User, PWSTR Password, DWORD Flags, const TYPED *Answers, ULONG Count)
{
    static WCHAR Remote[] = L"\\\\nas\\data", Local[] = L"Z:";
    NETRESOURCEW Resource = { 0 };

    Resource.dwType = RESOURCETYPE_DISK;
    Resource.lpRemoteName = Remote;
    Resource.lpLocalName = Local;
    Typed = Answers;
    TypedCount = Count;
    Prompts = Logons = Maps = Saves = Unmaps = 0;
    return NPAddConnection3((HWND)0x1234, &Resource, Password, User, Flags);
}

int main(void)
{
    static const TYPED Right[] = { { L"nasuser", L"right", FALSE } };
    static const TYPED WrongThenRight[] = { { L"nasuser", L"wrong", TRUE }, { L"nasuser", L"right", TRUE } };
    static WCHAR User[] = L"NAS\\nasuser", Plain[] = L"nasuser", Good[] = L"right", Bad[] = L"wrong";
    DWORD Error;

    EngineAttached = TRUE;

    Error = Connect(NULL, NULL, 0, Right, 1);
    HOST_CHECK_MSG(Error == ERROR_LOGON_FAILURE && Prompts == 0 && Maps == 0, "not interactive: %u, %u prompts",
                   (unsigned)Error, (unsigned)Prompts);
    HOST_CHECK(!LastHadUser && !LastHadPassword);

    Error = Connect(User, Bad, 0, Right, 1);
    HOST_CHECK(Error == ERROR_LOGON_FAILURE && Prompts == 0 && LastHadUser && LastHadPassword);
    HOST_CHECK_MSG(!wcscmp(User, L"NAS\\nasuser") && !wcscmp(Bad, L"wrong"), "the caller's strings were changed");

    Error = Connect(Plain, Good, CONNECT_INTERACTIVE | CONNECT_UPDATE_PROFILE, Right, 1);
    HOST_CHECK(Error == WN_SUCCESS && Prompts == 0 && Logons == 1 && Maps == 1 && Saves == 0);
    HOST_CHECK(!wcscmp(MapRequest, L"MAP|Z:|\\\\nas\\data|nasuser|1"));

    Error = Connect(NULL, NULL, CONNECT_INTERACTIVE, Right, 1);
    HOST_CHECK_MSG(Error == WN_SUCCESS && Prompts == 1 && Reasons[0] == ERROR_LOGON_FAILURE && Maps == 1 && Saves == 0,
                   "one prompt: %u, %u prompts", (unsigned)Error, (unsigned)Prompts);
    HOST_CHECK(!wcscmp(PromptServer, L"nas"));

    Error = Connect(NULL, NULL, CONNECT_INTERACTIVE, WrongThenRight, 2);
    HOST_CHECK(Error == WN_SUCCESS && Prompts == 2 && Reasons[1] == ERROR_LOGON_FAILURE && Logons == 3 && Maps == 1);
    HOST_CHECK(Saves == 1 && !wcscmp(SavedTarget, L"nas") && !wcscmp(SavedUser, L"nasuser") && !wcscmp(SavedPassword, L"right"));

    Error = Connect(NULL, NULL, CONNECT_INTERACTIVE, WrongThenRight, 1);
    HOST_CHECK(Error == WN_CANCEL && Prompts == 2 && Maps == 0 && Saves == 0);

    Error = Connect(NULL, NULL, CONNECT_INTERACTIVE | CONNECT_PROMPT, Right, 1);
    HOST_CHECK(Error == WN_SUCCESS && Prompts == 1 && Reasons[0] == NO_ERROR && Logons == 1);

    ServerError = ERROR_BAD_NETPATH;
    Error = Connect(NULL, NULL, CONNECT_INTERACTIVE, Right, 1);
    HOST_CHECK_MSG(Error == ERROR_BAD_NET_NAME && Prompts == 0, "no such server: %u, %u prompts", (unsigned)Error,
                   (unsigned)Prompts);
    ServerError = ERROR_NETNAME_DELETED;
    Error = Connect(NULL, NULL, CONNECT_INTERACTIVE, Right, 1);
    HOST_CHECK(Error == ERROR_NETNAME_DELETED && Prompts == 0);
    ServerError = ERROR_SESSION_CREDENTIAL_CONFLICT;
    Error = Connect(Plain, Good, CONNECT_INTERACTIVE, Right, 1);
    HOST_CHECK(Error == ERROR_SESSION_CREDENTIAL_CONFLICT && Prompts == 0);
    ServerError = ERROR_SMB_GUEST_LOGON_BLOCKED;
    Error = Connect(NULL, NULL, CONNECT_INTERACTIVE, NULL, 0);
    HOST_CHECK(Error == WN_CANCEL && Prompts == 1 && Reasons[0] == ERROR_SMB_GUEST_LOGON_BLOCKED);
    ServerError = NO_ERROR;

    ShareError = ERROR_BAD_NET_NAME;
    Error = Connect(Plain, Good, CONNECT_INTERACTIVE, Right, 1);
    HOST_CHECK(Error == ERROR_BAD_NET_NAME && Prompts == 0 && Maps == 1 && Unmaps == 1);
    ShareError = ERROR_ACCESS_DENIED;
    Error = Connect(Plain, Good, CONNECT_INTERACTIVE, NULL, 0);
    HOST_CHECK(Error == WN_CANCEL && Prompts == 1 && Reasons[0] == ERROR_ACCESS_DENIED && Unmaps == 1);
    ShareError = NO_ERROR;

    EngineAttached = FALSE;
    Error = Connect(NULL, NULL, CONNECT_INTERACTIVE, Right, 1);
    HOST_CHECK(Error == WN_NO_NETWORK && Prompts == 0);
    return HOST_CHECK_DONE();
}
