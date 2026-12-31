/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check interface command status and cleanup when a row cannot be printed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windef.h>
#include <winbase.h>
#include <initguid.h>
#include "dll/win32/ifmon/interface.c"
#define HOST_OWN_HEAP
#include <hostkernel32.h>

#define DEVICES ((HDEVINFO)(ULONG_PTR)7)
#define CLASS_KEY ((HKEY)(ULONG_PTR)8)

HINSTANCE hDllInstance;
static UINT Missing, FailedPrint, FailAt, Allocations, Outstanding, Destroyed, Rows, Diagnostics;
static BOOL KeyOpen;
static const UINT NewLine = MAXDWORD;

HANDLE WINAPI GetProcessHeap(void) { return NULL; }

LPVOID WINAPI
HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size)
{
    if (++Allocations == FailAt)
        return NULL;
    Outstanding++;
    return malloc(Size);
}

BOOL WINAPI
HeapFree(HANDLE Heap, DWORD Flags, LPVOID Memory)
{
    Outstanding--;
    free(Memory);
    return TRUE;
}

DWORD WINAPI GetLastError(void) { return ERROR_WRITE_FAULT; }

HDEVINFO WINAPI
SetupDiGetClassDevsW(const GUID *Class, PCWSTR Enumerator, HWND Window, DWORD Flags)
{
    HOST_CHECK(!memcmp(Class, &GUID_DEVCLASS_NET, sizeof(*Class)) && Flags == DIGCF_PRESENT);
    return DEVICES;
}

BOOL WINAPI
SetupDiEnumDeviceInfo(HDEVINFO Set, DWORD Index, PSP_DEVINFO_DATA Device)
{
    HOST_CHECK(Set == DEVICES && Device->cbSize == sizeof(*Device));
    return Index < 1;
}

BOOL WINAPI
SetupDiDestroyDeviceInfoList(HDEVINFO Set)
{
    HOST_CHECK(Set == DEVICES);
    Destroyed++;
    return TRUE;
}

HKEY WINAPI
SetupDiOpenDevRegKey(HDEVINFO Set, PSP_DEVINFO_DATA Device, DWORD Scope, DWORD Profile, DWORD Type, REGSAM Access)
{
    HOST_CHECK(Set == DEVICES && Scope == DICS_FLAG_GLOBAL && Type == DIREG_DRV && !KeyOpen);
    KeyOpen = TRUE;
    return CLASS_KEY;
}

LSTATUS WINAPI
RegQueryValueExW(HKEY Key, LPCWSTR Name, LPDWORD Reserved, LPDWORD Type, LPBYTE Data, LPDWORD Size)
{
    static const WCHAR Instance[] = L"{00112233-4455-6677-8899-AABBCCDDEEFF}";

    HOST_CHECK(Key == CLASS_KEY && KeyOpen);
    if (wcscmp(Name, L"NetCfgInstanceId"))
        return ERROR_FILE_NOT_FOUND;
    HOST_CHECK(*Size >= sizeof(Instance));
    memcpy(Data, Instance, sizeof(Instance));
    *Size = sizeof(Instance);
    *Type = REG_SZ;
    return ERROR_SUCCESS;
}

LSTATUS WINAPI
RegCloseKey(HKEY Key)
{
    HOST_CHECK(Key == CLASS_KEY && KeyOpen);
    KeyOpen = FALSE;
    return ERROR_SUCCESS;
}

HRESULT WINAPI
CLSIDFromString(LPCOLESTR Text, LPCLSID Guid)
{
    HOST_CHECK(Text[0] == L'{' && lstrlenW(Text) == 38);
    memset(Guid, 0x11, sizeof(*Guid));
    return NOERROR;
}

DWORD WINAPI
NhGetInterfaceNameFromGuid(const GUID *Guid, PWCHAR Name, PULONG Size, DWORD Index, DWORD Friendly)
{
    lstrcpyW(Name, L"Ethernet");
    return ERROR_SUCCESS;
}

NETIO_STATUS WINAPI ConvertInterfaceGuidToLuid(const GUID *Guid, PNET_LUID Luid) { return NO_ERROR; }

NETIO_STATUS WINAPI
GetIfEntry2(PMIB_IF_ROW2 Row)
{
    Row->AdminStatus = NET_IF_ADMIN_STATUS_UP;
    Row->MediaConnectState = MediaConnectStateConnected;
    return NO_ERROR;
}

DWORD WINAPI
PreprocessCommand(HANDLE Module, LPWSTR *Arguments, DWORD Current, DWORD Count, TAG_TYPE *Tags, DWORD TagCount, DWORD Required,
                  DWORD MaximumTags, DWORD *Types)
{
    return ERROR_SUCCESS;
}

INT WINAPI
LoadStringW(HINSTANCE Module, UINT Id, LPWSTR Buffer, INT Size)
{
    static const WCHAR Word[] = { L'x', L'y' };

    HOST_CHECK(!Size);
    *(PCWSTR *)Buffer = Word;
    return Id == Missing ? 0 : 2;
}

DWORD CDECL
PrintMessage(LPCWSTR Message, ...)
{
    return FailedPrint != NewLine;
}

DWORD CDECL
PrintMessageFromModule(HANDLE Module, DWORD Id, ...)
{
    if (Id == FailedPrint)
        return 0;
    if (Id == IDS_IFCTX_DETAILS || Id == IDS_IFCTX_ROW)
    {
        va_list Arguments;
        UINT Index;

        va_start(Arguments, Id);
        for (Index = 0; Index < 3; Index++)
            HOST_CHECK(!wcscmp(va_arg(Arguments, PWSTR), L"xy"));
        HOST_CHECK(!wcscmp(va_arg(Arguments, PWSTR), L"Ethernet"));
        va_end(Arguments);
        Rows++;
    }
    if (Id == IDS_IFCTX_NOT_REGISTERED)
        Diagnostics++;
    return 1;
}

static void
TestOutput(BOOL Named, UINT MissingId, UINT FailAllocation, UINT FailMessage, DWORD Expected)
{
    WCHAR Name[] = L"Ethernet";
    PWSTR Arguments[] = { Name };
    DWORD Error;

    Missing = MissingId;
    FailAt = FailAllocation;
    FailedPrint = FailMessage;
    Allocations = Destroyed = Rows = Diagnostics = 0;
    Error = ShowInterface(NULL, Arguments, 0, Named, 0, NULL, NULL);
    HOST_CHECK_MSG(Error == Expected, "named %d, resource %u, allocation %u, message %u returned %u",
                   Named, Missing, FailAt, FailedPrint, Error);
    HOST_CHECK(Rows == (Expected == ERROR_SUCCESS || FailMessage == NewLine));
    HOST_CHECK(Diagnostics == 0);
    HOST_CHECK(Outstanding == 0 && !KeyOpen);
    HOST_CHECK(Destroyed == (FailAt != 1));
}

int
main(void)
{
    BOOL Named;
    UINT Index;

    for (Named = FALSE; Named <= TRUE; Named++)
    {
        TestOutput(Named, 0, 0, 0, ERROR_SUCCESS);
        TestOutput(Named, IDS_IFCTX_ENABLED, 0, 0, ERROR_RESOURCE_NAME_NOT_FOUND);
        TestOutput(Named, IDS_IFCTX_CONNECTED, 0, 0, ERROR_RESOURCE_NAME_NOT_FOUND);
        TestOutput(Named, IDS_IFCTX_DEDICATED, 0, 0, ERROR_RESOURCE_NAME_NOT_FOUND);
        for (Index = 1; Index <= 4; Index++)
            TestOutput(Named, 0, Index, 0, ERROR_NOT_ENOUGH_MEMORY);
        TestOutput(Named, 0, 0, Named ? IDS_IFCTX_DETAILS : IDS_IFCTX_ROW, ERROR_WRITE_FAULT);
    }
    TestOutput(FALSE, 0, 0, IDS_IFCTX_HEADER, ERROR_WRITE_FAULT);
    TestOutput(FALSE, 0, 0, NewLine, ERROR_WRITE_FAULT);
    return HOST_CHECK_DONE();
}
