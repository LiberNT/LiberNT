/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     MessageBox task-modal window tracking across allocation failures
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windef.h>
#include <winbase.h>
#include <winuser.h>
#include <hostcheck.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

static BOOL FailHeapAlloc;
static BOOL FailHeapReAlloc;
static UINT HeapReAllocCalls;
static UINT EnumThreadWindowsCalls;
static UINT EnableWindowCalls;
static UINT WindowsToEnum;

LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Bytes)
{
    if (FailHeapAlloc)
        return NULL;
    return malloc(Bytes);
}

LPVOID WINAPI HeapReAlloc(HANDLE Heap, DWORD Flags, LPVOID Memblock, SIZE_T Bytes)
{
    HeapReAllocCalls++;
    if (FailHeapReAlloc)
        return NULL;
    return realloc(Memblock, Bytes);
}

BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Memblock)
{
    free(Memblock);
    return TRUE;
}

HANDLE WINAPI GetProcessHeap(VOID)
{
    return (HANDLE)1;
}

BOOL WINAPI NtUserEnableWindow(HWND Window, BOOL Enable)
{
    EnableWindowCalls++;
    return FALSE;
}

DWORD WINAPI GetCurrentThreadId(VOID)
{
    return 1;
}

BOOL WINAPI EnumThreadWindows(DWORD ThreadId, WNDENUMPROC Func, LPARAM Param)
{
    UINT Index;

    EnumThreadWindowsCalls++;
    for (Index = 0; Index < WindowsToEnum; Index++)
    {
        if (!Func((HWND)(SIZE_T)(Index + 1), Param))
            break;
    }
    return TRUE;
}

#include "msgbox_types.h"
#include "msgbox_enumproc.h"

static VOID DisableTaskModalWindows(const MSGBOXPARAMSW *msgbox, struct ThreadWindows *Result)
{
    struct ThreadWindows threadWindows = {0};
#include "msgbox_taskmodal_block.h"
    *Result = threadWindows;
}

static int ExerciseInitialAllocFailure(void)
{
    MSGBOXPARAMSW Msgbox = {0};
    struct ThreadWindows Windows;

    Msgbox.dwStyle = MB_TASKMODAL;
    Msgbox.hwndOwner = NULL;
    FailHeapAlloc = TRUE;
    FailHeapReAlloc = FALSE;
    WindowsToEnum = 1;
    memset(&Windows, 0, sizeof(Windows));
    DisableTaskModalWindows(&Msgbox, &Windows);

    if (EnumThreadWindowsCalls != 0 || EnableWindowCalls != 0 || Windows.numHandles != 0)
        return 2;
    return 0;
}

static int ExerciseReAllocFailure(void)
{
    MSGBOXPARAMSW Msgbox = {0};
    struct ThreadWindows Windows;

    Msgbox.dwStyle = MB_TASKMODAL;
    Msgbox.hwndOwner = NULL;
    FailHeapAlloc = FALSE;
    FailHeapReAlloc = TRUE;
    WindowsToEnum = 11;
    memset(&Windows, 0, sizeof(Windows));
    DisableTaskModalWindows(&Msgbox, &Windows);

    if (HeapReAllocCalls != 1 || EnableWindowCalls != 10 || Windows.numHandles != 10 ||
        Windows.numAllocs != 10 || Windows.handles == NULL)
        return 2;
    free(Windows.handles);
    return 0;
}

static int RunChild(int (*Func)(void))
{
    pid_t Pid = fork();
    int Status;

    if (Pid == 0)
        _exit(Func());
    if (Pid < 0 || waitpid(Pid, &Status, 0) != Pid)
        return -1;
    if (WIFEXITED(Status) && WEXITSTATUS(Status) == 0)
        return 0;
    return 1;
}

int main(void)
{
    HOST_CHECK(RunChild(ExerciseInitialAllocFailure) == 0);
    HOST_CHECK(RunChild(ExerciseReAllocFailure) == 0);

    return HOST_CHECK_DONE();
}
