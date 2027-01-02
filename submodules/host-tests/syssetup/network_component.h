/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     INF files, registry and identifiers for the tests that install a network component
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <rpc.h>
#include <winsvc.h>
#include <hostcheck.h>

#define CLASS_GUID L"{4D36E975-E325-11CE-BFC1-08002BE10318}"
#define PACKAGE_ROOT L"C:\\Windows\\System32\\DriverStore\\FileRepository\\component.inf_amd64_1"
#define FILTER_INSTANCE L"{6F0C2D51-8E0B-4B55-9C0E-3A7E5B1D2C94}"
#define INSTANCE_ID L"01234567-89ab-cdef-0123-456789abcdef"
#define NETWORK_KEY L"SYSTEM\\CurrentControlSet\\Control\\Network\\"
#define SERVICE_KEY L"SYSTEM\\CurrentControlSet\\Services\\"
#define FIND_HANDLE ((HANDLE)(ULONG_PTR)0x500)
#define QUEUE_CONTEXT ((PVOID)(ULONG_PTR)0x600)
#define LONG_SECTION L"0123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890123456789" \
                     L"0123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890123456789" \
                     L"0123456789012345678901234567890123456789012345678901234"
#define MAX_KEYS 8
#define MAX_VALUES 32

typedef struct _INF_LINE
{
    ULONG File;
    PCWSTR Section;
    PCWSTR Fields[4];
} INF_LINE;

typedef struct _VALUE
{
    HKEY Key;
    WCHAR Name[32];
    DWORD Type;
    DWORD Size;
    BYTE Data[512];
} VALUE;

static const PCWSTR FileNames[] = { L"other.inf", L"component.inf", L"late.inf", L"noclass.inf", L"long.inf",
                                     L"platform.inf", L"older.inf", L"newer.inf", L"equal.inf", L"remove.inf" };

static const INF_LINE Lines[] =
{
    { 0, L"Version", { L"Signature", L"$Windows NT$" } },
    { 0, L"Manufacturer", { L"Maker", L"Models", L"NTamd64" } },
    { 0, L"Models.NTamd64", { L"Some device", L"Device.Install", L"SOME_DEVICE" } },
    { 1, L"Version", { L"ClassGuid", CLASS_GUID } },
    { 1, L"Manufacturer", { L"First", L"First.Models", L"NTamd64" } },
    { 1, L"Manufacturer", { L"Second", L"Second.Models", L"NTamd64" } },
    { 1, L"First.Models.NTamd64", { L"Another protocol", L"Other.Install", L"OTHER_ID" } },
    { 1, L"Second.Models.NTamd64", { L"A client", L"Client.Install", L"CLIENT_ID" } },
    { 1, L"Second.Models.NTamd64", { L"A protocol", L"Protocol.Install", L"PROTOCOL_ID" } },
    { 1, L"Protocol.Install", { L"Characteristics", L"0xA0" } },
    { 1, L"Protocol.Install.Services", { L"AddService", L"Proto", L"2", L"Proto.Service" } },
    { 1, L"Protocol.Install.Services", { L"AddService", L"ProtoHelper", L"", L"Helper.Service" } },
    { 1, L"Proto.Service", { L"DisplayName", L"Protocol driver" } },
    { 1, L"Proto.Service", { L"ServiceType", L"1" } },
    { 1, L"Proto.Service", { L"StartType", L"1" } },
    { 1, L"Proto.Service", { L"ErrorControl", L"1" } },
    { 1, L"Proto.Service", { L"ServiceBinary", L"C:\\Windows\\system32\\drivers\\proto.sys" } },
    { 1, L"Proto.Service", { L"LoadOrderGroup", L"PNP_TDI" } },
    { 1, L"Proto.Service", { L"Dependencies", L"Afd", L"+TDI", L"Nsi" } },
    { 1, L"Helper.Service", { L"ServiceType", L"0x20" } },
    { 1, L"Helper.Service", { L"StartType", L"2" } },
    { 1, L"Helper.Service", { L"ErrorControl", L"1" } },
    { 1, L"Helper.Service", { L"ServiceBinary", L"C:\\Windows\\system32\\svchost.exe" } },
    { 2, L"Version", { L"ClassGuid", CLASS_GUID } },
    { 2, L"Manufacturer", { L"First", L"Missing.Models", L"NTamd64" } },
    { 2, L"Manufacturer", { L"Second", L"Late.Models", L"NTamd64" } },
    { 2, L"Late.Models.NTamd64", { L"A late protocol", L"Late.Install", L"LATE_ID" } },
    { 2, L"Late.Install.Services", { L"AddService", L"Late", L"2", L"Late.Service" } },
    { 3, L"Version", { L"Signature", L"$Windows NT$" } },
    { 3, L"Manufacturer", { L"Maker", L"NoClass.Models", L"NTamd64" } },
    { 3, L"NoClass.Models.NTamd64", { L"No class", L"NoClass.Install", L"NO_CLASS_ID" } },
    { 4, L"Version", { L"ClassGuid", CLASS_GUID } },
    { 4, L"Manufacturer", { L"Maker", L"Long.Models", L"NTamd64" } },
    { 4, L"Long.Models.NTamd64", { L"A long name", LONG_SECTION, L"LONG_ID" } },
    { 4, LONG_SECTION L".Services", { L"AddService", L"Long", L"2", L"Long.Service" } },
    { 5, L"Version", { L"Class", L"NetTrans" } },
    { 5, L"Version", { L"DriverVer", L"01/01/2026", L"1.0.0.0" } },
    { 5, L"Manufacturer", { L"Maker", L"Plain" } },
    { 5, L"Manufacturer", { L"Maker", L"Platform", L"NTamd64" } },
    { 5, L"Plain", { L"For 32-bit x86", L"Plain.Install", L"PLAIN_ID" } },
    { 5, L"Platform", { L"Without a platform", L"Plain.Install", L"PLATFORM_ID" } },
    { 5, L"Platform.NTamd64", { L"With a platform", L"Platform.Install", L"PLATFORM_ID" } },
    { 5, L"Platform.NTamd64", { L"A filter", L"Filter.Install", L"FILTER_ID" } },
    { 5, L"Platform.NTamd64", { L"Version 1", L"Platform.Install", L"VERSION_ID" } },
    { 5, L"Platform.NTamd64", { L"Same version 1", L"Platform.Install", L"EQUAL_ID" } },
    { 5, L"Platform.Install", { L"Characteristics", L"0x8" } },
    { 5, L"Platform.Install", { L"NetCfgInstanceId", FILTER_INSTANCE } },
    { 5, L"Platform.Install.NTamd64", { L"Characteristics", L"0x28" } },
    { 5, L"Platform.Install.NTamd64", { L"NetCfgInstanceId", FILTER_INSTANCE } },
    { 5, L"Filter.Install", { L"Characteristics", L"0x40000" } },
    { 5, L"Filter.Install", { L"NetCfgInstanceId", FILTER_INSTANCE } },
    { 6, L"Version", { L"ClassGuid", CLASS_GUID } },
    { 6, L"Manufacturer", { L"Maker", L"Models", L"NTamd64" } },
    { 6, L"Models.NTamd64", { L"Without a date", L"Older.Install", L"VERSION_ID" } },
    { 7, L"Version", { L"ClassGuid", CLASS_GUID } },
    { 7, L"Version", { L"DriverVer", L"12/30/2026", L"0.1.0.0" } },
    { 7, L"Manufacturer", { L"Maker", L"Models", L"NTamd64" } },
    { 7, L"Models.NTamd64", { L"Version 2", L"Newer.Install", L"VERSION_ID" } },
    { 8, L"Version", { L"ClassGuid", CLASS_GUID } },
    { 8, L"Version", { L"DriverVer", L"01/01/2026", L"1.0.0.0" } },
    { 8, L"Manufacturer", { L"Maker", L"Models", L"NTamd64" } },
    { 8, L"Models.NTamd64", { L"Same version 2", L"Equal.Install", L"EQUAL_ID" } },
    { 9, L"Version", { L"ClassGuid", CLASS_GUID } },
    { 9, L"Filter.Install.Remove", { L"DelReg", L"Filter.Values" } },
    { 9, L"Filter.Install.Remove.Services", { L"DelService", L"Filter", L"0x200" } },
};

static struct
{
    RPC_STATUS UuidCreate;
    RPC_STATUS UuidToString;
    LONG CreateKey;
    LONG SetValue;
    ULONG SetValueAt;
    DWORD InstallSection;
} Fail;

static DWORD LastError;
static ULONG KeysOpen, KeysCreated, KeysClosed, WrongCloses;
static BOOL KeyIsOpen[MAX_KEYS];
static WCHAR KeyPath[MAX_KEYS][128];
static VALUE Values[MAX_VALUES];
static ULONG ValueCount;
static LONG Blocks, OpenInfs, Finds, Queues, Uuids;
static ULONG NextFile;
static WCHAR Installed[4][300];
static UINT InstallFlags[4];
static HKEY InstallKeys[4];
static ULONG InstallCount;
static WCHAR OnlineServices[300];
static WCHAR UuidText[40];
static WCHAR SourceRoots[4][120];
static WCHAR DeletedTree[200];
static BOOL KeyExists;

DECLSPEC_NORETURN VOID __cdecl UnexpectedCall(const char *Name)
{
    fprintf(stderr, "unexpected call of %s\n", Name);
    abort();
}

VOID WINAPI SetLastError(DWORD Error)
{
    LastError = Error;
}

DWORD WINAPI GetLastError(VOID)
{
    return LastError;
}

HANDLE WINAPI GetProcessHeap(VOID)
{
    return (HANDLE)(ULONG_PTR)0x1000;
}

LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Bytes)
{
    (void)Heap;
    Blocks++;
    return (Flags & HEAP_ZERO_MEMORY) ? calloc(1, Bytes) : malloc(Bytes);
}

BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Block)
{
    (void)Heap; (void)Flags;
    Blocks--;
    free(Block);
    return TRUE;
}

UINT WINAPI GetWindowsDirectoryW(LPWSTR Buffer, UINT Size)
{
    static const WCHAR Directory[] = L"C:\\Windows";

    if (Size < ARRAYSIZE(Directory))
        return ARRAYSIZE(Directory);
    wcscpy(Buffer, Directory);
    return ARRAYSIZE(Directory) - 1;
}

HANDLE WINAPI FindFirstFileW(LPCWSTR Pattern, LPWIN32_FIND_DATAW Data)
{
    HOST_CHECK(!_wcsicmp(Pattern, L"C:\\Windows\\inf\\*.inf"));
    ZeroMemory(Data, sizeof(*Data));
    wcscpy(Data->cFileName, FileNames[0]);
    NextFile = 1;
    Finds++;
    return FIND_HANDLE;
}

BOOL WINAPI FindNextFileW(HANDLE Find, LPWIN32_FIND_DATAW Data)
{
    HOST_CHECK(Find == FIND_HANDLE);
    if (NextFile >= ARRAYSIZE(FileNames))
    {
        SetLastError(ERROR_NO_MORE_FILES);
        return FALSE;
    }
    wcscpy(Data->cFileName, FileNames[NextFile++]);
    return TRUE;
}

BOOL WINAPI FindClose(HANDLE Find)
{
    HOST_CHECK(Find == FIND_HANDLE);
    Finds--;
    return TRUE;
}

RPC_STATUS RPC_ENTRY UuidCreate(UUID *Uuid)
{
    static const UUID New = { 0x01234567, 0x89ab, 0xcdef, { 0x01, 0x23, 0x45, 0x67, 0x89, 0xab, 0xcd, 0xef } };

    *Uuid = New;
    return Fail.UuidCreate;
}

RPC_STATUS RPC_ENTRY UuidToStringW(UUID *Uuid, RPC_WSTR *Text)
{
    char Digits[40];
    ULONG Index;

    if (Fail.UuidToString != RPC_S_OK)
        return Fail.UuidToString;
    HOST_CHECK(Uuids == 0);
    snprintf(Digits, sizeof(Digits), "%08x-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x", (unsigned)Uuid->Data1, Uuid->Data2, Uuid->Data3,
             Uuid->Data4[0], Uuid->Data4[1], Uuid->Data4[2], Uuid->Data4[3], Uuid->Data4[4], Uuid->Data4[5], Uuid->Data4[6],
             Uuid->Data4[7]);
    for (Index = 0; Index < sizeof(Digits); Index++)
        UuidText[Index] = (WCHAR)Digits[Index];
    Uuids++;
    *Text = UuidText;
    return RPC_S_OK;
}

RPC_STATUS RPC_ENTRY RpcStringFreeW(RPC_WSTR *Text)
{
    HOST_CHECK(*Text == UuidText);
    Uuids--;
    *Text = NULL;
    return RPC_S_OK;
}

static ULONG KeyIndex(HKEY Key)
{
    ULONG_PTR Index = ((ULONG_PTR)Key - 0x100) / 0x10;

    return ((ULONG_PTR)Key & 0xf) == 0 && Index < KeysCreated && KeyIsOpen[Index] ? (ULONG)Index : MAX_KEYS;
}

LONG WINAPI RegCreateKeyExW(HKEY Root, LPCWSTR Path, DWORD Reserved, LPWSTR Class, DWORD Options, REGSAM Access,
                            const LPSECURITY_ATTRIBUTES Security, PHKEY Key, LPDWORD Disposition)
{
    (void)Reserved; (void)Class; (void)Access; (void)Security;
    HOST_CHECK(Root == HKEY_LOCAL_MACHINE && Options == REG_OPTION_NON_VOLATILE);
    if (Fail.CreateKey != ERROR_SUCCESS)
        return Fail.CreateKey;
    HOST_CHECK(KeysCreated < MAX_KEYS);
    wcscpy(KeyPath[KeysCreated], Path);
    KeyIsOpen[KeysCreated] = TRUE;
    *Key = (HKEY)(ULONG_PTR)(0x100 + 0x10 * KeysCreated);
    KeysCreated++;
    KeysOpen++;
    if (Disposition)
        *Disposition = KeyExists ? REG_OPENED_EXISTING_KEY : REG_CREATED_NEW_KEY;
    return ERROR_SUCCESS;
}

#ifndef OWN_DELETE_TREE
LONG WINAPI RegDeleteTreeW(HKEY Key, LPCWSTR SubKey)
{
    HOST_CHECK(Key == HKEY_LOCAL_MACHINE && KeysOpen == 0 && DeletedTree[0] == 0);
    wcscpy(DeletedTree, SubKey);
    return ERROR_SUCCESS;
}
#endif

LONG WINAPI RegCloseKey(HKEY Key)
{
    ULONG Index = KeyIndex(Key);

#ifdef OWN_DELETE_TREE
    if (CloseOwnKey(Key))
        return ERROR_SUCCESS;
#endif
    if (Index == MAX_KEYS)
    {
        WrongCloses++;
        return ERROR_INVALID_HANDLE;
    }
    KeyIsOpen[Index] = FALSE;
    KeysClosed++;
    KeysOpen--;
    return ERROR_SUCCESS;
}

LONG WINAPI RegSetValueExW(HKEY Key, LPCWSTR Name, DWORD Reserved, DWORD Type, const BYTE *Data, DWORD Size)
{
    VALUE *Value = &Values[ValueCount];

    (void)Reserved;
    HOST_CHECK(KeyIndex(Key) != MAX_KEYS);
    if (Fail.SetValue != ERROR_SUCCESS && ValueCount == Fail.SetValueAt)
        return Fail.SetValue;
    HOST_CHECK(ValueCount < MAX_VALUES && Size <= sizeof(Value->Data));
    ValueCount++;
    Value->Key = Key;
    wcscpy(Value->Name, Name);
    Value->Type = Type;
    Value->Size = Size;
    memcpy(Value->Data, Data, Size);
    return ERROR_SUCCESS;
}

static BOOL FindLine(PINFCONTEXT Context, ULONG File, PCWSTR Section, PCWSTR Key, ULONG First)
{
    ULONG Index;

    for (Index = First; Index < ARRAYSIZE(Lines); Index++)
    {
        if (Lines[Index].File == File && !_wcsicmp(Lines[Index].Section, Section) &&
            (Key == NULL || !_wcsicmp(Lines[Index].Fields[0], Key)))
        {
            Context->Inf = (PVOID)(ULONG_PTR)(File + 1);
            Context->CurrentInf = Context->Inf;
            Context->Line = Index;
            return TRUE;
        }
    }
    SetLastError(ERROR_LINE_NOT_FOUND);
    return FALSE;
}

HINF WINAPI SetupOpenInfFileW(PCWSTR Name, PCWSTR Class, DWORD Style, PUINT ErrorLine)
{
    PCWSTR File = wcsrchr(Name, L'\\');
    ULONG Index;

    (void)Class; (void)ErrorLine;
    HOST_CHECK(Style == INF_STYLE_WIN4);
    HOST_CHECK(File == NULL || !_wcsnicmp(Name, L"C:\\Windows\\inf\\", 15));
    File = File ? File + 1 : Name;
    for (Index = 0; Index < ARRAYSIZE(FileNames); Index++)
    {
        if (!_wcsicmp(File, FileNames[Index]))
        {
            OpenInfs++;
            return (HINF)(ULONG_PTR)(Index + 1);
        }
    }
    SetLastError(ERROR_FILE_NOT_FOUND);
    return INVALID_HANDLE_VALUE;
}

VOID WINAPI SetupCloseInfFile(HINF Inf)
{
    HOST_CHECK(Inf != NULL && Inf != INVALID_HANDLE_VALUE);
    OpenInfs--;
}

BOOL WINAPI SetupFindFirstLineW(HINF Inf, PCWSTR Section, PCWSTR Key, PINFCONTEXT Context)
{
    return FindLine(Context, (ULONG)(ULONG_PTR)Inf - 1, Section, Key, 0);
}

BOOL WINAPI SetupFindNextLine(PINFCONTEXT Context, PINFCONTEXT Next)
{
    return FindLine(Next, Lines[Context->Line].File, Lines[Context->Line].Section, NULL, Context->Line + 1);
}

BOOL WINAPI SetupFindNextMatchLineW(PINFCONTEXT Context, PCWSTR Key, PINFCONTEXT Next)
{
    return FindLine(Next, Lines[Context->Line].File, Lines[Context->Line].Section, Key, Context->Line + 1);
}

DWORD WINAPI SetupGetFieldCount(PINFCONTEXT Context)
{
    DWORD Count = 0;

    while (Count + 1 < ARRAYSIZE(Lines[0].Fields) && Lines[Context->Line].Fields[Count + 1])
        Count++;
    return Count;
}

BOOL WINAPI SetupGetStringFieldW(PINFCONTEXT Context, DWORD Field, PWSTR Buffer, DWORD Size, PDWORD Required)
{
    PCWSTR Text = Field < ARRAYSIZE(Lines[0].Fields) ? Lines[Context->Line].Fields[Field] : NULL;

    SetLastError(ERROR_SUCCESS);
    if (Text == NULL)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (Required)
        *Required = (DWORD)wcslen(Text) + 1;
    if (Buffer == NULL)
        return TRUE;
    if (wcslen(Text) >= Size)
    {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }
    wcscpy(Buffer, Text);
    return TRUE;
}

BOOL WINAPI SetupGetIntField(PINFCONTEXT Context, DWORD Field, PINT Value)
{
    PCWSTR Text = Lines[Context->Line].Fields[Field];
    INT Base = Text[0] == L'0' && Text[1] == L'x' ? 16 : 10, Digit;

    if (Base == 16)
        Text += 2;
    for (*Value = 0; *Text; Text++)
    {
        Digit = *Text <= L'9' ? *Text - L'0' : (*Text | 0x20) - L'a' + 10;
        *Value = *Value * Base + Digit;
    }
    return TRUE;
}

static BOOL HasSection(ULONG File, PCWSTR Section)
{
    INFCONTEXT Line;
    DWORD Error = LastError;
    BOOL Found = FindLine(&Line, File, Section, NULL, 0);

    LastError = Error;
    return Found;
}

/* A 64-bit system takes only the models of its own platform */
BOOL WINAPI SetupDiGetActualModelsSectionW(PINFCONTEXT Context, PSP_ALTPLATFORM_INFO Platform, PWSTR Section, DWORD Size,
                                           PDWORD Required, PVOID Reserved)
{
    HOST_CHECK(Platform == NULL && Required == NULL && Reserved == NULL);
    if (SetupGetFieldCount(Context) < 2)
    {
        SetLastError(ERROR_NOT_FOUND);
        return FALSE;
    }
    HOST_CHECK(Size > wcslen(Lines[Context->Line].Fields[1]) + 8);
    wcscpy(Section, Lines[Context->Line].Fields[1]);
    wcscat(Section, L".");
    wcscat(Section, Lines[Context->Line].Fields[2]);
    return TRUE;
}

BOOL WINAPI SetupDiGetActualSectionToInstallW(HINF Inf, PCWSTR Section, PWSTR Actual, DWORD Size, PDWORD Required, PWSTR *Extension)
{
    WCHAR Platform[300];

    HOST_CHECK(Required == NULL && Extension == NULL && Size > wcslen(Section));
    wcscpy(Platform, Section);
    wcscat(Platform, L".NTamd64");
    wcscpy(Actual, HasSection((ULONG)(ULONG_PTR)Inf - 1, Platform) ? Platform : Section);
    return TRUE;
}

BOOL WINAPI SetupDiClassGuidsFromNameW(PCWSTR Name, LPGUID Guids, DWORD Size, PDWORD Required)
{
    static const GUID Transport = { 0x4d36e975, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } };

    HOST_CHECK(Size == 1);
    *Required = _wcsicmp(Name, L"NetTrans") == 0;
    if (*Required)
        *Guids = Transport;
    return TRUE;
}

BOOL WINAPI SetupGetInfDriverStoreLocationW(PCWSTR Name, PSP_ALTPLATFORM_INFO Platform, PCWSTR Locale, PWSTR Location, DWORD Size,
                                            PDWORD Required)
{
    HOST_CHECK(Platform == NULL && Locale == NULL && Required == NULL && !_wcsnicmp(Name, L"C:\\Windows\\inf\\", 15));
    if (_wcsicmp(Name + 15, L"component.inf"))
    {
        SetLastError(ERROR_NOT_FOUND);
        return FALSE;
    }
    HOST_CHECK(Size > ARRAYSIZE(PACKAGE_ROOT L"\\component.inf"));
    wcscpy(Location, PACKAGE_ROOT L"\\component.inf");
    return TRUE;
}

BOOL WINAPI SetupGetLineTextW(PINFCONTEXT Context, HINF Inf, PCWSTR Section, PCWSTR Key, PWSTR Buffer, DWORD Size, PDWORD Required)
{
    INFCONTEXT Found;

    HOST_CHECK(Context == NULL);
    return SetupFindFirstLineW(Inf, Section, Key, &Found) && SetupGetStringFieldW(&Found, 1, Buffer, Size, Required);
}

PVOID WINAPI SetupInitDefaultQueueCallback(HWND Owner)
{
    HOST_CHECK(Owner == NULL);
    Queues++;
    return QUEUE_CONTEXT;
}

VOID WINAPI SetupTermDefaultQueueCallback(PVOID Context)
{
    HOST_CHECK(Context == QUEUE_CONTEXT);
    Queues--;
}

UINT WINAPI SetupDefaultQueueCallbackW(PVOID Context, UINT Notification, UINT_PTR Param1, UINT_PTR Param2)
{
    (void)Context; (void)Notification; (void)Param1; (void)Param2;
    UnexpectedCall("SetupDefaultQueueCallbackW");
}

BOOL WINAPI SetupInstallFromInfSectionW(HWND Owner, HINF Inf, PCWSTR Section, UINT Flags, HKEY RelativeKey, PCWSTR SourceRoot,
                                        UINT CopyFlags, PSP_FILE_CALLBACK_W Callback, PVOID Context, HDEVINFO DeviceInfoSet,
                                        PSP_DEVINFO_DATA DeviceInfoData)
{
    (void)Owner; (void)CopyFlags; (void)Callback; (void)Context; (void)DeviceInfoSet; (void)DeviceInfoData;
    HOST_CHECK((ULONG_PTR)Inf - 1 < ARRAYSIZE(FileNames));
#ifndef OWN_DELETE_TREE
    HOST_CHECK(KeyIndex(RelativeKey) != MAX_KEYS);
#endif
    if (Fail.InstallSection != ERROR_SUCCESS)
    {
        SetLastError(Fail.InstallSection);
        return FALSE;
    }
    HOST_CHECK(InstallCount < ARRAYSIZE(Installed));
    wcscpy(Installed[InstallCount], Section);
    wcscpy(SourceRoots[InstallCount], SourceRoot ? SourceRoot : L"");
    InstallFlags[InstallCount] = Flags;
    InstallKeys[InstallCount++] = RelativeKey;
    return TRUE;
}

BOOL WINAPI SetupInstallServicesFromInfSectionW(HINF Inf, PCWSTR Section, DWORD Flags)
{
    ULONG Index = 0;

    HOST_CHECK((ULONG_PTR)Inf - 1 < ARRAYSIZE(FileNames) && Flags == 0);
    do
        OnlineServices[Index] = Section[Index];
    while (Section[Index++] != 0);
    return TRUE;
}

static VOID ResetFakes(VOID)
{
    KeysOpen = KeysCreated = KeysClosed = WrongCloses = ValueCount = InstallCount = NextFile = 0;
    Blocks = OpenInfs = Finds = Queues = Uuids = 0;
    ZeroMemory(KeyIsOpen, sizeof(KeyIsOpen));
    ZeroMemory(Values, sizeof(Values));
    OnlineServices[0] = DeletedTree[0] = 0;
    SetLastError(0xdeadbeef);
}

static VOID CheckAllReleased(VOID)
{
    HOST_CHECK_MSG(WrongCloses == 0, "a key that was not open was closed %u times", WrongCloses);
    HOST_CHECK(KeysOpen == 0 && KeysClosed == KeysCreated);
    HOST_CHECK(Blocks == 0 && OpenInfs == 0 && Finds == 0 && Queues == 0 && Uuids == 0);
}

static const VALUE *GetValue(ULONG KeyNumber, PCWSTR Name)
{
    ULONG Index;

    for (Index = 0; Index < ValueCount; Index++)
    {
        if (Values[Index].Key == (HKEY)(ULONG_PTR)(0x100 + 0x10 * KeyNumber) && !wcscmp(Values[Index].Name, Name))
            return &Values[Index];
    }
    return NULL;
}

static VOID CheckText(ULONG KeyNumber, PCWSTR Name, DWORD Type, PCWSTR Text, DWORD Characters)
{
    const VALUE *Value = GetValue(KeyNumber, Name);

    HOST_CHECK(Value && Value->Type == Type && Value->Size == Characters * sizeof(WCHAR) && !memcmp(Value->Data, Text, Value->Size));
}

static VOID CheckNumber(ULONG KeyNumber, PCWSTR Name, DWORD Number)
{
    const VALUE *Value = GetValue(KeyNumber, Name);

    HOST_CHECK(Value && Value->Type == REG_DWORD && Value->Size == sizeof(DWORD) && *(const DWORD *)Value->Data == Number);
}

#define CHECK_TYPED_TEXT(Key, Name, Type, Text) CheckText(Key, Name, Type, Text, ARRAYSIZE(Text))
#define CHECK_TEXT(Key, Name, Text) CHECK_TYPED_TEXT(Key, Name, REG_SZ, Text)

/* A failure takes back the key that it made */
static VOID CheckDeleted(ULONG Keys)
{
    if (Keys == 0 || KeyExists)
        HOST_CHECK(DeletedTree[0] == 0);
    else
        HOST_CHECK(!wcscmp(DeletedTree, KeyPath[0]));
}

static VOID CheckInstanceKey(VOID)
{
    HOST_CHECK(!wcscmp(SourceRoots[0], PACKAGE_ROOT) && DeletedTree[0] == 0);
    HOST_CHECK(!wcscmp(KeyPath[0], NETWORK_KEY CLASS_GUID L"\\{" INSTANCE_ID L"}"));
    CheckNumber(0, L"Characteristics", 0xA0);
    CHECK_TEXT(0, L"ComponentId", L"PROTOCOL_ID");
    CHECK_TEXT(0, L"Description", L"A protocol");
    CHECK_TEXT(0, L"InfPath", L"component.inf");
    CHECK_TEXT(0, L"InfSection", L"Protocol.Install");
    HOST_CHECK(!wcscmp(Installed[0], L"Protocol.Install"));
    HOST_CHECK(InstallFlags[0] == SPINST_ALL && InstallKeys[0] == (HKEY)(ULONG_PTR)0x100);
}
