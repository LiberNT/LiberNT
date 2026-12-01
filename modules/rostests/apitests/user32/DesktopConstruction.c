/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that a desktop under construction or after failed construction cannot be opened, listed or used
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include "precomp.h"

typedef LONG (NTAPI *PQUERY_SYSTEM_INFORMATION)(ULONG, PVOID, ULONG, PULONG);

typedef struct
{
    PVOID Object;
    ULONG_PTR UniqueProcessId;
    ULONG_PTR HandleValue;
    ULONG GrantedAccess;
    USHORT CreatorBackTraceIndex;
    USHORT ObjectTypeIndex;
    ULONG HandleAttributes;
    ULONG Reserved;
} TEST_HANDLE_ENTRY;

typedef struct
{
    ULONG_PTR NumberOfHandles;
    ULONG_PTR Reserved;
    TEST_HANDLE_ENTRY Handles[1];
} TEST_HANDLE_INFORMATION;

typedef struct
{
    ULONG Tag;
    ULONG PagedAllocs;
    ULONG PagedFrees;
    SIZE_T PagedUsed;
    ULONG NonPagedAllocs;
    ULONG NonPagedFrees;
    SIZE_T NonPagedUsed;
} TEST_POOLTAG;

typedef struct
{
    ULONG Count;
    TEST_POOLTAG TagInfo[1];
} TEST_POOLTAG_INFORMATION;

typedef struct
{
    PCWSTR Name;
    BOOL Found;
} DESKTOP_SEARCH;

static PQUERY_SYSTEM_INFORMATION Query;
static DWORD Session;

static HANDLE
TestEvent(PCWSTR Prefix, PCWSTR Suffix)
{
    WCHAR Name[96];

    if (Suffix)
        wsprintfW(Name, L"Global\\%ls%ls-%lu", Prefix, Suffix, Session);
    else
        wsprintfW(Name, L"Global\\%ls-%lu", Prefix, Session);
    return CreateEventW(NULL, TRUE, FALSE, Name);
}

static BOOL CALLBACK
FindDesktop(LPWSTR Desktop, LPARAM Parameter)
{
    DESKTOP_SEARCH *Search = (DESKTOP_SEARCH *)Parameter;

    if (!lstrcmpiW(Desktop, Search->Name))
        Search->Found = TRUE;
    return TRUE;
}

static BOOL
DesktopListed(PCWSTR Name)
{
    DESKTOP_SEARCH Search = { Name, FALSE };

    EnumDesktopsW(GetProcessWindowStation(), FindDesktop, (LPARAM)&Search);
    return Search.Found;
}

static SIZE_T
RecordPoolUsage(VOID)
{
    TEST_POOLTAG_INFORMATION *Info;
    ULONG Size = 1 << 20, Length = 0, i;
    SIZE_T Used = 0;

    Info = HeapAlloc(GetProcessHeap(), 0, Size);
    if (Info && Query(22, Info, Size, &Length) >= 0)
    {
        for (i = 0; i < Info->Count; i++)
        {
            if (Info->TagInfo[i].Tag == 'cWxE')
                Used = Info->TagInfo[i].NonPagedUsed + Info->TagInfo[i].PagedUsed;
        }
    }
    if (Info)
        HeapFree(GetProcessHeap(), 0, Info);
    return Used;
}

/* A desktop's record is freed by its final delete, which retirement may run on its worker after the last close */
static SIZE_T
SettledRecordPoolUsage(SIZE_T Before)
{
    DWORD Start = GetTickCount();
    SIZE_T Used = RecordPoolUsage();

    while (Used > Before && GetTickCount() - Start < 5000)
    {
        Sleep(50);
        Used = RecordPoolUsage();
    }
    return Used;
}

static ULONG
OwnHandlesOfType(USHORT TypeIndex, ULONG_PTR *Handles, ULONG Max)
{
    TEST_HANDLE_INFORMATION *Info;
    ULONG Size = 8 << 20, Length = 0, Count = 0;
    ULONG_PTR i;

    Info = HeapAlloc(GetProcessHeap(), 0, Size);
    if (!Info || Query(64, Info, Size, &Length) < 0)
    {
        if (Info)
            HeapFree(GetProcessHeap(), 0, Info);
        return 0;
    }
    for (i = 0; i < Info->NumberOfHandles && Count < Max; i++)
    {
        if (Info->Handles[i].UniqueProcessId == GetCurrentProcessId() &&
            Info->Handles[i].ObjectTypeIndex == TypeIndex)
        {
            Handles[Count++] = Info->Handles[i].HandleValue;
        }
    }
    HeapFree(GetProcessHeap(), 0, Info);
    return Count;
}

static USHORT
DesktopTypeIndex(HDESK Known)
{
    TEST_HANDLE_INFORMATION *Info;
    ULONG Size = 8 << 20, Length = 0;
    ULONG_PTR i;
    USHORT Type = 0;

    Info = HeapAlloc(GetProcessHeap(), 0, Size);
    if (Info && Query(64, Info, Size, &Length) >= 0)
    {
        for (i = 0; i < Info->NumberOfHandles; i++)
        {
            if (Info->Handles[i].UniqueProcessId == GetCurrentProcessId() &&
                Info->Handles[i].HandleValue == (ULONG_PTR)Known)
            {
                Type = Info->Handles[i].ObjectTypeIndex;
            }
        }
    }
    if (Info)
        HeapFree(GetProcessHeap(), 0, Info);
    return Type;
}

static DWORD WINAPI
CreateDesktopThread(PVOID Parameter)
{
    return (DWORD)(ULONG_PTR)CreateDesktopW((PCWSTR)Parameter, NULL, NULL, 0, GENERIC_ALL, NULL);
}

static DWORD WINAPI
UseDesktopThread(PVOID Parameter)
{
    HWND Window;

    if (!SetThreadDesktop((HDESK)Parameter))
        return 0;
    Window = CreateWindowExW(0, L"STATIC", L"probe", WS_POPUP, 0, 0, 10, 10, NULL, NULL, NULL, NULL);
    if (!Window)
        return 0;
    DestroyWindow(Window);
    return 1;
}

static BOOL
UsableDesktop(HDESK Desktop)
{
    HANDLE Thread;
    DWORD Result = 0;

    Thread = CreateThread(NULL, 0, UseDesktopThread, Desktop, 0, NULL);
    if (!Thread)
        return FALSE;
    WaitForSingleObject(Thread, 10000);
    GetExitCodeThread(Thread, &Result);
    CloseHandle(Thread);
    return Result == 1;
}

static VOID
UnderConstruction(VOID)
{
    HANDLE Arrived, Release, Thread;
    ULONG_PTR Before[64], After[64], Building = 0;
    ULONG BeforeCount, AfterCount, i, j;
    HDESK Known, Probe, Created = NULL, Duplicate = NULL;
    USHORT Type;
    DWORD Result = 0;

    Known = OpenDesktopW(L"Default", 0, FALSE, DESKTOP_READOBJECTS);
    Type = Known ? DesktopTypeIndex(Known) : 0;
    Arrived = TestEvent(L"LiberNTDesktopConstructPause", L"Arrived");
    Release = TestEvent(L"LiberNTDesktopConstructPause", L"Release");
    if (!Known || !Type || !Arrived || !Release)
    {
        skip("construction probe setup failed: %lu\n", GetLastError());
        goto Cleanup;
    }
    BeforeCount = OwnHandlesOfType(Type, Before, ARRAYSIZE(Before));

    Thread = CreateThread(NULL, 0, CreateDesktopThread, (PVOID)L"LntBuilding", 0, NULL);
    ok(Thread != NULL, "CreateThread failed: %lu\n", GetLastError());
    if (!Thread)
        goto Cleanup;
    if (WaitForSingleObject(Arrived, 10000) != WAIT_OBJECT_0)
    {
        skip("this build has no construction pause hook\n");
        SetEvent(Release);
        WaitForSingleObject(Thread, 10000);
        CloseHandle(Thread);
        goto Cleanup;
    }

    SetLastError(0xdeadbeef);
    Probe = OpenDesktopW(L"LntBuilding", 0, FALSE, GENERIC_ALL);
    ok(Probe == NULL, "a desktop under construction was opened by name\n");
    if (Probe)
        CloseDesktop(Probe);
    SetLastError(0xdeadbeef);
    Probe = CreateDesktopW(L"LntBuilding", NULL, NULL, 0, GENERIC_ALL, NULL);
    ok(Probe == NULL, "a second desktop was created over one under construction\n");
    if (Probe)
        CloseDesktop(Probe);
    ok(!DesktopListed(L"LntBuilding"), "a desktop under construction is listed\n");

    AfterCount = OwnHandlesOfType(Type, After, ARRAYSIZE(After));
    for (i = 0; i < AfterCount; i++)
    {
        for (j = 0; j < BeforeCount && Before[j] != After[i]; j++)
            ;
        if (j == BeforeCount)
            Building = After[i];
    }
    ok(Building != 0, "the construction handle was not found\n");
    if (Building)
    {
        ok(!DuplicateHandle(GetCurrentProcess(), (HANDLE)Building, GetCurrentProcess(), (PHANDLE)&Duplicate, 0, FALSE,
                            DUPLICATE_SAME_ACCESS),
           "the construction handle was duplicated\n");
        if (Duplicate)
            CloseHandle(Duplicate);
        ok(!UsableDesktop((HDESK)Building), "a thread was put on a desktop under construction\n");
    }

    SetEvent(Release);
    WaitForSingleObject(Thread, 20000);
    GetExitCodeThread(Thread, &Result);
    CloseHandle(Thread);
    Created = (HDESK)(ULONG_PTR)Result;
    ok(Created != NULL, "the paused creation failed\n");
    ok(DesktopListed(L"LntBuilding"), "the completed desktop is not listed\n");
    Probe = OpenDesktopW(L"LntBuilding", 0, FALSE, GENERIC_ALL);
    ok(Probe != NULL, "the completed desktop could not be opened: %lu\n", GetLastError());
    if (Probe)
    {
        ok(UsableDesktop(Probe), "the completed desktop is not usable\n");
        CloseDesktop(Probe);
    }

Cleanup:
    if (Created)
        CloseDesktop(Created);
    if (Arrived)
        CloseHandle(Arrived);
    if (Release)
        CloseHandle(Release);
    if (Known)
        CloseDesktop(Known);
}

static VOID
RetainedFailedBody(VOID)
{
    HANDLE Fail, Retain, ReleaseRetained;
    HDESK Desktop, Replacement, Probe;
    SIZE_T Before, After;

    Fail = TestEvent(L"LiberNTDesktopMessageFail", NULL);
    Retain = TestEvent(L"LiberNTDesktopRetainFailed", NULL);
    if (!Fail || !Retain)
    {
        skip("failed-body probe setup failed: %lu\n", GetLastError());
        goto Cleanup;
    }
    Before = RecordPoolUsage();
    Desktop = CreateDesktopW(L"LntFailedBody", NULL, NULL, 0, GENERIC_ALL, NULL);
    CloseHandle(Retain);
    Retain = NULL;
    if (Desktop)
    {
        CloseDesktop(Desktop);
        skip("this build has no message window fault hook\n");
        goto Cleanup;
    }
    ok(!DesktopListed(L"LntFailedBody"), "the failed desktop is listed\n");
    Probe = OpenDesktopW(L"LntFailedBody", 0, FALSE, GENERIC_ALL);
    ok(Probe == NULL, "the failed desktop was opened by name\n");
    if (Probe)
        CloseDesktop(Probe);

    CloseHandle(Fail);
    Fail = NULL;
    Replacement = CreateDesktopW(L"LntFailedBody", NULL, NULL, 0, GENERIC_ALL, NULL);
    ok(Replacement != NULL, "recreating the name of the retained failed desktop failed: %lu\n", GetLastError());
    ok(DesktopListed(L"LntFailedBody"), "the replacement is not listed\n");

    ReleaseRetained = TestEvent(L"LiberNTDesktopReleaseRetained", NULL);
    Probe = CreateDesktopW(L"LntReleaseProbe", NULL, NULL, 0, GENERIC_ALL, NULL);
    if (Probe)
        CloseDesktop(Probe);
    if (ReleaseRetained)
        CloseHandle(ReleaseRetained);

    ok(DesktopListed(L"LntFailedBody"), "the replacement was unlisted by the original's final delete\n");
    Probe = OpenDesktopW(L"LntFailedBody", 0, FALSE, GENERIC_ALL);
    ok(Probe != NULL, "the replacement could not be opened after the original's final delete: %lu\n", GetLastError());
    if (Probe)
    {
        ok(UsableDesktop(Probe), "the replacement is not usable after the original's final delete\n");
        CloseDesktop(Probe);
    }
    if (Replacement)
        CloseDesktop(Replacement);
    After = SettledRecordPoolUsage(Before);
    ok(After <= Before, "desktop records were left behind: %lu -> %lu bytes\n", (ULONG)Before, (ULONG)After);

Cleanup:
    if (Fail)
        CloseHandle(Fail);
    if (Retain)
        CloseHandle(Retain);
}

static VOID
RetainedHandleFailure(VOID)
{
    HANDLE Fail, Retain, ReleaseRetained;
    HDESK Desktop, Replacement, Probe;
    SIZE_T Before, After;

    Fail = TestEvent(L"LiberNTDesktopHandleFail", NULL);
    Retain = TestEvent(L"LiberNTDesktopRetainFailed", NULL);
    if (!Fail || !Retain)
    {
        skip("handle-failure probe setup failed: %lu\n", GetLastError());
        goto Cleanup;
    }
    Before = RecordPoolUsage();
    Desktop = CreateDesktopW(L"LntHandleFail", NULL, NULL, 0, GENERIC_ALL, NULL);
    CloseHandle(Retain);
    Retain = NULL;
    if (Desktop)
    {
        CloseDesktop(Desktop);
        skip("this build has no creator handle fault hook\n");
        goto Cleanup;
    }
    ok(!DesktopListed(L"LntHandleFail"), "a desktop whose handle failed is listed\n");
    Probe = OpenDesktopW(L"LntHandleFail", 0, FALSE, GENERIC_ALL);
    ok(Probe == NULL, "a desktop whose handle failed was opened by name\n");
    if (Probe)
        CloseDesktop(Probe);

    CloseHandle(Fail);
    Fail = NULL;
    Replacement = CreateDesktopW(L"LntHandleFail", NULL, NULL, 0, GENERIC_ALL, NULL);
    ok(Replacement != NULL, "recreating the name after a handle failure failed: %lu\n", GetLastError());
    ok(DesktopListed(L"LntHandleFail"), "the replacement after a handle failure is not listed\n");

    ReleaseRetained = TestEvent(L"LiberNTDesktopReleaseRetained", NULL);
    Probe = CreateDesktopW(L"LntReleaseProbe2", NULL, NULL, 0, GENERIC_ALL, NULL);
    if (Probe)
        CloseDesktop(Probe);
    if (ReleaseRetained)
        CloseHandle(ReleaseRetained);

    ok(DesktopListed(L"LntHandleFail"), "the replacement was unlisted by the failed body's final delete\n");
    Probe = OpenDesktopW(L"LntHandleFail", 0, FALSE, GENERIC_ALL);
    ok(Probe != NULL, "the replacement could not be opened after the failed body's final delete: %lu\n",
       GetLastError());
    if (Probe)
    {
        ok(UsableDesktop(Probe), "the replacement is not usable after the failed body's final delete\n");
        CloseDesktop(Probe);
    }
    if (Replacement)
        CloseDesktop(Replacement);
    After = SettledRecordPoolUsage(Before);
    ok(After <= Before, "desktop records were left behind after a handle failure: %lu -> %lu bytes\n",
       (ULONG)Before, (ULONG)After);

Cleanup:
    if (Fail)
        CloseHandle(Fail);
    if (Retain)
        CloseHandle(Retain);
}

static VOID
RecordBalance(VOID)
{
    HANDLE Fail;
    HDESK Desktop;
    SIZE_T Before, After;
    WCHAR Name[32];
    ULONG Round, Created = 0, Failed = 0;

    Before = RecordPoolUsage();
    for (Round = 0; Round < 50; Round++)
    {
        wsprintfW(Name, L"LntBalance%lu", Round);
        Desktop = CreateDesktopW(Name, NULL, NULL, 0, GENERIC_ALL, NULL);
        if (Desktop)
        {
            Created++;
            CloseDesktop(Desktop);
        }
    }
    Fail = TestEvent(L"LiberNTDesktopMessageFail", NULL);
    for (Round = 0; Fail && Round < 50; Round++)
    {
        wsprintfW(Name, L"LntBalanceFail%lu", Round);
        Desktop = CreateDesktopW(Name, NULL, NULL, 0, GENERIC_ALL, NULL);
        if (Desktop)
            CloseDesktop(Desktop);
        else
            Failed++;
    }
    if (Fail)
        CloseHandle(Fail);
    After = SettledRecordPoolUsage(Before);
    ok(Created == 50, "only %lu of 50 desktops were created\n", Created);
    ok(Failed == 50, "only %lu of 50 failing creations failed\n", Failed);
    ok(After <= Before, "desktop records were left behind: %lu -> %lu bytes\n", (ULONG)Before, (ULONG)After);
    trace("desktop record pool: %lu -> %lu bytes\n", (ULONG)Before, (ULONG)After);
}

static VOID
StationRecordBalance(VOID)
{
    HANDLE Fail;
    HWINSTA Station;
    SIZE_T Before, After;
    WCHAR Name[32];
    ULONG Round, Created = 0, Failed = 0;

    Before = RecordPoolUsage();
    for (Round = 0; Round < 50; Round++)
    {
        wsprintfW(Name, L"LntStation%lu", Round);
        Station = CreateWindowStationW(Name, 0, WINSTA_ALL_ACCESS, NULL);
        if (Station)
        {
            Created++;
            CloseWindowStation(Station);
        }
    }
    Fail = TestEvent(L"LiberNTStationAtomFail", NULL);
    for (Round = 0; Fail && Round < 50; Round++)
    {
        wsprintfW(Name, L"LntStationFail%lu", Round);
        Station = CreateWindowStationW(Name, 0, WINSTA_ALL_ACCESS, NULL);
        if (Station)
            CloseWindowStation(Station);
        else
            Failed++;
    }
    if (Fail)
        CloseHandle(Fail);
    Station = CreateWindowStationW(L"LntStationFail0", 0, WINSTA_ALL_ACCESS, NULL);
    ok(Station != NULL, "the name of a failed window station was not freed: %lu\n", GetLastError());
    if (Station)
        CloseWindowStation(Station);
    After = SettledRecordPoolUsage(Before);
    ok(Created == 50, "only %lu of 50 window stations were created\n", Created);
    ok(Failed == 50, "only %lu of 50 failing window station creations failed\n", Failed);
    ok(After <= Before, "window station records were left behind: %lu -> %lu bytes\n", (ULONG)Before, (ULONG)After);
    trace("window station record pool: %lu -> %lu bytes\n", (ULONG)Before, (ULONG)After);
}

static HANDLE
PinEvent(PCWSTR Prefix)
{
    WCHAR Name[80];

    wsprintfW(Name, L"Global\\%ls-%lu", Prefix, Session);
    return CreateEventW(NULL, TRUE, FALSE, Name);
}

static BOOL
Signalled(HANDLE Event)
{
    return WaitForSingleObject(Event, 0) == WAIT_OBJECT_0;
}

static VOID
PinObservation(VOID)
{
    HANDLE Admitted = PinEvent(L"LiberNTDesktopPinAdmitted");
    HANDLE Released = PinEvent(L"LiberNTDesktopPinReleased");
    HANDLE Fault = NULL;
    HDESK Kept, Again, Opened, Failed;

    if (!Admitted || !Released)
    {
        skip("the pin observation events need the global namespace: %lu\n", GetLastError());
        goto Done;
    }

    Kept = CreateDesktopW(L"LntPinNormal", NULL, NULL, 0, GENERIC_ALL, NULL);
    ok(Kept != NULL, "CreateDesktopW failed: %lu\n", GetLastError());
    ok(Signalled(Admitted), "a desktop created in session %lu took no pin from its session\n", Session);
    ok(Signalled(Released), "a desktop created in session %lu kept its pin past the creation\n", Session);

    ResetEvent(Admitted);
    ResetEvent(Released);
    Again = CreateDesktopW(L"LntPinNormal", NULL, NULL, 0, GENERIC_ALL, NULL);
    ok(Again != NULL, "opening the existing desktop through CreateDesktopW failed: %lu\n", GetLastError());
    Opened = OpenDesktopW(L"LntPinNormal", 0, FALSE, GENERIC_ALL);
    ok(Opened != NULL, "OpenDesktopW failed: %lu\n", GetLastError());
    ok(!Signalled(Admitted) && !Signalled(Released), "opening an existing desktop admitted a creation\n");
    if (Opened) CloseDesktop(Opened);
    if (Again) CloseDesktop(Again);
    if (Kept) CloseDesktop(Kept);

    Fault = PinEvent(L"LiberNTDesktopInfoFail");
    if (!Fault) goto Done;
    ResetEvent(Admitted);
    ResetEvent(Released);
    Failed = CreateDesktopW(L"LntPinRollback", NULL, NULL, 0, GENERIC_ALL, NULL);
    ok(Failed == NULL, "the forced desktop construction failure did not fail\n");
    if (Failed) CloseDesktop(Failed);
    ok(Signalled(Admitted), "a rolled back desktop creation took no pin from session %lu\n", Session);
    ok(Signalled(Released), "a rolled back desktop creation kept its pin\n");

Done:
    if (Fault) CloseHandle(Fault);
    if (Released) CloseHandle(Released);
    if (Admitted) CloseHandle(Admitted);
}

START_TEST(DesktopConstruction)
{
    Query = (PQUERY_SYSTEM_INFORMATION)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQuerySystemInformation");
    ProcessIdToSessionId(GetCurrentProcessId(), &Session);
    if (!Query)
    {
        skip("NtQuerySystemInformation is not available\n");
        return;
    }
    UnderConstruction();
    RetainedFailedBody();
    RetainedHandleFailure();
    RecordBalance();
    PinObservation();
    StationRecordBalance();
}
