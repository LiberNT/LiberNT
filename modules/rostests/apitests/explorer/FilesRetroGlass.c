/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Test that the command bar and the details pane of a Retro Glass folder window share one gradient
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <shellapi.h>
#include <commctrl.h>
#include <libernt/lnttheme.h>

typedef HRESULT(WINAPI *PFN_APPLY)(PCWSTR);
typedef HRESULT(WINAPI *PFN_CLEAR)(VOID);

static HWND GlassRoot;

static VOID CALLBACK
GlassHeaderShown(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    WCHAR Class[32];
    HWND Root;

    UNREFERENCED_PARAMETER(Hook);
    UNREFERENCED_PARAMETER(Event);
    UNREFERENCED_PARAMETER(Child);
    UNREFERENCED_PARAMETER(Thread);
    UNREFERENCED_PARAMETER(Time);
    if (GlassRoot || Object != OBJID_WINDOW || !GetClassNameW(Window, Class, _countof(Class)) ||
        lstrcmpiW(Class, L"SysHeader32"))
        return;
    Root = GetAncestor(Window, GA_ROOT);
    if (!Root || !GetClassNameW(Root, Class, _countof(Class)) || lstrcmpW(Class, L"CabinetWClass"))
        return;
    GlassRoot = Root;
    PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
}

static BOOL
ReadColumn(HWND Window, LONG X, LONG Top, LONG Height, DWORD *Pixels)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), 1, -Height, 1, 32, BI_RGB } };
    HDC Dc = GetDC(Window), Memory = CreateCompatibleDC(Dc);
    DWORD *Bits = NULL;
    HBITMAP Bitmap = CreateDIBSection(NULL, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    HGDIOBJ Old = SelectObject(Memory, Bitmap);
    BOOL Read = Bits && BitBlt(Memory, 0, 0, 1, Height, Dc, X, Top, SRCCOPY);

    GdiFlush();
    if (Read)
        memcpy(Pixels, Bits, Height * sizeof(DWORD));
    SelectObject(Memory, Old);
    DeleteObject(Bitmap);
    DeleteDC(Memory);
    ReleaseDC(Window, Dc);
    return Read;
}

static VOID
CompareStrips(HWND Window, HWND Status)
{
    UINT Dpi = GetDpiForWindow(Window);
    LONG Frame = MulDiv(8, Dpi, 96), Head = MulDiv(65, Dpi, 96), Bar = MulDiv(31, Dpi, 96), Pane, i;
    DWORD Upper[256] = { 0 }, Lower[256] = { 0 };
    RECT Client;

    GetClientRect(Status, &Client);
    Pane = Client.bottom;
    ok(Pane > Bar && Pane <= (LONG)_countof(Lower), "The details pane is %ld high, the command bar %ld\n", Pane, Bar);
    if (Pane <= Bar || Pane > (LONG)_countof(Lower))
        return;
    RedrawWindow(Window, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW | RDW_ALLCHILDREN);
    SendMessageW(Window, WM_NULL, 0, 0);
    ok(ReadColumn(Window, Frame + 2, Head, Bar, Upper), "The command bar could not be read\n");
    ok(ReadColumn(Status, 2, 0, Pane, Lower), "The details pane could not be read\n");
    for (i = 1; i < 8; i++)
    {
        DWORD A = Upper[Bar * i / 8], B = Lower[Pane * i / 8];

        ok(abs((INT)GetRValue(A) - GetRValue(B)) <= 2 && abs((INT)GetGValue(A) - GetGValue(B)) <= 2 &&
               abs((INT)GetBValue(A) - GetBValue(B)) <= 2 && abs((INT)(A >> 24) - (INT)(B >> 24)) <= 2,
           "At %ld/8 the command bar is %08lx and the details pane %08lx\n", i, A, B);
        ok((B >> 24) >= 230, "At %ld/8 the details pane lets the window behind it through: %08lx\n", i, B);
    }
    ok(Upper[0] == Lower[0], "The command bar starts with %08lx, the details pane with %08lx\n", Upper[0], Lower[0]);
    ok((Lower[Pane / 8] & 0xFF) >= (Lower[Pane * 7 / 8] & 0xFF) + 12, "The details pane has no gradient, %08lx to %08lx\n",
       Lower[Pane / 8], Lower[Pane * 7 / 8]);
}

START_TEST(FilesRetroGlass)
{
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_APPLY pApply = Engine ? (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    PFN_CLEAR pClear = Engine ? (PFN_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    WCHAR Previous[MAX_PATH] = L"", Folder[MAX_PATH];
    DWORD Size = sizeof(Previous);
    HWINEVENTHOOK Hook;
    HWND Status;
    MSG Message;

    if (!pApply || !pClear)
    {
        skip("The theme engine is not available\n");
        return;
    }
    if (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, Previous, &Size) !=
        ERROR_SUCCESS)
        Previous[0] = 0;
    ok(pApply(L"org.libernt.retroglass") == S_OK, "The Retro Glass theme could not be applied\n");
    Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, NULL, GlassHeaderShown, 0, 0, WINEVENT_OUTOFCONTEXT);
    ok(Hook != NULL, "The folder window could not be watched\n");
    if (Hook)
    {
        GetWindowsDirectoryW(Folder, _countof(Folder));
        Folder[3] = 0;
        ShellExecuteW(NULL, L"open", L"explorer.exe", Folder, NULL, SW_SHOWNORMAL);
        while (!GlassRoot && GetMessageW(&Message, NULL, 0, 0))
            DispatchMessageW(&Message);
        Status = GlassRoot ? FindWindowExW(GlassRoot, NULL, STATUSCLASSNAMEW, NULL) : NULL;
        ok(Status != NULL, "The folder window has no details pane\n");
        if (Status)
            CompareStrips(GlassRoot, Status);
        if (GlassRoot)
            SendMessageW(GlassRoot, WM_CLOSE, 0, 0);
        UnhookWinEvent(Hook);
    }
    if (Previous[0])
        pApply(Previous);
    else
        pClear();
}
