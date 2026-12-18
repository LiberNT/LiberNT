/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the VerifyConsoleIoHandle export surface and invalid-handle behavior
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef BOOL (WINAPI *PFN_VERIFY_CONSOLE_IO_HANDLE)(HANDLE);

START_TEST(VerifyConsoleIoHandle)
{
    HMODULE Kernel32;
    HMODULE KernelBase;
    PFN_VERIFY_CONSOLE_IO_HANDLE VerifyConsoleIoHandleFn;
    DWORD Error;

    Kernel32 = GetModuleHandleW(L"kernel32.dll");
    ok(Kernel32 != NULL, "kernel32.dll is not loaded\n");
    if (!Kernel32)
        return;

    VerifyConsoleIoHandleFn =
        (PFN_VERIFY_CONSOLE_IO_HANDLE)GetProcAddress(Kernel32, "VerifyConsoleIoHandle");
    ok(VerifyConsoleIoHandleFn != NULL, "kernel32.dll does not export VerifyConsoleIoHandle\n");

    KernelBase = LoadLibraryW(L"kernelbase.dll");
    ok(KernelBase != NULL, "kernelbase.dll failed to load: %lu\n", GetLastError());
    if (KernelBase)
    {
        ok(GetProcAddress(KernelBase, "VerifyConsoleIoHandle") == NULL,
           "kernelbase.dll exports VerifyConsoleIoHandle by name\n");
        FreeLibrary(KernelBase);
    }

    if (!VerifyConsoleIoHandleFn)
        return;

    Error = 0xdeadbeef;
    SetLastError(Error);
    ok(!VerifyConsoleIoHandleFn((HANDLE)(ULONG_PTR)0xdeadbee0),
       "VerifyConsoleIoHandle accepted an invalid handle\n");
    ok_long(GetLastError(), Error);
}
