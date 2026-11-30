/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test desktop handle admission across inheritance, duplication and refused opens
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include "precomp.h"

#define CHILD_FAILED       1
#define CHILD_NOT_MAPPED   2
#define CHILD_NOT_UNMAPPED 4

static ULONG
CountMappedViews(void)
{
    MEMORY_BASIC_INFORMATION Info;
    PBYTE Address = NULL;
    ULONG Count = 0;

    while (VirtualQuery(Address, &Info, sizeof(Info)) == sizeof(Info))
    {
        if (Info.State == MEM_COMMIT && Info.Type == MEM_MAPPED && Info.BaseAddress == Info.AllocationBase)
            Count++;
        Address = (PBYTE)Info.BaseAddress + Info.RegionSize;
    }
    return Count;
}

static BOOL
DesktopNamed(HDESK Desktop, PCWSTR Name)
{
    WCHAR Found[80];
    DWORD Length = 0;

    return GetUserObjectInformationW(Desktop, UOI_NAME, Found, sizeof(Found), &Length) && !lstrcmpiW(Found, Name);
}

static HANDLE
OpenTestFault(void)
{
    WCHAR Name[80];
    DWORD Session = 0;

    ProcessIdToSessionId(GetCurrentProcessId(), &Session);
    wsprintfW(Name, L"Global\\LiberNTDesktopOpenFail-%lu", Session);
    return CreateEventW(NULL, TRUE, FALSE, Name);
}

static DWORD
RunChildProcess(PCSTR Arguments, BOOL Inherit, DWORD Flags, PROCESS_INFORMATION *Info)
{
    char CommandLine[MAX_PATH * 2], Module[MAX_PATH];
    STARTUPINFOA Startup = { sizeof(Startup) };

    GetModuleFileNameA(NULL, Module, ARRAYSIZE(Module));
    wsprintfA(CommandLine, "\"%s\" DesktopHandleLifetime %s", Module, Arguments);
    if (!CreateProcessA(NULL, CommandLine, NULL, NULL, Inherit, Flags, NULL, NULL, &Startup, Info))
        return GetLastError();
    return ERROR_SUCCESS;
}

static DWORD
WaitChild(PROCESS_INFORMATION *Info)
{
    DWORD Code = ~0u;

    ok(WaitForSingleObject(Info->hProcess, 30000) == WAIT_OBJECT_0, "the child did not finish\n");
    GetExitCodeProcess(Info->hProcess, &Code);
    CloseHandle(Info->hThread);
    CloseHandle(Info->hProcess);
    return Code;
}

static void
ChildMain(int argc, char **argv)
{
    HDESK Desktop;
    WCHAR Name[80];
    DWORD Result = 0;

    Desktop = (HDESK)(ULONG_PTR)strtoul(argv[3], NULL, 16);
    if (!strcmp(argv[2], "use") && argc >= 5)
    {
        char Found[80];
        DWORD Length = 0;

        if (!GetUserObjectInformationA(Desktop, UOI_NAME, Found, sizeof(Found), &Length) ||
            lstrcmpiA(Found, argv[4]) || !CloseDesktop(Desktop))
        {
            Result |= CHILD_FAILED;
        }
    }
    else if (!strcmp(argv[2], "dropped"))
    {
        SetLastError(0xdeadbeef);
        if (GetUserObjectInformationW(Desktop, UOI_NAME, Name, sizeof(Name), NULL) ||
            GetLastError() != ERROR_INVALID_HANDLE)
        {
            Result |= CHILD_FAILED;
        }
    }
    else if (!strcmp(argv[2], "dup") && argc >= 6)
    {
        HANDLE Ready = OpenEventA(EVENT_MODIFY_STATE, FALSE, argv[4]);
        HANDLE Go = OpenEventA(SYNCHRONIZE, FALSE, argv[5]);
        ULONG Before = CountMappedViews();
        char Path[MAX_PATH];
        HANDLE File;
        DWORD Read = 0;
        ULONG_PTR Value = 0;

        if (!Ready || !Go)
            ExitProcess(CHILD_FAILED);
        SetEvent(Ready);
        WaitForSingleObject(Go, 30000);
        GetTempPathA(ARRAYSIZE(Path), Path);
        lstrcatA(Path, "LntDeskLifeDup.bin");
        File = CreateFileA(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
        if (File == INVALID_HANDLE_VALUE || !ReadFile(File, &Value, sizeof(Value), &Read, NULL) || Read != sizeof(Value))
            ExitProcess(CHILD_FAILED);
        CloseHandle(File);
        Desktop = (HDESK)Value;
        if (CountMappedViews() != Before + 1)
            Result |= CHILD_NOT_MAPPED;
        if (!GetUserObjectInformationW(Desktop, UOI_NAME, Name, sizeof(Name), NULL) || !CloseDesktop(Desktop))
            Result |= CHILD_FAILED;
        if (CountMappedViews() != Before)
            Result |= CHILD_NOT_UNMAPPED;
    }
    else
    {
        Result |= CHILD_FAILED;
    }
    ExitProcess(Result);
}

static HDESK
CreateTestDesktop(PCWSTR Name, BOOL Inherit)
{
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes), NULL, Inherit };
    HDESK Desktop = CreateDesktopW(Name, NULL, NULL, 0, GENERIC_ALL, &Attributes);

    ok(Desktop != NULL, "CreateDesktopW(%ls) failed: %lu\n", Name, GetLastError());
    return Desktop;
}

static void
TestInheritAfterParentClose(void)
{
    PROCESS_INFORMATION Info;
    char Arguments[128];
    HDESK Desktop;
    DWORD Error;

    Desktop = CreateTestDesktop(L"LntDeskLifeInherit", TRUE);
    if (!Desktop)
        return;
    wsprintfA(Arguments, "use %p LntDeskLifeInherit", Desktop);
    Error = RunChildProcess(Arguments, TRUE, CREATE_SUSPENDED, &Info);
    ok(Error == ERROR_SUCCESS, "CreateProcess failed: %lu\n", Error);
    ok(CloseDesktop(Desktop), "CloseDesktop failed: %lu\n", GetLastError());
    if (Error != ERROR_SUCCESS)
        return;
    ResumeThread(Info.hThread);
    ok(WaitChild(&Info) == 0, "the child could not use its inherited desktop after the parent closed its own\n");
    ok(OpenDesktopW(L"LntDeskLifeInherit", 0, FALSE, GENERIC_READ) == NULL,
       "the desktop outlived both of its handles\n");
}

static void
TestRefusedInheritDropped(void)
{
    PROCESS_INFORMATION Info;
    char Arguments[128];
    HANDLE Fault;
    HDESK Desktop;
    DWORD Error;

    Desktop = CreateTestDesktop(L"LntDeskLifeRefused", TRUE);
    if (!Desktop)
        return;
    Fault = OpenTestFault();
    ok(Fault != NULL, "creating the open fault failed: %lu\n", GetLastError());
    wsprintfA(Arguments, "dropped %p", Desktop);
    Error = RunChildProcess(Arguments, TRUE, CREATE_SUSPENDED, &Info);
    if (Fault)
        CloseHandle(Fault);
    ok(Error == ERROR_SUCCESS, "CreateProcess failed: %lu\n", Error);
    if (Error == ERROR_SUCCESS)
    {
        ResumeThread(Info.hThread);
        ok(WaitChild(&Info) == 0, "an inherited desktop handle whose open was refused was kept\n");
    }
    ok(DesktopNamed(Desktop, L"LntDeskLifeRefused"), "the parent's desktop handle no longer works\n");
    ok(CloseDesktop(Desktop), "CloseDesktop failed: %lu\n", GetLastError());
}

static void
TestDuplicateIntoChild(void)
{
    PROCESS_INFORMATION Info;
    char Arguments[192], ReadyName[64], GoName[64], Path[MAX_PATH];
    HANDLE Ready, Go, Copy = NULL, File;
    HDESK Desktop;
    ULONG Before;
    DWORD Error, Written;

    Desktop = CreateTestDesktop(L"LntDeskLifeDup", FALSE);
    if (!Desktop)
        return;
    wsprintfA(ReadyName, "LntDeskLifeReady%lu", GetCurrentProcessId());
    wsprintfA(GoName, "LntDeskLifeGo%lu", GetCurrentProcessId());
    Ready = CreateEventA(NULL, TRUE, FALSE, ReadyName);
    Go = CreateEventA(NULL, TRUE, FALSE, GoName);
    wsprintfA(Arguments, "dup 0 %s %s", ReadyName, GoName);
    Error = RunChildProcess(Arguments, FALSE, 0, &Info);
    ok(Error == ERROR_SUCCESS, "CreateProcess failed: %lu\n", Error);
    if (Error == ERROR_SUCCESS)
    {
        ok(WaitForSingleObject(Ready, 30000) == WAIT_OBJECT_0, "the child did not get ready\n");
        Before = CountMappedViews();
        ok(DuplicateHandle(GetCurrentProcess(), Desktop, Info.hProcess, &Copy, 0, FALSE, DUPLICATE_SAME_ACCESS),
           "DuplicateHandle failed: %lu\n", GetLastError());
        ok(CountMappedViews() == Before, "duplicating into the child mapped a view into the source\n");
        GetTempPathA(ARRAYSIZE(Path), Path);
        lstrcatA(Path, "LntDeskLifeDup.bin");
        File = CreateFileA(Path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, CREATE_ALWAYS, 0, NULL);
        ok(File != INVALID_HANDLE_VALUE, "CreateFile failed: %lu\n", GetLastError());
        if (File != INVALID_HANDLE_VALUE)
        {
            WriteFile(File, &Copy, sizeof(Copy), &Written, NULL);
            CloseHandle(File);
        }
        SetEvent(Go);
        Error = WaitChild(&Info);
        ok(Error == 0, "the child's duplicated desktop handle failed: 0x%lx\n", Error);
        ok(CountMappedViews() == Before, "the child's close changed the source's views\n");
        DeleteFileA(Path);
    }
    ok(DesktopNamed(Desktop, L"LntDeskLifeDup"), "the source desktop handle no longer works\n");
    ok(CloseDesktop(Desktop), "CloseDesktop failed: %lu\n", GetLastError());
    if (Ready)
        CloseHandle(Ready);
    if (Go)
        CloseHandle(Go);
}

static void
TestTwoFailingOpens(void)
{
    HANDLE Fault;
    HDESK Desktop, Opened;
    int Index;

    Desktop = CreateTestDesktop(L"LntDeskLifeFail", FALSE);
    if (!Desktop)
        return;
    Fault = OpenTestFault();
    ok(Fault != NULL, "creating the open fault failed: %lu\n", GetLastError());
    for (Index = 0; Index < 2; Index++)
    {
        SetLastError(0xdeadbeef);
        Opened = OpenDesktopW(L"LntDeskLifeFail", 0, FALSE, GENERIC_READ);
        ok(Opened == NULL, "open %d of a faulted desktop succeeded\n", Index);
        if (Opened)
            CloseDesktop(Opened);
    }
    if (Fault)
        CloseHandle(Fault);
    ok(DesktopNamed(Desktop, L"LntDeskLifeFail"), "failed opens retired a desktop that still has a handle\n");
    Opened = OpenDesktopW(L"LntDeskLifeFail", 0, FALSE, GENERIC_READ);
    ok(Opened != NULL, "the desktop cannot be opened after the fault: %lu\n", GetLastError());
    if (Opened)
        CloseDesktop(Opened);
    ok(CloseDesktop(Desktop), "CloseDesktop failed: %lu\n", GetLastError());
    ok(OpenDesktopW(L"LntDeskLifeFail", 0, FALSE, GENERIC_READ) == NULL, "the closed desktop can still be opened\n");
}

START_TEST(DesktopHandleLifetime)
{
    char **argv;
    int argc = winetest_get_mainargs(&argv);

    if (argc >= 4)
    {
        ChildMain(argc, argv);
        return;
    }
    TestInheritAfterParentClose();
    TestRefusedInheritDropped();
    TestDuplicateIntoChild();
    TestTwoFailingOpens();
}
