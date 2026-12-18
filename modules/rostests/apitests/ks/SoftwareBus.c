/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Requests to the software device bus of the system
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <winioctl.h>
#include <setupapi.h>
#include <ks.h>
#include <swenum.h>

static const GUID BusClass = { 0x4747b320, 0x62ce, 0x11cf, { 0xa5, 0xd6, 0x28, 0xdb, 0x04, 0xc1, 0x00, 0x00 } };
static const GUID TestDeviceId = { 0x6f1d2c3c, 0x0a59, 0x4e71, { 0xb2, 0x47, 0x1c, 0x8d, 0x93, 0x5e, 0xa0, 0x64 } };
static const GUID NamelessDeviceId = { 0x6f1d2c3e, 0x0a59, 0x4e71, { 0xb2, 0x47, 0x1c, 0x8d, 0x93, 0x5e, 0xa0, 0x64 } };
static const GUID TestInterfaceId = { 0x6f1d2c3d, 0x0a59, 0x4e71, { 0xb2, 0x47, 0x1c, 0x8d, 0x93, 0x5e, 0xa0, 0x64 } };

/* How many interfaces of a class are there, and the name of the first one */
static ULONG CountInterfaces(const GUID *Class, WCHAR *Path, ULONG Size)
{
    BYTE Buffer[1024];
    PSP_DEVICE_INTERFACE_DETAIL_DATA_W Detail = (PSP_DEVICE_INTERFACE_DETAIL_DATA_W)Buffer;
    SP_DEVICE_INTERFACE_DATA Interface;
    ULONG Count = 0;
    HDEVINFO Devices;

    Devices = SetupDiGetClassDevsW(Class, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    ok(Devices != INVALID_HANDLE_VALUE, "Error %lu\n", GetLastError());
    if (Devices == INVALID_HANDLE_VALUE)
        return ~0UL;
    Interface.cbSize = sizeof(Interface);
    while (SetupDiEnumDeviceInterfaces(Devices, NULL, Class, Count, &Interface))
    {
        Detail->cbSize = sizeof(*Detail);
        if (Count == 0 && Path != NULL && SetupDiGetDeviceInterfaceDetailW(Devices, &Interface, Detail, sizeof(Buffer), NULL, NULL))
            lstrcpynW(Path, Detail->DevicePath, Size);
        Count++;
    }
    SetupDiDestroyDeviceInfoList(Devices);
    return Count;
}

static BOOL SetLoadPrivilege(BOOL Enable)
{
    TOKEN_PRIVILEGES Privileges = { 1 };
    HANDLE Token;
    BOOL Set;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, &Token))
        return FALSE;
    LookupPrivilegeValueW(NULL, L"SeLoadDriverPrivilege", &Privileges.Privileges[0].Luid);
    Privileges.Privileges[0].Attributes = Enable ? SE_PRIVILEGE_ENABLED : 0;
    Set = AdjustTokenPrivileges(Token, FALSE, &Privileges, 0, NULL, NULL) && GetLastError() == ERROR_SUCCESS;
    CloseHandle(Token);
    return Set;
}

static DWORD AskBus(HANDLE Bus, ULONG ControlCode, PVOID Input, ULONG InputLength, PVOID Output, ULONG OutputLength, PULONG Returned)
{
    *Returned = 0;
    return DeviceIoControl(Bus, ControlCode, Input, InputLength, Output, OutputLength, Returned, NULL) ? ERROR_SUCCESS : GetLastError();
}

START_TEST(SoftwareBus)
{
    DECLSPEC_ALIGN(8) BYTE Buffer[FIELD_OFFSET(SWENUM_INSTALL_INTERFACE, ReferenceString) + sizeof(L"one")];
    PSWENUM_INSTALL_INTERFACE Install = (PSWENUM_INSTALL_INTERFACE)Buffer;
    WCHAR Path[512] = L"", Name[16];
    ULONG Returned;
    HANDLE Bus, Device;

    ok_dec(CountInterfaces(&BusClass, Path, _countof(Path)), 1UL);
    Bus = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(Bus != INVALID_HANDLE_VALUE, "%ls: error %lu\n", Path, GetLastError());
    if (Bus == INVALID_HANDLE_VALUE)
        return;

    ok_dec(AskBus(Bus, IOCTL_SWENUM_GET_BUS_ID, NULL, 0, NULL, 0, &Returned), ERROR_MORE_DATA);
    ok_dec(Returned, (ULONG)sizeof(L"SW"));
    ok_dec(AskBus(Bus, IOCTL_SWENUM_GET_BUS_ID, NULL, 0, Name, sizeof(WCHAR), &Returned), ERROR_INSUFFICIENT_BUFFER);
    ZeroMemory(Name, sizeof(Name));
    ok_dec(AskBus(Bus, IOCTL_SWENUM_GET_BUS_ID, NULL, 0, Name, sizeof(Name), &Returned), ERROR_SUCCESS);
    ok_dec(Returned, (ULONG)sizeof(L"SW"));
    ok_wstr(Name, L"SW");
    ok_dec(AskBus(Bus, IOCTL_KS_PROPERTY, NULL, 0, NULL, 0, &Returned), ERROR_INVALID_FUNCTION);

    Install->DeviceId = TestDeviceId;
    Install->InterfaceId = TestInterfaceId;
    CopyMemory(Install->ReferenceString, L"one", sizeof(L"one"));
    ok_dec(CountInterfaces(&TestInterfaceId, NULL, 0), 0UL);

    /* Whoever installs a device needs the privilege to load drivers, and that comes first */
    ok(SetLoadPrivilege(FALSE), "Error %lu\n", GetLastError());
    ok_dec(AskBus(Bus, IOCTL_SWENUM_INSTALL_INTERFACE, Install, sizeof(GUID), NULL, 0, &Returned), ERROR_PRIVILEGE_NOT_HELD);
    ok_dec(AskBus(Bus, IOCTL_SWENUM_INSTALL_INTERFACE, Install, sizeof(Buffer), NULL, 0, &Returned), ERROR_PRIVILEGE_NOT_HELD);
    ok_dec(AskBus(Bus, IOCTL_SWENUM_REMOVE_INTERFACE, Install, sizeof(Buffer), NULL, 0, &Returned), ERROR_PRIVILEGE_NOT_HELD);
    ok_dec(CountInterfaces(&TestInterfaceId, NULL, 0), 0UL);
    if (!SetLoadPrivilege(TRUE))
    {
        skip("The privilege to load drivers is missing\n");
        CloseHandle(Bus);
        return;
    }

    ok_dec(AskBus(Bus, IOCTL_SWENUM_REMOVE_INTERFACE, Install, sizeof(Buffer), NULL, 0, &Returned), ERROR_FILE_NOT_FOUND);
    ok_dec(AskBus(Bus, IOCTL_SWENUM_INSTALL_INTERFACE, Install, sizeof(GUID), NULL, 0, &Returned), ERROR_INVALID_PARAMETER);
    ok_dec(AskBus(Bus, IOCTL_SWENUM_INSTALL_INTERFACE, Install, FIELD_OFFSET(SWENUM_INSTALL_INTERFACE, ReferenceString), NULL, 0, &Returned), ERROR_INVALID_PARAMETER);
    Install->ReferenceString[1] = L'\\';
    ok_dec(AskBus(Bus, IOCTL_SWENUM_INSTALL_INTERFACE, Install, sizeof(Buffer), NULL, 0, &Returned), ERROR_INVALID_PARAMETER);
    Install->DeviceId = NamelessDeviceId;
    Install->ReferenceString[0] = UNICODE_NULL;
    ok_dec(AskBus(Bus, IOCTL_SWENUM_INSTALL_INTERFACE, Install, sizeof(Buffer), NULL, 0, &Returned), ERROR_NOT_FOUND);
    Install->DeviceId = TestDeviceId;
    CopyMemory(Install->ReferenceString, L"one", sizeof(L"one"));
    ok_dec(CountInterfaces(&TestInterfaceId, NULL, 0), 0UL);

    /* An installed interface is there for everybody at once, and gone after it was removed */
    ok_dec(AskBus(Bus, IOCTL_SWENUM_INSTALL_INTERFACE, Install, sizeof(Buffer), NULL, 0, &Returned), ERROR_SUCCESS);
    ok_dec(CountInterfaces(&TestInterfaceId, Path, _countof(Path)), 1UL);
    ok_wstr(Path, L"\\\\?\\root#system#0000#{6f1d2c3d-0a59-4e71-b247-1c8d935ea064}\\{6f1d2c3c-0a59-4e71-b247-1c8d935ea064}&one");
    ok_dec(AskBus(Bus, IOCTL_SWENUM_INSTALL_INTERFACE, Install, sizeof(Buffer), NULL, 0, &Returned), ERROR_SUCCESS);
    ok_dec(CountInterfaces(&TestInterfaceId, NULL, 0), 1UL);
    ok_dec(AskBus(Bus, IOCTL_SWENUM_REMOVE_INTERFACE, Install, sizeof(Buffer), NULL, 0, &Returned), ERROR_SUCCESS);
    ok_dec(CountInterfaces(&TestInterfaceId, NULL, 0), 0UL);
    ok_dec(AskBus(Bus, IOCTL_SWENUM_REMOVE_INTERFACE, Install, sizeof(Buffer), NULL, 0, &Returned), ERROR_FILE_NOT_FOUND);

    /* The system has no driver for this device, so an open does not find it. Its interface stays away until it is removed and installed again */
    ok_dec(AskBus(Bus, IOCTL_SWENUM_INSTALL_INTERFACE, Install, sizeof(Buffer), NULL, 0, &Returned), ERROR_SUCCESS);
    ok_dec(CountInterfaces(&TestInterfaceId, NULL, 0), 1UL);
    Device = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(Device == INVALID_HANDLE_VALUE && GetLastError() == ERROR_FILE_NOT_FOUND, "Handle %p, error %lu\n", Device, GetLastError());
    ok_dec(CountInterfaces(&TestInterfaceId, NULL, 0), 0UL);
    Device = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(Device == INVALID_HANDLE_VALUE && GetLastError() == ERROR_PATH_NOT_FOUND, "Handle %p, error %lu\n", Device, GetLastError());
    ok_dec(AskBus(Bus, IOCTL_SWENUM_INSTALL_INTERFACE, Install, sizeof(Buffer), NULL, 0, &Returned), ERROR_SUCCESS);
    ok_dec(CountInterfaces(&TestInterfaceId, NULL, 0), 0UL);
    ok_dec(AskBus(Bus, IOCTL_SWENUM_REMOVE_INTERFACE, Install, sizeof(Buffer), NULL, 0, &Returned), ERROR_SUCCESS);
    ok_dec(AskBus(Bus, IOCTL_SWENUM_INSTALL_INTERFACE, Install, sizeof(Buffer), NULL, 0, &Returned), ERROR_SUCCESS);
    ok_dec(CountInterfaces(&TestInterfaceId, NULL, 0), 1UL);
    ok_dec(AskBus(Bus, IOCTL_SWENUM_REMOVE_INTERFACE, Install, sizeof(Buffer), NULL, 0, &Returned), ERROR_SUCCESS);
    ok_dec(CountInterfaces(&TestInterfaceId, NULL, 0), 0UL);
    CloseHandle(Bus);
}
