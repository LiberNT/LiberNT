/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Opens of the software device bus while the bus announces a new device (user mode)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <winuser.h>
#include <winioctl.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <ks.h>
#include <swenum.h>

static const GUID BusClass = { 0x4747b320, 0x62ce, 0x11cf, { 0xa5, 0xd6, 0x28, 0xdb, 0x04, 0xc1, 0x00, 0x00 } };
static const GUID NotifyDevice = { 0x6f1d2c40, 0x0a59, 0x4e71, { 0xb2, 0x47, 0x1c, 0x8d, 0x93, 0x5e, 0xa0, 0x64 } };
static const GUID NotifyInterface = { 0x6f1d2c41, 0x0a59, 0x4e71, { 0xb2, 0x47, 0x1c, 0x8d, 0x93, 0x5e, 0xa0, 0x64 } };

static
BOOL
EnableLoadPrivilege(VOID)
{
    TOKEN_PRIVILEGES Privileges = { 1 };
    HANDLE Token;
    BOOL Set;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, &Token))
        return FALSE;
    LookupPrivilegeValueW(NULL, L"SeLoadDriverPrivilege", &Privileges.Privileges[0].Luid);
    Privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    Set = AdjustTokenPrivileges(Token, FALSE, &Privileges, 0, NULL, NULL) && GetLastError() == ERROR_SUCCESS;
    CloseHandle(Token);
    return Set;
}

START_TEST(KsBusNotify)
{
    DECLSPEC_ALIGN(8) BYTE Buffer[FIELD_OFFSET(SWENUM_INSTALL_INTERFACE, ReferenceString) + sizeof(L"one")];
    PSWENUM_INSTALL_INTERFACE Install = (PSWENUM_INSTALL_INTERFACE)Buffer;
    WCHAR Path[512] = L"";
    DWORD Returned;
    BOOL Success;
    HANDLE Bus;

    ok_eq_ulong(CM_Get_Device_Interface_ListW((LPGUID)&BusClass, NULL, Path, RTL_NUMBER_OF(Path), CM_GET_DEVICE_INTERFACE_LIST_PRESENT), (ULONG)CR_SUCCESS);
    Bus = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(Bus != INVALID_HANDLE_VALUE, "%ls: error %lu\n", Path, GetLastError());
    if (Bus == INVALID_HANDLE_VALUE)
        return;
    if (!skip(EnableLoadPrivilege(), "The privilege to load drivers is missing\n"))
    {
        Install->DeviceId = NotifyDevice;
        Install->InterfaceId = NotifyInterface;
        CopyMemory(Install->ReferenceString, L"one", sizeof(L"one"));
        KmtRunKernelTest("KsBusNotifyStart");
        Success = DeviceIoControl(Bus, IOCTL_SWENUM_INSTALL_INTERFACE, Install, sizeof(Buffer), NULL, 0, &Returned, NULL);
        ok(Success, "Error %lu\n", GetLastError());
        KmtRunKernelTest("KsBusNotifyEnd");
        Success = DeviceIoControl(Bus, IOCTL_SWENUM_REMOVE_INTERFACE, Install, sizeof(Buffer), NULL, 0, &Returned, NULL);
        ok(Success, "Error %lu\n", GetLastError());
    }
    CloseHandle(Bus);
}
