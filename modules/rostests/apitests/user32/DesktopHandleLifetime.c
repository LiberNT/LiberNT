/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test desktop handle admission and desktop retirement across inheritance, duplication, refused opens and the input desktop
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
OpenNamedFault(PCWSTR Prefix)
{
    WCHAR Name[80];
    DWORD Session = 0;

    ProcessIdToSessionId(GetCurrentProcessId(), &Session);
    wsprintfW(Name, L"Global\\%ls-%lu", Prefix, Session);
    return CreateEventW(NULL, TRUE, FALSE, Name);
}

static HANDLE
OpenTestFault(void)
{
    return OpenNamedFault(L"LiberNTDesktopOpenFail");
}

static BOOL CALLBACK
FindDesktopName(LPWSTR Name, LPARAM Param)
{
    if (!lstrcmpiW(Name, (PCWSTR)((PVOID *)Param)[0]))
    {
        ((PVOID *)Param)[1] = (PVOID)TRUE;
        return FALSE;
    }
    return TRUE;
}

static BOOL
DesktopListed(PCWSTR Name)
{
    PVOID Param[2] = { (PVOID)Name, NULL };

    EnumDesktopsW(GetProcessWindowStation(), FindDesktopName, (LPARAM)Param);
    return Param[1] != NULL;
}

static DWORD WINAPI
DesktopWindowThread(LPVOID Param)
{
    PVOID *Values = Param;

    if (!SetThreadDesktop((HDESK)Values[0]))
        return GetLastError();
    Values[1] = GetDesktopWindow();
    return ERROR_SUCCESS;
}

static HWND
GetDesktopRoot(HDESK Desktop)
{
    PVOID Values[2] = { Desktop, NULL };
    HANDLE Thread;
    DWORD Code = ~0u;

    Thread = CreateThread(NULL, 0, DesktopWindowThread, Values, 0, NULL);
    if (!Thread)
        return NULL;
    WaitForSingleObject(Thread, 30000);
    GetExitCodeThread(Thread, &Code);
    CloseHandle(Thread);
    ok(Code == ERROR_SUCCESS, "SetThreadDesktop failed: %lu\n", Code);
    return Values[1];
}

/* IsWindow reads the window's desktop heap, which a process no longer maps once it closed that desktop */
static BOOL
WindowAlive(HWND Window)
{
    WCHAR Name[64];

    return GetClassNameW(Window, Name, ARRAYSIZE(Name)) > 0;
}

static BOOL
WaitWindowGone(HWND Window)
{
    int Index;

    for (Index = 0; Index < 100 && WindowAlive(Window); Index++)
        Sleep(50);
    return !WindowAlive(Window);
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

static DWORD ChildMenu(PCSTR Name, PCSTR ReadyName, PCSTR GoName);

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
    else if (!strcmp(argv[2], "menu") && argc >= 7)
    {
        Result = ChildMenu(argv[4], argv[5], argv[6]);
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

static void
TestBusyInputDesktopReleased(void)
{
    HDESK Desktop, Original;
    HWND Root;

    Original = OpenInputDesktop(0, FALSE, DESKTOP_SWITCHDESKTOP);
    if (!Original)
    {
        skip("OpenInputDesktop failed: %lu\n", GetLastError());
        return;
    }
    Desktop = CreateTestDesktop(L"LntDeskLifeBusy", FALSE);
    if (!Desktop)
    {
        CloseDesktop(Original);
        return;
    }
    Root = GetDesktopRoot(Desktop);
    ok(Root != NULL && WindowAlive(Root), "the new desktop has no desktop window\n");
    if (!SwitchDesktop(Desktop))
    {
        skip("SwitchDesktop failed: %lu\n", GetLastError());
        CloseDesktop(Desktop);
        CloseDesktop(Original);
        return;
    }
    ok(CloseDesktop(Desktop), "CloseDesktop failed: %lu\n", GetLastError());
    ok(OpenDesktopW(L"LntDeskLifeBusy", 0, FALSE, GENERIC_READ) == NULL, "the closed input desktop can still be opened\n");
    ok(!DesktopListed(L"LntDeskLifeBusy"), "the closed input desktop is still listed\n");
    Sleep(200);
    ok(WindowAlive(Root), "the input desktop lost its desktop window while it was still the input desktop\n");
    ok(SwitchDesktop(Original), "switching back failed: %lu\n", GetLastError());
    ok(WaitWindowGone(Root), "the closed desktop kept its desktop window after it stopped being the input desktop\n");
    CloseDesktop(Original);
}

static void
TestRefusedCreateRetired(void)
{
    HANDLE Fault;
    HDESK Desktop;
    HWND Root;

    Fault = OpenTestFault();
    ok(Fault != NULL, "creating the open fault failed: %lu\n", GetLastError());
    SetLastError(0xdeadbeef);
    Desktop = CreateDesktopW(L"LntDeskLifeCreate", NULL, NULL, 0, GENERIC_ALL, NULL);
    ok(Desktop == NULL, "creating a desktop whose open is refused succeeded\n");
    if (Fault)
        CloseHandle(Fault);
    if (Desktop)
        CloseDesktop(Desktop);
    ok(!DesktopListed(L"LntDeskLifeCreate"), "a desktop whose only open was refused is still listed\n");
    ok(OpenDesktopW(L"LntDeskLifeCreate", 0, FALSE, GENERIC_READ) == NULL,
       "a desktop whose only open was refused can still be opened\n");

    Desktop = CreateTestDesktop(L"LntDeskLifeCreate", FALSE);
    if (!Desktop)
        return;
    Root = GetDesktopRoot(Desktop);
    ok(Root != NULL, "the desktop created again has no desktop window\n");
    ok(CloseDesktop(Desktop), "CloseDesktop failed: %lu\n", GetLastError());
    ok(Root == NULL || WaitWindowGone(Root), "the closed desktop kept its desktop window\n");
}

static void
TestPartialCreationHandedOff(void)
{
    HANDLE Fault;
    HDESK Desktop;
    HWND Root;

    Fault = OpenNamedFault(L"LiberNTDesktopRootFail");
    ok(Fault != NULL, "creating the root fault failed: %lu\n", GetLastError());
    Desktop = CreateDesktopW(L"LntDeskLifeRoot", NULL, NULL, 0, GENERIC_ALL, NULL);
    if (Fault)
        CloseHandle(Fault);
    if (Desktop)
    {
        skip("this build has no root creation fault\n");
        CloseDesktop(Desktop);
        return;
    }
    ok(!DesktopListed(L"LntDeskLifeRoot"), "a desktop whose creation failed is still listed\n");
    ok(OpenDesktopW(L"LntDeskLifeRoot", 0, FALSE, GENERIC_READ) == NULL,
       "a desktop whose creation failed can still be opened\n");

    Desktop = CreateTestDesktop(L"LntDeskLifeRoot", FALSE);
    if (!Desktop)
        return;
    Root = GetDesktopRoot(Desktop);
    ok(Root != NULL, "the desktop created again has no desktop window\n");
    ok(CloseDesktop(Desktop), "CloseDesktop failed: %lu\n", GetLastError());
    ok(Root == NULL || WaitWindowGone(Root), "the closed desktop kept its desktop window\n");
}

static DWORD WINAPI
DesktopMenuThread(LPVOID Param)
{
    PVOID *Values = Param;

    if (!SetThreadDesktop((HDESK)Values[0]))
        return GetLastError();
    Values[2] = CreateMenu();
    if (!Values[2] || !AppendMenuW((HMENU)Values[2], MF_STRING, 1, L"LntDeskLife"))
        return 1;
    if (!SetThreadDesktop((HDESK)Values[1]))
        return GetLastError();
    return ERROR_SUCCESS;
}

static DWORD
ChildMenu(PCSTR Name, PCSTR ReadyName, PCSTR GoName)
{
    PVOID Values[3] = { NULL, NULL, NULL };
    HANDLE Ready = OpenEventA(EVENT_MODIFY_STATE, FALSE, ReadyName);
    HANDLE Go = OpenEventA(SYNCHRONIZE, FALSE, GoName);
    HANDLE Thread;
    HDESK Desktop;
    DWORD Code = ~0u;

    if (!Ready || !Go)
        return CHILD_FAILED;
    Desktop = OpenDesktopA(Name, 0, FALSE, GENERIC_ALL);
    if (!Desktop)
        return CHILD_FAILED;
    Values[0] = Desktop;
    Values[1] = GetThreadDesktop(GetCurrentThreadId());
    Thread = CreateThread(NULL, 0, DesktopMenuThread, Values, 0, NULL);
    if (!Thread || WaitForSingleObject(Thread, 30000) != WAIT_OBJECT_0 ||
        !GetExitCodeThread(Thread, &Code) || Code != ERROR_SUCCESS)
    {
        ExitProcess(CHILD_FAILED);
    }
    CloseHandle(Thread);
    if (!CloseDesktop(Desktop))
        return CHILD_FAILED;
    SetEvent(Ready);
    WaitForSingleObject(Go, 30000);
    return 0;
}

static BOOL
HasDeleteHook(DWORD Session)
{
    WCHAR DoneName[128];
    HANDLE Done;
    HDESK Desktop;
    BOOL Signalled = FALSE;

    wsprintfW(DoneName, L"Global\\LiberNTDesktopDeleteDone-%lu-LntRetirePauseProbe", Session);
    Done = CreateEventW(NULL, TRUE, FALSE, DoneName);
    if (!Done)
        return FALSE;
    Desktop = CreateDesktopW(L"LntRetirePauseProbe", NULL, NULL, 0, GENERIC_ALL, NULL);
    if (Desktop)
    {
        CloseDesktop(Desktop);
        Signalled = WaitForSingleObject(Done, 5000) == WAIT_OBJECT_0;
    }
    CloseHandle(Done);
    return Signalled;
}

static void
TestMenuPinsDesktop(void)
{
    PROCESS_INFORMATION Info;
    char Arguments[192], ReadyName[64], GoName[64];
    WCHAR DoneName[128];
    HANDLE Ready, Go, Done;
    HDESK Desktop;
    DWORD Error, Session = 0;

    ProcessIdToSessionId(GetCurrentProcessId(), &Session);
    if (!HasDeleteHook(Session))
    {
        skip("This build has no desktop deletion hook\n");
        return;
    }
    Desktop = CreateTestDesktop(L"LntRetirePauseMenu", FALSE);
    if (!Desktop)
        return;
    wsprintfW(DoneName, L"Global\\LiberNTDesktopDeleteDone-%lu-LntRetirePauseMenu", Session);
    Done = CreateEventW(NULL, TRUE, FALSE, DoneName);
    wsprintfA(ReadyName, "LntDeskLifeMenuReady%lu", GetCurrentProcessId());
    wsprintfA(GoName, "LntDeskLifeMenuGo%lu", GetCurrentProcessId());
    Ready = CreateEventA(NULL, TRUE, FALSE, ReadyName);
    Go = CreateEventA(NULL, TRUE, FALSE, GoName);
    ok(Done && Ready && Go, "creating the events failed: %lu\n", GetLastError());
    wsprintfA(Arguments, "menu 0 LntRetirePauseMenu %s %s", ReadyName, GoName);
    Error = RunChildProcess(Arguments, FALSE, 0, &Info);
    ok(Error == ERROR_SUCCESS, "CreateProcess failed: %lu\n", Error);
    if (Error == ERROR_SUCCESS)
    {
        ok(WaitForSingleObject(Ready, 30000) == WAIT_OBJECT_0, "the child did not create its menu\n");
        ok(CloseDesktop(Desktop), "CloseDesktop failed: %lu\n", GetLastError());
        Desktop = NULL;
        ok(!DesktopListed(L"LntRetirePauseMenu"), "the closed desktop is still listed\n");
        if (Done)
            ok(WaitForSingleObject(Done, 1000) == WAIT_TIMEOUT, "the desktop was deleted while a menu in its heap was alive\n");
        SetEvent(Go);
        ok(WaitChild(&Info) == 0, "the child failed to create its menu on the desktop\n");
        if (Done)
            ok(WaitForSingleObject(Done, 10000) == WAIT_OBJECT_0, "the desktop was not deleted after its last menu was freed\n");
    }
    if (Desktop)
        CloseDesktop(Desktop);
    if (Done)
        CloseHandle(Done);
    if (Ready)
        CloseHandle(Ready);
    if (Go)
        CloseHandle(Go);
}

typedef struct _OVERLAP_CREATE
{
    char Arguments[128];
    PROCESS_INFORMATION Info;
    DWORD Error;
} OVERLAP_CREATE;

typedef struct _OVERLAP_CLOSE
{
    HDESK Desktop;
    HANDLE Reached;
    DWORD Error;
} OVERLAP_CLOSE;

static DWORD WINAPI
OverlapCreateThread(LPVOID Param)
{
    OVERLAP_CREATE *Create = Param;

    Create->Error = RunChildProcess(Create->Arguments, TRUE, CREATE_SUSPENDED, &Create->Info);
    return 0;
}

static DWORD WINAPI
OverlapCloseThread(LPVOID Param)
{
    OVERLAP_CLOSE *Close = Param;

    SetEvent(Close->Reached);
    Close->Error = CloseDesktop(Close->Desktop) ? ERROR_SUCCESS : GetLastError();
    return 0;
}

static void
TestInheritOverlapsParentClose(void)
{
    /* The workers own these until they are joined, so they outlive a failed wait */
    static OVERLAP_CREATE Create;
    static OVERLAP_CLOSE Close;
    WCHAR Name[80];
    HANDLE Arrived = NULL, Release = NULL, Creator = NULL, Closer = NULL;
    HDESK Desktop;
    DWORD Session = 0;
    BOOL CreatorJoined = FALSE, CloserJoined = FALSE;

    ProcessIdToSessionId(GetCurrentProcessId(), &Session);
    if (!HasDeleteHook(Session))
    {
        skip("This build has no DBG hooks\n");
        return;
    }
    Desktop = CreateTestDesktop(L"LntDeskLifeOverlap", TRUE);
    if (!Desktop)
        return;
    wsprintfW(Name, L"Global\\LiberNTObInheritPauseArrived-%lu", GetCurrentProcessId());
    Arrived = CreateEventW(NULL, TRUE, FALSE, Name);
    wsprintfW(Name, L"Global\\LiberNTObInheritPauseRelease-%lu", GetCurrentProcessId());
    Release = CreateEventW(NULL, TRUE, FALSE, Name);
    ZeroMemory(&Close, sizeof(Close));
    Close.Desktop = Desktop;
    Close.Error = ~0u;
    Close.Reached = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Arrived && Release && Close.Reached, "creating the events failed: %lu\n", GetLastError());
    if (!Arrived || !Release || !Close.Reached)
        goto cleanup;

    ZeroMemory(&Create, sizeof(Create));
    wsprintfA(Create.Arguments, "use %p LntDeskLifeOverlap", Desktop);
    Create.Error = ~0u;
    Creator = CreateThread(NULL, 0, OverlapCreateThread, &Create, 0, NULL);
    ok(Creator != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (!Creator)
        goto cleanup;
    ok(WaitForSingleObject(Arrived, 10000) == WAIT_OBJECT_0,
       "the child's inherited desktop copy did not reach the reservation pause\n");
    if (WaitForSingleObject(Arrived, 0) != WAIT_OBJECT_0)
        goto cleanup;

    Closer = CreateThread(NULL, 0, OverlapCloseThread, &Close, 0, NULL);
    ok(Closer != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (Closer)
        ok(WaitForSingleObject(Close.Reached, 10000) == WAIT_OBJECT_0, "the parent's close was not reached\n");
    SetEvent(Release);

    CreatorJoined = WaitForSingleObject(Creator, 30000) == WAIT_OBJECT_0;
    ok(CreatorJoined, "the child creation did not finish\n");
    if (Closer)
    {
        CloserJoined = WaitForSingleObject(Closer, 30000) == WAIT_OBJECT_0;
        ok(CloserJoined, "the parent's close did not finish\n");
    }
    if (!CreatorJoined || !CloserJoined)
        goto cleanup;
    ok(Close.Error == ERROR_SUCCESS, "the parent's CloseDesktop failed: %lu\n", Close.Error);
    if (Close.Error == ERROR_SUCCESS)
        Desktop = NULL;
    ok(Create.Error == ERROR_SUCCESS, "CreateProcess failed: %lu\n", Create.Error);
    if (Create.Error == ERROR_SUCCESS)
    {
        ok(DesktopListed(L"LntDeskLifeOverlap"), "the desktop was retired while its inherited copy held a charge\n");
        ResumeThread(Create.Info.hThread);
        ok(WaitChild(&Create.Info) == 0, "the child could not use the desktop inherited across the parent's close\n");
        Create.Info.hProcess = Create.Info.hThread = NULL;
        ok(OpenDesktopW(L"LntDeskLifeOverlap", 0, FALSE, GENERIC_READ) == NULL,
           "the desktop outlived both of its handles\n");
    }

cleanup:
    if (Release)
        SetEvent(Release);
    if (Creator && !CreatorJoined)
        CreatorJoined = WaitForSingleObject(Creator, 30000) == WAIT_OBJECT_0;
    if (Closer && !CloserJoined)
        CloserJoined = WaitForSingleObject(Closer, 30000) == WAIT_OBJECT_0;
    if (Creator && CreatorJoined && Create.Error == ERROR_SUCCESS && Create.Info.hProcess &&
        WaitForSingleObject(Create.Info.hProcess, 0) == WAIT_TIMEOUT)
    {
        TerminateProcess(Create.Info.hProcess, 0);
        WaitChild(&Create.Info);
    }
    if (Creator && CreatorJoined)
        CloseHandle(Creator);
    if (Closer && CloserJoined)
        CloseHandle(Closer);
    if (Desktop && (!Closer || (CloserJoined && Close.Error != ERROR_SUCCESS)))
        CloseDesktop(Desktop);
    if (Close.Reached && (!Closer || CloserJoined))
        CloseHandle(Close.Reached);
    if (Arrived)
        CloseHandle(Arrived);
    if (Release && (!Creator || CreatorJoined))
        CloseHandle(Release);
}

static void
TestHeldRootPinsDesktop(void)
{
    WCHAR Name[128];
    HANDLE Arrived = NULL, Release = NULL, Done = NULL;
    HDESK Desktop;
    HWND Root;
    DWORD Session = 0;

    ProcessIdToSessionId(GetCurrentProcessId(), &Session);
    if (!HasDeleteHook(Session))
    {
        skip("This build has no DBG hooks\n");
        return;
    }
    wsprintfW(Name, L"Global\\LiberNTDesktopRootHoldArrived-%lu", Session);
    Arrived = CreateEventW(NULL, TRUE, FALSE, Name);
    wsprintfW(Name, L"Global\\LiberNTDesktopRootHoldRelease-%lu", Session);
    Release = CreateEventW(NULL, TRUE, FALSE, Name);
    wsprintfW(Name, L"Global\\LiberNTDesktopDeleteDone-%lu-LntRetirePauseHold", Session);
    Done = CreateEventW(NULL, TRUE, FALSE, Name);
    ok(Arrived && Release && Done, "creating the events failed: %lu\n", GetLastError());
    if (!Arrived || !Release || !Done)
        goto cleanup;

    Desktop = CreateTestDesktop(L"LntRetirePauseHold", FALSE);
    if (!Desktop)
        goto cleanup;
    Root = GetDesktopRoot(Desktop);
    ok(Root != NULL, "the desktop has no desktop window\n");
    ok(CloseDesktop(Desktop), "CloseDesktop failed: %lu\n", GetLastError());
    ok(WaitForSingleObject(Arrived, 10000) == WAIT_OBJECT_0, "the drain did not take the held reference to the desktop window\n");
    if (WaitForSingleObject(Arrived, 0) != WAIT_OBJECT_0)
        goto cleanup;
    ok(Root == NULL || WaitWindowGone(Root), "the held desktop window was not destroyed\n");
    ok(WaitForSingleObject(Done, 1000) == WAIT_TIMEOUT, "the desktop was deleted while a reference to its desktop window lived\n");
    SetEvent(Release);
    ok(WaitForSingleObject(Done, 10000) == WAIT_OBJECT_0, "the desktop was not deleted after the root's reference was dropped\n");

cleanup:
    if (Release)
    {
        SetEvent(Release);
        CloseHandle(Release);
    }
    if (Arrived)
        CloseHandle(Arrived);
    if (Done)
        CloseHandle(Done);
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
    TestInheritOverlapsParentClose();
    TestRefusedInheritDropped();
    TestDuplicateIntoChild();
    TestTwoFailingOpens();
    TestBusyInputDesktopReleased();
    TestRefusedCreateRetired();
    TestPartialCreationHandedOff();
    TestMenuPinsDesktop();
    TestHeldRootPinsDesktop();
}
