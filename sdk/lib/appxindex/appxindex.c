/*
 * PROJECT:     LiberNT package index
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Reads the package index
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <winnls.h>
#include <strsafe.h>
#define NTOS_MODE_USER
#include <ndk/rtlfuncs.h>
#include <appxindex.h>

#define FULL_NAME_FIELDS 5

typedef struct _NAME_FIELD
{
    PCWSTR Text;
    INT Length;
} NAME_FIELD;

static
BOOL
SplitFullName(
    _In_ PCWSTR FullName,
    _Out_writes_(FULL_NAME_FIELDS) NAME_FIELD *Fields)
{
    PCWSTR Start = FullName;
    ULONG Count = 0;

    for (;; FullName++)
    {
        if (*FullName && *FullName != L'_')
            continue;
        if (Count == FULL_NAME_FIELDS)
            return FALSE;
        Fields[Count].Text = Start;
        Fields[Count].Length = (INT)(FullName - Start);
        Count++;
        if (!*FullName)
            return Count == FULL_NAME_FIELDS;
        Start = FullName + 1;
    }
}

static
BOOL
SameField(
    _In_ const NAME_FIELD *First,
    _In_ const NAME_FIELD *Second)
{
    return First->Length == Second->Length &&
           (!First->Length ||
            CompareStringOrdinal(First->Text, First->Length, Second->Text, Second->Length, TRUE) == CSTR_EQUAL);
}

ULONGLONG
AppxNameVersion(
    _In_ PCWSTR FullName)
{
    NAME_FIELD Fields[FULL_NAME_FIELDS];
    ULONGLONG Version = 0;
    ULONG Part = 0;
    INT Index;

    if (!SplitFullName(FullName, Fields))
        return 0;
    for (Index = 0; Index < Fields[1].Length; Index++)
    {
        if (Fields[1].Text[Index] == L'.')
        {
            Version = (Version | Part) << 16;
            Part = 0;
        }
        else
        {
            Part = (Part * 10 + (Fields[1].Text[Index] - L'0')) & 0xFFFF;
        }
    }
    return Version | Part;
}

BOOL
AppxNameFamily(
    _In_ PCWSTR FullName,
    _Out_writes_(APPX_FAMILY_NAME_SIZE) PWSTR Family)
{
    NAME_FIELD Fields[FULL_NAME_FIELDS];

    Family[0] = UNICODE_NULL;
    return SplitFullName(FullName, Fields) &&
           SUCCEEDED(StringCchPrintfW(Family, APPX_FAMILY_NAME_SIZE, L"%.*s_%.*s", Fields[0].Length, Fields[0].Text,
                                      Fields[4].Length, Fields[4].Text));
}

/* A user has at most one version of the packages that share a name, a publisher and a resource */
BOOL
AppxNameSameSlot(
    _In_ PCWSTR First,
    _In_ PCWSTR Second)
{
    NAME_FIELD A[FULL_NAME_FIELDS], B[FULL_NAME_FIELDS];

    return SplitFullName(First, A) && SplitFullName(Second, B) &&
           SameField(&A[0], &B[0]) && SameField(&A[3], &B[3]) && SameField(&A[4], &B[4]);
}

VOID
AppxIndexFree(
    _In_opt_ PVOID Memory)
{
    if (Memory)
        HeapFree(GetProcessHeap(), 0, Memory);
}

static
LONG
OpenIndexKey(
    _In_ PCWSTR Root,
    _In_opt_ PCWSTR Sid,
    _In_ PCWSTR FullName,
    _Out_ PHKEY Key)
{
    WCHAR Path[ARRAYSIZE(APPX_INDEX_PACKAGES) + 2 * APPX_INDEX_NAME_SIZE];

    *Key = NULL;
    if (wcschr(FullName, L'\\') || (Sid && wcschr(Sid, L'\\')) ||
        FAILED(StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\%s%s%s", Root, Sid ? Sid : L"", Sid ? L"\\" : L"", FullName)))
    {
        return ERROR_INVALID_PARAMETER;
    }
    return RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_QUERY_VALUE | KEY_WOW64_64KEY, Key);
}

DWORD
AppxIndexReadState(
    _In_ PCWSTR Root,
    _In_opt_ PCWSTR Sid,
    _In_ PCWSTR FullName)
{
    DWORD State = 0, Type = REG_NONE, Size = sizeof(State);
    HKEY Key;

    if (OpenIndexKey(Root, Sid, FullName, &Key) != ERROR_SUCCESS)
        return 0;
    if (RegQueryValueExW(Key, APPX_VALUE_STATE, NULL, &Type, (PBYTE)&State, &Size) != ERROR_SUCCESS || Type != REG_DWORD)
        State = 0;
    RegCloseKey(Key);
    return State;
}

/* The list is read again when the key changed under the enumeration, so it is the state of one moment */
LONG
AppxIndexListKeys(
    _In_ PCWSTR Path,
    _Outptr_ PAPPX_NAME_LIST *List)
{
    PAPPX_NAME_LIST Names = NULL;
    FILETIME Before, After;
    DWORD Count, CountAfter, Length;
    LONG Error;
    HKEY Key;

    *List = NULL;
    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_READ | KEY_WOW64_64KEY, &Key);
    if (Error == ERROR_FILE_NOT_FOUND)
    {
        Names = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Names));
        *List = Names;
        return Names ? ERROR_SUCCESS : ERROR_NOT_ENOUGH_MEMORY;
    }
    if (Error != ERROR_SUCCESS)
        return Error;

    for (;;)
    {
        Error = RegQueryInfoKeyW(Key, NULL, NULL, NULL, &Count, NULL, NULL, NULL, NULL, NULL, NULL, &Before);
        if (Error != ERROR_SUCCESS)
            break;
        AppxIndexFree(Names);
        Names = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY,
                          FIELD_OFFSET(APPX_NAME_LIST, Names) + (SIZE_T)max(Count, 1) * sizeof(Names->Names[0]));
        if (!Names)
        {
            Error = ERROR_NOT_ENOUGH_MEMORY;
            break;
        }
        Names->Capacity = Count;
        while (Names->Count < Count)
        {
            Length = APPX_INDEX_NAME_SIZE;
            Error = RegEnumKeyExW(Key, Names->Count, Names->Names[Names->Count], &Length, NULL, NULL, NULL, NULL);
            if (Error != ERROR_SUCCESS)
                break;
            Names->Count++;
        }
        if (Error != ERROR_SUCCESS && Error != ERROR_NO_MORE_ITEMS)
            break;
        Error = RegQueryInfoKeyW(Key, NULL, NULL, NULL, &CountAfter, NULL, NULL, NULL, NULL, NULL, NULL, &After);
        if (Error != ERROR_SUCCESS)
            break;
        if (Names->Count == CountAfter && !CompareFileTime(&Before, &After))
            break;
    }
    RegCloseKey(Key);

    if (Error != ERROR_SUCCESS)
    {
        AppxIndexFree(Names);
        return Error;
    }
    ASSERT(Names->Count <= max(Names->Capacity, 1));
    *List = Names;
    return ERROR_SUCCESS;
}

/* The packages a user has: complete entries only, and the new version alone while an update replaces the old one */
LONG
AppxIndexListUser(
    _In_ PCWSTR Sid,
    _Outptr_ PAPPX_NAME_LIST *List)
{
    WCHAR Path[ARRAYSIZE(APPX_INDEX_USERS) + APPX_INDEX_NAME_SIZE];
    PAPPX_NAME_LIST Names;
    ULONG Index, Other, Kept = 0;
    LONG Error;

    *List = NULL;
    if (!*Sid || wcschr(Sid, L'\\') || FAILED(StringCchPrintfW(Path, ARRAYSIZE(Path), APPX_INDEX_USERS L"\\%s", Sid)))
        return ERROR_INVALID_PARAMETER;
    Error = AppxIndexListKeys(Path, &Names);
    if (Error != ERROR_SUCCESS)
        return Error;

    for (Index = 0; Index < Names->Count; Index++)
    {
        if (AppxIndexReadState(APPX_INDEX_USERS, Sid, Names->Names[Index]) != APPX_STATE_READY ||
            AppxIndexReadState(APPX_INDEX_PACKAGES, NULL, Names->Names[Index]) != APPX_STATE_READY)
        {
            continue;
        }
        for (Other = 0; Other < Kept && !AppxNameSameSlot(Names->Names[Other], Names->Names[Index]); Other++)
            ;
        if (Other < Kept && AppxNameVersion(Names->Names[Other]) > AppxNameVersion(Names->Names[Index]))
            continue;
        if (Other != Index)
            CopyMemory(Names->Names[Other], Names->Names[Index], sizeof(Names->Names[0]));
        if (Other == Kept)
            Kept++;
    }
    ASSERT(Kept <= Names->Count);
    Names->Count = Kept;
    *List = Names;
    return ERROR_SUCCESS;
}

BOOL
AppxIndexHasUser(
    _In_ PCWSTR Sid,
    _In_ PCWSTR FullName)
{
    PAPPX_NAME_LIST Names;
    BOOL Found = FALSE;
    ULONG Index;

    if (AppxIndexListUser(Sid, &Names) != ERROR_SUCCESS)
        return FALSE;
    for (Index = 0; Index < Names->Count && !Found; Index++)
        Found = CompareStringOrdinal(Names->Names[Index], -1, FullName, -1, TRUE) == CSTR_EQUAL;
    AppxIndexFree(Names);
    return Found;
}

LONG
AppxIndexCurrentUser(
    _Out_writes_(APPX_INDEX_NAME_SIZE) PWSTR Sid)
{
    union
    {
        TOKEN_USER User;
        BYTE Space[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    } Buffer;
    UNICODE_STRING Text;
    HANDLE Token;
    DWORD Size;
    LONG Error = ERROR_SUCCESS;
    NTSTATUS Status;

    Sid[0] = UNICODE_NULL;
    if (!OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &Token))
    {
        if (GetLastError() != ERROR_NO_TOKEN)
            return GetLastError();
        if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token))
            return GetLastError();
    }
    if (!GetTokenInformation(Token, TokenUser, &Buffer, sizeof(Buffer), &Size))
    {
        Error = GetLastError();
    }
    else
    {
        Text.Buffer = Sid;
        Text.Length = 0;
        Text.MaximumLength = APPX_INDEX_NAME_SIZE * sizeof(WCHAR);
        Status = RtlConvertSidToUnicodeString(&Text, Buffer.User.User.Sid, FALSE);
        if (!NT_SUCCESS(Status))
            Error = RtlNtStatusToDosError(Status);
        else
            ASSERT(Sid[Text.Length / sizeof(WCHAR)] == UNICODE_NULL);
    }
    CloseHandle(Token);
    return Error;
}

static
LONG
ReadText(
    _In_ HKEY Key,
    _In_ PCWSTR Value,
    _Outptr_ PWSTR *Data)
{
    DWORD Type, Size = 0, Allocated;
    PWSTR Text = NULL;
    LONG Error;

    *Data = NULL;
    Error = RegQueryValueExW(Key, Value, NULL, &Type, NULL, &Size);
    while (Error == ERROR_SUCCESS || Error == ERROR_MORE_DATA)
    {
        AppxIndexFree(Text);
        Allocated = Size;
        Text = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, Allocated + sizeof(WCHAR));
        if (!Text)
        {
            Error = ERROR_NOT_ENOUGH_MEMORY;
            break;
        }
        Error = RegQueryValueExW(Key, Value, NULL, &Type, (PBYTE)Text, &Size);
        if (Error == ERROR_SUCCESS)
        {
            if (Type != REG_SZ)
                Error = ERROR_INVALID_DATA;
            break;
        }
    }
    if (Error != ERROR_SUCCESS)
    {
        AppxIndexFree(Text);
        return Error;
    }
    *Data = Text;
    return ERROR_SUCCESS;
}

LONG
AppxIndexReadString(
    _In_ PCWSTR FullName,
    _In_ PCWSTR Value,
    _Outptr_ PWSTR *Data)
{
    LONG Error;
    HKEY Key;

    *Data = NULL;
    Error = OpenIndexKey(APPX_INDEX_PACKAGES, NULL, FullName, &Key);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = ReadText(Key, Value, Data);
    RegCloseKey(Key);
    return Error;
}

/* ERROR_FILE_NOT_FOUND for a package that is registered from the folder of a developer */
LONG
AppxIndexReadBlockMapHash(
    _In_ PCWSTR FullName,
    _Out_writes_(APPX_BLOCK_MAP_HASH_SIZE) PBYTE Hash)
{
    DWORD Type = REG_NONE, Size = APPX_BLOCK_MAP_HASH_SIZE;
    LONG Error;
    HKEY Key;

    Error = OpenIndexKey(APPX_INDEX_PACKAGES, NULL, FullName, &Key);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = RegQueryValueExW(Key, APPX_VALUE_BLOCK_MAP_HASH, NULL, &Type, Hash, &Size);
    RegCloseKey(Key);
    if (Error == ERROR_SUCCESS && (Type != REG_BINARY || Size != APPX_BLOCK_MAP_HASH_SIZE))
        Error = ERROR_INVALID_DATA;
    return Error;
}

LONG
AppxIndexReadApplication(
    _In_ PCWSTR FullName,
    _In_ PCWSTR Id,
    _In_ PCWSTR Value,
    _Outptr_ PWSTR *Data)
{
    WCHAR Path[ARRAYSIZE(APPX_KEY_APPLICATIONS) + APPX_INDEX_NAME_SIZE];
    HKEY Package, Key;
    LONG Error;

    *Data = NULL;
    if (!*Id || wcschr(Id, L'\\') || FAILED(StringCchPrintfW(Path, ARRAYSIZE(Path), APPX_KEY_APPLICATIONS L"\\%s", Id)))
        return ERROR_FILE_NOT_FOUND;
    Error = OpenIndexKey(APPX_INDEX_PACKAGES, NULL, FullName, &Package);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = RegOpenKeyExW(Package, Path, 0, KEY_QUERY_VALUE | KEY_WOW64_64KEY, &Key);
    RegCloseKey(Package);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = ReadText(Key, Value, Data);
    RegCloseKey(Key);
    return Error;
}

LONG
AppxIndexReadInstallTime(
    _In_ PCWSTR Sid,
    _In_ PCWSTR FullName,
    _Out_ PULONGLONG Time)
{
    DWORD Type, Size = sizeof(*Time);
    LONG Error;
    HKEY Key;

    *Time = 0;
    Error = OpenIndexKey(APPX_INDEX_USERS, Sid, FullName, &Key);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = RegQueryValueExW(Key, APPX_VALUE_INSTALL_TIME, NULL, &Type, (PBYTE)Time, &Size);
    RegCloseKey(Key);
    if (Error == ERROR_SUCCESS && (Type != REG_QWORD || Size != sizeof(*Time)))
        Error = ERROR_INVALID_DATA;
    return Error;
}
