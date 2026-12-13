/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the layouts of the CPU usage history of Task Manager
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winuser.h>
#include <winreg.h>
#include <commctrl.h>

#include "resource.h"

#define PERFORMANCE_TAB 2
#define KERNEL_TIMES_SWITCHES 20
#define COLOR_COUNT (COLOR_3DHILIGHT + 1)
#define BACK_COLOR RGB(0, 0, 0)
#define GRID_COLOR RGB(0, 128, 64)
#define PLOT_COLOR RGB(0, 255, 0)
#define KERNEL_PLOT_COLOR RGB(255, 0, 0)

typedef struct _SHOT
{
    INT Width;
    INT Height;
    INT Gaps;
    INT Edges;
    BOOL LeftIsGap;
    BOOL HighUsage;
    BOOL KernelPlot;
} SHOT;

static const WCHAR g_SettingsKey[] = L"Software\\ReactOS\\TaskManager";
static const WCHAR g_SettingsValue[] = L"Preferences";

static PROCESS_INFORMATION g_Process;
static HWND g_Main;
static HWND g_Graph;
static PBYTE g_Settings;
static DWORD g_SettingsSize;
static volatile LONG g_Spin;

static VOID
SaveSettings(VOID)
{
    HKEY Key;
    DWORD Size = 0;

    if (RegOpenKeyExW(HKEY_CURRENT_USER, g_SettingsKey, 0, KEY_READ, &Key) != ERROR_SUCCESS)
        return;

    if (RegQueryValueExW(Key, g_SettingsValue, NULL, NULL, NULL, &Size) == ERROR_SUCCESS && Size)
    {
        g_Settings = HeapAlloc(GetProcessHeap(), 0, Size);
        if (g_Settings && RegQueryValueExW(Key, g_SettingsValue, NULL, NULL, g_Settings, &Size) == ERROR_SUCCESS)
        {
            g_SettingsSize = Size;
        }
        else if (g_Settings)
        {
            HeapFree(GetProcessHeap(), 0, g_Settings);
            g_Settings = NULL;
        }
    }

    RegCloseKey(Key);
}

static VOID
RestoreSettings(VOID)
{
    HKEY Key;

    if (!g_Settings)
    {
        RegDeleteKeyW(HKEY_CURRENT_USER, g_SettingsKey);
        return;
    }

    if (RegOpenKeyExW(HKEY_CURRENT_USER, g_SettingsKey, 0, KEY_WRITE, &Key) == ERROR_SUCCESS)
    {
        RegSetValueExW(Key, g_SettingsValue, 0, REG_BINARY, g_Settings, g_SettingsSize);
        RegCloseKey(Key);
    }

    HeapFree(GetProcessHeap(), 0, g_Settings);
    g_Settings = NULL;
}

static BOOL CALLBACK
FindMainWindow(HWND Window, LPARAM Param)
{
    DWORD ProcessId = 0;

    UNREFERENCED_PARAMETER(Param);

    if (GetWindowThreadProcessId(Window, &ProcessId) && ProcessId == g_Process.dwProcessId &&
        IsWindowVisible(Window) && GetDlgItem(Window, IDC_TAB))
    {
        g_Main = Window;
        return FALSE;
    }

    return TRUE;
}

static BOOL CALLBACK
FindGraphWindow(HWND Window, LPARAM Param)
{
    UNREFERENCED_PARAMETER(Param);

    if (GetDlgCtrlID(Window) == IDC_CPU_USAGE_HISTORY_GRAPH)
    {
        g_Graph = Window;
        return FALSE;
    }

    return TRUE;
}

static BOOL
StartTaskManager(VOID)
{
    WCHAR Path[MAX_PATH];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PWCHAR Name;
    DWORD Length;
    UINT Try;

    Length = GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    Name = Length && Length < ARRAYSIZE(Path) ? wcsrchr(Path, L'\\') : NULL;
    if (!Name || (Name - Path) + ARRAYSIZE(L"\\taskmgr.exe") > ARRAYSIZE(Path))
        return FALSE;

    wcscpy(Name, L"\\taskmgr.exe");
    if (GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES)
    {
        Length = GetSystemDirectoryW(Path, ARRAYSIZE(Path));
        if (!Length || Length + ARRAYSIZE(L"\\taskmgr.exe") > ARRAYSIZE(Path))
            return FALSE;

        wcscat(Path, L"\\taskmgr.exe");
    }

    if (!CreateProcessW(Path, NULL, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &g_Process))
        return FALSE;

    WaitForInputIdle(g_Process.hProcess, 10000);
    for (Try = 0; Try < 100 && !g_Main; Try++)
    {
        EnumWindows(FindMainWindow, 0);
        if (!g_Main)
            Sleep(50);
    }

    return g_Main != NULL;
}

static VOID
StopTaskManager(VOID)
{
    if (g_Main)
        PostMessageW(g_Main, WM_CLOSE, 0, 0);

    if (!g_Main || WaitForSingleObject(g_Process.hProcess, 5000) != WAIT_OBJECT_0)
    {
        TerminateProcess(g_Process.hProcess, 1);
        WaitForSingleObject(g_Process.hProcess, 5000);
    }

    CloseHandle(g_Process.hThread);
    CloseHandle(g_Process.hProcess);
}

static VOID
Command(UINT Id)
{
    DWORD_PTR Result;

    SendMessageTimeoutW(g_Main, WM_COMMAND, Id, 0, SMTO_ABORTIFHUNG, 5000, &Result);
}

static BOOL
ShowPerformancePage(VOID)
{
    HWND Tab = GetDlgItem(g_Main, IDC_TAB);
    UINT Try;

    for (Try = 0; Try < 4; Try++)
    {
        INT Current = (INT)SendMessageW(Tab, TCM_GETCURSEL, 0, 0);

        if (Current == PERFORMANCE_TAB)
            break;

        SendMessageW(Tab, WM_KEYDOWN, Current < PERFORMANCE_TAB ? VK_RIGHT : VK_LEFT, 0);
    }

    EnumChildWindows(g_Main, FindGraphWindow, 0);
    return g_Graph && IsWindowVisible(g_Graph);
}

static VOID
GetTaskManagerColors(COLORREF *Colors)
{
    BOOL (WINAPI *GetColorTable)(BOOL, int, COLORREF *);
    int i;

    GetColorTable = (PVOID)GetProcAddress(GetModuleHandleW(L"user32.dll"), "UserGetSysColorTable");
    if (GetColorTable && GetColorTable(FALSE, COLOR_COUNT, Colors))
        return;
    for (i = 0; i < COLOR_COUNT; i++)
        Colors[i] = GetSysColor(i);
}

static BOOL
EdgesAreVisible(VOID)
{
    COLORREF Colors[COLOR_COUNT];

    GetTaskManagerColors(Colors);
    return Colors[COLOR_3DSHADOW] != Colors[COLOR_3DFACE] || Colors[COLOR_3DHILIGHT] != Colors[COLOR_3DFACE];
}

static VOID
Capture(SHOT *Shot)
{
    COLORREF Colors[COLOR_COUNT], Face;
    RECT Client;
    HDC Window, Memory;
    HBITMAP Bitmap, Previous;
    INT x, y;

    GetTaskManagerColors(Colors);
    Face = Colors[COLOR_3DFACE];
    ZeroMemory(Shot, sizeof(*Shot));
    RedrawWindow(g_Graph, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
    if (!GetClientRect(g_Graph, &Client) || Client.right < 16 || Client.bottom < 16)
        return;

    Window = GetDC(g_Graph);
    Memory = CreateCompatibleDC(Window);
    Bitmap = CreateCompatibleBitmap(Window, Client.right, Client.bottom);
    if (Window && Memory && Bitmap)
    {
        Previous = SelectObject(Memory, Bitmap);
        BitBlt(Memory, 0, 0, Client.right, Client.bottom, Window, 0, 0, SRCCOPY);

        Shot->Width = Client.right;
        Shot->Height = Client.bottom;
        for (x = 0; x < Client.right; x++)
        {
            COLORREF Color = GetPixel(Memory, x, Client.bottom / 4);

            if (Color == Face)
                Shot->Gaps++;
            else if (Color != BACK_COLOR && Color != GRID_COLOR && Color != PLOT_COLOR && Color != KERNEL_PLOT_COLOR)
                Shot->Edges++;
        }

        Shot->LeftIsGap = GetPixel(Memory, 3, Client.bottom / 4) == Face;
        for (x = Client.right - 10; x < Client.right - 3; x++)
        {
            for (y = 0; y < Client.bottom / 2; y++)
            {
                if (GetPixel(Memory, x, y) == PLOT_COLOR)
                    Shot->HighUsage = TRUE;
            }
        }

        for (x = 0; x < Client.right && !Shot->KernelPlot; x++)
        {
            for (y = Client.bottom / 2; y < Client.bottom; y++)
            {
                if (GetPixel(Memory, x, y) == KERNEL_PLOT_COLOR)
                {
                    Shot->KernelPlot = TRUE;
                    break;
                }
            }
        }

        SelectObject(Memory, Previous);
    }

    if (Bitmap)
        DeleteObject(Bitmap);
    if (Memory)
        DeleteDC(Memory);
    if (Window)
        ReleaseDC(g_Graph, Window);
}

static BOOL
WaitForGaps(BOOL Expected, SHOT *Shot)
{
    UINT Try;

    for (Try = 0; Try < 100; Try++)
    {
        Capture(Shot);
        if (Shot->Width && (Shot->Gaps != 0) == Expected)
            return TRUE;

        Sleep(30);
    }

    return FALSE;
}

static DWORD WINAPI
SpinThread(LPVOID Param)
{
    UNREFERENCED_PARAMETER(Param);

    while (g_Spin)
    {
    }

    return 0;
}

static VOID
RecordBusyProcessors(DWORD Processors)
{
    HANDLE Threads[MAXIMUM_WAIT_OBJECTS];
    DWORD Count = 0;
    UINT i;

    g_Spin = 1;
    for (i = 0; i < min(Processors, MAXIMUM_WAIT_OBJECTS); i++)
    {
        Threads[Count] = CreateThread(NULL, 0, SpinThread, NULL, 0, NULL);
        if (Threads[Count])
            Count++;
    }

    for (i = 0; i < 5; i++)
    {
        Command(ID_VIEW_REFRESH);
        Sleep(200);
    }

    g_Spin = 0;
    if (Count)
        WaitForMultipleObjects(Count, Threads, TRUE, 5000);

    for (i = 0; i < Count; i++)
        CloseHandle(Threads[i]);
}

static BOOL
KernelTimesShown(VOID)
{
    return (GetMenuState(GetMenu(g_Main), ID_VIEW_SHOWKERNELTIMES, MF_BYCOMMAND) & MF_CHECKED) != 0;
}

static VOID
ResizeMainWindow(INT Wider, INT Taller)
{
    RECT Window;

    GetWindowRect(g_Main, &Window);
    SetWindowPos(g_Main, NULL, 0, 0, Window.right - Window.left + Wider, Window.bottom - Window.top + Taller,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

START_TEST(cpuhistory)
{
    SYSTEM_INFO System;
    SHOT Shot;
    INT PerCpuGaps, PerCpuEdges, Width, Height;
    UINT i, Damaged = 0;

    GetSystemInfo(&System);
    if (System.dwNumberOfProcessors < 2)
    {
        skip("Task Manager has one layout of the CPU usage history on a single processor\n");
        return;
    }

    SaveSettings();
    if (!StartTaskManager())
    {
        skip("no Task Manager with a Performance tab\n");
        if (g_Process.hProcess)
            StopTaskManager();
        RestoreSettings();
        return;
    }

    Command(ID_VIEW_UPDATESPEED_PAUSED);
    ok(ShowPerformancePage(), "the CPU usage history is not shown\n");
    if (!g_Graph)
    {
        StopTaskManager();
        RestoreSettings();
        return;
    }

    Command(ID_VIEW_CPUHISTORY_ONEGRAPHPERCPU);
    Command(ID_VIEW_REFRESH);
    ok(WaitForGaps(TRUE, &Shot), "one graph per CPU: the graphs are not separated\n");
    PerCpuGaps = Shot.Gaps;
    PerCpuEdges = Shot.Edges;
    ok(!Shot.LeftIsGap, "one graph per CPU: the first graph does not start at the left edge\n");
    ok((PerCpuEdges != 0) == EdgesAreVisible(), "one graph per CPU: the graphs have %d pixels of edges\n", PerCpuEdges);

    if (!KernelTimesShown())
        Command(ID_VIEW_SHOWKERNELTIMES);
    ok(KernelTimesShown(), "the kernel times are not shown\n");

    RecordBusyProcessors(System.dwNumberOfProcessors);
    Capture(&Shot);
    ok(Shot.KernelPlot, "one graph per CPU: the kernel times of busy processors are not drawn\n");

    Command(ID_VIEW_CPUHISTORY_ONEGRAPHALL);
    ok(WaitForGaps(FALSE, &Shot), "one graph, all CPUs: %d pixels of the separations are left\n", Shot.Gaps);
    ok(Shot.Edges == 0, "one graph, all CPUs: %d pixels of the edges are left\n", Shot.Edges);
    ok(Shot.HighUsage, "one graph, all CPUs: the usage recorded with one graph per CPU is not drawn\n");
    Height = Shot.Height;

    ResizeMainWindow(0, 60);
    Capture(&Shot);
    ok(Shot.Height > Height, "the graph is %d pixels high, it was %d\n", Shot.Height, Height);
    ok(Shot.Gaps == 0, "one graph, all CPUs, taller: %d pixels of separations\n", Shot.Gaps);
    ok(Shot.Edges == 0, "one graph, all CPUs, taller: %d pixels of edges\n", Shot.Edges);

    Command(ID_VIEW_CPUHISTORY_ONEGRAPHPERCPU);
    ok(WaitForGaps(TRUE, &Shot), "back to one graph per CPU: the graphs are not separated\n");
    ok(Shot.Gaps == PerCpuGaps, "back to one graph per CPU: %d pixels of separations, expected %d\n", Shot.Gaps, PerCpuGaps);
    ok(Shot.Edges == PerCpuEdges, "back to one graph per CPU: %d pixels of edges, expected %d\n", Shot.Edges, PerCpuEdges);
    Width = Shot.Width;

    for (i = 0; i < KERNEL_TIMES_SWITCHES; i++)
    {
        Command(ID_VIEW_SHOWKERNELTIMES);
        Capture(&Shot);
        if (Shot.Gaps != PerCpuGaps || Shot.Edges != PerCpuEdges)
            Damaged++;
    }
    ok(Damaged == 0, "kernel times shown and hidden: the graphs were damaged %u times out of %u\n", Damaged, KERNEL_TIMES_SWITCHES);

    ResizeMainWindow(80, 0);
    Capture(&Shot);
    ok(Shot.Width > Width, "the graph is %d pixels wide, it was %d\n", Shot.Width, Width);
    ok(Shot.Gaps == PerCpuGaps, "one graph per CPU, wider: %d pixels of separations, expected %d\n", Shot.Gaps, PerCpuGaps);
    ok(Shot.Edges == PerCpuEdges, "one graph per CPU, wider: %d pixels of edges, expected %d\n", Shot.Edges, PerCpuEdges);
    ok(!Shot.LeftIsGap, "one graph per CPU, wider: the first graph does not start at the left edge\n");

    StopTaskManager();
    RestoreSettings();
}
