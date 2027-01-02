/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A row of the navigation list that the window cuts off looks like the same row in full
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <windows.h>
#include <shellapi.h>
#include <commctrl.h>
#include <strsafe.h>

#define ROWS 4
#define STEPS 4
#define LIMIT 300000  /* only a test that fails waits this long */

static WCHAR Name[32];
static HWND Window;

static BOOL CALLBACK FindHeader(HWND Child, LPARAM Found)
{
    WCHAR Class[32];

    *(BOOL *)Found = GetClassNameW(Child, Class, _countof(Class)) && !lstrcmpiW(Class, WC_HEADERW) && IsWindowVisible(Child);
    return !*(BOOL *)Found;
}

/* the window that shows the folder of this test, once its list is there */
static VOID CALLBACK OnEvent(HWINEVENTHOOK Hook, DWORD Event, HWND Changed, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    WCHAR Text[MAX_PATH];
    BOOL Found = FALSE;
    HWND Root;

    if (Window || Object != OBJID_WINDOW || (Event != EVENT_OBJECT_SHOW && Event != EVENT_OBJECT_NAMECHANGE))
        return;
    Root = GetAncestor(Changed, GA_ROOT);
    if (!Root || !GetClassNameW(Root, Text, _countof(Text)) || lstrcmpW(Text, L"CabinetWClass") ||
        !GetWindowTextW(Root, Text, _countof(Text)) || !wcsstr(Text, Name))
        return;
    EnumChildWindows(Root, FindHeader, (LPARAM)&Found);
    if (Found)
        Window = Root;
}

/* The program that was started may hand the folder to the shell and end. When neither is there any more, no window comes. */
static BOOL OpenFolder(PCWSTR Folder)
{
    SHELLEXECUTEINFOW Info = { sizeof(Info), SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI, NULL, L"open", L"explorer.exe",
                               Folder, NULL, SW_SHOWNORMAL };
    HANDLE Hosts[2];
    ULONGLONG End = GetTickCount64() + LIMIT, Now;
    DWORD Count = 0, Shell = 0, Code, Wait;
    HWINEVENTHOOK Hook;
    MSG Message;

    Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_NAMECHANGE, NULL, OnEvent, 0, 0, WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "The folder window could not be watched\n");
    if (!Hook)
        return FALSE;
    if (GetShellWindow())
        GetWindowThreadProcessId(GetShellWindow(), &Shell);
    if (Shell && (Hosts[Count] = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, Shell)) != NULL)
        Count++;
    if (!ShellExecuteExW(&Info))
        ok(FALSE, "Explorer could not be started, error %lu\n", GetLastError());
    else
    {
        ok(Info.hProcess != NULL, "Explorer was started without a process\n");
        if (Info.hProcess)
            Hosts[Count++] = Info.hProcess;
        while (!Window && Count)
        {
            Now = GetTickCount64();
            Wait = Now < End ? MsgWaitForMultipleObjects(Count, Hosts, FALSE, (DWORD)(End - Now), QS_ALLINPUT) : WAIT_TIMEOUT;
            while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
                DispatchMessageW(&Message);
            if (Wait >= WAIT_OBJECT_0 + Count)
            {
                if (Wait == WAIT_OBJECT_0 + Count)
                    continue;
                ok(FALSE, "The wait for the window failed with %lu, error %lu\n", Wait, GetLastError());
                break;
            }
            if (!GetExitCodeProcess(Hosts[Wait], &Code))
            {
                ok(FALSE, "Explorer ended and its exit code cannot be read, error %lu\n", GetLastError());
                break;
            }
            if (Code)
            {
                ok(FALSE, "Explorer ended with %lu\n", Code);
                break;
            }
            CloseHandle(Hosts[Wait]);
            Hosts[Wait] = Hosts[--Count];
        }
        ok(Window != NULL, "Explorer did not show the folder\n");
    }
    while (Count)
        CloseHandle(Hosts[--Count]);
    UnhookWinEvent(Hook);
    return Window != NULL;
}

static HWND FindTree(HWND Root)
{
    HWND Child = NULL, Host = FindWindowExW(Root, NULL, L"ReactOS Namespace Tree Control", NULL);

    while (!Host && (Child = FindWindowExW(Root, Child, NULL, NULL)) != NULL)
        Host = FindWindowExW(Child, NULL, L"ReactOS Namespace Tree Control", NULL);
    return Host ? FindWindowExW(Host, NULL, WC_TREEVIEWW, NULL) : NULL;
}

static BOOL TakePicture(HWND Tree, LONG Left, LONG Width, LONG Height, COLORREF *Pixels)
{
    HDC Dc;
    LONG X, Y;

    RedrawWindow(Tree, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
    SendMessageW(Tree, WM_NULL, 0, 0);
    Dc = GetDC(Tree);
    ok(Dc != NULL, "The list has no device context\n");
    if (!Dc)
        return FALSE;
    for (Y = 0; Y < Height; Y++)
    {
        for (X = 0; X < Width; X++)
            Pixels[Y * Width + X] = GetPixel(Dc, Left + X, Y);
    }
    ReleaseDC(Tree, Dc);
    return TRUE;
}

static BOOL SetHeight(HWND Tree, const RECT *Frame, LONG Height, LONG Expected)
{
    BOOL Set = SetWindowPos(Tree, NULL, 0, 0, Frame->right - Frame->left, Height,
                            SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    RECT Client = { 0 };

    ok(Set, "The list was not made %ld high, error %lu\n", Expected, GetLastError());
    ok(GetClientRect(Tree, &Client) && Client.bottom == Expected, "The list is %ld high, not %ld\n", Client.bottom, Expected);
    return Set && Client.bottom == Expected;
}

static VOID TestRows(HWND Tree)
{
    LONG Dpi = GetDpiForWindow(Tree), Left = MulDiv(53, Dpi, 96), Width = MulDiv(32, Dpi, 96);
    LONG Row = (LONG)SendMessageW(Tree, TVM_GETITEMHEIGHT, 0, 0), Step = Row / STEPS, Height = Row * ROWS, Cut, Index, Wrong;
    LONG Ink = 0;
    COLORREF *Full, *Part;
    RECT Frame, Client;

    if (!GetWindowRect(Tree, &Frame) || !GetClientRect(Tree, &Client))
    {
        ok(FALSE, "The list has no size, error %lu\n", GetLastError());
        return;
    }
    ok(Step > 0 && Width > 0 && Client.bottom >= Height, "The list is %ld high, a row %ld and a name %ld wide\n",
       Client.bottom, Row, Width);
    if (Step <= 0 || Width <= 0 || Client.bottom < Height)
        return;
    Full = HeapAlloc(GetProcessHeap(), 0, Width * Height * sizeof(*Full));
    Part = HeapAlloc(GetProcessHeap(), 0, Width * Height * sizeof(*Part));
    ok(Full != NULL && Part != NULL, "No memory for the pictures\n");
    if (Full && Part && TakePicture(Tree, Left, Width, Height, Full))
    {
        for (Index = 0; Index < Width * Height; Index++)
            Ink += Full[Index] != Full[0];
        ok(Ink > 0, "The list shows no names\n");
        for (Cut = Row + Step; Cut < Height; Cut += Step)
        {
            if (!SetHeight(Tree, &Frame, Cut + (Frame.bottom - Frame.top - Client.bottom), Cut) ||
                !TakePicture(Tree, Left, Width, Cut, Part))
                break;
            for (Index = Wrong = 0; Index < Width * Cut; Index++)
                Wrong += Part[Index] != Full[Index];
            ok(Wrong == 0, "Cut off at %ld with rows of %ld the names differ in %ld pixels\n", Cut, Row, Wrong);
        }
        SetHeight(Tree, &Frame, Frame.bottom - Frame.top, Client.bottom);
    }
    if (Part)
        HeapFree(GetProcessHeap(), 0, Part);
    if (Full)
        HeapFree(GetProcessHeap(), 0, Full);
}

START_TEST(FilesNavCutRow)
{
    WCHAR Folder[MAX_PATH];
    POINT Cursor;
    BOOL Moved;
    DWORD Length;
    HWND Tree;

    Length = GetTempPathW(_countof(Folder), Folder);
    StringCchPrintfW(Name, _countof(Name), L"cutrow%lu", GetCurrentProcessId());
    if (!Length || Length >= _countof(Folder) || FAILED(StringCchCatW(Folder, _countof(Folder), Name)) ||
        !CreateDirectoryW(Folder, NULL))
    {
        ok(FALSE, "The folder of the test could not be made, error %lu\n", GetLastError());
        return;
    }
    Moved = GetCursorPos(&Cursor) && SetCursorPos(0, 0);
    if (OpenFolder(Folder))
    {
        ok(SetWindowPos(Window, HWND_TOPMOST, 40, 40, 900, 560, SWP_NOACTIVATE), "The window was not placed, error %lu\n",
           GetLastError());
        Tree = FindTree(Window);
        ok(Tree != NULL, "The navigation list is missing\n");
        if (Tree)
            TestRows(Tree);
        SendMessageW(Window, WM_CLOSE, 0, 0);
    }
    if (Moved)
        SetCursorPos(Cursor.x, Cursor.y);
    ok(RemoveDirectoryW(Folder), "The folder of the test stays, error %lu\n", GetLastError());
}
