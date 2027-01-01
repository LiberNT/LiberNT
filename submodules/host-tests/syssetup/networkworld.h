/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A registry, network adapters, a notify object and a property sheet for the network configuration
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define INITGUID
#include "precomp.h"
#include <hostcheck.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#define CONTROL L"SYSTEM\\CurrentControlSet\\Control\\"
#define SERVICES L"SYSTEM\\CurrentControlSet\\Services\\"
#define DRIVER_CLASS L"{4D36E972-E325-11CE-BFC1-08002BE10318}\\"
#define TRANSPORT CONTROL L"Network\\{4D36E975-E325-11CE-BFC1-08002BE10318}\\"
#define CLIENT CONTROL L"Network\\{4D36E973-E325-11CE-BFC1-08002BE10318}\\"
#define SERVICE CONTROL L"Network\\{4D36E974-E325-11CE-BFC1-08002BE10318}\\"
#define NOTIFY_CLASS L"{0123ABCD-0000-1111-2222-333344445555}"
#define DEVICES ((HDEVINFO)(ULONG_PTR)0x800)
#define WINDOW ((HWND)(ULONG_PTR)0x900)
#define PAGE ((HPROPSHEETPAGE)(ULONG_PTR)0xA00)
#define UNTOUCHED ((PVOID)(ULONG_PTR)0x1234)
#define FIRST_KEY 0x1000
#define MAX_WORLD_KEYS 80
#define MAX_WORLD_VALUES 120

typedef struct
{
    ULONG Key;
    PCWSTR Name;
    DWORD Type;
    DWORD Size;
    BYTE Data[1400];
} WORLD_VALUE;

/* A device without a driver key has NULL there */
typedef struct
{
    PCWSTR Id;
    PCWSTR DriverKey;
    PCWSTR Description;
    WCHAR FriendlyName[300];
    ULONG Status;
    ULONG Problem;
    BOOL Gone;
} WORLD_DEVICE;

HRESULT WINAPI INetCfg_Constructor(IUnknown *Outer, REFIID InterfaceId, LPVOID *Object);

HINSTANCE netcfgx_hInstance;
static WCHAR KeyPaths[MAX_WORLD_KEYS][200];
static LONG KeyOpened[MAX_WORLD_KEYS];
static ULONG KeyCount, ValueCount, DeviceCount;
static WORLD_VALUE Values[MAX_WORLD_VALUES];
static WORLD_DEVICE Devices[8];
static LONG Blocks, FailAllocation = -1, OpenKeys, OpenDeviceLists, OpenMutexes;
static ULONG Mutexes;
static DWORD LastError;

DWORD WINAPI GetLastError(VOID) { return LastError; }
VOID WINAPI SetLastError(DWORD Error) { LastError = Error; }
int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File,
                const char *Function, const int Line, const char *Format, ...) { return 0; }
const char *wine_dbg_sprintf(const char *Format, ...) { return ""; }

/* Fresh memory is dirty. The allocation with the number FailAllocation fails */
LPVOID WINAPI CoTaskMemAlloc(SIZE_T Size)
{
    PVOID Block;

    if (FailAllocation >= 0 && FailAllocation-- == 0)
        return NULL;
    Block = malloc(Size);
    memset(Block, 0xCC, Size);
    Blocks++;
    return Block;
}

VOID WINAPI CoTaskMemFree(LPVOID Block)
{
    Blocks -= Block != NULL;
    free(Block);
}

INT WINAPI StringFromGUID2(REFGUID Id, LPOLESTR Text, INT Length)
{
    static const BYTE Order[] = { 3, 2, 1, 0, 5, 4, 7, 6, 8, 9, 10, 11, 12, 13, 14, 15 };
    ULONG Index;

    if (Length < 39)
        return 0;
    *Text++ = L'{';
    for (Index = 0; Index < ARRAYSIZE(Order); Index++)
    {
        if (Index == 4 || Index == 6 || Index == 8 || Index == 10)
            *Text++ = L'-';
        *Text++ = L"0123456789ABCDEF"[((const BYTE *)Id)[Order[Index]] >> 4];
        *Text++ = L"0123456789ABCDEF"[((const BYTE *)Id)[Order[Index]] & 15];
    }
    *Text++ = L'}';
    *Text = 0;
    return 39;
}

HRESULT WINAPI StringFromCLSID(REFCLSID Id, LPOLESTR *Text)
{
    *Text = CoTaskMemAlloc(39 * sizeof(WCHAR));
    if (*Text == NULL)
        return E_OUTOFMEMORY;
    StringFromGUID2(Id, *Text, 39);
    return S_OK;
}

HRESULT WINAPI CLSIDFromString(LPCOLESTR Text, LPCLSID Id)
{
    static const BYTE Order[] = { 3, 2, 1, 0, 5, 4, 7, 6, 8, 9, 10, 11, 12, 13, 14, 15 };
    ULONG Index, Digit, Value;
    PCWSTR Next = Text;
    WCHAR Check[39];
    BYTE Byte;

    ZeroMemory(Id, sizeof(*Id));
    if (Text == NULL || wcslen(Text) != 38)
        return CO_E_CLASSSTRING;
    for (Index = 0; Index < ARRAYSIZE(Order); Index++)
    {
        while (*Next == L'{' || *Next == L'-')
            Next++;
        for (Byte = 0, Digit = 0; Digit < 2; Digit++, Next++)
        {
            Value = *Next >= L'0' && *Next <= L'9' ? *Next - L'0' : (*Next | 0x20) >= L'a' && (*Next | 0x20) <= L'f' ?
                    (*Next | 0x20) - L'a' + 10 : 16;
            if (Value > 15)
                return CO_E_CLASSSTRING;
            Byte = (BYTE)(Byte << 4 | Value);
        }
        ((BYTE *)Id)[Order[Index]] = Byte;
    }
    StringFromGUID2(Id, Check, ARRAYSIZE(Check));
    return _wcsicmp(Check, Text) == 0 ? S_OK : CO_E_CLASSSTRING;
}

HANDLE WINAPI CreateMutexW(LPSECURITY_ATTRIBUTES Security, BOOL Owned, LPCWSTR Name)
{
    Mutexes++;
    OpenMutexes++;
    return (HANDLE)(ULONG_PTR)0x700;
}
BOOL WINAPI CloseHandle(HANDLE Handle) { OpenMutexes--; return TRUE; }
DWORD WINAPI WaitForSingleObject(HANDLE Handle, DWORD Time) { return WAIT_OBJECT_0; }
BOOL WINAPI ReleaseMutex(HANDLE Handle) { return TRUE; }

/* Registry */
static LONG
FindKey(PCWSTR Path)
{
    ULONG Index;

    for (Index = 0; Index < KeyCount; Index++)
    {
        if (!_wcsicmp(KeyPaths[Index], Path))
            return (LONG)Index;
    }
    return -1;
}

static ULONG
AddKey(PCWSTR Path)
{
    LONG Known = FindKey(Path);

    if (Known >= 0)
        return (ULONG)Known;
    HOST_CHECK(KeyCount < MAX_WORLD_KEYS && wcslen(Path) < ARRAYSIZE(KeyPaths[0]));
    wcscpy(KeyPaths[KeyCount], Path);
    return KeyCount++;
}

static VOID
AddValue(PCWSTR Path, PCWSTR Name, DWORD Type, const VOID *Data, DWORD Size)
{
    WORLD_VALUE *Value = &Values[ValueCount++];

    HOST_CHECK(ValueCount <= MAX_WORLD_VALUES && Size <= sizeof(Value->Data));
    Value->Key = AddKey(Path);
    Value->Name = Name;
    Value->Type = Type;
    Value->Size = Size;
    memcpy(Value->Data, Data, Size);
}

static VOID
AddText(PCWSTR Path, PCWSTR Name, PCWSTR Text)
{
    AddValue(Path, Name, REG_SZ, Text, (DWORD)((wcslen(Text) + 1) * sizeof(WCHAR)));
}

static VOID
AddNumber(PCWSTR Path, PCWSTR Name, DWORD Number)
{
    AddValue(Path, Name, REG_DWORD, &Number, sizeof(Number));
}

static VOID
JoinPath(WCHAR *Path, HKEY Key, PCWSTR SubKey)
{
    *Path = 0;
    if (Key != HKEY_LOCAL_MACHINE)
    {
        HOST_CHECK(KeyOpened[(ULONG_PTR)Key - FIRST_KEY] > 0);
        wcscpy(Path, KeyPaths[(ULONG_PTR)Key - FIRST_KEY]);
        if (SubKey != NULL)
            wcscat(Path, L"\\");
    }
    if (SubKey != NULL)
        wcscat(Path, SubKey);
}

static LONG
OpenWorldKey(ULONG Index, PHKEY Key)
{
    KeyOpened[Index]++;
    OpenKeys++;
    *Key = (HKEY)(ULONG_PTR)(FIRST_KEY + Index);
    return ERROR_SUCCESS;
}

LONG WINAPI RegOpenKeyExW(HKEY Root, LPCWSTR SubKey, DWORD Options, REGSAM Access, PHKEY Key)
{
    WCHAR Path[1000];
    LONG Index;

    JoinPath(Path, Root, SubKey);
    Index = FindKey(Path);
    return Index >= 0 ? OpenWorldKey((ULONG)Index, Key) : ERROR_FILE_NOT_FOUND;
}

LONG WINAPI RegCreateKeyExW(HKEY Root, LPCWSTR SubKey, DWORD Reserved, LPWSTR Class, DWORD Options, REGSAM Access,
                            const LPSECURITY_ATTRIBUTES Security, PHKEY Key, LPDWORD Disposition)
{
    WCHAR Path[1000];

    JoinPath(Path, Root, SubKey);
    return OpenWorldKey(AddKey(Path), Key);
}

LONG WINAPI RegCloseKey(HKEY Key)
{
    HOST_CHECK(KeyOpened[(ULONG_PTR)Key - FIRST_KEY] > 0);
    KeyOpened[(ULONG_PTR)Key - FIRST_KEY]--;
    OpenKeys--;
    return ERROR_SUCCESS;
}

LONG WINAPI RegEnumKeyExW(HKEY Key, DWORD Number, LPWSTR Name, LPDWORD Size, LPDWORD Reserved, LPWSTR Class, LPDWORD ClassSize,
                          PFILETIME Time)
{
    WCHAR Path[1000];
    SIZE_T Length;
    ULONG Index;

    JoinPath(Path, Key, L"");
    Length = wcslen(Path);
    for (Index = 0; Index < KeyCount; Index++)
    {
        if (_wcsnicmp(KeyPaths[Index], Path, Length) || wcschr(KeyPaths[Index] + Length, L'\\') || Number-- != 0)
            continue;
        if (wcslen(KeyPaths[Index] + Length) >= *Size)
            return ERROR_MORE_DATA;
        wcscpy(Name, KeyPaths[Index] + Length);
        *Size = (DWORD)wcslen(Name);
        return ERROR_SUCCESS;
    }
    return ERROR_NO_MORE_ITEMS;
}

static LONG
CopyValue(PCWSTR Path, PCWSTR Name, DWORD Types, LPDWORD Type, PVOID Data, LPDWORD Size)
{
    DWORD Room = Size != NULL ? *Size : 0;
    LONG Key = FindKey(Path);
    ULONG Index;

    for (Index = 0; Index < ValueCount; Index++)
    {
        if (Key < 0 || Values[Index].Key != (ULONG)Key || _wcsicmp(Values[Index].Name, Name))
            continue;
        if (Type != NULL)
            *Type = Values[Index].Type;
        if (!(Types & 1u << (Values[Index].Type - 1)))
            return ERROR_UNSUPPORTED_TYPE;
        if (Size != NULL)
            *Size = Values[Index].Size;
        if (Data != NULL && Room < Values[Index].Size)
            return ERROR_MORE_DATA;
        if (Data != NULL)
            memcpy(Data, Values[Index].Data, Values[Index].Size);
        return ERROR_SUCCESS;
    }
    return ERROR_FILE_NOT_FOUND;
}

LONG WINAPI RegQueryValueExW(HKEY Key, LPCWSTR Name, LPDWORD Reserved, LPDWORD Type, LPBYTE Data, LPDWORD Size)
{
    WCHAR Path[1000];

    JoinPath(Path, Key, NULL);
    return CopyValue(Path, Name, ~0u, Type, Data, Size);
}

LONG WINAPI RegGetValueW(HKEY Key, LPCWSTR SubKey, LPCWSTR Name, DWORD Flags, LPDWORD Type, PVOID Data, LPDWORD Size)
{
    DWORD Types = (Flags & RRF_RT_REG_SZ ? 1u << (REG_SZ - 1) : 0) | (Flags & RRF_RT_REG_DWORD ? 1u << (REG_DWORD - 1) : 0) |
                  (Flags & RRF_RT_REG_MULTI_SZ ? 1u << (REG_MULTI_SZ - 1) : 0);
    WCHAR Path[1000];

    JoinPath(Path, Key, SubKey);
    return CopyValue(Path, Name, Types, Type, Data, Size);
}

LONG WINAPI RegSetValueExW(HKEY Key, LPCWSTR Name, DWORD Reserved, DWORD Type, const BYTE *Data, DWORD Size) { return ERROR_SUCCESS; }

/* Devices */
static VOID
AddDevice(PCWSTR Id, PCWSTR DriverKey, PCWSTR Description, PCWSTR FriendlyName)
{
    WORLD_DEVICE *Device = &Devices[DeviceCount++];

    HOST_CHECK(DeviceCount <= ARRAYSIZE(Devices));
    Device->Id = Id;
    Device->DriverKey = DriverKey;
    Device->Description = Description;
    wcscpy(Device->FriendlyName, FriendlyName);
}

HDEVINFO WINAPI SetupDiGetClassDevsW(const GUID *Class, PCWSTR Enumerator, HWND Parent, DWORD Flags)
{
    HOST_CHECK(IsEqualGUID(Class, &GUID_DEVCLASS_NET) && (Flags & DIGCF_PRESENT));
    OpenDeviceLists++;
    return DEVICES;
}

HDEVINFO WINAPI SetupDiCreateDeviceInfoList(const GUID *Class, HWND Parent)
{
    OpenDeviceLists++;
    return DEVICES;
}

BOOL WINAPI SetupDiDestroyDeviceInfoList(HDEVINFO List)
{
    HOST_CHECK(List == DEVICES);
    OpenDeviceLists--;
    return TRUE;
}

BOOL WINAPI SetupDiEnumDeviceInfo(HDEVINFO List, DWORD Index, PSP_DEVINFO_DATA Data)
{
    HOST_CHECK(Data->cbSize == sizeof(*Data));
    Data->DevInst = Index;
    LastError = ERROR_NO_MORE_ITEMS;
    return Index < DeviceCount;
}

BOOL WINAPI SetupDiOpenDeviceInfoW(HDEVINFO List, PCWSTR Id, HWND Parent, DWORD Flags, PSP_DEVINFO_DATA Data)
{
    HOST_CHECK(Data->cbSize == sizeof(*Data));
    for (Data->DevInst = 0; Data->DevInst < DeviceCount; Data->DevInst++)
    {
        if (!Devices[Data->DevInst].Gone && !_wcsicmp(Devices[Data->DevInst].Id, Id))
            return TRUE;
    }
    LastError = ERROR_NO_SUCH_DEVINST;
    return FALSE;
}

BOOL WINAPI SetupDiGetDeviceRegistryPropertyW(HDEVINFO List, PSP_DEVINFO_DATA Data, DWORD Property, PDWORD Type, PBYTE Buffer,
                                              DWORD Size, PDWORD Required)
{
    const WORLD_DEVICE *Device = &Devices[Data->DevInst];
    PCWSTR Text = Property == SPDRP_DRIVER ? Device->DriverKey : Property == SPDRP_DEVICEDESC ? Device->Description :
                  Property == SPDRP_FRIENDLYNAME && *Device->FriendlyName ? Device->FriendlyName : NULL;
    DWORD Needed = Text != NULL ? (DWORD)((wcslen(Text) + 1) * sizeof(WCHAR)) : 0;

    LastError = Text == NULL ? ERROR_INVALID_DATA : ERROR_INSUFFICIENT_BUFFER;
    if (Text != NULL && Type != NULL)
        *Type = REG_SZ;
    if (Required != NULL)
        *Required = Needed;
    if (Text == NULL || Buffer == NULL || Size < Needed)
        return FALSE;
    memcpy(Buffer, Text, Needed);
    return TRUE;
}

BOOL WINAPI SetupDiSetDeviceRegistryPropertyW(HDEVINFO List, PSP_DEVINFO_DATA Data, DWORD Property, const BYTE *Buffer, DWORD Size)
{
    HOST_CHECK(Property == SPDRP_FRIENDLYNAME && Size == (wcslen((PCWSTR)Buffer) + 1) * sizeof(WCHAR));
    memcpy(Devices[Data->DevInst].FriendlyName, Buffer, Size);
    return TRUE;
}

BOOL WINAPI SetupDiGetDeviceInstanceIdW(HDEVINFO List, PSP_DEVINFO_DATA Data, PWSTR Id, DWORD Length, PDWORD Required)
{
    HOST_CHECK(wcslen(Devices[Data->DevInst].Id) < Length);
    wcscpy(Id, Devices[Data->DevInst].Id);
    return TRUE;
}

HKEY WINAPI SetupDiOpenDevRegKey(HDEVINFO List, PSP_DEVINFO_DATA Data, DWORD Scope, DWORD Profile, DWORD KeyType, REGSAM Access)
{
    WCHAR Path[300] = CONTROL L"Class\\";
    HKEY Key;

    HOST_CHECK(Scope == DICS_FLAG_GLOBAL && KeyType == DIREG_DRV);
    LastError = ERROR_KEY_DOES_NOT_EXIST;
    if (Devices[Data->DevInst].DriverKey == NULL)
        return INVALID_HANDLE_VALUE;
    wcscat(Path, Devices[Data->DevInst].DriverKey);
    return RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, Access, &Key) == ERROR_SUCCESS ? Key : INVALID_HANDLE_VALUE;
}

CONFIGRET WINAPI CM_Get_DevNode_Status(PULONG Status, PULONG Problem, DEVINST Device, ULONG Flags)
{
    if (Device >= DeviceCount || Devices[Device].Gone)
        return CR_NO_SUCH_DEVNODE;
    *Status = Devices[Device].Status;
    *Problem = Devices[Device].Problem;
    return CR_SUCCESS;
}

static VOID
CheckNothingLeft(VOID)
{
    HOST_CHECK_MSG(Blocks == 0, "%d blocks are left", Blocks);
    HOST_CHECK_MSG(OpenKeys == 0, "%d keys are left open", OpenKeys);
    HOST_CHECK_MSG(OpenMutexes == 0, "%d of %u mutex handles are left", OpenMutexes, Mutexes);
    HOST_CHECK_MSG(OpenDeviceLists == 0, "%d device lists are left", OpenDeviceLists);
}

typedef struct
{
    const char *Name;
    VOID (*Run)(VOID);
} WORLD_CASE;

/* A case that crashes is one failure, and the next one goes on in a new world */
static VOID
RunCases(const WORLD_CASE *Cases, ULONG Count, VOID (*Prepare)(VOID))
{
    unsigned int *Results = mmap(NULL, 2 * sizeof(*Results), PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    ULONG Index;
    int Status;
    pid_t Child;

    for (Index = 0; Index < Count; Index++)
    {
        fflush(NULL);
        Child = fork();
        if (Child == 0)
        {
            HostChecks = HostCheckFailures = 0;
            Prepare();
            Cases[Index].Run();
            if (HostCheckFailures != 0)
                fprintf(stderr, "%s: %u failures\n", Cases[Index].Name, HostCheckFailures);
            Results[0] += HostChecks;
            Results[1] += HostCheckFailures;
            fflush(NULL);
            _exit(0);
        }
        HOST_CHECK(Child > 0 && waitpid(Child, &Status, 0) == Child);
        HOST_CHECK_MSG(WIFEXITED(Status) && WEXITSTATUS(Status) == 0, "%s: status %x", Cases[Index].Name, Status);
    }
    HostChecks += Results[0];
    HostCheckFailures += Results[1];
}
