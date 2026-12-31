/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A connection to a share asks for an account when, and only when, another account can help
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <windef.h>
#include <winbase.h>
#include <winnetwk.h>
#include <lmcons.h>
#include <lmerr.h>
#include <lmapibuf.h>
#include <lmshare.h>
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
static WCHAR OfferedUser[64];
static ULONG TypedCount, Prompts, ConsolePrompts, Logons, Maps, Saves, Unmaps;
static DWORD Reasons[8], ServerError, ShareError, LastError;
static WCHAR PromptServer[64], MapRequest[256], SavedUser[64], SavedPassword[64], SavedTarget[64];
static PCWSTR UsedShare;
static PCWSTR Mapping;                      /* the engine's answer for Z: */
static BOOL LastHadUser, LastHadPassword, EngineAttached, GiveUpLate, NewServer;
static LONG KnownInUse;
static ULONG Searches;

/* the server knows nasuser with the password "right" */
static DWORD SmbcCtlExecuteWait(PCWSTR Request, PWSTR Reply, ULONG ReplySize, PULONG ReplyChars, ULONG TimeoutMs)
{
    static SMBC_LOGON Logon;
    DWORD Error = NO_ERROR;

    if (!wcscmp(Request, L"SEARCH"))
        Searches++;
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
            Error = !_wcsicmp(Logon.Share, L"IPC$") || (UsedShare != NULL && !_wcsicmp(Logon.Share, UsedShare)) ? ERROR_LOGON_FAILURE : ERROR_INVALID_PASSWORD;
    }
    else if (!wcsncmp(Request, L"MAP|", 4))
    {
        Maps++;
        wcscpy(MapRequest, Request);
    }
    else if (!wcsncmp(Request, L"UNMAP|", 6))
        Unmaps++;
    else if (!wcscmp(Request, L"SEARCH"))
        NewServer = TRUE;
    else if (!wcsncmp(Request, L"GET|", 4))
    {
        if (Mapping != NULL && (Mapping[0] == L'|' || !wcscmp(Request, L"GET|Z:")))
        {
            wcscpy(Reply, Mapping);
            *ReplyChars = (ULONG)wcslen(Reply) + 1;
            return NO_ERROR;
        }
        Error = ERROR_NOT_CONNECTED;
    }
    else
        HOST_CHECK(FALSE);
    if (Error == NO_ERROR)
        wcscpy(Reply, L"OK|0");
    else
        _snwprintf(Reply, ReplySize, L"ERR|%u", (unsigned)Error);
    *ReplyChars = (ULONG)wcslen(Reply) + 1;
    return NO_ERROR;
}

const char *wine_dbgstr_wn(const WCHAR *String, int Count) { return ""; }
int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File, const char *Function,
                const int Line, const char *Format, ...)
{
    return 0;
}

/* the windows of the logon hear of a letter that came or went, once it has */
static WCHAR Heard[64];

BOOL WINAPI DefineDosDeviceW(DWORD Flags, LPCWSTR Device, LPCWSTR Target)
{
    HOST_CHECK((Flags & ~DDD_REMOVE_DEFINITION) == DDD_LUID_BROADCAST_DRIVE && Target == NULL);
    HOST_CHECK((Flags & DDD_REMOVE_DEFINITION) ? Unmaps == 1 : Maps == 1);
    wcscat(Heard, (Flags & DDD_REMOVE_DEFINITION) ? L"-" : L"+");
    wcscat(Heard, Device);
    return TRUE;
}

DWORD WINAPI GetFileAttributesW(LPCWSTR Name)
{
    LastError = ShareError;
    return ShareError == NO_ERROR ? FILE_ATTRIBUTE_DIRECTORY : INVALID_FILE_ATTRIBUTES;
}

DWORD WINAPI GetLastError(VOID) { return LastError; }

/* the window tries what is typed itself, until a try succeeds, another account cannot help or nothing more is typed */
static DWORD WINAPI Window(HWND Owner, PCWSTR Target, PCWSTR User, DWORD Error, BOOL Save, PLNT_LOGON_ATTEMPT Attempt,
                           PVOID Context)
{
    const TYPED *Entry;
    BOOL Retry = TRUE;

    HOST_CHECK(Owner == (HWND)0x1234 && !Save);
    wcscpy(PromptServer, Target);
    wcscpy(OfferedUser, User);
    while (Retry)
    {
        HOST_CHECK(Prompts < ARRAYSIZE(Reasons));
        Reasons[Prompts] = Error;
        if (Prompts++ >= TypedCount)
            return ERROR_CANCELLED;
        Entry = &Typed[Prompts - 1];
        Retry = FALSE;
        Error = Attempt(Context, Entry->User, Entry->Password, Entry->Save, &Retry);
        HOST_CHECK(Error != NO_ERROR || !Retry);
    }
    return GiveUpLate ? ERROR_CANCELLED : Error;
}

HMODULE WINAPI LoadLibraryW(LPCWSTR Name) { HOST_CHECK(!wcscmp(Name, L"credui.dll")); return (HMODULE)1; }
BOOL WINAPI FreeLibrary(HMODULE Module) { return TRUE; }

static DWORD WINAPI CommandLinePrompt(PCWSTR Target, PCtxtHandle Reserved, DWORD Error, PWSTR User, ULONG UserChars,
                                      PWSTR Password, ULONG PasswordChars, BOOL *Save, DWORD Flags)
{
    HOST_CHECK((Flags & (CREDUI_FLAGS_DO_NOT_PERSIST | CREDUI_FLAGS_EXCLUDE_CERTIFICATES)) ==
               (CREDUI_FLAGS_DO_NOT_PERSIST | CREDUI_FLAGS_EXCLUDE_CERTIFICATES));
    HOST_CHECK(!(Flags & (CREDUI_FLAGS_ALWAYS_SHOW_UI | CREDUI_FLAGS_SHOW_SAVE_CHECK_BOX)) && Password[0] == 0);
    wcscpy(OfferedUser, User);
    ConsolePrompts++;
    Reasons[Prompts] = Error;
    if (Prompts++ >= TypedCount)
        return ERROR_CANCELLED;
    wcscpy(User, Typed[Prompts - 1].User);
    wcscpy(Password, Typed[Prompts - 1].Password);
    *Save = Typed[Prompts - 1].Save;
    return NO_ERROR;
}

FARPROC WINAPI GetProcAddress(HMODULE Module, LPCSTR Name)
{
    if (!strcmp(Name, "CredUICmdLinePromptForCredentialsW"))
        return (FARPROC)CommandLinePrompt;
    HOST_CHECK(!strcmp(Name, LNT_LOGON_PROMPT_ENTRY));
    return (FARPROC)Window;
}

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

static PCWSTR Known;                        /* the user name saved for the server */

BOOL WINAPI CredReadW(LPCWSTR Target, DWORD Type, DWORD Flags, PCREDENTIALW *Credential)
{
    static CREDENTIALW Record;

    HOST_CHECK(!wcscmp(Target, L"nas") && Type == CRED_TYPE_DOMAIN_PASSWORD && Flags == 0);
    LastError = ERROR_NOT_FOUND;
    if (Known == NULL)
        return FALSE;
    Record.UserName = (PWSTR)Known;
    *Credential = &Record;
    KnownInUse++;
    return TRUE;
}

VOID WINAPI CredFree(PVOID Buffer) { KnownInUse--; }

static SHARE_INFO_1 ServerShares[] =
{
    { (PWSTR)L"data", STYPE_DISKTREE, (PWSTR)L"" }, { (PWSTR)L"Movies & TV", STYPE_DISKTREE, (PWSTR)L"films" },
    { (PWSTR)L"laser", STYPE_PRINTQ, (PWSTR)L"" }, { (PWSTR)L"C$", STYPE_DISKTREE | STYPE_SPECIAL, (PWSTR)L"" },
    { (PWSTR)L"hidden$", STYPE_DISKTREE, (PWSTR)L"" }, { (PWSTR)L"IPC$", STYPE_IPC | STYPE_SPECIAL, (PWSTR)L"" },
};
static ULONG ShareBuffers, Enumerations;

HANDLE WINAPI GetProcessHeap(VOID) { return (HANDLE)1; }
LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Bytes)
{
    HOST_CHECK(Flags == HEAP_ZERO_MEMORY);
    Enumerations++;
    return calloc(1, Bytes);
}
BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Memory) { Enumerations--; free(Memory); return TRUE; }

ULONG SmbcServersSnapshot(PSMBC_SERVER_ENTRY Entries, ULONG Max, PULONG Total)
{
    wcscpy(Entries[0].Name, L"NAS");
    wcscpy(Entries[0].Comment, L"");
    if (NewServer)
        wcscpy(Entries[1].Name, L"FOUND");
    return *Total = NewServer ? 2 : 1;
}

NET_API_STATUS WINAPI NetShareEnum(LMSTR Server, DWORD Level, LPBYTE *Buffer, DWORD Preferred, LPDWORD Read, LPDWORD Total,
                                   LPDWORD Resume)
{
    HOST_CHECK(!wcscmp(Server, L"\\\\nas") && Level == 1 && Preferred == MAX_PREFERRED_LENGTH);
    if (ShareError != NO_ERROR)
        return ShareError;
    ShareBuffers++;
    *Buffer = (LPBYTE)ServerShares;
    *Read = *Total = ARRAYSIZE(ServerShares);
    return NERR_Success;
}

NET_API_STATUS WINAPI NetApiBufferFree(LPVOID Buffer)
{
    HOST_CHECK(Buffer == ServerShares);
    ShareBuffers--;
    return NERR_Success;
}

static void CheckShares(DWORD Type, PCWSTR Expected)
{
    static WCHAR Remote[] = L"\\\\nas";
    NETRESOURCEW Resource = { 0 }, *Entry;
    WCHAR Seen[256] = L"";
    BYTE Buffer[128 + sizeof(NETRESOURCEW)];
    HANDLE Enum = NULL;
    DWORD Count, Size, Error;

    Resource.lpRemoteName = Remote;
    Resource.dwUsage = RESOURCEUSAGE_CONTAINER;
    Error = NPOpenEnum(RESOURCE_GLOBALNET, Type, 0, &Resource, &Enum);
    HOST_CHECK_MSG(Error == WN_SUCCESS, "the shares of a server: %u", (unsigned)Error);
    if (Error != WN_SUCCESS)
        return;
    for (;;)
    {
        Count = (DWORD)-1;
        Size = sizeof(Buffer);
        Error = NPEnumResource(Enum, &Count, Buffer, &Size);
        if (Error != WN_SUCCESS)
            break;
        for (Entry = (NETRESOURCEW *)Buffer; Count != 0; Count--, Entry++)
        {
            HOST_CHECK(Entry->dwScope == RESOURCE_GLOBALNET && Entry->dwDisplayType == RESOURCEDISPLAYTYPE_SHARE &&
                       Entry->dwUsage == RESOURCEUSAGE_CONNECTABLE && Entry->lpLocalName == NULL);
            HOST_CHECK(!wcscmp(Entry->lpProvider, L"Microsoft Windows Network"));
            HOST_CHECK(Entry->dwType == (wcsstr(Entry->lpRemoteName, L"laser") ? RESOURCETYPE_PRINT : RESOURCETYPE_DISK));
            wcscat(Seen, Entry->lpRemoteName);
            wcscat(Seen, L"=");
            wcscat(Seen, Entry->lpComment);
            wcscat(Seen, L";");
        }
    }
    HOST_CHECK(Error == WN_NO_MORE_ENTRIES);
    HOST_CHECK_MSG(!wcscmp(Seen, Expected), "type %u lists other shares", (unsigned)Type);
    NPCloseEnum(Enum);
    HOST_CHECK(ShareBuffers == 0 && Enumerations == 0);
}

/* what the search finds is in the list that asked for it; without the engine the list has what was known */
static void CheckServers(BOOL Attached, ULONG Expected)
{
    BYTE Buffer[1024 + 4 * sizeof(NETRESOURCEW)];
    HANDLE Enum = NULL;
    DWORD Count = (DWORD)-1, Size = sizeof(Buffer);
    BOOL Before = EngineAttached;

    EngineAttached = Attached;
    NewServer = FALSE;
    Searches = 0;
    HOST_CHECK(NPOpenEnum(RESOURCE_GLOBALNET, RESOURCETYPE_DISK, 0, NULL, &Enum) == WN_SUCCESS);
    HOST_CHECK(Searches == 1);
    HOST_CHECK(NPEnumResource(Enum, &Count, Buffer, &Size) == WN_SUCCESS && Count == Expected);
    NPCloseEnum(Enum);
    HOST_CHECK(Searches == 1 && Enumerations == 0);
    EngineAttached = Before;
    NewServer = FALSE;
}

static DWORD ConnectServer(DWORD Flags, const TYPED *Answers, ULONG Count)
{
    static WCHAR Remote[] = L"\\\\nas\\ipc$";
    NETRESOURCEW Resource = { 0 };
    DWORD Error;

    Resource.lpRemoteName = Remote;
    Typed = Answers;
    TypedCount = Count;
    Prompts = ConsolePrompts = Logons = Maps = Saves = Unmaps = 0;
    ShareError = ERROR_BAD_NET_NAME;
    Error = NPAddConnection3((HWND)0x1234, &Resource, NULL, NULL, Flags);
    ShareError = NO_ERROR;
    return Error;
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
    Prompts = ConsolePrompts = Logons = Maps = Saves = Unmaps = 0;
    return NPAddConnection3((HWND)0x1234, &Resource, Password, User, Flags);
}

BOOLEAN WINAPI GetUserNameExW(EXTENDED_NAME_FORMAT Format, LPWSTR Buffer, PULONG Size)
{
    HOST_CHECK(Format == NameSamCompatible && *Size >= 10);
    wcscpy(Buffer, L"PC\\tester");
    *Size = 9;
    return TRUE;
}

/* the sizes are Windows 11's: the one needed comes back with "more data" only */
static VOID CheckUser(VOID)
{
    static WCHAR Upper[] = L"Z:", Lower[] = L"z:", Other[] = L"Q:", Share[] = L"\\\\nas\\data";
    static WCHAR ShareUpper[] = L"\\\\NAS\\Data", ShareSlash[] = L"\\\\nas\\data\\";
    static WCHAR Folder[] = L"\\\\nas\\data\\folder", Server[] = L"\\\\nas";
    WCHAR User[16];
    DWORD Size = 16;

    Mapping = L"Z:|\\\\nas\\data|nasuser|1|0|0|1";
    HOST_CHECK(NPGetUser(Upper, User, &Size) == WN_SUCCESS && Size == 16 && !wcscmp(User, L"nasuser"));
    HOST_CHECK(NPGetUser(Lower, User, &Size) == WN_SUCCESS && !wcscmp(User, L"nasuser"));
    Size = 8;
    HOST_CHECK(NPGetUser(Upper, User, &Size) == WN_SUCCESS && Size == 8);
    Size = 7;
    User[0] = L'x';
    HOST_CHECK(NPGetUser(Upper, User, &Size) == WN_MORE_DATA && Size == 8 && User[0] == L'x');
    Size = 16;
    HOST_CHECK(NPGetUser(Other, User, &Size) == WN_NOT_CONNECTED && Size == 16);
    HOST_CHECK(NPGetUser(Share, User, &Size) == WN_NOT_CONNECTED && Size == 16);
    HOST_CHECK(NPGetUser(NULL, User, &Size) == WN_BAD_POINTER && NPGetUser(Upper, User, NULL) == WN_BAD_POINTER);
    Size = 0;
    HOST_CHECK(NPGetUser(Upper, NULL, &Size) == WN_MORE_DATA && Size == 8);
    Mapping = L"Z:|\\\\nas\\data||1|0|0|1";
    Size = 16;
    HOST_CHECK(NPGetUser(Upper, User, &Size) == WN_SUCCESS && !wcscmp(User, L"PC\\tester"));
    HOST_CHECK(NPGetUser(Upper, NULL, &Size) == WN_SUCCESS && Size == 16);

    /* a share without a letter: the exact name only */
    Mapping = L"|\\\\nas\\data|nasuser|0|0|0|1";
    HOST_CHECK(NPGetUser(Share, User, &Size) == WN_SUCCESS && Size == 16 && !wcscmp(User, L"nasuser"));
    HOST_CHECK(NPGetUser(ShareUpper, User, &Size) == WN_SUCCESS && !wcscmp(User, L"nasuser"));
    HOST_CHECK(NPGetUser(ShareSlash, User, &Size) == WN_NOT_CONNECTED && Size == 16);
    HOST_CHECK(NPGetUser(Folder, User, &Size) == WN_NOT_CONNECTED);
    HOST_CHECK(NPGetUser(Server, User, &Size) == WN_NOT_CONNECTED);
    HOST_CHECK(NPGetUser(ShareUpper, NULL, &Size) == WN_SUCCESS && Size == 16);
    Size = 3;
    HOST_CHECK(NPGetUser(Share, NULL, &Size) == WN_MORE_DATA && Size == 8);
    Mapping = NULL;
    Size = 16;
    HOST_CHECK(NPGetUser(Share, User, &Size) == WN_NOT_CONNECTED);
}

static VOID CheckHeard(VOID)
{
    static const TYPED Right[] = { { L"nasuser", L"right", FALSE } };
    static WCHAR User[] = L"nasuser", Good[] = L"right", Letter[] = L"z:", Share[] = L"\\\\nas\\data";

    Heard[0] = 0;
    HOST_CHECK(Connect(User, Good, 0, Right, 1) == WN_SUCCESS && !wcscmp(Heard, L"+Z:"));
    Heard[0] = 0;
    HOST_CHECK(Connect(User, NULL, CONNECT_DEFERRED, Right, 1) == WN_SUCCESS && !wcscmp(Heard, L"+Z:"));
    Heard[0] = 0;
    Unmaps = 0;
    HOST_CHECK(NPCancelConnection(Letter, FALSE) == WN_SUCCESS && !wcscmp(Heard, L"-Z:"));
    Heard[0] = 0;
    HOST_CHECK(NPCancelConnection(Share, FALSE) == WN_SUCCESS && Heard[0] == 0);
    HOST_CHECK(ConnectServer(CONNECT_INTERACTIVE, Right, 1) == WN_SUCCESS && Heard[0] == 0);
    ShareError = ERROR_BAD_NET_NAME;
    HOST_CHECK(Connect(User, Good, 0, Right, 1) == ERROR_BAD_NET_NAME && Heard[0] == 0);
    ShareError = NO_ERROR;
}

/* mpr asks for the size without a buffer first */
static VOID CheckConnection(VOID)
{
    WCHAR Local[] = L"Z:", Name[32];
    DWORD Size = 0, Error;

    Mapping = L"Z:|\\\\nas\\data|nasuser|1|0|0|1";
    Error = NPGetConnection(Local, NULL, &Size);
    HOST_CHECK_MSG(Error == WN_MORE_DATA && Size == 11, "%u, %u characters", (unsigned)Error, (unsigned)Size);
    Size--;
    Error = NPGetConnection(Local, Name, &Size);
    HOST_CHECK(Error == WN_MORE_DATA && Size == 11);
    Error = NPGetConnection(Local, Name, &Size);
    HOST_CHECK(Error == WN_SUCCESS && !wcscmp(Name, L"\\\\nas\\data"));
    Mapping = NULL;
}

int main(void)
{
    static const TYPED Right[] = { { L"nasuser", L"right", FALSE } };
    static const TYPED WrongThenRight[] = { { L"nasuser", L"wrong", TRUE }, { L"nasuser", L"right", TRUE } };
    static WCHAR User[] = L"NAS\\nasuser", Plain[] = L"nasuser", Good[] = L"right", Bad[] = L"wrong";
    DWORD Error;

    EngineAttached = TRUE;

    Error = Connect(NULL, NULL, 0, Right, 1);
    HOST_CHECK_MSG(Error == ERROR_INVALID_PASSWORD && Prompts == 0 && Maps == 0, "not interactive: %u, %u prompts",
                   (unsigned)Error, (unsigned)Prompts);
    HOST_CHECK(!LastHadUser && !LastHadPassword);

    Error = Connect(User, Bad, 0, Right, 1);
    HOST_CHECK_MSG(Error == ERROR_INVALID_PASSWORD && Prompts == 0 && LastHadUser && LastHadPassword, "wrong password: %u",
                   (unsigned)Error);
    Error = Connect(User, Bad, CONNECT_TEMPORARY, Right, 1);
    HOST_CHECK_MSG(Error == ERROR_INVALID_PASSWORD && Prompts == 0, "a temporary connection: %u", (unsigned)Error);
    UsedShare = L"other";
    Error = Connect(User, Bad, 0, Right, 1);
    HOST_CHECK_MSG(Error == ERROR_INVALID_PASSWORD && Prompts == 0, "another share was used: %u", (unsigned)Error);
    UsedShare = L"data";
    Error = Connect(User, Bad, 0, Right, 1);
    HOST_CHECK_MSG(Error == ERROR_LOGON_FAILURE && Prompts == 0, "wrong password for a used server: %u", (unsigned)Error);
    Error = Connect(User, Bad, CONNECT_TEMPORARY, Right, 1);
    HOST_CHECK_MSG(Error == ERROR_LOGON_FAILURE && Prompts == 0, "a used server, temporary: %u", (unsigned)Error);
    Error = Connect(NULL, NULL, CONNECT_INTERACTIVE, WrongThenRight, 2);
    HOST_CHECK(Error == WN_SUCCESS && Prompts == 2 && Reasons[0] == NO_ERROR && Reasons[1] == ERROR_LOGON_FAILURE);
    UsedShare = NULL;
    HOST_CHECK_MSG(!wcscmp(User, L"NAS\\nasuser") && !wcscmp(Bad, L"wrong"), "the caller's strings were changed");

    Error = Connect(Plain, Good, CONNECT_INTERACTIVE | CONNECT_UPDATE_PROFILE, Right, 1);
    HOST_CHECK(Error == WN_SUCCESS && Prompts == 0 && Logons == 1 && Maps == 1 && Saves == 0);
    HOST_CHECK(!wcscmp(MapRequest, L"MAP|Z:|\\\\nas\\data|nasuser|1"));

    Error = Connect(NULL, NULL, CONNECT_INTERACTIVE, Right, 1);
    HOST_CHECK_MSG(Reasons[0] == NO_ERROR, "the window blames an account that nobody gave: %u", (unsigned)Reasons[0]);
    HOST_CHECK_MSG(Error == WN_SUCCESS && Prompts == 1 && Maps == 1 && Saves == 0,
                   "one prompt: %u, %u prompts", (unsigned)Error, (unsigned)Prompts);
    HOST_CHECK(!wcscmp(PromptServer, L"nas"));

    Error = Connect(NULL, NULL, CONNECT_INTERACTIVE, WrongThenRight, 2);
    HOST_CHECK(Error == WN_SUCCESS && Prompts == 2 && Reasons[1] == ERROR_LOGON_FAILURE && Logons == 3 && Maps == 1);
    HOST_CHECK(Saves == 1 && !wcscmp(SavedTarget, L"nas") && !wcscmp(SavedUser, L"nasuser") && !wcscmp(SavedPassword, L"right"));

    Error = Connect(NULL, NULL, CONNECT_INTERACTIVE, WrongThenRight, 1);
    HOST_CHECK(Error == WN_CANCEL && Prompts == 2 && Maps == 0 && Saves == 0);

    /* the logon succeeds after the user has given up: nothing of it stays */
    GiveUpLate = TRUE;
    Error = Connect(NULL, NULL, CONNECT_INTERACTIVE, WrongThenRight, 2);
    HOST_CHECK_MSG(Error == WN_CANCEL && Maps == 1 && Unmaps == 1 && Saves == 0, "given up late: %u, %u maps, %u unmaps",
                   (unsigned)Error, (unsigned)Maps, (unsigned)Unmaps);
    GiveUpLate = FALSE;

    /* the account of a drive whose password is not known */
    Error = Connect(Plain, NULL, CONNECT_INTERACTIVE, Right, 1);
    HOST_CHECK(Error == WN_SUCCESS && Prompts == 1 && !wcscmp(OfferedUser, L"nasuser") && Reasons[0] == ERROR_LOGON_FAILURE);

    /* the password that was saved does not work any more: the window says so, about that account */
    Known = L"nasuser";
    Error = Connect(NULL, NULL, CONNECT_INTERACTIVE, Right, 1);
    HOST_CHECK_MSG(Error == WN_SUCCESS && Prompts == 1 && !wcscmp(OfferedUser, L"nasuser") && Reasons[0] == ERROR_LOGON_FAILURE,
                   "a saved account: %u, offered %ls, %u", (unsigned)Error, OfferedUser, (unsigned)Reasons[0]);
    Known = NULL;
    HOST_CHECK(KnownInUse == 0);

    Error = Connect(NULL, NULL, CONNECT_INTERACTIVE | CONNECT_PROMPT, Right, 1);
    HOST_CHECK(Error == WN_SUCCESS && Prompts == 1 && Reasons[0] == NO_ERROR && Logons == 1);

    /* the server itself: its IPC$ cannot be opened as a folder */
    Error = ConnectServer(CONNECT_TEMPORARY, Right, 1);
    HOST_CHECK_MSG(Error == ERROR_LOGON_FAILURE && Prompts == 0 && Maps == 0, "a server without an account: %u", (unsigned)Error);
    Error = ConnectServer(CONNECT_INTERACTIVE | CONNECT_TEMPORARY, WrongThenRight, 2);
    HOST_CHECK_MSG(Error == WN_SUCCESS && Prompts == 2 && Maps == 1 && Unmaps == 0, "a server: %u, %u prompts, %u unmaps",
                   (unsigned)Error, (unsigned)Prompts, (unsigned)Unmaps);

    CheckShares(RESOURCETYPE_DISK, L"\\\\nas\\data=;\\\\nas\\Movies & TV=films;");
    CheckShares(RESOURCETYPE_ANY, L"\\\\nas\\data=;\\\\nas\\Movies & TV=films;\\\\nas\\laser=;");
    CheckShares(RESOURCETYPE_PRINT, L"\\\\nas\\laser=;");

    /* a console asks once and says what became of it */
    Error = Connect(NULL, NULL, CONNECT_INTERACTIVE | CONNECT_COMMANDLINE, Right, 1);
    HOST_CHECK_MSG(Error == WN_SUCCESS && ConsolePrompts == 1 && Prompts == 1 && Saves == 0, "console: %u, %u prompts",
                   (unsigned)Error, (unsigned)ConsolePrompts);
    HOST_CHECK(OfferedUser[0] == 0);
    Error = Connect(Plain, NULL, CONNECT_INTERACTIVE | CONNECT_COMMANDLINE, WrongThenRight, 2);
    HOST_CHECK_MSG(Error == ERROR_INVALID_PASSWORD && ConsolePrompts == 1 && Maps == 0, "console, wrong: %u, %u prompts",
                   (unsigned)Error, (unsigned)ConsolePrompts);
    HOST_CHECK(!wcscmp(OfferedUser, L"nasuser"));
    Error = Connect(Plain, Bad, CONNECT_INTERACTIVE | CONNECT_COMMANDLINE, Right, 1);
    HOST_CHECK_MSG(Error == ERROR_INVALID_PASSWORD && Prompts == 0, "console, wrong password given: %u, %u prompts",
                   (unsigned)Error, (unsigned)Prompts);
    Error = Connect(NULL, NULL, CONNECT_INTERACTIVE | CONNECT_COMMANDLINE | CONNECT_CMD_SAVECRED, Right, 1);
    HOST_CHECK(Error == WN_SUCCESS && ConsolePrompts == 1 && Saves == 1 && !wcscmp(SavedTarget, L"nas"));
    Error = Connect(NULL, NULL, CONNECT_INTERACTIVE | CONNECT_COMMANDLINE | CONNECT_CMD_SAVECRED, WrongThenRight, 1);
    HOST_CHECK(Error == ERROR_INVALID_PASSWORD && Saves == 0);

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
    HOST_CHECK(Error == ERROR_BAD_NET_NAME && Prompts == 0 && Maps == 0 && Unmaps == 0);
    ShareError = ERROR_ACCESS_DENIED;
    Error = Connect(Plain, Good, CONNECT_INTERACTIVE, NULL, 0);
    HOST_CHECK(Error == WN_CANCEL && Prompts == 1 && Reasons[0] == ERROR_ACCESS_DENIED && Maps == 0 && Unmaps == 0);
    ShareError = NO_ERROR;

    CheckUser();
    CheckHeard();
    CheckConnection();

    /* a drive that comes back at sign-in: no server is asked, not even one that is away, and nobody is prompted */
    HOST_CHECK((NPGetCaps(WNNC_CONNECTION) & WNNC_CON_DEFER) != 0);
    ServerError = ERROR_BAD_NETPATH;
    ShareError = ERROR_BAD_NETPATH;
    Error = Connect(Plain, NULL, CONNECT_DEFERRED | CONNECT_UPDATE_PROFILE, Right, 1);
    HOST_CHECK_MSG(Error == WN_SUCCESS && Prompts == 0 && Logons == 0 && Maps == 1 && Unmaps == 0, "deferred: %u, %u logons",
                   (unsigned)Error, (unsigned)Logons);
    HOST_CHECK(!wcscmp(MapRequest, L"MAP|Z:|\\\\nas\\data|nasuser|1"));
    Error = Connect(NULL, NULL, CONNECT_DEFERRED, Right, 1);
    HOST_CHECK(Error == WN_SUCCESS && Logons == 0 && !wcscmp(MapRequest, L"MAP|Z:|\\\\nas\\data||0"));
    ServerError = ShareError = NO_ERROR;

    EngineAttached = FALSE;
    Error = Connect(NULL, NULL, CONNECT_DEFERRED, Right, 1);
    HOST_CHECK(Error == WN_NO_NETWORK);
    Error = Connect(NULL, NULL, CONNECT_INTERACTIVE, Right, 1);
    HOST_CHECK(Error == WN_NO_NETWORK && Prompts == 0);
    /* nothing above wanted the list of the servers */
    HOST_CHECK(Searches == 0);
    CheckServers(TRUE, 2);
    CheckServers(FALSE, 1);
    return HOST_CHECK_DONE();
}
