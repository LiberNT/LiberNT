/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that GetPropW stays safe while another thread removes a property of the same window
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

typedef BOOL (WINAPI *PFN_PROP_HOOK)(DWORD, HANDLE, HANDLE);

static HWND RaceWindow;

static DWORD WINAPI
RaceReader(PVOID Parameter)
{
    UNREFERENCED_PARAMETER(Parameter);
    return (DWORD)(ULONG_PTR)GetPropW(RaceWindow, L"LntRaceLast");
}

START_TEST(GetPropRace)
{
    PFN_PROP_HOOK pHook = (PFN_PROP_HOOK)GetProcAddress(GetModuleHandleW(L"user32.dll"), "UserTestPropertyWalkHook");
    HANDLE Reached = CreateEventW(NULL, TRUE, FALSE, NULL), Resume = CreateEventW(NULL, TRUE, FALSE, NULL);
    HANDLE Thread, Handles[2];
    DWORD ThreadId = 0, Result = 0;

    RaceWindow = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 10, 10, NULL, NULL, NULL, NULL);
    ok(RaceWindow != NULL && Reached && Resume, "The window or the events could not be created\n");
    if (!RaceWindow || !Reached || !Resume)
        return;
    /* Properties are kept in the order they were set: the walk for the last one passes the middle one */
    SetPropW(RaceWindow, L"LntRaceFirst", (HANDLE)0x1111);
    SetPropW(RaceWindow, L"LntRaceMiddle", (HANDLE)0x2222);
    SetPropW(RaceWindow, L"LntRaceLast", (HANDLE)0x3333);
    Thread = CreateThread(NULL, 0, RaceReader, NULL, CREATE_SUSPENDED, &ThreadId);
    ok(Thread != NULL, "The reading thread could not be created\n");
    if (!Thread)
        goto Done;
    if (pHook)
        pHook(ThreadId, Reached, Resume);
    ResumeThread(Thread);
    Handles[0] = Reached;
    Handles[1] = Thread;
    if (WaitForMultipleObjects(2, Handles, FALSE, INFINITE) == WAIT_OBJECT_0)
    {
        RemovePropW(RaceWindow, L"LntRaceMiddle");
        SetPropW(RaceWindow, L"LntRaceChurnA", (HANDLE)0x4444);
        SetPropW(RaceWindow, L"LntRaceChurnB", (HANDLE)0x5555);
        SetEvent(Resume);
    }
    WaitForSingleObject(Thread, INFINITE);
    GetExitCodeThread(Thread, &Result);
    CloseHandle(Thread);
    ok(Result == 0x3333, "GetPropW racing with RemovePropW returned 0x%lx instead of 0x3333\n", Result);
    if (pHook)
        pHook(0, NULL, NULL);

Done:
    RemovePropW(RaceWindow, L"LntRaceFirst");
    RemovePropW(RaceWindow, L"LntRaceLast");
    RemovePropW(RaceWindow, L"LntRaceChurnA");
    RemovePropW(RaceWindow, L"LntRaceChurnB");
    DestroyWindow(RaceWindow);
    CloseHandle(Reached);
    CloseHandle(Resume);
}
