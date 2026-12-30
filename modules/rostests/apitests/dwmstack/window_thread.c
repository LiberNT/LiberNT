/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Checks that no window of the compositor waits for its drawing thread
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <windows.h>
#include <tlhelp32.h>

#include "../../../../base/system/dwm/settings.h"
#include "../../../../base/system/dwm/windowthread.h"

typedef struct _WINDOW_OWNERS
{
    DWORD Process;
    DWORD DrawingThread;
    ULONG Count;
} WINDOW_OWNERS;

static BOOL CALLBACK
CheckOwner(HWND Window, LPARAM Parameter)
{
    WINDOW_OWNERS *Owners = (WINDOW_OWNERS *)Parameter;
    WCHAR Class[64] = L"";
    DWORD Process = 0, Thread = GetWindowThreadProcessId(Window, &Process);

    if (Thread == 0 || Process != Owners->Process)
        return TRUE;
    GetClassNameW(Window, Class, ARRAYSIZE(Class));
    ok(Thread != Owners->DrawingThread, "%ls answers on the drawing thread\n", Class);
    ++Owners->Count;
    return TRUE;
}

static ULONG
FindDrawingThread(DWORD Process, DWORD *DrawingThread)
{
    HANDLE Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    THREADENTRY32 Entry = {sizeof(Entry)};
    ULONG Count = 0;
    BOOL More;

    if (Snapshot == INVALID_HANDLE_VALUE)
        return 0;
    for (More = Thread32First(Snapshot, &Entry); More; More = Thread32Next(Snapshot, &Entry))
    {
        PWSTR Name = NULL;
        HANDLE Thread;

        if (Entry.th32OwnerProcessID != Process)
            continue;
        Thread = OpenThread(THREAD_QUERY_INFORMATION, FALSE, Entry.th32ThreadID);
        if (Thread == NULL)
            continue;
        if (SUCCEEDED(GetThreadDescription(Thread, &Name)) && !lstrcmpW(Name, DWM_DRAWING_THREAD_NAME))
        {
            *DrawingThread = Entry.th32ThreadID;
            ++Count;
        }
        LocalFree(Name);
        CloseHandle(Thread);
    }
    CloseHandle(Snapshot);
    return Count;
}

static void
TestCompositorWindows(void)
{
    WINDOW_OWNERS Owners = {0};
    HWND Window = FindWindowW(DWM_SETTINGS_CLASS, NULL);
    ULONG Found;

    if (Window == NULL)
    {
        skip("the LiberNT compositor is not running\n");
        return;
    }
    GetWindowThreadProcessId(Window, &Owners.Process);
    Found = FindDrawingThread(Owners.Process, &Owners.DrawingThread);
    ok(Found == 1, "found %lu drawing threads\n", Found);
    if (Found != 1)
        return;
    EnumWindows(CheckOwner, (LPARAM)&Owners);
    for (Window = NULL; (Window = FindWindowExW(HWND_MESSAGE, Window, NULL, NULL)) != NULL;)
        CheckOwner(Window, (LPARAM)&Owners);
    ok(Owners.Count >= 2, "checked %lu windows\n", Owners.Count);
}

static BOOL
NotActive(void)
{
    return FALSE;
}

static HWND
CreateSettings(void *Context)
{
    return DwmSettingsCreateWindow(GetModuleHandleW(NULL), Context);
}

static void
TestWindowThread(void)
{
    DWM_SETTINGS Settings = {DWM_EFFECT_ALL, FALSE, NotActive};
    DWORD Process;
    HWND Window;
    LRESULT Reply;
    MSG Message;

    PeekMessageW(&Message, NULL, WM_USER, WM_USER, PM_NOREMOVE);
    Settings.Thread = GetCurrentThreadId();
    ok(DwmWindowThreadStart(), "the window thread did not start\n");
    Window = DwmWindowThreadCreate(CreateSettings, &Settings);
    ok(Window != NULL, "no window\n");
    ok(GetWindowThreadProcessId(Window, &Process) != GetCurrentThreadId(), "the window belongs to the caller\n");

    while (PeekMessageW(&Message, (HWND)-1, WM_NULL, WM_NULL, PM_REMOVE))
        ;
    Reply = SendMessageW(Window, DWM_SETTINGS_QUERY, 0, 0);
    ok((Reply & 0xffff0000) == DWM_SETTINGS_REPLY, "the query returned %#lx\n", (ULONG)Reply);
    ok(!Settings.Changed, "a query changed the settings\n");
    ok(!PeekMessageW(&Message, (HWND)-1, WM_NULL, WM_NULL, PM_REMOVE), "a query woke the drawing thread\n");
    Reply = SendMessageW(Window, WM_SETTINGCHANGE, 0, 0);
    ok((Reply & 0xffff0000) == DWM_SETTINGS_REPLY, "the change returned %#lx\n", (ULONG)Reply);
    ok(Settings.Changed, "the change was not noted\n");
    ok(PeekMessageW(&Message, (HWND)-1, WM_NULL, WM_NULL, PM_REMOVE), "the change did not wake the drawing thread\n");

    ok(DwmWindowThreadDestroy(Window), "the window was not destroyed\n");
    ok(!IsWindow(Window), "the window is still there\n");
    ok(!DwmWindowThreadDestroy(Window), "a destroyed window was destroyed again\n");

    Window = DwmWindowThreadCreate(CreateSettings, &Settings);
    ok(Window != NULL, "no second window\n");
    DwmWindowThreadStop();
    ok(!IsWindow(Window), "a window outlived its thread\n");
    DwmWindowThreadStop();

    Window = DwmWindowThreadCreate(CreateSettings, &Settings);
    ok(GetWindowThreadProcessId(Window, &Process) == GetCurrentThreadId(), "no fallback to the caller's thread\n");
    ok(DwmWindowThreadDestroy(Window), "the fallback window was not destroyed\n");
}

START_TEST(window_thread)
{
    TestCompositorWindows();
    TestWindowThread();
}
