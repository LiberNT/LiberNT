/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Open a layered picture in mspaint.exe and copy it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "icons.h"
#include "layerfile.h"
#include "resource.h"
#include <apitest.h>
#include <windows.h>
#include <commctrl.h>
#include <strsafe.h>

using namespace Paint;

static BOOL CALLBACK
FindMain(HWND Window, LPARAM Param)
{
    if (IsWindowVisible(Window) && !GetWindow(Window, GW_OWNER))
    {
        *(HWND *)Param = Window;
        return FALSE;
    }
    return TRUE;
}

static Pixel
ClipboardPixel(int *Width, int *Height)
{
    HANDLE Data;
    Pixel Result = 0;

    *Width = *Height = 0;
    if (!OpenClipboard(NULL))
        return 0;
    if ((Data = GetClipboardData(CF_DIBV5)))
    {
        const BITMAPV5HEADER *Header = (const BITMAPV5HEADER *)GlobalLock(Data);
        *Width = Header->bV5Width;
        *Height = Header->bV5Height;
        if (Header->bV5BitCount == 32)
            Result = *(const Pixel *)((const BYTE *)Header + Header->bV5Size);
        GlobalUnlock(Data);
    }
    CloseClipboard();
    return Result;
}

static COLORREF
WindowPixel(HWND Window, int X, int Y)
{
    int Dpi = GetDpiForWindow(Window);
    HDC Dc = GetDC(Window);
    COLORREF Color = GetPixel(Dc, MulDiv(X, Dpi, 96), MulDiv(Y, Dpi, 96));

    ReleaseDC(Window, Dc);
    return Color;
}

static void
CheckBar(HWND Main, HMENU Bar)
{
    HDC Dc = GetWindowDC(Main);
    RECT Window, Item;

    GetWindowRect(Main, &Window);
    for (int i = 0; i < GetMenuItemCount(Bar); i++)
    {
        int Low = 255, High = 0;
        ok(GetMenuItemRect(Main, Bar, i, &Item), "No menu item %d\n", i);
        ok(Item.right - Item.left >= 20 && Item.right - Item.left <= 120, "Menu item %d is %ld wide\n", i,
           Item.right - Item.left);
        for (int y = Item.top + 2; y < Item.bottom - 2; y++)
        {
            for (int x = Item.left; x < Item.right; x++)
            {
                COLORREF Color = GetPixel(Dc, x - Window.left, y - Window.top);
                int Level = (GetRValue(Color) * 54 + GetGValue(Color) * 183 + GetBValue(Color) * 19) >> 8;
                Low = Min(Low, Level);
                High = Max(High, Level);
            }
        }
        ok(High - Low >= 120, "Menu item %d cannot be read, from %d to %d\n", i, Low, High);
    }
    ReleaseDC(Main, Dc);
}

static void
TestFrame(HWND Main)
{
    HMENU Bar = GetMenu(Main), Edit = GetSubMenu(Bar, 1);
    COLORREF Highlight = GetSysColor(COLOR_HIGHLIGHT);
    RECT Frame = { 0, 0, 1000, 700 }, Window, Item;
    POINT Client = { 0, 0 };
    MONITORINFO Screen = { sizeof(Screen) };
    RECT Inside;
    WCHAR Name[32] = L"";

    GetWindowRect(Main, &Window);
    GetClientRect(Main, &Inside);
    ClientToScreen(Main, &Client);
    AdjustWindowRectExForDpi(&Frame, GetWindowLongW(Main, GWL_STYLE), TRUE, GetWindowLongW(Main, GWL_EXSTYLE),
                             GetDpiForWindow(Main));
    ok_long(Client.x - Window.left, -Frame.left);
    ok_long(Client.y - Window.top, -Frame.top);
    ok_long(Window.right - Client.x - Inside.right, Frame.right - 1000);
    ok_long(Window.bottom - Client.y - Inside.bottom, Frame.bottom - 700);
    ok(GetMonitorInfoW(MonitorFromWindow(Main, MONITOR_DEFAULTTONEAREST), &Screen), "No monitor\n");
    ok(Window.left >= Screen.rcWork.left && Window.top >= Screen.rcWork.top && Window.right <= Screen.rcWork.right &&
       Window.bottom <= Screen.rcWork.bottom, "The window %ld, %ld, %ld, %ld leaves the desktop %ld, %ld\n", Window.left,
       Window.top, Window.right, Window.bottom, Screen.rcWork.right, Screen.rcWork.bottom);

    ok_int(GetMenuItemCount(Bar), 6);
    GetMenuStringW(Bar, 1, Name, _countof(Name), MF_BYPOSITION);
    ok_wstr(Name, L"&Edit");
    ok(GetMenuItemRect(Main, Bar, 1, &Item), "No menu bar\n");
    ok_long((LONG)SendMessageW(Main, WM_NCHITTEST, 0, MAKELPARAM(Item.left + 4, Item.top + 4)), HTMENU);
    ok_long((LONG)SendMessageW(Main, WM_NCHITTEST, 0, MAKELPARAM((Window.left + Window.right) / 2, Item.top - 8)),
            HTCAPTION);

    CheckBar(Main, Bar);

    SendMessageW(Main, WM_INITMENUPOPUP, (WPARAM)Edit, MAKELPARAM(1, FALSE));
    ok_hex(GetMenuState(Edit, CMD_UNDO, MF_BYCOMMAND) & MF_GRAYED, MF_GRAYED);
    ok_hex(GetMenuState(Edit, CMD_COPY_MERGED, MF_BYCOMMAND) & MF_GRAYED, 0);

    ok_hex(WindowPixel(Main, 4, 460), RGB(28, 32, 40));
    ok_hex(WindowPixel(Main, 88, 90), RGB(19, 22, 28));
    ok_hex(WindowPixel(Main, 8, Inside.bottom >= MulDiv(622, GetDpiForWindow(Main), 96) ? 199 : 139),
           RGB((28 * 62 + GetRValue(Highlight) * 38) / 100, (32 * 62 + GetGValue(Highlight) * 38) / 100,
               (40 * 62 + GetBValue(Highlight) * 38) / 100));
}

static BOOL CALLBACK
FindDialog(HWND Window, LPARAM Param)
{
    WCHAR Name[16];

    if (GetClassNameW(Window, Name, _countof(Name)) && !lstrcmpW(Name, L"#32770"))
    {
        *(HWND *)Param = Window;
        return FALSE;
    }
    return TRUE;
}

static VOID CALLBACK
CommandDone(HWND Window, UINT Message, ULONG_PTR Data, LRESULT Result)
{
    *(bool *)Data = true;
    PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
}

static HWND
OpenDialog(HWND Main, DWORD Thread, int Command, bool *Finished)
{
    HWND Dialog = NULL;
    DWORD_PTR Result;

    *Finished = false;
    ok(SendMessageCallbackW(Main, WM_COMMAND, Command, 0, CommandDone, (ULONG_PTR)Finished),
       "Cannot send, error %lu\n", GetLastError());
    SendMessageTimeoutW(Main, WM_NULL, 0, 0, SMTO_NORMAL, 10000, &Result);
    EnumThreadWindows(Thread, FindDialog, (LPARAM)&Dialog);
    ok(Dialog != NULL, "Command %d shows no dialog\n", Command);
    return Dialog;
}

static bool
EndDialogWith(HWND Dialog, int Button, const bool *Finished)
{
    UINT_PTR Guard = SetTimer(NULL, 0, 10000, NULL);
    DWORD_PTR Result;
    MSG Message;

    SendMessageTimeoutW(Dialog, WM_COMMAND, Button, 0, SMTO_NORMAL, 10000, &Result);
    while (!*Finished && GetMessageW(&Message, NULL, 0, 0) > 0 && Message.message != WM_TIMER)
        DispatchMessageW(&Message);
    KillTimer(NULL, Guard);
    return *Finished;
}

static void
CheckPlaces(HWND Dialog, int Command)
{
    RECT Boxes[40], Client, Common;
    int Count = 0;

    GetClientRect(Dialog, &Client);
    MapWindowPoints(Dialog, NULL, (POINT *)&Client, 2);
    for (HWND Item = GetWindow(Dialog, GW_CHILD); Item && Count < (int)_countof(Boxes);
         Item = GetWindow(Item, GW_HWNDNEXT))
    {
        RECT *Box = &Boxes[Count++];
        int Id = GetDlgCtrlID(Item);
        GetWindowRect(Item, Box);
        ok(Box->left >= Client.left && Box->top >= Client.top && Box->right <= Client.right &&
           Box->bottom <= Client.bottom && Box->right > Box->left && Box->bottom > Box->top,
           "Command %d: control %d is outside\n", Command, Id);
        for (int i = 0; i < Count - 1; i++)
            ok(!IntersectRect(&Common, Box, &Boxes[i]), "Command %d: control %d covers another one\n", Command, Id);
    }
    ok(Count >= 5, "Command %d: only %d controls\n", Command, Count);
}

static void
CheckThumbs(HWND Dialog, int Command, const Slider *Sliders, int Count)
{
    DWORD Id = 0;
    HANDLE Process;
    RECT *Remote;

    GetWindowThreadProcessId(Dialog, &Id);
    Process = OpenProcess(PROCESS_VM_OPERATION | PROCESS_VM_READ, FALSE, Id);
    Remote = (RECT *)VirtualAllocEx(Process, NULL, sizeof(RECT), MEM_COMMIT, PAGE_READWRITE);
    ok(Remote != NULL, "No memory in Paint, error %lu\n", GetLastError());
    for (int i = 0; Remote && i < Count; i++)
    {
        HWND Track = GetDlgItem(Dialog, IDC_TRACK_FIRST + i);
        RECT Thumb = { 0 }, Channel = { 0 };
        int At, Half, Center, Place;
        DWORD_PTR Result;

        if (Sliders[i].Switch)
            continue;
        SendMessageTimeoutW(Track, WM_PAINT, 0, 0, SMTO_NORMAL, 10000, &Result);
        SendMessageTimeoutW(Track, TBM_GETTHUMBRECT, 0, (LPARAM)Remote, SMTO_NORMAL, 10000, &Result);
        ReadProcessMemory(Process, Remote, &Thumb, sizeof(Thumb), NULL);
        SendMessageTimeoutW(Track, TBM_GETCHANNELRECT, 0, (LPARAM)Remote, SMTO_NORMAL, 10000, &Result);
        ReadProcessMemory(Process, Remote, &Channel, sizeof(Channel), NULL);
        At = (int)SendMessageW(Track, TBM_GETPOS, 0, 0);
        Half = (int)(Thumb.right - Thumb.left) / 2;
        Center = (int)Thumb.left + Half;
        Place = (int)Channel.left + Half + MulDiv(Channel.right - Channel.left - 2 * Half, At - Sliders[i].Low,
                                             Sliders[i].High - Sliders[i].Low);
        ok(Half > 0 && abs(Center - Place) <= Half, "Command %d: slider %d at %d is drawn at %d, not %d\n",
           Command, i, At, Center, Place);
    }
    if (Remote)
        VirtualFreeEx(Process, Remote, 0, MEM_RELEASE);
    CloseHandle(Process);
}

static void
ShowSet(HWND Dialog, int Set)
{
    HWND Sets = GetDlgItem(Dialog, IDC_SET);
    DWORD_PTR Result;

    SendMessageTimeoutW(Sets, CB_SETCURSEL, Set, 0, SMTO_NORMAL, 10000, &Result);
    SendMessageTimeoutW(Dialog, WM_COMMAND, MAKEWPARAM(IDC_SET, CBN_SELCHANGE), (LPARAM)Sets, SMTO_NORMAL, 10000, &Result);
}

static void
CheckLetters(HMENU Menu, const wchar_t *Title)
{
    wchar_t Used[64], Text[128];
    int Count = 0, Items = GetMenuItemCount(Menu);

    ok(Items > 0, "Menu %ls is empty\n", Title);
    for (int i = 0; i < Items; i++)
    {
        const wchar_t *Mark;
        wchar_t Letter;
        if (!GetMenuStringW(Menu, i, Text, ARRAYSIZE(Text), MF_BYPOSITION))
            continue;
        Mark = wcschr(Text, L'&');
        Letter = Mark ? (wchar_t)(ULONG_PTR)CharUpperW((LPWSTR)(ULONG_PTR)Mark[1]) : 0;
        for (int k = 0; Letter && k < Count; k++)
            ok(Used[k] != Letter, "Menu %ls uses %c twice, again in %ls\n", Title, (char)Letter, Text);
        if (Letter && Count < (int)ARRAYSIZE(Used))
            Used[Count++] = Letter;
        if (GetSubMenu(Menu, i))
            CheckLetters(GetSubMenu(Menu, i), Text);
    }
}

static void
TestStyleDialog(HWND Main, DWORD Thread)
{
    const int Overlay = StyleSlot(Effect::ColorOverlay);
    DWORD_PTR Result;
    bool Finished;
    HWND Dialog;
    int Width, Height;
    Pixel Before, After;

    SendMessageTimeoutW(Main, WM_COMMAND, CMD_COPY_MERGED, 0, SMTO_NORMAL, 10000, &Result);
    Before = ClipboardPixel(&Width, &Height);
    if (!(Dialog = OpenDialog(Main, Thread, CMD_STYLE_EDIT, &Finished)))
        return;
    CheckPlaces(Dialog, CMD_STYLE_EDIT);
    ok_int((int)SendDlgItemMessageW(Dialog, IDC_STYLES, LVM_GETITEMCOUNT, 0, 0), StyleCount + 1);
    ok_int((int)SendDlgItemMessageW(Dialog, IDC_STYLES, LVM_GETNEXTITEM, (WPARAM)-1, LVNI_SELECTED), 0);
    ok_int((int)SendDlgItemMessageW(Dialog, IDC_MODE, CB_GETCOUNT, 0, 0), (int)Blend::Through);
    ok_int((int)SendDlgItemMessageW(Dialog, IDC_MODE, CB_GETCURSEL, 0, 0), (int)Blend::Multiply);
    ok_int((int)GetDlgItemInt(Dialog, IDC_VALUE_FIRST, NULL, FALSE), 100);
    ok_int((int)GetDlgItemInt(Dialog, IDC_VALUE_FIRST + 1, NULL, FALSE), 100);
    SendMessageTimeoutW(GetDlgItem(Dialog, IDC_VALUE_FIRST), WM_SETTEXT, 0, (LPARAM)L"0", SMTO_NORMAL, 10000, &Result);
    ok(EndDialogWith(Dialog, IDOK, &Finished), "The style dialog does not end\n");
    SendMessageTimeoutW(Main, WM_COMMAND, CMD_COPY_MERGED, 0, SMTO_NORMAL, 10000, &Result);
    After = ClipboardPixel(&Width, &Height);
    ok_hex(After, 0xFF80C0FF);
    SendMessageTimeoutW(Main, WM_COMMAND, CMD_UNDO, 0, SMTO_NORMAL, 10000, &Result);

    if (!(Dialog = OpenDialog(Main, Thread, CMD_EFFECT_FIRST + (int)Effect::ColorOverlay, &Finished)))
        return;
    for (int i = 0; i < StyleCount; i++)
        ok_int((int)SendDlgItemMessageW(Dialog, IDC_STYLES, LVM_GETITEMSTATE, i + 1, LVIS_STATEIMAGEMASK) >> 12,
               i == Overlay ? 2 : 1);
    ok_int((int)SendDlgItemMessageW(Dialog, IDC_STYLES, LVM_GETNEXTITEM, (WPARAM)-1, LVNI_SELECTED), Overlay + 1);
    ok(GetDlgItem(Dialog, IDC_MODE) == NULL, "The blend mode shows beside an effect\n");
    ok(EndDialogWith(Dialog, IDOK, &Finished), "The style dialog does not end\n");
    SendMessageTimeoutW(Main, WM_COMMAND, CMD_COPY_MERGED, 0, SMTO_NORMAL, 10000, &Result);
    ok_hex(ClipboardPixel(&Width, &Height), 0xFF000000);
    SendMessageTimeoutW(Main, WM_COMMAND, CMD_UNDO, 0, SMTO_NORMAL, 10000, &Result);
    SendMessageTimeoutW(Main, WM_COMMAND, CMD_COPY_MERGED, 0, SMTO_NORMAL, 10000, &Result);
    ok_hex(ClipboardPixel(&Width, &Height), Before);
}

static void
TestDialogs(HWND Main, DWORD Thread)
{
    const Slider *Sliders;
    DWORD_PTR Result;
    bool Finished;
    HWND Dialog;
    int Width, Height;

    CheckLetters(GetMenu(Main), L"bar");
    SendMessageTimeoutW(Main, WM_COMMAND, CMD_SELECT_ALL, 0, SMTO_NORMAL, 10000, &Result);
    for (int Kind = 1; Kind < (int)Effect::Count; Kind++)
    {
        int Command = CMD_EFFECT_FIRST + Kind, Count = SlidersOf((Effect)Kind, &Sliders);
        if (!Count)
            continue;
        if (!(Dialog = OpenDialog(Main, Thread, Command, &Finished)))
            return;
        CheckPlaces(Dialog, Command);
        CheckThumbs(Dialog, Command, Sliders, Count);
        if (!EndDialogWith(Dialog, IDCANCEL, &Finished))
        {
            ok(0, "The dialog of command %d does not end\n", Command);
            return;
        }
    }
    TestStyleDialog(Main, Thread);

    SendMessageTimeoutW(Main, WM_COMMAND, CMD_UNDO, 0, SMTO_NORMAL, 10000, &Result);
    if (!(Dialog = OpenDialog(Main, Thread, CMD_ADJUST_FIRST + (int)Effect::Threshold, &Finished)))
        return;
    Result = 1;
    ok(SendMessageTimeoutW(Main, WM_QUERYENDSESSION, 0, 0, SMTO_NORMAL, 10000, &Result) && !Result,
       "Paint agrees to end with a dialog open\n");
    SendMessageTimeoutW(Main, WM_CLOSE, 0, 0, SMTO_NORMAL, 10000, &Result);
    ok(IsWindow(Main) && IsWindow(Dialog), "Paint closes under its dialog\n");
    if (!IsWindow(Dialog))
        return;
    SendMessageTimeoutW(GetDlgItem(Dialog, IDC_VALUE_FIRST), WM_SETTEXT, 0, (LPARAM)L"1", SMTO_NORMAL, 10000, &Result);
    ok(EndDialogWith(Dialog, IDOK, &Finished), "The dialog does not end\n");
    SendMessageTimeoutW(Main, WM_COMMAND, CMD_COPY_MERGED, 0, SMTO_NORMAL, 10000, &Result);
    ok_hex(ClipboardPixel(&Width, &Height), 0xFFFFFFFF);
    SendMessageTimeoutW(Main, WM_COMMAND, CMD_UNDO, 0, SMTO_NORMAL, 10000, &Result);

    SendMessageTimeoutW(Main, WM_COMMAND, CMD_COPY_MERGED, 0, SMTO_NORMAL, 10000, &Result);
    Pixel Before = ClipboardPixel(&Width, &Height);
    ok(RedOf(Before) != 0, "The picture has no red\n");
    if (!(Dialog = OpenDialog(Main, Thread, CMD_ADJUST_FIRST + (int)Effect::Levels, &Finished)))
        return;
    ok_int((int)SendDlgItemMessageW(Dialog, IDC_SET, CB_GETCOUNT, 0, 0), 4);
    ShowSet(Dialog, 1);
    SendMessageTimeoutW(GetDlgItem(Dialog, IDC_VALUE_FIRST + 4), WM_SETTEXT, 0, (LPARAM)L"0", SMTO_NORMAL, 10000, &Result);
    ShowSet(Dialog, 0);
    ok_int((int)GetDlgItemInt(Dialog, IDC_VALUE_FIRST + 4, NULL, FALSE), 255);
    ShowSet(Dialog, 1);
    ok_int((int)GetDlgItemInt(Dialog, IDC_VALUE_FIRST + 4, NULL, FALSE), 0);
    ok(EndDialogWith(Dialog, IDOK, &Finished), "The dialog does not end\n");
    SendMessageTimeoutW(Main, WM_COMMAND, CMD_COPY_MERGED, 0, SMTO_NORMAL, 10000, &Result);
    ok_hex(ClipboardPixel(&Width, &Height), Before & 0xFF00FFFF);
    SendMessageTimeoutW(Main, WM_COMMAND, CMD_UNDO, 0, SMTO_NORMAL, 10000, &Result);
}

static void
TestSystemColors(const WCHAR *Program, const WCHAR *Folder)
{
    WCHAR Copy[MAX_PATH], Command[MAX_PATH + 8];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    DWORD_PTR Result;
    HWND Main = NULL;

    StringCchPrintfW(Copy, _countof(Copy), L"%lspaintcopy.exe", Folder);
    StringCchPrintfW(Command, _countof(Command), L"\"%ls\"", Copy);
    ok(CopyFileW(Program, Copy, FALSE), "Cannot copy %ls: %lu\n", Program, GetLastError());
    if (!CreateProcessW(Copy, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        ok(0, "Cannot start %ls: %lu\n", Copy, GetLastError());
        DeleteFileW(Copy);
        return;
    }
    ok_long(WaitForInputIdle(Process.hProcess, 10000), 0);
    EnumThreadWindows(Process.dwThreadId, FindMain, (LPARAM)&Main);
    ok(Main != NULL, "The copy shows no window\n");
    if (Main)
    {
        UpdateWindow(Main);
        CheckBar(Main, GetMenu(Main));
        SendMessageTimeoutW(Main, WM_CLOSE, 0, 0, SMTO_NORMAL, 10000, &Result);
    }
    if (WaitForSingleObject(Process.hProcess, 10000) != WAIT_OBJECT_0)
    {
        ok(0, "The copy does not close\n");
        TerminateProcess(Process.hProcess, 0);
        WaitForSingleObject(Process.hProcess, INFINITE);
    }
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    DeleteFileW(Copy);
}

static void
TestIcons(const WCHAR *Program)
{
    HMODULE Module = LoadLibraryExW(Program, NULL, LOAD_LIBRARY_AS_DATAFILE);
    const void *Data[(int)Icon::Count];
    DWORD Size[(int)Icon::Count];

    ok(Module != NULL, "Cannot load %ls, error %lu\n", Program, GetLastError());
    for (int i = 0; Module && i < (int)Icon::Count; i++)
    {
        HRSRC Found = FindResourceW(Module, MAKEINTRESOURCEW(1000 + i), (LPCWSTR)RT_RCDATA);
        Size[i] = Found ? SizeofResource(Module, Found) : 0;
        Data[i] = Found ? LockResource(LoadResource(Module, Found)) : NULL;
        ok(Data[i] != NULL && Size[i], "Icon %d is missing\n", i);
        for (int k = 0; k < i; k++)
            ok(Size[i] != Size[k] || memcmp(Data[i], Data[k], Size[i]), "Icons %d and %d are the same\n", k, i);
    }
    if (Module)
        FreeLibrary(Module);
}

START_TEST(launch)
{
    WCHAR Folder[MAX_PATH], File[MAX_PATH], Program[MAX_PATH], Command[2 * MAX_PATH + 8];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    Document *Doc = Document::Create(24, 16, L"Background", true);
    List<uint8_t> Bytes;
    HWND Main = NULL;
    HANDLE Handle;
    DWORD Done;
    DWORD_PTR Result;
    int Width, Height;
    Pixel Color;

    GetModuleFileNameW(NULL, Program, _countof(Program));
    TestIcons(Program);
    Doc->Fill(0xFF80C0FF, NULL);
    Doc->AddLayer(L"Shade", NULL);
    Doc->Fill(0xFF808080, NULL);
    Doc->SetLayerBlend(1, Blend::Multiply);
    SaveLayers(Doc, &Bytes);
    GetTempPathW(_countof(Folder), Folder);
    StringCchPrintfW(File, _countof(File), L"%lslayers.lpaint", Folder);
    Handle = CreateFileW(File, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(Handle != INVALID_HANDLE_VALUE && WriteFile(Handle, Bytes.Data(), Bytes.Count(), &Done, NULL),
       "Cannot write %ls\n", File);
    CloseHandle(Handle);

    if (OpenClipboard(NULL))
    {
        EmptyClipboard();
        CloseClipboard();
    }
    StringCchPrintfW(Command, _countof(Command), L"\"%ls\" \"%ls\"", Program, File);
    if (!CreateProcessW(Program, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        ok(0, "Cannot start %ls: %lu\n", Program, GetLastError());
        delete Doc;
        return;
    }
    ok_long(WaitForInputIdle(Process.hProcess, 10000), 0);
    EnumThreadWindows(Process.dwThreadId, FindMain, (LPARAM)&Main);
    ok(Main != NULL, "Paint shows no window\n");
    if (Main)
    {
        UpdateWindow(Main);
        TestFrame(Main);
        ok(SendMessageTimeoutW(Main, WM_COMMAND, CMD_COPY_MERGED, 0, SMTO_NORMAL, 10000, &Result) != 0,
           "Paint does not answer\n");
        Color = ClipboardPixel(&Width, &Height);
        ok_int(Width, 24);
        ok_int(Height, 16);
        ok_hex(Color, Doc->Flat()->Data[0]);
        TestDialogs(Main, Process.dwThreadId);
        SendMessageTimeoutW(Main, WM_CLOSE, 0, 0, SMTO_NORMAL, 10000, &Result);
    }
    if (WaitForSingleObject(Process.hProcess, 10000) != WAIT_OBJECT_0)
    {
        ok(0, "Paint does not close\n");
        TerminateProcess(Process.hProcess, 0);
        WaitForSingleObject(Process.hProcess, INFINITE);
    }
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    DeleteFileW(File);
    delete Doc;
    TestSystemColors(Program, Folder);
}
