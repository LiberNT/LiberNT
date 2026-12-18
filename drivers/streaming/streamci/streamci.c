/*
 * PROJECT:     LiberNT Streaming Device Installer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Installs and removes the interfaces of software devices for installation files
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <winioctl.h>
#include <objbase.h>
#include <setupapi.h>
#include <ks.h>
#include <swenum.h>

#define INSTALL_LENGTH (FIELD_OFFSET(SWENUM_INSTALL_INTERFACE, ReferenceString) + (MAX_PATH + 1) * sizeof(WCHAR))

static const GUID SoftwareBusClass = { 0x4747b320, 0x62ce, 0x11cf, { 0xa5, 0xd6, 0x28, 0xdb, 0x04, 0xc1, 0x00, 0x00 } };

/* {device id},reference string,{interface class}[,installation file,section for the key of the interface] */
typedef struct _DEVICE_LINE
{
    GUID DeviceId;
    PCWSTR Reference;
    GUID InterfaceId;
    PCWSTR FileName;
    PCWSTR Section;
} DEVICE_LINE, *PDEVICE_LINE;

/* Cuts the next part off the line. A part in quotation marks can hold a comma. */
static
PWSTR
NextPart(
    _Inout_ PWSTR *Line)
{
    WCHAR End = L',';
    PWSTR Part = *Line, Last;

    if (Part == NULL)
        return NULL;
    if (*Part == L'"')
    {
        End = L'"';
        Part++;
    }
    Last = wcschr(Part, End);
    if (Last != NULL && End == L'"')
    {
        *Last++ = UNICODE_NULL;
        Last = wcschr(Last, L',');
    }
    if (Last != NULL)
        *Last++ = UNICODE_NULL;
    *Line = Last;
    return Part;
}

static
BOOL
ParseLine(
    _Inout_ PWSTR Text,
    _Out_ PDEVICE_LINE Line)
{
    PCWSTR Device, Interface;

    Device = NextPart(&Text);
    Line->Reference = NextPart(&Text);
    Interface = NextPart(&Text);
    Line->FileName = NextPart(&Text);
    Line->Section = NextPart(&Text);
    return Interface != NULL && *Line->Reference != UNICODE_NULL && wcslen(Line->Reference) <= MAX_PATH &&
           SUCCEEDED(IIDFromString(Device, &Line->DeviceId)) && SUCCEEDED(IIDFromString(Interface, &Line->InterfaceId));
}

/* The bus only listens to those who may load drivers */
static
BOOL
EnableLoadPrivilege(
    _In_ HANDLE Token)
{
    TOKEN_PRIVILEGES Privileges = { 1 };

    Privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    return LookupPrivilegeValueW(NULL, L"SeLoadDriverPrivilege", &Privileges.Privileges[0].Luid) &&
           AdjustTokenPrivileges(Token, FALSE, &Privileges, 0, NULL, NULL) && GetLastError() == ERROR_SUCCESS;
}

/* The thread gets a token of its own, so that the rest of the process stays without the privilege */
static
BOOL
BeginPrivilege(
    _Out_ PHANDLE Previous)
{
    HANDLE Process = NULL, Copy = NULL;
    BOOL Success;

    if (!OpenThreadToken(GetCurrentThread(), TOKEN_DUPLICATE | TOKEN_IMPERSONATE, TRUE, Previous))
    {
        *Previous = NULL;
        if (!OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE, &Process))
            return FALSE;
    }
    Success = DuplicateTokenEx(*Previous != NULL ? *Previous : Process, TOKEN_ADJUST_PRIVILEGES | TOKEN_IMPERSONATE | TOKEN_QUERY, NULL,
                               SecurityImpersonation, TokenImpersonation, &Copy);
    if (Process != NULL)
        CloseHandle(Process);
    if (!Success)
        Copy = NULL;
    Success = Success && EnableLoadPrivilege(Copy) && SetThreadToken(NULL, Copy);
    if (Copy != NULL)
        CloseHandle(Copy);
    if (!Success && *Previous != NULL)
        CloseHandle(*Previous);
    return Success;
}

static
VOID
EndPrivilege(
    _In_opt_ HANDLE Previous)
{
    SetThreadToken(NULL, Previous);
    if (Previous != NULL)
        CloseHandle(Previous);
}

static
HANDLE
OpenBus(VOID)
{
    DECLSPEC_ALIGN(8) BYTE Buffer[FIELD_OFFSET(SP_DEVICE_INTERFACE_DETAIL_DATA_W, DevicePath) + MAX_PATH * sizeof(WCHAR)];
    PSP_DEVICE_INTERFACE_DETAIL_DATA_W Detail = (PSP_DEVICE_INTERFACE_DETAIL_DATA_W)Buffer;
    SP_DEVICE_INTERFACE_DATA Interface = { sizeof(Interface) };
    HANDLE Bus = INVALID_HANDLE_VALUE;
    HDEVINFO Devices;

    Devices = SetupDiGetClassDevsW(&SoftwareBusClass, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (Devices == INVALID_HANDLE_VALUE)
        return INVALID_HANDLE_VALUE;
    Detail->cbSize = sizeof(*Detail);
    if (SetupDiEnumDeviceInterfaces(Devices, NULL, &SoftwareBusClass, 0, &Interface) &&
        SetupDiGetDeviceInterfaceDetailW(Devices, &Interface, Detail, sizeof(Buffer), NULL, NULL))
    {
        Bus = CreateFileW(Detail->DevicePath, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    }
    SetupDiDestroyDeviceInfoList(Devices);
    return Bus;
}

static
BOOL
AskBus(
    _In_ const DEVICE_LINE *Line,
    _In_ DWORD ControlCode)
{
    SIZE_T Size = (wcslen(Line->Reference) + 1) * sizeof(WCHAR);
    PSWENUM_INSTALL_INTERFACE Install;
    HANDLE Bus, Previous;
    BOOL Success = FALSE;
    DWORD Returned;

    if (!BeginPrivilege(&Previous))
        return FALSE;
    Install = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, INSTALL_LENGTH);
    Bus = OpenBus();
    if (Install != NULL && Bus != INVALID_HANDLE_VALUE)
    {
        Install->DeviceId = Line->DeviceId;
        Install->InterfaceId = Line->InterfaceId;
        CopyMemory(Install->ReferenceString, Line->Reference, Size);
        Success = DeviceIoControl(Bus, ControlCode, Install, (DWORD)(FIELD_OFFSET(SWENUM_INSTALL_INTERFACE, ReferenceString) + Size),
                                  NULL, 0, &Returned, NULL);
    }
    if (Bus != INVALID_HANDLE_VALUE)
        CloseHandle(Bus);
    if (Install != NULL)
        HeapFree(GetProcessHeap(), 0, Install);
    EndPrivilege(Previous);
    return Success;
}

/* The name of an interface ends with the device id and the reference string */
static
BOOL
IsInterfaceOfLine(
    _In_ PCWSTR Path,
    _In_ const DEVICE_LINE *Line)
{
    PCWSTR Last = wcsrchr(Path, L'\\');
    WCHAR Device[40];
    SIZE_T Length;

    Length = StringFromGUID2(&Line->DeviceId, Device, RTL_NUMBER_OF(Device)) - 1;
    return Last != NULL && _wcsnicmp(Last + 1, Device, Length) == 0 && Last[1 + Length] == L'&' &&
           _wcsicmp(Last + 2 + Length, Line->Reference) == 0;
}

/* What an interface has in the registry: filled from the section, or removed when the interface is */
static
VOID
ChangeInterfaceKey(
    _In_ const DEVICE_LINE *Line,
    _In_opt_ HINF File)
{
    DWORD Size = FIELD_OFFSET(SP_DEVICE_INTERFACE_DETAIL_DATA_W, DevicePath) + 3 * MAX_PATH * sizeof(WCHAR), i;
    SP_DEVICE_INTERFACE_DATA Interface = { sizeof(Interface) };
    PSP_DEVICE_INTERFACE_DETAIL_DATA_W Detail;
    HDEVINFO Devices;
    HKEY Key;

    Detail = HeapAlloc(GetProcessHeap(), 0, Size);
    if (Detail == NULL)
        return;
    Devices = SetupDiGetClassDevsW(&Line->InterfaceId, NULL, NULL, DIGCF_DEVICEINTERFACE);
    for (i = 0; Devices != INVALID_HANDLE_VALUE && SetupDiEnumDeviceInterfaces(Devices, NULL, &Line->InterfaceId, i, &Interface); i++)
    {
        Detail->cbSize = sizeof(*Detail);
        if (!SetupDiGetDeviceInterfaceDetailW(Devices, &Interface, Detail, Size, NULL, NULL) || !IsInterfaceOfLine(Detail->DevicePath, Line))
            continue;
        if (File == NULL)
        {
            SetupDiRemoveDeviceInterface(Devices, &Interface);
            break;
        }
        Key = SetupDiCreateDeviceInterfaceRegKeyW(Devices, &Interface, 0, KEY_ALL_ACCESS, File, Line->Section);
        if (Key != INVALID_HANDLE_VALUE)
            RegCloseKey(Key);
        break;
    }
    if (Devices != INVALID_HANDLE_VALUE)
        SetupDiDestroyDeviceInfoList(Devices);
    HeapFree(GetProcessHeap(), 0, Detail);
}

/* rundll32 looks for the wide versions first. The others are there to be found, and do nothing. */
VOID
WINAPI
StreamingDeviceSetupW(
    _In_opt_ HWND Window,
    _In_opt_ HINSTANCE Instance,
    _Inout_ PWSTR Text,
    _In_ INT Show)
{
    DEVICE_LINE Line;
    HINF File;

    UNREFERENCED_PARAMETER(Window);
    UNREFERENCED_PARAMETER(Instance);
    UNREFERENCED_PARAMETER(Show);
    if (!ParseLine(Text, &Line) || !AskBus(&Line, IOCTL_SWENUM_INSTALL_INTERFACE) || Line.Section == NULL)
        return;
    File = SetupOpenInfFileW(Line.FileName, NULL, INF_STYLE_WIN4, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return;
    ChangeInterfaceKey(&Line, File);
    SetupCloseInfFile(File);
}

VOID
WINAPI
StreamingDeviceRemoveW(
    _In_opt_ HWND Window,
    _In_opt_ HINSTANCE Instance,
    _Inout_ PWSTR Text,
    _In_ INT Show)
{
    DEVICE_LINE Line;

    UNREFERENCED_PARAMETER(Window);
    UNREFERENCED_PARAMETER(Instance);
    UNREFERENCED_PARAMETER(Show);
    if (ParseLine(Text, &Line) && AskBus(&Line, IOCTL_SWENUM_REMOVE_INTERFACE))
        ChangeInterfaceKey(&Line, NULL);
}

VOID
WINAPI
StreamingDeviceSetupA(
    _In_opt_ HWND Window,
    _In_opt_ HINSTANCE Instance,
    _In_opt_ PSTR Text,
    _In_ INT Show)
{
    UNREFERENCED_PARAMETER(Window);
    UNREFERENCED_PARAMETER(Instance);
    UNREFERENCED_PARAMETER(Text);
    UNREFERENCED_PARAMETER(Show);
}

VOID
WINAPI
StreamingDeviceRemoveA(
    _In_opt_ HWND Window,
    _In_opt_ HINSTANCE Instance,
    _In_opt_ PSTR Text,
    _In_ INT Show)
{
    UNREFERENCED_PARAMETER(Window);
    UNREFERENCED_PARAMETER(Instance);
    UNREFERENCED_PARAMETER(Text);
    UNREFERENCED_PARAMETER(Show);
}

DWORD
WINAPI
StreamingDeviceClassInstaller(
    _In_ DI_FUNCTION Function,
    _In_ HDEVINFO Devices,
    _In_opt_ PSP_DEVINFO_DATA Device)
{
    if (Function != DIF_INSTALLDEVICE)
        return ERROR_DI_DO_DEFAULT;
    return SetupDiInstallDevice(Devices, Device) ? NO_ERROR : GetLastError();
}

DWORD
WINAPI
SwEnumCoInstaller(
    _In_ DI_FUNCTION Function,
    _In_ HDEVINFO Devices,
    _In_opt_ PSP_DEVINFO_DATA Device,
    _Inout_ PCOINSTALLER_CONTEXT_DATA Context)
{
    UNREFERENCED_PARAMETER(Function);
    UNREFERENCED_PARAMETER(Devices);
    UNREFERENCED_PARAMETER(Device);
    UNREFERENCED_PARAMETER(Context);
    return NO_ERROR;
}
