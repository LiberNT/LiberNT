/*
 * PROJECT:     LiberNT net command
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     NET USE: connect to shared resources, list the connections and disconnect
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "net.h"

#define PROFILE_KEY    L"Software\\Microsoft\\Windows NT\\CurrentVersion\\Network\\Persistent Connections"
#define PROFILE_VALUE  L"SaveConnections"
#define REMOTE_COLUMN  25

static BOOL RememberConnections(VOID)
{
    WCHAR Value[8];
    DWORD Size = sizeof(Value);

    return RegGetValueW(HKEY_CURRENT_USER, PROFILE_KEY, PROFILE_VALUE, RRF_RT_REG_SZ, NULL, Value, &Size) != ERROR_SUCCESS ||
           _wcsicmp(Value, L"no") != 0;
}

static DWORD SetRememberConnections(BOOL Remember)
{
    PCWSTR Value = Remember ? L"yes" : L"no";

    return RegSetKeyValueW(HKEY_CURRENT_USER, PROFILE_KEY, PROFILE_VALUE, REG_SZ, Value,
                           (DWORD)((wcslen(Value) + 1) * sizeof(WCHAR)));
}

static DWORD AddConnections(DWORD Scope, PUSE_LIST List)
{
    DWORD Error, Size = 0x4000, Count, Index, Known;
    LPNETRESOURCEW Buffer, Larger;
    PUSE_ENTRY Entry;
    HANDLE Enum;

    Error = WNetOpenEnumW(Scope, RESOURCETYPE_ANY, 0, NULL, &Enum);
    if (Error != NO_ERROR)
        return Error == ERROR_NO_NETWORK ? NO_ERROR : Error;
    Buffer = HeapAlloc(GetProcessHeap(), 0, Size);
    if (Buffer == NULL)
        Error = ERROR_NOT_ENOUGH_MEMORY;
    while (Error == NO_ERROR)
    {
        DWORD Needed = Size;

        Count = (DWORD)-1;
        Error = WNetEnumResourceW(Enum, &Count, Buffer, &Needed);
        if (Error == ERROR_MORE_DATA && Needed > Size)
        {
            Larger = HeapReAlloc(GetProcessHeap(), 0, Buffer, Needed);
            Error = Larger != NULL ? NO_ERROR : ERROR_NOT_ENOUGH_MEMORY;
            if (Larger != NULL)
            {
                Buffer = Larger;
                Size = Needed;
            }
            continue;
        }
        for (Index = 0; Error == NO_ERROR && Index < Count; Index++)
        {
            PCWSTR Local = Buffer[Index].lpLocalName != NULL ? Buffer[Index].lpLocalName : L"";

            for (Known = 0; Scope == RESOURCE_REMEMBERED && Known < List->Count; Known++)
            {
                if (_wcsicmp(List->Entries[Known].Local, Local) == 0)
                    break;
            }
            if ((Scope == RESOURCE_REMEMBERED && (Known < List->Count || Local[0] == 0)) ||
                Buffer[Index].lpRemoteName == NULL)
            {
                continue;
            }
            if (List->Count == ARRAYSIZE(List->Entries))
            {
                Error = ERROR_NOT_ENOUGH_MEMORY;
                break;
            }
            Entry = &List->Entries[List->Count++];
            Entry->Connected = Scope == RESOURCE_CONNECTED;
            StringCchCopyW(Entry->Local, ARRAYSIZE(Entry->Local), Local);
            StringCchCopyW(Entry->Remote, ARRAYSIZE(Entry->Remote), Buffer[Index].lpRemoteName);
            StringCchCopyW(Entry->Provider, ARRAYSIZE(Entry->Provider),
                           Buffer[Index].lpProvider != NULL ? Buffer[Index].lpProvider : L"");
        }
    }
    HeapFree(GetProcessHeap(), 0, Buffer);
    WNetCloseEnum(Enum);
    return Error == ERROR_NO_MORE_ITEMS ? NO_ERROR : Error;
}

static int __cdecl CompareEntries(const void *Left, const void *Right)
{
    const USE_ENTRY *First = Left, *Second = Right;

    if ((First->Local[0] == 0) != (Second->Local[0] == 0))
        return First->Local[0] == 0 ? 1 : -1;
    return _wcsicmp(First->Local[0] != 0 ? First->Local : First->Remote,
                    Second->Local[0] != 0 ? Second->Local : Second->Remote);
}

/* the connections of the user, the drives first; the caller frees *List with HeapFree */
DWORD GetConnections(PUSE_LIST *List, BOOL Remembered)
{
    DWORD Error;

    *List = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(**List));
    if (*List == NULL)
        return ERROR_NOT_ENOUGH_MEMORY;
    Error = AddConnections(RESOURCE_CONNECTED, *List);
    if (Error == NO_ERROR && Remembered)
        Error = AddConnections(RESOURCE_REMEMBERED, *List);
    if (Error != NO_ERROR)
    {
        HeapFree(GetProcessHeap(), 0, *List);
        *List = NULL;
        return Error;
    }
    qsort((*List)->Entries, (*List)->Count, sizeof((*List)->Entries[0]), CompareEntries);
    return NO_ERROR;
}

static DWORD StatusMessage(const USE_ENTRY *Entry, DWORD Status)
{
    if (!Entry->Connected)
        return 4728;
    switch (Status)
    {
        case USE_PAUSED:
            return 4717;
        case USE_SESSLOST:
            return 4718;
        case USE_NETERR:
            return 4719;
        case USE_CONN:
            return 4720;
        case USE_RECONN:
            return 4721;
        default:
            return 4715;
    }
}

static PUSE_INFO_1 GetUse(const USE_ENTRY *Entry)
{
    PUSE_INFO_1 Info = NULL;

    if (!Entry->Connected || NetUseGetInfo(NULL, (LMSTR)(Entry->Local[0] != 0 ? Entry->Local : Entry->Remote), 1,
                                           (LPBYTE *)&Info) != NERR_Success)
    {
        return NULL;
    }
    return Info;
}

static INT Finish(DWORD Error)
{
    PrintErrorMessage(Error);
    return Error == NO_ERROR ? 0 : 2;
}

static INT Syntax(PCWSTR Option)
{
    if (Option != NULL)
    {
        PrintMessageStringV(3506, Option);
        ConPuts(StdOut, L"\n");
    }
    PrintMessageString(4381);
    ConPuts(StdOut, L"\n");
    PrintNetMessage(MSG_USE_SYNTAX);
    if (Option != NULL)
    {
        PrintMessageStringV(3514, L"3506");
        ConPuts(StdOut, L"\n");
    }
    return 1;
}

static INT ListConnections(VOID)
{
    PUSE_LIST List;
    PUSE_INFO_1 Info;
    DWORD Error, Index;

    Error = GetConnections(&List, TRUE);
    if (Error != NO_ERROR)
        return Finish(Error);
    PrintMessageString(RememberConnections() ? 3676 : 3677);
    ConPuts(StdOut, L"\n");
    if (List->Count == 0)
    {
        PrintMessageString(3683);
        ConPuts(StdOut, L"\n");
        HeapFree(GetProcessHeap(), 0, List);
        return 0;
    }
    ConPuts(StdOut, L"\n");
    PrintMessageString(4714);
    ConPuts(StdOut, L"\n");
    PrintPadding(L'-', 79);
    ConPuts(StdOut, L"\n");
    for (Index = 0; Index < List->Count; Index++)
    {
        const USE_ENTRY *Entry = &List->Entries[Index];

        Info = GetUse(Entry);
        PrintPaddedMessageString(StatusMessage(Entry, Info != NULL ? Info->ui1_status : USE_OK), 13);
        if (Info != NULL)
            NetApiBufferFree(Info);
        if (wcslen(Entry->Remote) > REMOTE_COLUMN)
            ConPrintf(StdOut, L"%-10s%s \n%48s%s\n", Entry->Local, Entry->Remote, L"", Entry->Provider);
        else
            ConPrintf(StdOut, L"%-10s%-26s%s\n", Entry->Local, Entry->Remote, Entry->Provider);
    }
    HeapFree(GetProcessHeap(), 0, List);
    return Finish(NO_ERROR);
}

static VOID PrintField(DWORD Message)
{
    PrintPaddedMessageString(Message, 18);
}

static INT ShowConnection(PCWSTR Local)
{
    PUSE_LIST List;
    PUSE_INFO_1 Info;
    DWORD Error, Index;

    Error = GetConnections(&List, TRUE);
    if (Error != NO_ERROR)
        return Finish(Error);
    for (Index = 0; Index < List->Count && _wcsicmp(List->Entries[Index].Local, Local) != 0; Index++)
        ;
    if (Index == List->Count)
    {
        HeapFree(GetProcessHeap(), 0, List);
        return Finish(ERROR_NOT_CONNECTED);
    }
    Info = GetUse(&List->Entries[Index]);
    PrintField(4723);
    ConPrintf(StdOut, L"%s\n", List->Entries[Index].Local);
    PrintField(4724);
    ConPrintf(StdOut, L"%s\n", List->Entries[Index].Remote);
    PrintField(4725);
    PrintMessageString(4710);
    ConPuts(StdOut, L"\n");
    PrintField(4722);
    PrintMessageString(StatusMessage(&List->Entries[Index], Info != NULL ? Info->ui1_status : USE_OK));
    ConPuts(StdOut, L"\n");
    PrintField(4726);
    ConPrintf(StdOut, L"%lu\n", Info != NULL ? Info->ui1_refcount : 0);
    PrintField(4727);
    ConPrintf(StdOut, L"%lu\n", Info != NULL ? Info->ui1_usecount : 0);
    if (Info != NULL)
        NetApiBufferFree(Info);
    HeapFree(GetProcessHeap(), 0, List);
    return Finish(NO_ERROR);
}

/* the question of message Id, answered with No unless the user says otherwise */
BOOL Confirm(DWORD Id)
{
    WCHAR Choices[32] = L"", Yes[8] = L"", Answer[16];
    DWORD Mode;

    FormatMessageW(FORMAT_MESSAGE_FROM_HMODULE | FORMAT_MESSAGE_IGNORE_INSERTS, hModuleNetMsg, 4341, 0, Choices,
                   ARRAYSIZE(Choices), NULL);
    FormatMessageW(FORMAT_MESSAGE_FROM_HMODULE | FORMAT_MESSAGE_IGNORE_INSERTS, hModuleNetMsg, 4344, 0, Yes,
                   ARRAYSIZE(Yes), NULL);
    PrintMessageStringV(Id, Choices);
    if (!GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), &Mode))
    {
        ConPuts(StdOut, L"\n");
        PrintMessageString(3757);
        return FALSE;
    }
    ReadFromConsole(Answer, ARRAYSIZE(Answer), TRUE);
    return Answer[0] != 0 && towupper(Answer[0]) == towupper(Yes[0]);
}

static INT Disconnect(PWSTR Name, BOOL Yes, BOOL No)
{
    DWORD Error;

    Error = WNetCancelConnection2W(Name, CONNECT_UPDATE_PROFILE, FALSE);
    if (Error == ERROR_OPEN_FILES || Error == ERROR_DEVICE_IN_USE)
    {
        PrintMessageStringV(3691, Name);
        ConPuts(StdOut, L"\n");
        if (No)
            return 2;
        if (!Yes && !Confirm(5289))
            return -1;
        Error = WNetCancelConnection2W(Name, CONNECT_UPDATE_PROFILE, TRUE);
    }
    if (Error != NO_ERROR)
        return Finish(Error);
    PrintMessageStringV(4650, Name);
    ConPuts(StdOut, L"\n");
    return 0;
}

static INT DisconnectAll(BOOL Yes, BOOL No)
{
    PUSE_LIST List;
    DWORD Error, Index, Result = NO_ERROR;

    Error = GetConnections(&List, TRUE);
    if (Error != NO_ERROR)
        return Finish(Error);
    if (List->Count == 0)
    {
        PrintMessageString(3683);
        ConPuts(StdOut, L"\n");
        HeapFree(GetProcessHeap(), 0, List);
        return 0;
    }
    PrintMessageString(3670);
    ConPuts(StdOut, L"\n");
    for (Index = 0; Index < List->Count; Index++)
        ConPrintf(StdOut, L"    %-16s%s\n", List->Entries[Index].Local, List->Entries[Index].Remote);
    PrintMessageString(3671);
    ConPuts(StdOut, L"\n");
    if (No || (!Yes && !Confirm(5284)))
    {
        HeapFree(GetProcessHeap(), 0, List);
        return No ? 2 : -1;
    }
    for (Index = 0; Index < List->Count; Index++)
    {
        const USE_ENTRY *Entry = &List->Entries[Index];

        Error = WNetCancelConnection2W(Entry->Local[0] != 0 ? Entry->Local : Entry->Remote, CONNECT_UPDATE_PROFILE, TRUE);
        if (Error != NO_ERROR)
            Result = Error;
    }
    HeapFree(GetProcessHeap(), 0, List);
    return Finish(Result);
}

static INT Connect(PWSTR Local, PWSTR Remote, PWSTR Password, PWSTR User, BOOL Remember, BOOL SaveLogon)
{
    NETRESOURCEW Resource = { 0 };
    WCHAR Typed[PWLEN + 1], Access[MAX_PATH];
    DWORD Error, Result = 0, Size = ARRAYSIZE(Access), Flags = CONNECT_INTERACTIVE | CONNECT_COMMANDLINE;
    BOOL AnyDrive = Local != NULL && wcscmp(Local, L"*") == 0;

    if (Password != NULL && wcscmp(Password, L"*") == 0)
    {
        PrintMessageStringV(4357, Remote);
        ReadFromConsole(Typed, ARRAYSIZE(Typed), FALSE);
        ConPuts(StdOut, L"\n");
        Password = Typed;
    }
    Resource.dwType = AnyDrive || Local != NULL ? RESOURCETYPE_DISK : RESOURCETYPE_ANY;
    Resource.lpLocalName = AnyDrive ? NULL : Local;
    Resource.lpRemoteName = Remote;
    if (AnyDrive)
        Flags |= CONNECT_REDIRECT;
    if (Remember && Local != NULL)
        Flags |= CONNECT_UPDATE_PROFILE;
    if (SaveLogon)
        Flags |= CONNECT_CMD_SAVECRED;
    Error = WNetUseConnectionW(NULL, &Resource, Password, User, Flags, Access, &Size, &Result);
    SecureZeroMemory(Typed, sizeof(Typed));
    if (Error == NO_ERROR && AnyDrive)
    {
        PrintMessageStringV(3919, Access, Remote);
        ConPuts(StdOut, L"\n");
    }
    return Finish(Error);
}

static BOOL IsDrive(PCWSTR Name)
{
    return iswalpha(Name[0]) && Name[1] == L':' && Name[2] == 0;
}

INT cmdUse(INT argc, WCHAR **argv)
{
    PWSTR Names[3] = { NULL }, Local = NULL, Remote, Password, User = NULL;
    BOOL Delete = FALSE, Yes = FALSE, No = FALSE, SaveLogon = FALSE, Remember = RememberConnections(), SetRemember = FALSE;
    INT Count = 0, Index;
    DWORD Error;

    for (Index = 2; Index < argc; Index++)
    {
        PWSTR Argument = argv[Index];

        if (Argument[0] != L'/')
        {
            if (Count == ARRAYSIZE(Names))
                return Syntax(NULL);
            Names[Count++] = Argument;
        }
        else if (_wcsicmp(Argument, L"/?") == 0)
            return Syntax(NULL);
        else if (_wcsicmp(Argument, L"/help") == 0)
        {
            Syntax(NULL);
            PrintNetMessage(MSG_USE_HELP);
            return 1;
        }
        else if (_wcsicmp(Argument, L"/delete") == 0 || _wcsicmp(Argument, L"/d") == 0)
            Delete = TRUE;
        else if (_wcsicmp(Argument, L"/yes") == 0 || _wcsicmp(Argument, L"/y") == 0)
            Yes = TRUE;
        else if (_wcsicmp(Argument, L"/no") == 0 || _wcsicmp(Argument, L"/n") == 0)
            No = TRUE;
        else if (_wcsicmp(Argument, L"/savecred") == 0)
            SaveLogon = TRUE;
        else if (_wcsnicmp(Argument, L"/user:", 6) == 0)
            User = Argument + 6;
        else if (_wcsicmp(Argument, L"/persistent:yes") == 0 || _wcsicmp(Argument, L"/persistent:no") == 0)
        {
            Remember = _wcsicmp(Argument, L"/persistent:yes") == 0;
            SetRemember = TRUE;
        }
        else
            return Syntax(_wcsupr(Argument));
    }

    if (Yes && No)
        return Finish(3510);
    if (Delete)
    {
        if (Count != 1)
            return Syntax(NULL);
        if (wcscmp(Names[0], L"*") == 0)
            return DisconnectAll(Yes, No);
        return Disconnect(Names[0], Yes, No);
    }
    if (SetRemember)
    {
        Error = SetRememberConnections(Remember);
        if (Error != NO_ERROR || Count == 0)
            return Finish(Error);
    }
    if (Count == 0)
        return ListConnections();
    if (IsDrive(Names[0]) || wcscmp(Names[0], L"*") == 0)
        Local = _wcsupr(Names[0]);
    if (Local != NULL && Count == 1)
        return Local[0] == L'*' ? Syntax(NULL) : ShowConnection(Local);
    Remote = Names[Local != NULL ? 1 : 0];
    Password = Names[Local != NULL ? 2 : 1];
    if (Local == NULL && Count == 3)
        return Syntax(NULL);
    if (SaveLogon && (Password != NULL || User != NULL))
        return Finish(3510);
    return Connect(Local, Remote, Password, User, Remember, SaveLogon);
}
