/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Windows a file system folder calls: registry, files, ini files, paths and memory
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define TEXT_ROOM 1200
#define ENTRIES 160

typedef struct
{
    WCHAR Key[TEXT_ROOM], Name[64], Text[TEXT_ROOM];
    DWORD Type, Number, Size;
} HOST_VALUE;

typedef struct
{
    WCHAR Path[TEXT_ROOM];
    DWORD Attributes;
    ULONGLONG Size;
    FILETIME Written;
} HOST_FILE;

typedef struct
{
    WCHAR File[TEXT_ROOM], Section[64], Key[64], Value[TEXT_ROOM];
} HOST_INI;

typedef struct
{
    BOOL Open;
    WCHAR Path[TEXT_ROOM];
} HOST_KEY;

typedef struct
{
    BOOL Open, Dots;
    unsigned Next;
    WCHAR Directory[TEXT_ROOM], Name[TEXT_ROOM];
} HOST_FIND;

static HOST_VALUE Values[ENTRIES];
static HOST_FILE Files[ENTRIES];
static HOST_INI Inis[ENTRIES];
static HOST_KEY Keys[64];
static HOST_FIND Finds[16];
static unsigned ValueCount, FileCount, IniCount, KeysOpen, FindsOpen, HandlesOpen, FindCalls;
static DWORD LastError;
static int FailAllocationAfter = -1;
static BOOL HideAllExtensions;
static WCHAR KnownFolder[16][MAX_PATH];
static const GUID *KnownFolderId[16];
static unsigned KnownFolderCount;

WCHAR swShell32Name[MAX_PATH] = L"C:\\Windows\\System32\\shell32.dll";
HINSTANCE shell32_hInstance;

static WCHAR *HostSearch(const WCHAR *Text, const WCHAR *Set)
{
    for (; *Text; Text++)
    {
        if (wcschr(Set, *Text))
            return (WCHAR *)Text;
    }
    return NULL;
}
#define wcspbrk HostSearch

/* Written here and not in the host runtime, so that the address sanitizer sees each store */
static WCHAR *HostCopy(WCHAR *Target, const WCHAR *Source)
{
    size_t Index = 0;

    do
        Target[Index] = Source[Index];
    while (Source[Index++]);
    return Target;
}

static WCHAR *HostAppend(WCHAR *Target, const WCHAR *Source)
{
    HostCopy(Target + wcslen(Target), Source);
    return Target;
}
#define wcscpy HostCopy
#define wcscat HostAppend

static WCHAR *Repeat(WCHAR *Buffer, const WCHAR *Start, WCHAR Filler, size_t Length)
{
    size_t Index = wcslen(Start);

    wcscpy(Buffer, Start);
    while (Index < Length)
        Buffer[Index++] = Filler;
    Buffer[Index] = 0;
    return Buffer;
}

static void RegistryValue(const WCHAR *Key, const WCHAR *Name, const WCHAR *Text)
{
    HOST_VALUE *Value = &Values[ValueCount++];

    wcscpy(Value->Key, Key);
    wcscpy(Value->Name, Name ? Name : L"");
    wcscpy(Value->Text, Text ? Text : L"");
    Value->Type = Text ? REG_SZ : REG_NONE;
    Value->Size = (DWORD)((wcslen(Value->Text) + 1) * sizeof(WCHAR));
}

static void RegistryNumber(const WCHAR *Key, const WCHAR *Name, DWORD Number)
{
    RegistryValue(Key, Name, L"");
    Values[ValueCount - 1].Type = REG_DWORD;
    Values[ValueCount - 1].Number = Number;
    Values[ValueCount - 1].Size = sizeof(DWORD);
}

/* A value as someone else may have stored it: any type, any size, and a string without its end */
static void RegistryData(const WCHAR *Key, const WCHAR *Name, DWORD Type, const void *Data, DWORD Size)
{
    RegistryValue(Key, Name, L"");
    memcpy(Values[ValueCount - 1].Text, Data, Size);
    memcpy(&Values[ValueCount - 1].Number, Data, Size < sizeof(DWORD) ? Size : sizeof(DWORD));
    Values[ValueCount - 1].Type = Type;
    Values[ValueCount - 1].Size = Size;
}

static HOST_FILE *AddFile(const WCHAR *Path, DWORD Attributes, ULONGLONG Size)
{
    HOST_FILE *File = &Files[FileCount++];

    wcscpy(File->Path, Path);
    File->Attributes = Attributes;
    File->Size = Size;
    return File;
}

static void AddIni(const WCHAR *File, const WCHAR *Section, const WCHAR *Key, const WCHAR *Value)
{
    HOST_INI *Ini = &Inis[IniCount++];

    wcscpy(Ini->File, File);
    wcscpy(Ini->Section, Section);
    wcscpy(Ini->Key, Key);
    wcscpy(Ini->Value, Value);
}

static void AddKnownFolder(const GUID *Id, const WCHAR *Path)
{
    KnownFolderId[KnownFolderCount] = Id;
    wcscpy(KnownFolder[KnownFolderCount++], Path);
}

static HOST_FILE *FindHostFile(const WCHAR *Path)
{
    if (wcslen(Path) >= MAX_PATH)
        return NULL;
    for (unsigned Index = 0; Index < FileCount; Index++)
    {
        if (!_wcsicmp(Files[Index].Path, Path))
            return &Files[Index];
    }
    return NULL;
}

static BOOL FullKey(WCHAR *Buffer, HKEY Key, const WCHAR *Path)
{
    if (Key == HKEY_CLASSES_ROOT)
        wcscpy(Buffer, L"HKCR");
    else if (Key == HKEY_LOCAL_MACHINE)
        wcscpy(Buffer, L"HKLM");
    else if (Key == HKEY_CURRENT_USER)
        wcscpy(Buffer, L"HKCU");
    else
    {
        HOST_KEY *Known = (HOST_KEY *)Key;

        HOST_CHECK(Known >= Keys && Known < Keys + _countof(Keys) && Known->Open);
        wcscpy(Buffer, Known->Path);
    }
    if (Path && *Path)
    {
        wcscat(Buffer, L"\\");
        wcscat(Buffer, Path);
    }
    return TRUE;
}

static BOOL KeyExists(const WCHAR *Path)
{
    size_t Length = wcslen(Path);

    for (unsigned Index = 0; Index < ValueCount; Index++)
    {
        if (!_wcsnicmp(Values[Index].Key, Path, Length) && (!Values[Index].Key[Length] || Values[Index].Key[Length] == '\\'))
            return TRUE;
    }
    return !wcscmp(Path, L"HKCR") || !wcscmp(Path, L"HKLM") || !wcscmp(Path, L"HKCU");
}

static HOST_VALUE *FindValue(HKEY Key, const WCHAR *Path, const WCHAR *Name, LONG *Error)
{
    WCHAR Full[2 * TEXT_ROOM];

    FullKey(Full, Key, Path);
    for (unsigned Index = 0; Index < ValueCount; Index++)
    {
        if (Values[Index].Type != REG_NONE && !_wcsicmp(Values[Index].Key, Full) &&
            !_wcsicmp(Values[Index].Name, Name ? Name : L""))
        {
            *Error = ERROR_SUCCESS;
            return &Values[Index];
        }
    }
    *Error = ERROR_FILE_NOT_FOUND;
    return NULL;
}

/* The bytes as they are stored */
static LONG CopyStored(HOST_VALUE *Value, DWORD *Type, void *Data, DWORD *Size)
{
    DWORD Room = Size ? *Size : 0;

    if (Type)
        *Type = Value->Type;
    if (Size)
        *Size = Value->Size;
    if (!Data)
        return ERROR_SUCCESS;
    if (Room < Value->Size)
        return ERROR_MORE_DATA;
    memcpy(Data, Value->Type == REG_DWORD ? (void *)&Value->Number : (void *)Value->Text, Value->Size);
    return ERROR_SUCCESS;
}

extern "C" {

VOID WINAPI InitializeCriticalSection(LPCRITICAL_SECTION Section) {}
BOOL WINAPI InitializeCriticalSectionAndSpinCount(LPCRITICAL_SECTION Section, DWORD Count) { return TRUE; }
BOOL WINAPI InitializeCriticalSectionEx(LPCRITICAL_SECTION Section, DWORD Count, DWORD Flags) { return TRUE; }
VOID WINAPI DeleteCriticalSection(LPCRITICAL_SECTION Section) {}
VOID WINAPI EnterCriticalSection(LPCRITICAL_SECTION Section) {}
VOID WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Section) {}

BOOL WINAPI GetModuleHandleExW(DWORD Flags, LPCWSTR Name, HMODULE *Module)
{
    *Module = NULL;
    return TRUE;
}

VOID WINAPI OutputDebugStringA(LPCSTR Text) {}
DWORD WINAPI GetLastError(void) { return LastError; }
VOID WINAPI SetLastError(DWORD Error) { LastError = Error; }

LONG WINAPI RegOpenKeyExW(HKEY Key, LPCWSTR Path, DWORD Options, REGSAM Access, PHKEY Result)
{
    WCHAR Full[2 * TEXT_ROOM];

    FullKey(Full, Key, Path);
    if (!KeyExists(Full))
        return ERROR_FILE_NOT_FOUND;
    for (unsigned Index = 0; Index < _countof(Keys); Index++)
    {
        if (!Keys[Index].Open)
        {
            Keys[Index].Open = TRUE;
            wcscpy(Keys[Index].Path, Full);
            KeysOpen++;
            *Result = (HKEY)&Keys[Index];
            return ERROR_SUCCESS;
        }
    }
    HOST_CHECK(!"no key handle left");
    return ERROR_NO_SYSTEM_RESOURCES;
}

LONG WINAPI RegOpenKeyW(HKEY Key, LPCWSTR Path, PHKEY Result) { return RegOpenKeyExW(Key, Path, 0, KEY_READ, Result); }

LONG WINAPI RegCloseKey(HKEY Key)
{
    HOST_KEY *Known = (HOST_KEY *)Key;

    HOST_CHECK(Known >= Keys && Known < Keys + _countof(Keys) && Known->Open);
    Known->Open = FALSE;
    KeysOpen--;
    return ERROR_SUCCESS;
}

/* Strings are expanded and always have an end */
LONG WINAPI RegGetValueW(HKEY Key, LPCWSTR Path, LPCWSTR Name, DWORD Flags, LPDWORD Type, PVOID Data, LPDWORD Size)
{
    WCHAR Stored[TEXT_ROOM + 1], Text[2 * TEXT_ROOM];
    LONG Error;
    HOST_VALUE *Value = FindValue(Key, Path, Name, &Error);
    DWORD Room = Size ? *Size : 0, Needed;

    if (!Value)
        return Error;
    if (Value->Type == REG_SZ || Value->Type == REG_EXPAND_SZ)
    {
        if (!(Flags & (RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ)))
            return ERROR_UNSUPPORTED_TYPE;
        memcpy(Stored, Value->Text, Value->Size);
        Stored[Value->Size / sizeof(WCHAR)] = 0;
        if (Value->Type == REG_EXPAND_SZ && !(Flags & RRF_NOEXPAND))
            ExpandEnvironmentStringsW(Stored, Text, _countof(Text));
        else
            wcscpy(Text, Stored);
        if (Type)
            *Type = REG_SZ;
        Needed = (DWORD)((wcslen(Text) + 1) * sizeof(WCHAR));
        if (Size)
            *Size = Needed;
        if (Data && Room < Needed)
            return ERROR_MORE_DATA;
        if (Data)
            memcpy(Data, Text, Needed);
        return ERROR_SUCCESS;
    }
    if (!(Flags & (Value->Type == REG_DWORD ? RRF_RT_REG_DWORD : Value->Type == REG_BINARY ? RRF_RT_REG_BINARY : 0)))
        return ERROR_UNSUPPORTED_TYPE;
    if (Value->Type == REG_BINARY && (Flags & RRF_RT_ANY) == RRF_RT_DWORD && Value->Size != sizeof(DWORD))
        return ERROR_INVALID_DATA;
    return CopyStored(Value, Type, Data, Size);
}

LSTATUS WINAPI SHRegGetValueW(HKEY Key, LPCWSTR Path, LPCWSTR Name, SRRF Flags, LPDWORD Type, LPVOID Data, LPDWORD Size)
{
    return RegGetValueW(Key, Path, Name, Flags, Type, Data, Size);
}

LONG WINAPI RegQueryValueExW(HKEY Key, LPCWSTR Name, LPDWORD Reserved, LPDWORD Type, LPBYTE Data, LPDWORD Size)
{
    LONG Error;
    HOST_VALUE *Value = FindValue(Key, NULL, Name, &Error);

    return Value ? CopyStored(Value, Type, Data, Size) : Error;
}

DWORD WINAPI SHQueryValueExW(HKEY Key, LPCWSTR Name, LPDWORD Reserved, LPDWORD Type, LPVOID Data, LPDWORD Size)
{
    return RegQueryValueExW(Key, Name, Reserved, Type, (LPBYTE)Data, Size);
}

/* A key without a default value has an empty one */
LONG WINAPI RegQueryValueW(HKEY Key, LPCWSTR Path, LPWSTR Data, PLONG Size)
{
    WCHAR Full[2 * TEXT_ROOM];
    LONG Error;
    HOST_VALUE *Value;

    FullKey(Full, Key, Path);
    if (!KeyExists(Full))
        return ERROR_FILE_NOT_FOUND;
    Value = FindValue(Key, Path, NULL, &Error);
    if (Value)
        return CopyStored(Value, NULL, Data, (LPDWORD)Size);
    if (Data)
        *Data = 0;
    if (Size)
        *Size = sizeof(WCHAR);
    return ERROR_SUCCESS;
}

int WINAPI StringFromGUID2(REFGUID Guid, LPOLESTR Buffer, int Count)
{
    if (Count < 39)
        return 0;
    _snwprintf(Buffer, Count, L"{%08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X}", (unsigned)Guid.Data1, Guid.Data2,
               Guid.Data3, Guid.Data4[0], Guid.Data4[1], Guid.Data4[2], Guid.Data4[3], Guid.Data4[4], Guid.Data4[5],
               Guid.Data4[6], Guid.Data4[7]);
    return 39;
}

HRESULT WINAPI CLSIDFromString(LPCOLESTR Text, LPCLSID Guid)
{
    char Narrow[40];
    unsigned First, Second, Third, Bytes[8];

    memset(Guid, 0, sizeof(*Guid));
    if (!Text || wcslen(Text) != 38)
        return CO_E_CLASSSTRING;
    for (unsigned Index = 0; Index < 39; Index++)
        Narrow[Index] = (char)Text[Index];
    if (sscanf(Narrow, "{%8x-%4x-%4x-%2x%2x-%2x%2x%2x%2x%2x%2x}", &First, &Second, &Third, &Bytes[0], &Bytes[1], &Bytes[2],
               &Bytes[3], &Bytes[4], &Bytes[5], &Bytes[6], &Bytes[7]) != 11)
        return CO_E_CLASSSTRING;
    Guid->Data1 = First;
    Guid->Data2 = Second;
    Guid->Data3 = Third;
    for (unsigned Index = 0; Index < 8; Index++)
        Guid->Data4[Index] = Bytes[Index];
    return S_OK;
}

HRESULT WINAPI SHRegGetCLSIDKeyW(REFGUID Guid, LPCWSTR Path, BOOL User, BOOL Create, PHKEY Key)
{
    WCHAR Text[40], Full[128];

    StringFromGUID2(Guid, Text, _countof(Text));
    _snwprintf(Full, _countof(Full), L"CLSID\\%s\\%s", Text, Path);
    return HRESULT_FROM_WIN32(RegOpenKeyExW(HKEY_CLASSES_ROOT, Full, 0, KEY_READ, Key));
}

LPVOID WINAPI CoTaskMemAlloc(SIZE_T Size)
{
    if (FailAllocationAfter >= 0 && !FailAllocationAfter--)
    {
        FailAllocationAfter = 0;
        return NULL;
    }
    return malloc(Size ? Size : 1);
}

VOID WINAPI CoTaskMemFree(LPVOID Memory) { free(Memory); }
LPVOID WINAPI SHAlloc(SIZE_T Size) { return CoTaskMemAlloc(Size); }
VOID WINAPI SHFree(LPVOID Memory) { free(Memory); }

HRESULT WINAPI SHStrDupW(LPCWSTR Text, LPWSTR *Copy)
{
    *Copy = NULL;
    if (!Text)
        return E_INVALIDARG;
    *Copy = (LPWSTR)CoTaskMemAlloc((wcslen(Text) + 1) * sizeof(WCHAR));
    if (!*Copy)
        return E_OUTOFMEMORY;
    wcscpy(*Copy, Text);
    return S_OK;
}

int WINAPI lstrlenW(LPCWSTR Text) { return Text ? (int)wcslen(Text) : 0; }
LPSTR WINAPI lstrcpyA(LPSTR Target, LPCSTR Source) { return strcpy(Target, Source); }
int WINAPI lstrcmpiW(LPCWSTR First, LPCWSTR Second)
{
    if (!First || !Second)
        return !!First - !!Second;
    return _wcsicmp(First, Second);
}

LPWSTR WINAPI lstrcpynW(LPWSTR Target, LPCWSTR Source, int Count)
{
    LPWSTR Start = Target;

    if (!Source)
        return NULL;
    while (Count > 1 && *Source)
        *Target++ = *Source++, Count--;
    if (Count > 0)
        *Target = 0;
    return Start;
}

long wcstol(const wchar_t *Text, wchar_t **End, int Base)
{
    char Narrow[64], *Last;
    unsigned Index;

    for (Index = 0; Index < sizeof(Narrow) - 1 && Text[Index]; Index++)
        Narrow[Index] = (char)Text[Index];
    Narrow[Index] = 0;
    long Value = strtol(Narrow, &Last, Base);
    if (End)
        *End = (wchar_t *)Text + (Last - Narrow);
    return Value;
}

int HostNumber(const WCHAR *Text) { return (int)wcstol(Text, NULL, 10); }

int WINAPIV wsprintfW(LPWSTR Buffer, LPCWSTR Format, ...)
{
    WCHAR Text[1025];
    va_list Arguments;

    va_start(Arguments, Format);
    int Length = _vsnwprintf(Text, 1024, Format, Arguments);
    va_end(Arguments);
    Text[1024] = 0;
    wcscpy(Buffer, Text);
    return Length;
}

int WINAPI MultiByteToWideChar(UINT Page, DWORD Flags, LPCSTR Source, int SourceCount, LPWSTR Target, int Count)
{
    int Length = SourceCount < 0 ? (int)strlen(Source) + 1 : SourceCount;

    if (!Count)
        return Length;
    if (Length > Count)
        return 0;
    for (int Index = 0; Index < Length; Index++)
        Target[Index] = (UCHAR)Source[Index];
    return Length;
}

int WINAPI WideCharToMultiByte(UINT Page, DWORD Flags, LPCWSTR Source, int SourceCount, LPSTR Target, int Count, LPCSTR Default,
                               LPBOOL Used)
{
    int Length = SourceCount < 0 ? (int)wcslen(Source) + 1 : SourceCount;

    if (!Count)
        return Length;
    if (Length > Count)
        return 0;
    for (int Index = 0; Index < Length; Index++)
        Target[Index] = (char)Source[Index];
    return Length;
}

BOOL WINAPI FileTimeToDosDateTime(const FILETIME *Time, LPWORD Date, LPWORD Clock)
{
    *Date = Time->dwHighDateTime >> 16;
    *Clock = (WORD)Time->dwHighDateTime;
    return TRUE;
}

BOOL WINAPI DosDateTimeToFileTime(WORD Date, WORD Clock, LPFILETIME Time)
{
    Time->dwHighDateTime = (Date << 16) | Clock;
    Time->dwLowDateTime = 0;
    return Date != 0;
}

INT WINAPI DosDateTimeToVariantTime(USHORT Date, USHORT Clock, double *Time)
{
    *Time = Date + Clock / 65536.0;
    return Date != 0;
}

static void FillFindData(HOST_FILE *File, WIN32_FIND_DATAW *Data)
{
    memset(Data, 0, sizeof(*Data));
    lstrcpynW(Data->cFileName, wcsrchr(File->Path, '\\') + 1, _countof(Data->cFileName));
    Data->dwFileAttributes = File->Attributes;
    Data->nFileSizeLow = (DWORD)File->Size;
    Data->nFileSizeHigh = (DWORD)(File->Size >> 32);
    Data->ftLastWriteTime.dwHighDateTime = 0x5a210000 | (DWORD)(File - Files);
}

BOOL WINAPI FindNextFileW(HANDLE Handle, LPWIN32_FIND_DATAW Data)
{
    HOST_FIND *Find = (HOST_FIND *)Handle;
    size_t Length = wcslen(Find->Directory);

    HOST_CHECK(Find >= Finds && Find < Finds + _countof(Finds) && Find->Open);
    FindCalls++;
    if (Find->Dots)
    {
        memset(Data, 0, sizeof(*Data));
        wcscpy(Data->cFileName, Find->Next++ ? L".." : L".");
        Data->dwFileAttributes = FILE_ATTRIBUTE_DIRECTORY;
        if (Find->Next == 2)
            Find->Dots = FALSE, Find->Next = 0;
        return TRUE;
    }
    while (Find->Next < FileCount)
    {
        HOST_FILE *File = &Files[Find->Next++];

        if (!_wcsnicmp(File->Path, Find->Directory, Length) && File->Path[Length] && !wcschr(File->Path + Length, '\\') &&
            (!Find->Name[0] || !_wcsicmp(File->Path + Length, Find->Name)))
        {
            FillFindData(File, Data);
            return TRUE;
        }
    }
    LastError = ERROR_NO_MORE_FILES;
    return FALSE;
}

HANDLE WINAPI FindFirstFileW(LPCWSTR Path, LPWIN32_FIND_DATAW Data)
{
    const WCHAR *Name = wcsrchr(Path, '\\');
    WCHAR Parent[TEXT_ROOM];

    if (!Name || wcslen(Path) >= MAX_PATH)
    {
        LastError = ERROR_PATH_NOT_FOUND;
        return INVALID_HANDLE_VALUE;
    }
    wcscpy(Parent, Path);
    Parent[Name - Path] = 0;
    if (Name - Path > 2 && !FindHostFile(Parent))
    {
        LastError = ERROR_PATH_NOT_FOUND;
        return INVALID_HANDLE_VALUE;
    }
    for (unsigned Index = 0; Index < _countof(Finds); Index++)
    {
        HOST_FIND *Find = &Finds[Index];

        if (Find->Open)
            continue;
        Find->Open = TRUE;
        FindsOpen++;
        wcscpy(Find->Directory, Parent);
        wcscat(Find->Directory, L"\\");
        wcscpy(Find->Name, Name[1] == '*' ? L"" : Name + 1);
        Find->Next = 0;
        Find->Dots = Name[1] == '*' && Name - Path > 2;
        if (FindNextFileW(Find, Data))
            return Find;
        Find->Open = FALSE;
        FindsOpen--;
        LastError = ERROR_FILE_NOT_FOUND;
        return INVALID_HANDLE_VALUE;
    }
    HOST_CHECK(!"no find handle left");
    return INVALID_HANDLE_VALUE;
}

BOOL WINAPI FindClose(HANDLE Handle)
{
    HOST_FIND *Find = (HOST_FIND *)Handle;

    HOST_CHECK(Find >= Finds && Find < Finds + _countof(Finds) && Find->Open);
    Find->Open = FALSE;
    FindsOpen--;
    return TRUE;
}

DWORD WINAPI GetFileAttributesW(LPCWSTR Path)
{
    HOST_FILE *File = FindHostFile(Path);

    LastError = ERROR_FILE_NOT_FOUND;
    return File ? File->Attributes : INVALID_FILE_ATTRIBUTES;
}

BOOL WINAPI GetFileAttributesExW(LPCWSTR Path, GET_FILEEX_INFO_LEVELS Level, LPVOID Buffer)
{
    WIN32_FILE_ATTRIBUTE_DATA *Data = (WIN32_FILE_ATTRIBUTE_DATA *)Buffer;
    HOST_FILE *File = FindHostFile(Path);

    LastError = ERROR_FILE_NOT_FOUND;
    if (!File)
        return FALSE;
    memset(Data, 0, sizeof(*Data));
    Data->dwFileAttributes = File->Attributes;
    Data->nFileSizeLow = (DWORD)File->Size;
    Data->nFileSizeHigh = (DWORD)(File->Size >> 32);
    return TRUE;
}

BOOL WINAPI CreateDirectoryW(LPCWSTR Path, LPSECURITY_ATTRIBUTES Security)
{
    if (FindHostFile(Path))
    {
        LastError = ERROR_ALREADY_EXISTS;
        return FALSE;
    }
    AddFile(Path, FILE_ATTRIBUTE_DIRECTORY, 0);
    return TRUE;
}

static BOOL RemoveFile(LPCWSTR Path)
{
    HOST_FILE *File = FindHostFile(Path);

    LastError = ERROR_FILE_NOT_FOUND;
    if (!File)
        return FALSE;
    File->Path[0] = 0;
    return TRUE;
}

BOOL WINAPI RemoveDirectoryW(LPCWSTR Path) { return RemoveFile(Path); }
BOOL WINAPI DeleteFileW(LPCWSTR Path) { return RemoveFile(Path); }

/* A file handle is the file itself */
HANDLE WINAPI CreateFileW(LPCWSTR Path, DWORD Access, DWORD Share, LPSECURITY_ATTRIBUTES Security, DWORD How, DWORD Flags, HANDLE Model)
{
    HOST_FILE *File = FindHostFile(Path);

    LastError = ERROR_FILE_NOT_FOUND;
    if (!File)
        return INVALID_HANDLE_VALUE;
    HandlesOpen++;
    return File;
}

BOOL WINAPI SetFileTime(HANDLE Handle, const FILETIME *Created, const FILETIME *Read, const FILETIME *Written)
{
    ((HOST_FILE *)Handle)->Written = *Written;
    return TRUE;
}

BOOL WINAPI CloseHandle(HANDLE Handle)
{
    HandlesOpen--;
    return TRUE;
}

BOOL WINAPI MoveFileW(LPCWSTR From, LPCWSTR To)
{
    HOST_FILE *File = FindHostFile(From);

    LastError = File ? ERROR_ALREADY_EXISTS : ERROR_FILE_NOT_FOUND;
    if (!File || FindHostFile(To))
        return FALSE;
    wcscpy(File->Path, To);
    return TRUE;
}

DWORD WINAPI GetPrivateProfileStringW(LPCWSTR Section, LPCWSTR Key, LPCWSTR Default, LPWSTR Buffer, DWORD Count, LPCWSTR File)
{
    const WCHAR *Text = Default ? Default : L"";

    for (unsigned Index = 0; Index < IniCount; Index++)
    {
        if (!_wcsicmp(Inis[Index].File, File) && !_wcsicmp(Inis[Index].Section, Section) && !_wcsicmp(Inis[Index].Key, Key))
            Text = Inis[Index].Value;
    }
    lstrcpynW(Buffer, Text, Count);
    return (DWORD)wcslen(Buffer);
}

UINT WINAPI GetPrivateProfileIntW(LPCWSTR Section, LPCWSTR Key, INT Default, LPCWSTR File)
{
    WCHAR Text[32];

    return GetPrivateProfileStringW(Section, Key, NULL, Text, _countof(Text), File) ? _wtoi(Text) : Default;
}

DWORD WINAPI ExpandEnvironmentStringsW(LPCWSTR Source, LPWSTR Target, DWORD Count)
{
    WCHAR Text[2 * TEXT_ROOM];

    if (!_wcsnicmp(Source, L"%long%", 6))
    {
        Repeat(Text, L"C:\\", 'e', 300);
        wcscat(Text, Source + 6);
    }
    else if (!_wcsnicmp(Source, L"%short%", 7))
    {
        wcscpy(Text, L"C:\\much longer than its name");
        wcscat(Text, Source + 7);
    }
    else
        wcscpy(Text, Source);
    if (wcslen(Text) < Count)
        wcscpy(Target, Text);
    else if (Count)
        lstrcpynW(Target, Text, Count);
    return (DWORD)wcslen(Text) + 1;
}

DWORD WINAPI GetFullPathNameW(LPCWSTR Path, DWORD Count, LPWSTR Buffer, LPWSTR *Name)
{
    DWORD Length = (DWORD)wcslen(Path);

    if (Length >= Count)
        return Length + 1;
    wcscpy(Buffer, Path);
    return Length;
}

LPWSTR WINAPI PathFindFileNameW(LPCWSTR Path)
{
    const WCHAR *Name = Path;

    for (; *Path; Path++)
    {
        if ((*Path == '\\' || *Path == '/' || *Path == ':') && Path[1] && Path[1] != '\\' && Path[1] != '/')
            Name = Path + 1;
    }
    return (LPWSTR)Name;
}

LPWSTR WINAPI PathFindExtensionW(LPCWSTR Path)
{
    const WCHAR *Point = NULL;

    for (; *Path; Path++)
    {
        if (*Path == '\\' || *Path == ' ')
            Point = NULL;
        else if (*Path == '.')
            Point = Path;
    }
    return (LPWSTR)(Point ? Point : Path);
}

VOID WINAPI PathRemoveExtensionW(LPWSTR Path) { *PathFindExtensionW(Path) = 0; }
BOOL WINAPI PathIsRelativeW(LPCWSTR Path) { return !*Path || !(*Path == '\\' || Path[1] == ':'); }
BOOL WINAPI PathIsFileSpecW(LPCWSTR Path) { return Path && !wcschr(Path, '\\') && !wcschr(Path, ':'); }
BOOL WINAPI PathIsNetworkPathW(LPCWSTR Path) { return Path[0] == '\\' && Path[1] == '\\'; }
BOOL WINAPI PathIsDirectoryW(LPCWSTR Path)
{
    DWORD Attributes = GetFileAttributesW(Path);

    return Attributes != INVALID_FILE_ATTRIBUTES && (Attributes & FILE_ATTRIBUTE_DIRECTORY);
}
BOOL WINAPI PathFileExistsW(LPCWSTR Path) { return GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES; }

LPWSTR WINAPI PathAddBackslashW(LPWSTR Path)
{
    size_t Length = wcslen(Path);

    if (Length && Path[Length - 1] == '\\')
        return Path + Length;
    if (Length >= MAX_PATH - 1)
        return NULL;
    Path[Length] = '\\';
    Path[Length + 1] = 0;
    return Path + Length + 1;
}

LPWSTR WINAPI PathRemoveBackslashW(LPWSTR Path)
{
    size_t Length = wcslen(Path);

    if (!Length)
        return Path;
    if (Path[Length - 1] == '\\' && !(Length == 3 && Path[1] == ':'))
        Path[--Length] = 0;
    return Path + Length;
}

BOOL WINAPI PathRemoveFileSpecW(LPWSTR Path)
{
    WCHAR *Last = wcsrchr(Path, '\\');

    if (!Last)
        return FALSE;
    Last[Last - Path == 2] = 0;
    return TRUE;
}

LPWSTR WINAPI PathCombineW(LPWSTR Target, LPCWSTR Directory, LPCWSTR Name)
{
    WCHAR Text[2 * TEXT_ROOM + 2];

    if (!Target)
        return NULL;
    if ((!Directory && !Name) || (Directory && Name && wcslen(Directory) + wcslen(Name) > 2 * TEXT_ROOM))
    {
        *Target = 0;
        return NULL;
    }
    if (!Name || !*Name || !Directory || !*Directory || !PathIsRelativeW(Name))
        wcscpy(Text, Name && *Name ? Name : Directory);
    else
    {
        wcscpy(Text, Directory);
        if (Text[wcslen(Text) - 1] != '\\')
            wcscat(Text, L"\\");
        wcscat(Text, Name);
    }
    if (wcslen(Text) >= MAX_PATH)
    {
        *Target = 0;
        return NULL;
    }
    return wcscpy(Target, Text);
}

BOOL WINAPI PathAppendW(LPWSTR Path, LPCWSTR More)
{
    WCHAR Directory[TEXT_ROOM];

    while (*More == '\\')
        More++;
    wcscpy(Directory, Path);
    return PathCombineW(Path, Directory, More) != NULL;
}

int WINAPI PathParseIconLocationW(LPWSTR Path)
{
    WCHAR *Comma = wcschr(Path, ',');
    int Index = 0;

    if (Comma)
    {
        Index = _wtoi(Comma + 1);
        *Comma = 0;
    }
    PathUnquoteSpacesW(Path);
    PathRemoveBlanksW(Path);
    return Index;
}

BOOL WINAPI PathUnquoteSpacesW(LPWSTR Path)
{
    size_t Length = wcslen(Path);

    if (Length < 2 || Path[0] != '"' || Path[Length - 1] != '"')
        return FALSE;
    Path[Length - 1] = 0;
    memmove(Path, Path + 1, (Length - 1) * sizeof(WCHAR));
    return TRUE;
}

BOOL WINAPI PathIsValidCharW(WCHAR Character, DWORD Class) { return !wcschr(L"\\/:*?\"<>|", Character); }

BOOL WINAPI StrTrimW(LPWSTR Text, LPCWSTR Set)
{
    size_t Length = wcslen(Text), Start = 0;

    while (Length && wcschr(Set, Text[Length - 1]))
        Text[--Length] = 0;
    while (Text[Start] && wcschr(Set, Text[Start]))
        Start++;
    memmove(Text, Text + Start, (Length - Start + 1) * sizeof(WCHAR));
    return TRUE;
}

VOID WINAPI PathRemoveBlanksW(LPWSTR Path) { StrTrimW(Path, L" "); }

LPWSTR WINAPI StrPBrkW(LPCWSTR Text, LPCWSTR Set) { return wcspbrk(Text, Set); }

LPWSTR WINAPI StrFormatKBSizeW(LONGLONG Size, LPWSTR Buffer, UINT Count)
{
    _snwprintf(Buffer, Count, L"%llu KB", (Size + 1023) / 1024);
    return Buffer;
}

void WINAPI SHGetSetSettings(LPSHELLSTATE State, DWORD Mask, BOOL Set)
{
    memset(State, 0, sizeof(*State));
    State->fShowExtensions = !HideAllExtensions;
}

HRESULT WINAPI SHGetKnownFolderPath(REFKNOWNFOLDERID Id, DWORD Flags, HANDLE Token, PWSTR *Path)
{
    *Path = NULL;
    for (unsigned Index = 0; Index < KnownFolderCount; Index++)
    {
        if (IsEqualGUID(Id, *KnownFolderId[Index]))
            return SHStrDupW(KnownFolder[Index], Path);
    }
    return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
}

BOOL WINAPI SHGetSpecialFolderPathW(HWND Window, LPWSTR Path, int Folder, BOOL Create)
{
    if ((Folder & 0xff) != CSIDL_PERSONAL)
        return FALSE;
    wcscpy(Path, L"C:\\Users\\Me\\Documents");
    return TRUE;
}

HRESULT WINAPI SHGetFolderPathW(HWND Window, int Folder, HANDLE Token, DWORD Flags, LPWSTR Path)
{
    wcscpy(Path, L"C:\\Users\\Me\\Desktop");
    return S_OK;
}

int WINAPI LoadStringW(HINSTANCE Module, UINT Id, LPWSTR Buffer, int Count) { return _snwprintf(Buffer, Count, L"string %u", Id); }

HRESULT WINAPI SHLoadIndirectString(PCWSTR Source, PWSTR Target, UINT Count, void **Reserved)
{
    return Source[0] == '@' ? StringCchPrintfW(Target, Count, L"Localized %s", Source + 1) : E_FAIL;
}

}

BOOL PathIsDotOrDotDotW(LPCWSTR Path) { return !wcscmp(Path, L".") || !wcscmp(Path, L".."); }
BOOL PathIsValidElement(LPCWSTR Path) { return *Path && !PathIsDotOrDotDotW(Path) && !wcspbrk(Path, L"/:*?\"<>|"); }
BOOL PathIsDosDevice(LPCWSTR Name) { return !_wcsicmp(Name, L"NUL") || !_wcsicmp(Name, L"COM1"); }
HRESULT SHILAppend(LPITEMIDLIST Item, LPITEMIDLIST *List)
{
    LPITEMIDLIST Old = *List;
    HRESULT Result;

    if (!Old)
    {
        *List = Item;
        return S_OK;
    }
    Result = SHILCombine(Old, Item, List);
    ILFree(Old);
    ILFree(Item);
    return Result;
}

int WINAPI SHELL_StrCmpLogical(LPCWSTR First, LPCWSTR Second) { return _wcsicmp(First, Second); }
