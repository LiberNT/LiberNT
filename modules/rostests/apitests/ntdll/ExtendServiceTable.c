/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that a second window manager load in a running session is refused before any image is mapped
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include "precomp.h"

static ULONG
ModuleCount(VOID)
{
    ULONG Length = 0;
    RTL_PROCESS_MODULES Header;
    NTSTATUS Status;

    Status = NtQuerySystemInformation(SystemModuleInformation, &Header, sizeof(Header), &Length);
    if (!NT_SUCCESS(Status) && Status != STATUS_INFO_LENGTH_MISMATCH)
        return 0;
    return Header.NumberOfModules;
}

static NTSTATUS
ExtendServiceTable(PCWSTR Image)
{
    UNICODE_STRING Name;

    RtlInitUnicodeString(&Name, Image);
    return NtSetSystemInformation(SystemExtendServiceTableInformation, &Name, sizeof(Name));
}

START_TEST(ExtendServiceTable)
{
    typedef HANDLE (WINAPI *PCREATE_DESKTOP)(LPCWSTR, LPCWSTR, PVOID, DWORD, ACCESS_MASK, PVOID);
    typedef BOOL (WINAPI *PCLOSE_DESKTOP)(HANDLE);
    HMODULE User32 = LoadLibraryW(L"user32.dll");
    PCREATE_DESKTOP CreateDesktopProc = User32 ? (PCREATE_DESKTOP)GetProcAddress(User32, "CreateDesktopW") : NULL;
    PCLOSE_DESKTOP CloseDesktopProc = User32 ? (PCLOSE_DESKTOP)GetProcAddress(User32, "CloseDesktop") : NULL;
    BOOLEAN Enabled;
    NTSTATUS Status;
    ULONG Before, After;
    HANDLE Desktop;

    Status = RtlAdjustPrivilege(SE_LOAD_DRIVER_PRIVILEGE, TRUE, FALSE, &Enabled);
    if (!NT_SUCCESS(Status))
    {
        skip("SeLoadDriverPrivilege is not held: 0x%lx\n", Status);
        return;
    }

    Before = ModuleCount();
    Status = ExtendServiceTable(L"\\SystemRoot\\System32\\win32k.sys");
    ok_hex(Status, STATUS_IMAGE_ALREADY_LOADED);
    Status = ExtendServiceTable(L"\\SystemRoot\\System32\\LiberNTNotAnImage.sys");
    ok_hex(Status, STATUS_IMAGE_ALREADY_LOADED);
    After = ModuleCount();
    ok(After == Before, "a refused window manager load changed the module count from %lu to %lu\n", Before, After);

    ok(CreateDesktopProc != NULL && CloseDesktopProc != NULL, "user32 desktop functions are not available\n");
    if (CreateDesktopProc && CloseDesktopProc)
    {
        Desktop = CreateDesktopProc(L"LntAfterSecondLoad", NULL, NULL, 0, GENERIC_ALL, NULL);
        ok(Desktop != NULL, "the session stopped serving after a refused window manager load: %lu\n", GetLastError());
        if (Desktop)
            CloseDesktopProc(Desktop);
    }

    RtlAdjustPrivilege(SE_LOAD_DRIVER_PRIVILEGE, Enabled, FALSE, &Enabled);
}
