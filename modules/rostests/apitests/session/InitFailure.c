/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that a process whose address space fails to initialize never becomes a session attach target
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include <apitest.h>
#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winuser.h>
#include <ndk/ntndk.h>

static HANDLE
TestEvent(PCWSTR Prefix, BOOL ManualReset)
{
    WCHAR Name[80];

    wsprintfW(Name, L"Global\\%ls-%lu", Prefix, GetCurrentProcessId());
    return CreateEventW(NULL, ManualReset, FALSE, Name);
}

static NTSTATUS
CloneSelf(PHANDLE Process)
{
    *Process = NULL;
    return NtCreateProcessEx(Process, PROCESS_ALL_ACCESS, NULL, NtCurrentProcess(), 0, NULL, NULL, NULL, 0);
}

static BOOL
StartChild(PPROCESS_INFORMATION Info)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH + 32];
    STARTUPINFOW Startup = { sizeof(Startup) };

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    wsprintfW(Command, L"\"%ls\" LntNoSuchTest", Path);
    return CreateProcessW(Path, Command, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &Startup, Info);
}

START_TEST(InitFailure)
{
    HANDLE Fault, Checked, Clone;
    PROCESS_INFORMATION Info;
    NTSTATUS Status;
    BOOL Started;

    Fault = TestEvent(L"LiberNTMmInitFault", TRUE);
    Checked = TestEvent(L"LiberNTMmInitFaultChecked", FALSE);
    if (!Fault || !Checked)
    {
        skip("Creating the fault events needs the global namespace: %lu\n", GetLastError());
        return;
    }

    Status = CloneSelf(&Clone);
    if (NT_SUCCESS(Status))
    {
        NtTerminateProcess(Clone, STATUS_SUCCESS);
        NtClose(Clone);
        CloseHandle(Checked);
        CloseHandle(Fault);
        skip("This build has no address space initialization fault point\n");
        return;
    }
    ok(Status == STATUS_INSUFFICIENT_RESOURCES, "a clone under the fault returned 0x%lx\n", Status);
    ok(Clone == NULL, "a failed clone returned a handle\n");
    ok(WaitForSingleObject(Checked, 5000) == WAIT_OBJECT_0, "the failed clone was not checked unattachable\n");

    SetLastError(0xdeadbeef);
    Started = StartChild(&Info);
    ok(!Started, "a process started under the image map fault\n");
    ok(GetLastError() == ERROR_NO_SYSTEM_RESOURCES, "the image map fault failed with %lu\n", GetLastError());
    if (Started)
    {
        TerminateProcess(Info.hProcess, 0);
        CloseHandle(Info.hThread);
        CloseHandle(Info.hProcess);
    }
    ok(WaitForSingleObject(Checked, 5000) == WAIT_OBJECT_0, "the failed image process was not checked unattachable\n");

    CloseHandle(Fault);

    Status = CloneSelf(&Clone);
    ok(NT_SUCCESS(Status), "a clone without the fault returned 0x%lx\n", Status);
    if (NT_SUCCESS(Status))
    {
        NtTerminateProcess(Clone, STATUS_SUCCESS);
        NtClose(Clone);
    }
    ok(WaitForSingleObject(Checked, 0) == WAIT_TIMEOUT, "a successful clone was reported as failed\n");

    Started = StartChild(&Info);
    ok(Started, "a process could not start after the fault was cleared: %lu\n", GetLastError());
    if (Started)
    {
        TerminateProcess(Info.hProcess, 0);
        CloseHandle(Info.hThread);
        CloseHandle(Info.hProcess);
    }
    ok(WaitForSingleObject(Checked, 0) == WAIT_TIMEOUT, "a successful process was reported as failed\n");

    CloseHandle(Checked);
}
