/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test which core system DLLs export the __chkstk stack probe
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

START_TEST(StackProbeExports)
{
    HMODULE Kernel32 = GetModuleHandleW(L"kernel32.dll");
    HMODULE KernelBase = GetModuleHandleW(L"kernelbase.dll");
    HMODULE Ntdll = GetModuleHandleW(L"ntdll.dll");
    FARPROC NtdllProbe;
    FARPROC Probe;

    ok(Kernel32 != NULL, "kernel32 is not loaded\n");
    ok(KernelBase != NULL, "kernelbase is not loaded\n");
    ok(Ntdll != NULL, "ntdll is not loaded\n");
    if (!Kernel32 || !KernelBase || !Ntdll)
        return;

#if defined(_M_ARM64)
    NtdllProbe = GetProcAddress(Ntdll, "__chkstk");
    ok(NtdllProbe != NULL, "ntdll!__chkstk is missing, error %lu\n", GetLastError());

    Probe = GetProcAddress(KernelBase, "__chkstk");
    ok(Probe != NULL, "kernelbase!__chkstk is missing, error %lu\n", GetLastError());
    ok(Probe == NtdllProbe, "kernelbase!__chkstk is %p, expected ntdll's %p\n", Probe, NtdllProbe);

    SetLastError(0xdeadbeef);
    Probe = GetProcAddress(Kernel32, "__chkstk");
    ok(Probe == NULL, "kernel32 exports __chkstk at %p\n", Probe);
    ok(GetLastError() == ERROR_PROC_NOT_FOUND, "GetLastError() is %lu\n", GetLastError());

    Probe = GetProcAddress(Ntdll, "__chkstk_arm64ec");
    ok(Probe == NULL, "ntdll exports __chkstk_arm64ec at %p in the native view\n", Probe);
    Probe = GetProcAddress(KernelBase, "__chkstk_arm64ec");
    ok(Probe == NULL, "kernelbase exports __chkstk_arm64ec at %p in the native view\n", Probe);
    Probe = GetProcAddress(Kernel32, "__chkstk_arm64ec");
    ok(Probe == NULL, "kernel32 exports __chkstk_arm64ec at %p in the native view\n", Probe);
#else
    UNREFERENCED_PARAMETER(NtdllProbe);
    UNREFERENCED_PARAMETER(Probe);
    skip("The __chkstk exports are only pinned against Windows 11 on ARM64\n");
#endif
}
