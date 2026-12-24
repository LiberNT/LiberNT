/*
 * PROJECT:     LiberNT SetX
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Stores environment variables in the registry
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include <libernt/lntcmd.h>
#include <winnls.h>
#include <winreg.h>
#include <winuser.h>
#include <sddl.h>
#include <lmcons.h>

#include "resource.h"

#define SETX_TOOL L"SETX"
#define MAX_VALUE_CHARS 1024
#define MAX_EXTRA_DELIMITERS 11
#define MAX_FILE_BYTES (64 * 1024 * 1024)
#define SYSTEM_ENVIRONMENT L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment"
#define USER_ENVIRONMENT L"Environment"

enum
{
    OptionHelp,
    OptionSystem,
    OptionUser,
    OptionPassword,
    OptionKey,
    OptionFile,
    OptionAbsolute,
    OptionRelative,
    OptionShow,
    OptionDelimiters,
    OptionMachine,
    OptionCount
};

static CMD_OPTION Options[OptionCount] =
{
    [OptionHelp] = { L"/?", CmdOptionSwitch },
    [OptionSystem] = { L"/S", CmdOptionValue },
    [OptionUser] = { L"/U", CmdOptionValue },
    [OptionPassword] = { L"/P", CmdOptionOptionalValue },
    [OptionKey] = { L"/K", CmdOptionValue },
    [OptionFile] = { L"/F", CmdOptionValue },
    [OptionAbsolute] = { L"/A", CmdOptionValue },
    [OptionRelative] = { L"/R", CmdOptionValue },
    [OptionShow] = { L"/X", CmdOptionSwitch },
    [OptionDelimiters] = { L"/D", CmdOptionValue, NULL, 0, TRUE },
    [OptionMachine] = { L"/M", CmdOptionSwitch }
};

static CMD_OPERANDS Operands = { 2 };
static WCHAR UserKey[256];
static PCWSTR RemoteSystem;

typedef struct _POSITION
{
    LONG Line;
    LONG Item;
} POSITION, *PPOSITION;

typedef BOOL (*ITEM_CALLBACK)(_In_ PWSTR Item, _In_ const POSITION *Position, _Inout_ PVOID Context);

typedef struct _SEARCH
{
    PCWSTR Text;
    BOOL Found;
    POSITION Target;
    PWSTR Value;
} SEARCH, *PSEARCH;

static BOOL
Fail(_In_ UINT Message)
{
    CmdPrintResource(STD_ERROR_HANDLE, Message);
    return FALSE;
}

static BOOL
CheckOptions(_In_ int Count)
{
    BOOL Key = Options[OptionKey].Present, File = Options[OptionFile].Present, Show = Options[OptionShow].Present;
    BOOL Absolute = Options[OptionAbsolute].Present, Relative = Options[OptionRelative].Present;
    ULONG Expected;

    if (Options[OptionHelp].Present)
        return Count == 2 || CmdFailSyntax(SETX_TOOL);
    if (Key && (File || Show || Absolute || Relative))
        return CmdFailSyntax(SETX_TOOL);
    if (File ? Show + Absolute + Relative != 1 : Show || Absolute || Relative || Options[OptionDelimiters].Present)
        return CmdFailSyntax(SETX_TOOL);
    if (Show && Options[OptionMachine].Present)
        return CmdFailSyntax(SETX_TOOL);
    Expected = Show ? 0 : (Key || Absolute) ? 1 : 2;
    if (Operands.Count != Expected)
        return CmdFailSyntax(SETX_TOOL);

    if (Options[OptionUser].Present && !Options[OptionSystem].Present)
        return Fail(IDS_USER_ALONE);
    if (Options[OptionPassword].Present && !Options[OptionUser].Present)
        return Fail(IDS_PASSWORD_ALONE);
    if (Operands.Count && !*Operands.Values[0])
        return Fail(IDS_NAME_EMPTY);
    if (Operands.Count && wcschr(Operands.Values[0], L'='))
        return Fail(IDS_NAME_EQUALS);
    return TRUE;
}

static BOOL
ParseNumber(_In_ PCWSTR Text, _In_ WCHAR Terminator, _Out_ PLONG Number, _Out_ PCWSTR *Rest)
{
    PCWSTR Digits = Text + (*Text == L'-' || *Text == L'+');
    PWSTR End;

    *Number = 0;
    if (*Digits < L'0' || *Digits > L'9')
        return FALSE;
    *Number = wcstol(Text, &End, 10);
    *Rest = End + 1;
    return *End == Terminator;
}

static BOOL
ParsePosition(_In_ PCWSTR Text, _Out_ PPOSITION Position)
{
    PCWSTR Rest;

    if (!wcschr(Text, L','))
        return Fail(IDS_BAD_COORDINATES);
    if (!ParseNumber(Text, L',', &Position->Line, &Rest) || !ParseNumber(Rest, UNICODE_NULL, &Position->Item, &Rest))
    {
        CmdPrintResource(STD_ERROR_HANDLE, IDS_BAD_CHARACTERS, Text);
        return FALSE;
    }
    if (Options[OptionAbsolute].Present && (Position->Line < 0 || Position->Item < 0))
        return Fail(IDS_NEGATIVE);
    return TRUE;
}

static PWSTR
DecodeText(_In_reads_bytes_(Size) const CHAR *Bytes, _In_ DWORD Size)
{
    const CHAR *End = Bytes + Size, *LineEnd, *Terminator;
    PWSTR Text = malloc(((size_t)Size + 2) * sizeof(WCHAR)), Next = Text;
    int Length, Converted;

    if (!Text)
        return NULL;

    Terminator = memchr(Bytes, 0x1a, Size);
    if (Terminator)
        End = Terminator;

    while (Bytes < End)
    {
        LineEnd = memchr(Bytes, '\n', End - Bytes);
        if (!LineEnd)
            LineEnd = End;
        Terminator = memchr(Bytes, 0, LineEnd - Bytes);
        if (!Terminator)
            Terminator = LineEnd;
        Length = (int)(Terminator - Bytes);
        if (Length)
        {
            Converted = MultiByteToWideChar(CP_ACP, 0, Bytes, Length, Next, Length);
            if (!Converted)
            {
                free(Text);
                return NULL;
            }
            Next += Converted;
        }
        *Next++ = L'\n';
        Bytes = LineEnd + (LineEnd != End);
    }

    *Next = UNICODE_NULL;
    return Text;
}

static PWSTR
ReadTextFile(_In_ PCWSTR Name)
{
    HANDLE File;
    LARGE_INTEGER Size;
    PWSTR Text = NULL;
    CHAR *Bytes;
    DWORD Read;

    File = CreateFileW(Name, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return NULL;
    if (GetFileSizeEx(File, &Size) && Size.QuadPart <= MAX_FILE_BYTES)
    {
        Bytes = malloc(Size.LowPart + 1);
        if (Bytes && ReadFile(File, Bytes, Size.LowPart, &Read, NULL))
            Text = DecodeText(Bytes, Read);
        free(Bytes);
    }
    CloseHandle(File);
    return Text;
}

static BOOL
PrintItem(_In_ PWSTR Item, _In_ const POSITION *Position, _Inout_ PVOID Context)
{
    CmdPrint(STD_OUTPUT_HANDLE, L"(%ld,%ld %s)", Position->Line, Position->Item, Item);
    return TRUE;
}

static BOOL
FindText(_In_ PWSTR Item, _In_ const POSITION *Position, _Inout_ PVOID Context)
{
    PSEARCH Search = Context;

    if (wcscmp(Item, Search->Text))
        return TRUE;
    Search->Found = TRUE;
    Search->Target.Line += Position->Line;
    Search->Target.Item += Position->Item;
    return FALSE;
}

static BOOL
FindPosition(_In_ PWSTR Item, _In_ const POSITION *Position, _Inout_ PVOID Context)
{
    PSEARCH Search = Context;

    if (Position->Line != Search->Target.Line || Position->Item != Search->Target.Item)
        return TRUE;
    Search->Value = _wcsdup(Item);
    return FALSE;
}

/* The text is split in place: every item gets a terminator for the time of its callback */
static VOID
EnumerateItems(_In_ PWSTR Text, _In_ PCWSTR Delimiters, _In_ BOOL Show, _In_ ITEM_CALLBACK Callback, _Inout_opt_ PVOID Context)
{
    PWSTR LineEnd, Item, End;
    POSITION Position = { 0, 0 };
    WCHAR Saved, LineSaved;

    while (*Text)
    {
        LineEnd = Text + wcscspn(Text, L"\n");
        LineSaved = *LineEnd;
        *LineEnd = UNICODE_NULL;
        Position.Item = 0;
        for (Item = Text + wcsspn(Text, Delimiters); *Item; Item = End + wcsspn(End, Delimiters))
        {
            End = Item + wcscspn(Item, Delimiters);
            Saved = *End;
            *End = UNICODE_NULL;
            if (!Callback(Item, &Position, Context))
            {
                *End = Saved;
                *LineEnd = LineSaved;
                return;
            }
            *End = Saved;
            ++Position.Item;
        }
        if (Show)
            CmdWrite(STD_OUTPUT_HANDLE, L"\n");
        *LineEnd = LineSaved;
        Text = LineEnd + (LineSaved != UNICODE_NULL);
        ++Position.Line;
    }
}

static PWSTR
ReadFileValue(VOID)
{
    WCHAR Delimiters[4 + MAX_EXTRA_DELIMITERS + 1] = L" \t\r\n";
    PCWSTR Extra = Options[OptionDelimiters].Value;
    SEARCH Search = { 0 };
    POSITION Wanted = { 0, 0 };
    PWSTR Text;

    if (Extra && wcslen(Extra) > MAX_EXTRA_DELIMITERS)
    {
        CmdPrintResource(STD_ERROR_HANDLE, IDS_DELIMITERS, Extra);
        return NULL;
    }
    if (Extra)
        wcscat(Delimiters, Extra);
    if (!Options[OptionShow].Present)
    {
        if (!ParsePosition(Options[Options[OptionAbsolute].Present ? OptionAbsolute : OptionRelative].Value, &Wanted))
            return NULL;
    }
    Text = ReadTextFile(Options[OptionFile].Value);
    if (!Text)
    {
        CmdPrintResource(STD_ERROR_HANDLE, IDS_NO_FILE, Options[OptionFile].Value);
        return NULL;
    }
    if (Options[OptionShow].Present)
    {
        CmdWrite(STD_OUTPUT_HANDLE, L"\n");
        EnumerateItems(Text, Delimiters, TRUE, PrintItem, NULL);
        return Text;
    }

    Search.Target = Wanted;
    Search.Found = Options[OptionAbsolute].Present;
    if (!Search.Found)
    {
        Search.Text = Operands.Values[1];
        EnumerateItems(Text, Delimiters, FALSE, FindText, &Search);
    }
    if (Search.Found)
        EnumerateItems(Text, Delimiters, FALSE, FindPosition, &Search);
    free(Text);
    if (Search.Value)
        CmdPrintResource(STD_OUTPUT_HANDLE, IDS_EXTRACTED_FILE, Search.Value);
    else
        CmdPrintResource(STD_ERROR_HANDLE, Options[OptionAbsolute].Present ? IDS_NOT_FOUND : IDS_TEXT_NOT_FOUND,
                         Wanted.Line, Wanted.Item);
    return Search.Value;
}

static DWORD
OpenHive(_In_ HKEY Hive, _Out_ PHKEY Root, _Out_ PCWSTR *Prefix)
{
    *Prefix = L"";
    if (!RemoteSystem)
    {
        *Root = Hive;
        return ERROR_SUCCESS;
    }
    if (Hive == HKEY_CURRENT_USER)
    {
        Hive = HKEY_USERS;
        *Prefix = UserKey;
    }
    return RegConnectRegistryW(RemoteSystem, Hive, Root);
}

static DWORD
OpenKey(_In_ HKEY Hive, _In_ PCWSTR Path, _In_ REGSAM Access, _Out_ PHKEY Key)
{
    WCHAR Full[ARRAYSIZE(UserKey) + 1024];
    PCWSTR Prefix;
    DWORD Error;
    HKEY Root;
    int Length;

    Error = OpenHive(Hive, &Root, &Prefix);
    if (Error != ERROR_SUCCESS)
        return Error;
    Length = _snwprintf(Full, ARRAYSIZE(Full), L"%s%s", Prefix, Path);
    if (Length < 0 || Length >= (int)ARRAYSIZE(Full))
        Error = ERROR_PATH_NOT_FOUND;
    else
        Error = RegOpenKeyExW(Root, Full, 0, Access, Key);
    if (RemoteSystem)
        RegCloseKey(Root);
    return Error;
}

static PWSTR
FormatRegistryValue(_In_ DWORD Type, _In_reads_bytes_(Size) const BYTE *Data, _In_ DWORD Size)
{
    size_t Length = Size / sizeof(WCHAR), Index;
    WCHAR Number[16];
    DWORD Value;
    PWSTR Text;

    if (Type == REG_DWORD && Size == sizeof(DWORD))
    {
        memcpy(&Value, Data, sizeof(Value));
        _snwprintf(Number, ARRAYSIZE(Number), L"%lu", Value);
        return _wcsdup(Number);
    }
    if (Type != REG_SZ && Type != REG_EXPAND_SZ && Type != REG_MULTI_SZ)
    {
        Fail(IDS_BAD_TYPE);
        return NULL;
    }
    Text = malloc((Length + 1) * sizeof(WCHAR));
    if (!Text)
        return NULL;
    memcpy(Text, Data, Length * sizeof(WCHAR));
    while (Length && !Text[Length - 1])
        --Length;
    Text[Length] = UNICODE_NULL;
    for (Index = 0; Type == REG_MULTI_SZ && Index < Length; ++Index)
    {
        if (!Text[Index])
            Text[Index] = L';';
    }
    return Text;
}

static PWSTR
ReadRegistryValue(_In_ PCWSTR Name)
{
    static const struct
    {
        PCWSTR Name;
        HKEY Hive;
    } Hives[] =
    {
        { L"HKLM", HKEY_LOCAL_MACHINE },
        { L"HKEY_LOCAL_MACHINE", HKEY_LOCAL_MACHINE },
        { L"HKCU", HKEY_CURRENT_USER },
        { L"HKEY_CURRENT_USER", HKEY_CURRENT_USER },
    };
    size_t Length = wcscspn(Name, L"\\");
    DWORD Error, Type, Size = 0;
    PWSTR Path, Value, Text = NULL;
    PBYTE Data = NULL;
    ULONG Index;
    HKEY Key;

    for (Index = 0; Index < ARRAYSIZE(Hives); ++Index)
    {
        if (wcslen(Hives[Index].Name) == Length && !_wcsnicmp(Name, Hives[Index].Name, Length))
            break;
    }
    if (Index == ARRAYSIZE(Hives))
    {
        Fail(IDS_BAD_HIVE);
        return NULL;
    }
    Path = _wcsdup(Name[Length] ? Name + Length + 1 : L"");
    if (!Path)
    {
        CmdPrintSystemError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    Value = wcsrchr(Path, L'\\');
    if (Value)
        *Value++ = UNICODE_NULL;
    Error = Value ? OpenKey(Hives[Index].Hive, Path, KEY_QUERY_VALUE, &Key) : ERROR_PATH_NOT_FOUND;
    if (Error == ERROR_SUCCESS)
    {
        do
        {
            free(Data);
            Data = malloc(Size + 1);
            Error = Data ? RegQueryValueExW(Key, Value, NULL, &Type, Data, &Size) : ERROR_NOT_ENOUGH_MEMORY;
        } while (Error == ERROR_MORE_DATA);
        RegCloseKey(Key);
    }
    if (Error == ERROR_SUCCESS)
        Text = FormatRegistryValue(Type, Data, Size);
    else if (Error == ERROR_FILE_NOT_FOUND || Error == ERROR_PATH_NOT_FOUND)
        Fail(IDS_NO_KEY);
    else
        CmdPrintSystemError(Error);
    if (Text)
        CmdPrintResource(STD_OUTPUT_HANDLE, IDS_EXTRACTED_KEY, Text);
    free(Data);
    free(Path);
    return Text;
}

/* ~name~ is a way to write %name% that the command interpreter does not expand */
static DWORD
ConvertValue(_Inout_ PWSTR Value)
{
    size_t Length = wcslen(Value);
    PCWSTR First, Second;

    if (Length > 2 && Value[0] == L'~' && Value[Length - 1] == L'~')
        Value[0] = Value[Length - 1] = L'%';
    for (First = wcschr(Value, L'%'); First; First = Second)
    {
        Second = wcschr(First + 1, L'%');
        if (Second && Second > First + 1)
            return REG_EXPAND_SZ;
    }
    return REG_SZ;
}

static DWORD
SaveValue(_In_ PCWSTR Name, _Inout_ PWSTR Value)
{
    BOOL Machine = Options[OptionMachine].Present;
    DWORD_PTR Result;
    DWORD Error, Type;
    HKEY Key;

    if (wcslen(Value) > MAX_VALUE_CHARS)
    {
        CmdPrintResource(STD_ERROR_HANDLE, IDS_TRUNCATED);
        Value[MAX_VALUE_CHARS] = UNICODE_NULL;
    }
    Type = ConvertValue(Value);
    Error = OpenKey(Machine ? HKEY_LOCAL_MACHINE : HKEY_CURRENT_USER, Machine ? SYSTEM_ENVIRONMENT : USER_ENVIRONMENT,
                    KEY_SET_VALUE, &Key);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = RegSetValueExW(Key, Name, 0, Type, (const BYTE *)Value, (DWORD)(wcslen(Value) + 1) * sizeof(WCHAR));
    RegCloseKey(Key);
    if (Error == ERROR_SUCCESS && !RemoteSystem)
        SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, (LPARAM)L"Environment", SMTO_ABORTIFHUNG, 5000, &Result);
    return Error;
}

/* The variables of a user of another computer are in the profile that is loaded there under the user's SID */
static DWORD
FindRemoteUser(_In_ PCWSTR System, _In_opt_ PCWSTR User)
{
    BYTE Sid[SECURITY_MAX_SID_SIZE];
    WCHAR Name[UNLEN + 1], Domain[256];
    DWORD SidSize = sizeof(Sid), DomainSize = ARRAYSIZE(Domain), NameSize = ARRAYSIZE(Name);
    SID_NAME_USE Use;
    PWSTR Text;

    if (!User && !GetUserNameW(Name, &NameSize))
        return GetLastError();
    if (!LookupAccountNameW(System, User ? User : Name, Sid, &SidSize, Domain, &DomainSize, &Use) ||
        !ConvertSidToStringSidW(Sid, &Text))
    {
        return GetLastError();
    }
    _snwprintf(UserKey, ARRAYSIZE(UserKey), L"%s\\", Text);
    UserKey[ARRAYSIZE(UserKey) - 1] = UNICODE_NULL;
    LocalFree(Text);
    return ERROR_SUCCESS;
}

static BOOL
SetVariable(VOID)
{
    PWSTR Value;
    DWORD Error;

    if (Options[OptionFile].Present)
        Value = ReadFileValue();
    else if (Options[OptionKey].Present)
        Value = ReadRegistryValue(Options[OptionKey].Value);
    else
        Value = _wcsdup(Operands.Values[1]);
    if (!Value)
        return FALSE;
    if (Options[OptionShow].Present)
    {
        free(Value);
        return TRUE;
    }
    Error = SaveValue(Operands.Values[0], Value);
    free(Value);
    if (Error != ERROR_SUCCESS)
    {
        CmdPrintSystemError(Error);
        return FALSE;
    }
    if (!Options[OptionKey].Present && !Options[OptionFile].Present)
        CmdWrite(STD_OUTPUT_HANDLE, L"\n");
    CmdPrintResource(STD_OUTPUT_HANDLE, IDS_SAVED);
    return TRUE;
}

int
wmain(int Count, WCHAR **Arguments)
{
    PCWSTR System, User;
    WCHAR Connection[320];
    BOOL Success = FALSE;
    DWORD Error;

    if (!CmdParseOptions(SETX_TOOL, Count, Arguments, Options, OptionCount, &Operands) || !CheckOptions(Count))
        return 1;
    if (Options[OptionHelp].Present)
    {
        CmdPrintResource(STD_OUTPUT_HANDLE, IDS_USAGE);
        return 0;
    }

    System = Options[OptionSystem].Value;
    User = Options[OptionUser].Value;
    if (!System || CmdIsLocalSystem(System))
    {
        if (User)
        {
            CmdWrite(STD_ERROR_HANDLE, L"\n");
            CmdWarnLocalLogon();
        }
        return SetVariable() ? 0 : 1;
    }

    Error = CmdConnect(System, L"IPC$", User, Options[OptionPassword].Value, Connection, ARRAYSIZE(Connection));
    if (Error == ERROR_SUCCESS)
    {
        Connection[wcslen(Connection) - ARRAYSIZE(L"\\IPC$") + 1] = UNICODE_NULL;
        RemoteSystem = Connection;
        Error = FindRemoteUser(RemoteSystem, User);
        if (Error == ERROR_SUCCESS)
            Success = SetVariable();
        wcscat(Connection, L"\\IPC$");
        CmdDisconnect(Connection);
    }
    if (Error != ERROR_SUCCESS)
        CmdPrintSystemError(Error);
    return Success ? 0 : 1;
}
