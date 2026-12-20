/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check interface command status and cleanup when a row cannot be printed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <stdint.h>
#include <string.h>
#include <wchar.h>
#include "../hostwdk/include/hostcheck.h"
#include "interfaceres.h"

typedef int BOOL;
typedef uint32_t DWORD, *PDWORD, UINT;
typedef wchar_t WCHAR, *LPWSTR, *PWSTR;
typedef const wchar_t *LPCWSTR, *PCWSTR;
typedef const void *LPCVOID;
typedef void *HDEVINFO;
typedef struct { DWORD cbSize; } SP_DEVINFO_DATA;
#define VOID void
#define WINAPI
#define _In_
#define _Inout_
#define _Out_
#define FALSE 0
#define TRUE 1
#define UNICODE_NULL L'\0'
#define ERROR_SUCCESS 0
#define ERROR_NOT_ENOUGH_MEMORY 8
#define ERROR_WRITE_FAULT 29
#define ERROR_RESOURCE_NAME_NOT_FOUND 1814
#define INVALID_HANDLE_VALUE ((void *)-1)
#define hDllInstance NULL
#define CopyMemory memcpy
#define PreprocessCommand(...) ERROR_SUCCESS
#define SetupDiGetClassDevsW(...) (&DeviceSets)
#define SetupDiDestroyDeviceInfoList(Set) (++Destroyed)
#define SetupDiEnumDeviceInfo(Set, Index, Device) ((Index) < 1)
#define GetLastError() ERROR_WRITE_FAULT
#define PrintMessage(...) (FailedPrint != NewLine)
#define HeapAlloc(Heap, Flags, Size) Allocate(Size)
#define HeapFree(Heap, Flags, Pointer) (Outstanding--, free(Pointer))
#ifndef _WIN32
#define _wcsicmp wcscasecmp
#endif
#include "tag-types.h"

unsigned int HostChecks, HostCheckFailures;
static UINT Missing, FailedPrint, FailAt, Allocations, Outstanding, Destroyed, Rows, Diagnostics;
static const UINT NewLine = UINT32_MAX;
static int DeviceSets;

struct _LAN_INTERFACE;
static BOOL ReadLanInterface(HDEVINFO Set, SP_DEVINFO_DATA *Device, struct _LAN_INTERFACE *Row);

static void *
Allocate(size_t Size)
{
    if (++Allocations == FailAt)
        return NULL;
    Outstanding++;
    return malloc(Size);
}

static int
LoadStringW(void *Module, UINT Id, PWSTR Buffer, int Size)
{
    static const WCHAR Word[] = {L'x', L'y'};

    *(PCWSTR *)Buffer = Word;
    return Id == Missing ? 0 : 2;
}

static DWORD
PrintMessageFromModule(void *Module, DWORD Id, ...)
{
    if (Id == FailedPrint)
        return 0;
    if (Id == IDS_IFCTX_DETAILS || Id == IDS_IFCTX_ROW)
    {
        va_list Args;
        UINT Index;

        va_start(Args, Id);
        for (Index = 0; Index < 3; Index++)
        {
            PWSTR Text = va_arg(Args, PWSTR);
            HOST_CHECK(wcscmp(Text, L"xy") == 0);
        }
        PWSTR Name = va_arg(Args, PWSTR);
        HOST_CHECK(wcscmp(Name, L"Ethernet") == 0);
        va_end(Args);
        Rows++;
    }
    if (Id == IDS_IFCTX_NOT_REGISTERED)
        Diagnostics++;
    return 1;
}

#include "show-interface.h"

static BOOL
ReadLanInterface(HDEVINFO Set, SP_DEVINFO_DATA *Device, PLAN_INTERFACE Row)
{
    wcscpy(Row->Name, L"Ethernet");
    Row->AdminState = IDS_IFCTX_ENABLED;
    Row->ConnectState = IDS_IFCTX_CONNECTED;
    return TRUE;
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
    HOST_CHECK(Outstanding == 0);
    HOST_CHECK(Destroyed == (FailAt != 1));
}

int main(void)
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
