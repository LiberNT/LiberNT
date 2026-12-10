/*
 * PROJECT:         ReactOS api tests
 * LICENSE:         GPLv2+ - See COPYING in the top level directory
 * PURPOSE:         Test spoiling of StaticUnicodeString by CreateProcessA
 * PROGRAMMERS:     Mark Jansen
 */

#include "precomp.h"

#include <ndk/rtlfuncs.h>
#include <ndk/psfuncs.h>

/* A child started with nothing to shim still gets its shim data before it runs */
static void Test_ShimDataPresent(void)
{
    CHAR Path[MAX_PATH];
    STARTUPINFOA si = { sizeof(si) };
    PROCESS_INFORMATION pi;
    PROCESS_BASIC_INFORMATION Basic;
    MEMORY_BASIC_INFORMATION Region;
    PEB Peb;
    SIZE_T Read;
    NTSTATUS Status;
    BOOL Ret;

    SetEnvironmentVariableA("__COMPAT_LAYER", NULL);
    GetModuleFileNameA(NULL, Path, RTL_NUMBER_OF(Path));
    Ret = CreateProcessA(Path, "kernel32_apitest.exe --not-a-test", NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &si, &pi);
    ok(Ret, "CreateProcessA failed with %lu\n", GetLastError());
    if (!Ret)
        return;

    Status = NtQueryInformationProcess(pi.hProcess, ProcessBasicInformation, &Basic, sizeof(Basic), NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Ret = ReadProcessMemory(pi.hProcess, Basic.PebBaseAddress, &Peb, sizeof(Peb), &Read);
        ok(Ret, "ReadProcessMemory failed with %lu\n", GetLastError());
        if (Ret)
        {
            ok(Peb.pShimData != NULL, "the child has no shim data\n");
            if (Peb.pShimData != NULL)
            {
                ok(VirtualQueryEx(pi.hProcess, Peb.pShimData, &Region, sizeof(Region)) == sizeof(Region), "VirtualQueryEx failed with %lu\n", GetLastError());
                ok_hex(Region.State, MEM_COMMIT);
                ok_hex(Region.Protect, PAGE_READWRITE);
            }
        }
    }

    TerminateProcess(pi.hProcess, 0);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
}

START_TEST(CreateProcess)
{
    PUNICODE_STRING StaticString;
    UNICODE_STRING CompareString;
    BOOL Process;
    STARTUPINFO si = {0};
    PROCESS_INFORMATION pi = {0};
    LONG Result;

    StaticString = &NtCurrentTeb()->StaticUnicodeString;
    RtlInitUnicodeString(&CompareString, L"--sentinel--");
    RtlCopyUnicodeString(StaticString, &CompareString);

    si.cb = sizeof(si);
    Process = CreateProcessA("ApplicationName", "CommandLine", NULL, NULL, FALSE, 0, NULL, "CurrentDir", &si, &pi);
    ok_int(Process, 0);

    Result = RtlCompareUnicodeString(StaticString, &CompareString, TRUE);
    ok(!Result, "Expected %s to equal %s\n",
       wine_dbgstr_wn(StaticString->Buffer, StaticString->Length / sizeof(WCHAR)),
       wine_dbgstr_wn(CompareString.Buffer, CompareString.Length / sizeof(WCHAR)));

    Test_ShimDataPresent();
}
