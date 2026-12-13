/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test a class registered on one desktop and used only on another when its thread leaves the first
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

static const WCHAR CloneClassName[] = L"LiberNTDesktopClassClone";

typedef struct _CLONE_WORKER
{
    HDESK Desktop;
    HANDLE Created;
    HANDLE Release;
    HWND Window;
    BOOL SetDesktop;
} CLONE_WORKER, *PCLONE_WORKER;

static DWORD WINAPI
CloneWorker(PVOID Parameter)
{
    PCLONE_WORKER Worker = Parameter;
    MSG Message;

    Worker->SetDesktop = SetThreadDesktop(Worker->Desktop);
    if (Worker->SetDesktop)
        Worker->Window = CreateWindowExW(0, CloneClassName, L"Clone", WS_POPUP, 0, 0, 10, 10,
                                         NULL, NULL, GetModuleHandleW(NULL), NULL);
    SetEvent(Worker->Created);
    while (MsgWaitForMultipleObjects(1, &Worker->Release, FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0)
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
    if (Worker->Window)
        DestroyWindow(Worker->Window);
    return 0;
}

START_TEST(DesktopClassClone)
{
    HDESK Original, First, Second;
    CLONE_WORKER Worker = {0};
    WNDCLASSEXW Class = {sizeof(Class)};
    WNDCLASSEXW Info = {sizeof(Info)};
    WCHAR Name[64];
    HANDLE Thread;
    ATOM Atom;

    Original = GetThreadDesktop(GetCurrentThreadId());
    First = CreateDesktopW(L"LiberNTClassCloneA", NULL, NULL, 0, GENERIC_ALL, NULL);
    Second = CreateDesktopW(L"LiberNTClassCloneB", NULL, NULL, 0, GENERIC_ALL, NULL);
    ok(First != NULL && Second != NULL, "CreateDesktopW failed with %lu\n", GetLastError());
    if (!First || !Second)
        goto cleanup;

    ok(SetThreadDesktop(First), "SetThreadDesktop to the first desktop failed with %lu\n", GetLastError());
    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = CloneClassName;
    Atom = RegisterClassExW(&Class);
    ok(Atom != 0, "RegisterClassExW failed with %lu\n", GetLastError());

    Worker.Desktop = Second;
    Worker.Created = CreateEventW(NULL, TRUE, FALSE, NULL);
    Worker.Release = CreateEventW(NULL, TRUE, FALSE, NULL);
    Thread = CreateThread(NULL, 0, CloneWorker, &Worker, 0, NULL);
    ok(Thread != NULL, "CreateThread failed with %lu\n", GetLastError());
    if (!Thread)
        goto cleanup;
    ok(WaitForSingleObject(Worker.Created, 10000) == WAIT_OBJECT_0, "The worker did not create its window\n");
    ok(Worker.SetDesktop, "The worker could not switch to the second desktop\n");
    ok(Worker.Window != NULL, "The worker could not create a window of the class\n");

    ok(SetThreadDesktop(Second), "Leaving the desktop that holds the class failed with %lu\n", GetLastError());
    ok(GetClassInfoExW(Class.hInstance, CloneClassName, &Info), "GetClassInfoExW failed with %lu\n", GetLastError());
    ok(Info.lpfnWndProc == DefWindowProcW, "lpfnWndProc %p\n", Info.lpfnWndProc);
    if (Worker.Window)
    {
        ok((ATOM)GetClassLongPtrW(Worker.Window, GCW_ATOM) == Atom, "Class atom %#lx, expected %#x\n",
           (ULONG)GetClassLongPtrW(Worker.Window, GCW_ATOM), Atom);
        ok(GetClassNameW(Worker.Window, Name, ARRAYSIZE(Name)) && !wcscmp(Name, CloneClassName),
           "Class name %ls\n", Name);
    }
    ok(!UnregisterClassW(CloneClassName, Class.hInstance), "UnregisterClassW succeeded while a window used the class\n");

    SetEvent(Worker.Release);
    ok(WaitForSingleObject(Thread, 10000) == WAIT_OBJECT_0, "The worker did not exit\n");
    CloseHandle(Thread);
    ok(UnregisterClassW(CloneClassName, Class.hInstance), "UnregisterClassW failed with %lu\n", GetLastError());

cleanup:
    SetThreadDesktop(Original);
    if (Worker.Created) CloseHandle(Worker.Created);
    if (Worker.Release) CloseHandle(Worker.Release);
    if (Second) CloseDesktop(Second);
    if (First) CloseDesktop(First);
}
