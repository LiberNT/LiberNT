/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     MessageBox task-modal window tracking across allocation failures
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/user32/msgbox.c"
#include <hostwine.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

static BOOL FailHeapAlloc;
static BOOL FailHeapReAlloc;
static UINT HeapReAllocCalls;
static UINT EnumThreadWindowsCalls;
static UINT DisabledWindows;
static UINT EnabledWindows;
static UINT Boxes;
static UINT WindowsToEnum;

LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Bytes)
{
    /* The list of the windows to disable is the only block that is not cleared */
    if (FailHeapAlloc && Flags == 0 && Bytes == 10 * sizeof(HWND))
        return NULL;
    return calloc(1, Bytes);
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
    if (Enable)
        EnabledWindows++;
    else
        DisabledWindows++;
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

/* What the layout of the box asks for */
HMODULE user32_module = (HMODULE)4;
HRSRC WINAPI FindResourceExW(HMODULE Module, LPCWSTR Type, LPCWSTR Name, WORD Language) { return NULL; }
BOOL WINAPI SystemParametersInfoW(UINT Action, UINT Param, PVOID Data, UINT WinIni) { return Action == SPI_GETNONCLIENTMETRICS; }
HWND WINAPI GetActiveWindow(VOID) { return NULL; }
HMONITOR WINAPI MonitorFromWindow(HWND Window, DWORD Flags) { return (HMONITOR)1; }
BOOL WINAPI GetMonitorInfoW(HMONITOR Monitor, LPMONITORINFO Info)
{
    SetRect(&Info->rcWork, 0, 0, 1024, 768);
    return TRUE;
}
HFONT create_message_font(const LOGFONTW *Font) { return (HFONT)1; }
HFONT WINAPI CreateFontIndirectW(const LOGFONTW *Font) { return (HFONT)2; }
HGDIOBJ WINAPI SelectObject(HDC Dc, HGDIOBJ Object) { return (HGDIOBJ)3; }
BOOL WINAPI DeleteObject(HGDIOBJ Object) { return TRUE; }
HDC WINAPI NtUserGetDC(HWND Window) { return (HDC)1; }
INT WINAPI NtUserReleaseDC(HWND Window, HDC Dc) { return 1; }
LONG WINAPI GdiGetCharDimensions(HDC Dc, LPTEXTMETRICW Metrics, LONG *Height)
{
    *Height = 16;
    return 8;
}
BOOL WINAPI GetTextExtentPoint32W(HDC Dc, LPCWSTR Text, INT Count, LPSIZE Size)
{
    Size->cx = 8 * Count;
    Size->cy = 16;
    return TRUE;
}
INT WINAPI DrawTextW(HDC Dc, LPCWSTR Text, INT Count, LPRECT Rect, UINT Flags)
{
    Rect->right = Rect->left + 8;
    Rect->bottom = Rect->top + 16;
    return 16;
}
INT WINAPI GetSystemMetrics(INT Index) { return 16; }
INT WINAPI MulDiv(INT Number, INT Numerator, INT Denominator) { return Number * Numerator / Denominator; }
INT WINAPI lstrlenW(LPCWSTR Text)
{
    INT Length = 0;

    while (Text[Length] != 0)
        Length++;
    return Length;
}
BOOL WINAPI SetRect(LPRECT Rect, INT Left, INT Top, INT Right, INT Bottom)
{
    *Rect = (RECT){ Left, Top, Right, Bottom };
    return TRUE;
}
BOOL WINAPI SetRectEmpty(LPRECT Rect) { return SetRect(Rect, 0, 0, 0, 0); }
BOOL WINAPI NtUserModifyUserStartupInfoFlags(DWORD Mask, DWORD Flags) { return TRUE; }

INT_PTR WINAPI DialogBoxIndirectParamW(HINSTANCE Instance, LPCDLGTEMPLATEW Template, HWND Owner, DLGPROC Procedure, LPARAM Param)
{
    HOST_CHECK(EnabledWindows == 0);
    Boxes++;
    return IDOK;
}

static BOOL ShowBox(VOID)
{
    MSGBOXPARAMSW Box = { .cbSize = sizeof(Box), .lpszText = L"Text", .lpszCaption = L"Caption", .dwStyle = MB_TASKMODAL };

    return MessageBoxIndirectW(&Box) == IDOK && Boxes == 1;
}

static int ExerciseInitialAllocFailure(void)
{
    FailHeapAlloc = TRUE;
    WindowsToEnum = 1;
    return ShowBox() && EnumThreadWindowsCalls == 0 && DisabledWindows == 0 && EnabledWindows == 0 ? 0 : 2;
}

/* The windows found so far are disabled while the box is up, and enabled again */
static int ExerciseReAllocFailure(void)
{
    FailHeapReAlloc = TRUE;
    WindowsToEnum = 11;
    return ShowBox() && HeapReAllocCalls == 1 && DisabledWindows == 10 && EnabledWindows == 10 ? 0 : 2;
}

static int ExerciseManyWindows(void)
{
    WindowsToEnum = 25;
    return ShowBox() && HeapReAllocCalls == 2 && DisabledWindows == 25 && EnabledWindows == 25 ? 0 : 2;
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
    HOST_CHECK(RunChild(ExerciseManyWindows) == 0);

    return HOST_CHECK_DONE();
}
