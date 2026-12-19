/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the Earzu Files navigation scrollbar is a transparent 14 px lane with a 3 px thumb, also after a live switch, and that the status bar follows theme switches
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <shellapi.h>
#include <commctrl.h>
#include <libernt/lnttheme.h>

typedef HRESULT(WINAPI *PFN_APPLY)(PCWSTR);
typedef HRESULT(WINAPI *PFN_CLEAR)(VOID);
typedef HRESULT(WINAPI *PFN_FLUSH)(VOID);

static HWND LaneRoot;

static VOID CALLBACK
LaneHeaderShown(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    WCHAR Class[32];
    HWND Root;

    UNREFERENCED_PARAMETER(Hook);
    UNREFERENCED_PARAMETER(Event);
    UNREFERENCED_PARAMETER(Child);
    UNREFERENCED_PARAMETER(Thread);
    UNREFERENCED_PARAMETER(Time);
    if (LaneRoot || Object != OBJID_WINDOW || !GetClassNameW(Window, Class, _countof(Class)) ||
        lstrcmpiW(Class, L"SysHeader32"))
        return;
    Root = GetAncestor(Window, GA_ROOT);
    if (!Root || !GetClassNameW(Root, Class, _countof(Class)) || lstrcmpW(Class, L"CabinetWClass"))
        return;
    LaneRoot = Root;
    PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
}

static COLORREF
LaneScreen(LONG X, LONG Y)
{
    HDC Dc = GetDC(NULL);
    COLORREF Color = GetPixel(Dc, X, Y);

    ReleaseDC(NULL, Dc);
    return Color;
}

static BOOL
LaneNear(COLORREF A, COLORREF B, LONG Tolerance)
{
    return abs(GetRValue(A) - GetRValue(B)) <= Tolerance && abs(GetGValue(A) - GetGValue(B)) <= Tolerance &&
           abs(GetBValue(A) - GetBValue(B)) <= Tolerance;
}

static COLORREF
LaneDarkened(COLORREF Color, LONG Alpha)
{
    return RGB(GetRValue(Color) * (255 - Alpha) / 255, GetGValue(Color) * (255 - Alpha) / 255,
               GetBValue(Color) * (255 - Alpha) / 255);
}

static HWND
OpenLaneWindow(HWINEVENTHOOK *Hook)
{
    WCHAR Root[MAX_PATH];
    MSG Message;

    GetWindowsDirectoryW(Root, _countof(Root));
    Root[3] = 0;
    *Hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, NULL, LaneHeaderShown, 0, 0, WINEVENT_OUTOFCONTEXT);
    ok(*Hook != NULL, "The folder window could not be watched\n");
    if (!*Hook)
        return NULL;
    ShellExecuteW(NULL, L"open", L"explorer.exe", Root, NULL, SW_SHOWNORMAL);
    while (!LaneRoot && GetMessageW(&Message, NULL, 0, 0))
        DispatchMessageW(&Message);
    ok(LaneRoot != NULL, "The %ls window did not open\n", Root);
    return LaneRoot;
}

static VOID
StatusBarEdges(HWND Window, HWND Status, PRECT Edges, PRECT Client)
{
    SendMessageW(Window, WM_NULL, 0, 0);
    GetClientRect(Window, Client);
    GetWindowRect(Status, Edges);
    MapWindowPoints(NULL, Window, (POINT *)Edges, 2);
}

static VOID
StatusBarSwitch(VOID)
{
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_APPLY pApply = Engine ? (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    PFN_CLEAR pClear = Engine ? (PFN_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    WCHAR Previous[MAX_PATH] = L"";
    DWORD Size = sizeof(Previous);
    HWINEVENTHOOK Hook = NULL;
    HWND Window, Status;
    RECT Edges, Client, Styled;

    if (!pApply || !pClear)
    {
        skip("The theme engine is not available\n");
        return;
    }
    if (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, Previous, &Size) !=
        ERROR_SUCCESS)
        Previous[0] = 0;
    ok(pApply(L"org.libernt.earzu") == S_OK, "The Earzu global theme could not be applied\n");
    Window = OpenLaneWindow(&Hook);
    Status = Window ? FindWindowExW(Window, NULL, STATUSCLASSNAMEW, NULL) : NULL;
    ok(Status != NULL, "The folder window has no status bar\n");
    if (Status)
    {
        StatusBarEdges(Window, Status, &Styled, &Client);
        ok(Styled.left > 0 && Styled.right == Client.right && Styled.bottom == Client.bottom,
           "The Earzu status bar covers %ld-%ld down to %ld in a %ldx%ld window\n", Styled.left, Styled.right,
           Styled.bottom, Client.right, Client.bottom);
        ok(pApply(L"org.kde.breeze.desktop") == S_OK, "The Breeze global theme could not be applied\n");
        StatusBarEdges(Window, Status, &Edges, &Client);
        ok(Edges.left == 0 && Edges.right == Client.right && Edges.bottom == Client.bottom,
           "After the switch to Breeze the status bar covers %ld-%ld down to %ld in a %ldx%ld window\n", Edges.left,
           Edges.right, Edges.bottom, Client.right, Client.bottom);
        ok(pApply(L"org.libernt.earzu") == S_OK, "The Earzu global theme could not be applied again\n");
        StatusBarEdges(Window, Status, &Edges, &Client);
        ok(EqualRect(&Edges, &Styled), "Back on Earzu the status bar is at %s instead of %s\n", wine_dbgstr_rect(&Edges),
           wine_dbgstr_rect(&Styled));
    }
    if (Window)
        SendMessageW(Window, WM_CLOSE, 0, 0);
    if (Hook)
        UnhookWinEvent(Hook);
    if (Previous[0])
        pApply(Previous);
    else
        pClear();
    LaneRoot = NULL;
}

static VOID
NavLane(BOOL Live)
{
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    PFN_APPLY pApply = Engine ? (PFN_APPLY)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    PFN_CLEAR pClear = Engine ? (PFN_CLEAR)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    PFN_FLUSH pFlush = (PFN_FLUSH)GetProcAddress(LoadLibraryW(L"dwmapi.dll"), "DwmFlush");
    WCHAR Previous[MAX_PATH] = L"";
    DWORD Size = sizeof(Previous);
    HWINEVENTHOOK Hook = NULL;
    HWND Window, Host, Tree;
    SCROLLBARINFO Bar = { sizeof(Bar) };
    ANIMATIONINFO Saved = { sizeof(Saved) }, Still = { sizeof(Still), 0 };

    if (!pApply || !pClear || !pFlush)
    {
        skip("The theme engine or DWM is not available\n");
        return;
    }
    if (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, Previous, &Size) !=
        ERROR_SUCCESS)
        Previous[0] = 0;
    SetCursorPos(0, 0);
    SystemParametersInfoW(SPI_GETANIMATION, sizeof(Saved), &Saved, 0);
    SystemParametersInfoW(SPI_SETANIMATION, sizeof(Still), &Still, 0);
    if (Live)
        ok(pClear() == S_OK, "The default theme could not be selected\n");
    else
        ok(pApply(L"org.libernt.earzu") == S_OK, "The Earzu global theme could not be applied\n");
    Window = OpenLaneWindow(&Hook);
    if (!Window)
        goto Done;
    SetWindowPos(Window, HWND_TOPMOST, 0, 8, 800, 320, SWP_NOACTIVATE);
    Host = FindWindowExW(Window, NULL, L"ReactOS Namespace Tree Control", NULL);
    if (!Host)
    {
        HWND Child = NULL;

        while (!Host && (Child = FindWindowExW(Window, Child, NULL, NULL)) != NULL)
            Host = FindWindowExW(Child, NULL, L"ReactOS Namespace Tree Control", NULL);
    }
    Tree = Host ? FindWindowExW(Host, NULL, WC_TREEVIEWW, NULL) : NULL;
    ok(Tree != NULL, "The navigation list is missing\n");
    if (!Tree)
        goto Done;
    if (Live)
        ok(pApply(L"org.libernt.earzu") == S_OK, "The Earzu global theme could not be applied to the open window\n");
    RedrawWindow(Window, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW);
    ok(GetScrollBarInfo(Tree, OBJID_VSCROLL, &Bar) && !(Bar.rgstate[0] & STATE_SYSTEM_INVISIBLE),
       "The navigation list shows no vertical scrollbar in a 320 px tall window\n");
    if (Bar.rgstate[0] & STATE_SYSTEM_INVISIBLE)
        goto Done;
    ok(Bar.rcScrollBar.right - Bar.rcScrollBar.left == MulDiv(14, GetDpiForWindow(Tree), 96),
       "The navigation scrollbar lane is %ld px wide instead of the spec's 14\n",
       Bar.rcScrollBar.right - Bar.rcScrollBar.left);
    {
        RECT Client;
        POINT Edge = { 0, 0 };

        GetClientRect(Tree, &Client);
        Edge.x = Client.right;
        ClientToScreen(Tree, &Edge);
        ok(Edge.x == Bar.rcScrollBar.left, "The navigation list's client ends at %ld instead of meeting its lane at %ld\n",
           Edge.x, Bar.rcScrollBar.left);
    }
    /* DwmFlush leaves out a window whose thread has not finished its paint */
    SendMessageW(Window, WM_NULL, 0, 0);
    ok(pFlush() == S_OK, "The painted frame could not be flushed\n");
    {
        LONG Center = (Bar.rcScrollBar.left + Bar.rcScrollBar.right) / 2;
        LONG Side = Center + MulDiv(4, GetDpiForWindow(Tree), 96);
        LONG Pane = Bar.rcScrollBar.left - MulDiv(3, GetDpiForWindow(Tree), 96);
        LONG ThumbY = Bar.rcScrollBar.top + (Bar.xyThumbTop + Bar.xyThumbBottom) / 2;
        LONG TrackY = Bar.rcScrollBar.top + Bar.xyThumbBottom < Bar.rcScrollBar.bottom - 4 ?
                      (Bar.rcScrollBar.top + Bar.xyThumbBottom + Bar.rcScrollBar.bottom) / 2 :
                      (Bar.rcScrollBar.top + Bar.rcScrollBar.top + Bar.xyThumbTop) / 2;
        COLORREF Track = LaneScreen(Center, TrackY), TrackPane = LaneScreen(Pane, TrackY);
        COLORREF Thumb = LaneScreen(Center, ThumbY), ThumbSide = LaneScreen(Side, ThumbY);
        COLORREF ThumbPane = LaneScreen(Pane, ThumbY), Surface;
        RECT Frame;
        HDC Dc;

        GetWindowRect(Tree, &Frame);
        Dc = GetWindowDC(Tree);
        Surface = GetPixel(Dc, Center - Frame.left, TrackY - Frame.top);
        ReleaseDC(Tree, Dc);
        ok(Surface == RGB(0, 0, 0),
           "The navigation scrollbar track paints 0x%06lx instead of transparent black on the glass pane\n", Surface);
        ok(LaneNear(Track, TrackPane, 4),
           "The navigation scrollbar track shows 0x%06lx instead of the pane's material 0x%06lx\n", Track, TrackPane);
        ok(LaneNear(ThumbSide, ThumbPane, 4),
           "Beside the 3 px thumb the lane shows 0x%06lx instead of the pane's material 0x%06lx\n", ThumbSide,
           ThumbPane);
        ok(LaneNear(Thumb, LaneDarkened(ThumbPane, 0x73), 4),
           "The navigation scrollbar thumb is 0x%06lx instead of #00000073 over the material, 0x%06lx\n", Thumb,
           LaneDarkened(ThumbPane, 0x73));
    }

Done:
    if (Window)
        SendMessageW(Window, WM_CLOSE, 0, 0);
    if (Hook)
        UnhookWinEvent(Hook);
    SystemParametersInfoW(SPI_SETANIMATION, sizeof(Saved), &Saved, 0);
    if (Previous[0])
        pApply(Previous);
    else
        pClear();
    LaneRoot = NULL;
}

START_TEST(FilesNavLane)
{
    NavLane(FALSE);
    NavLane(TRUE);
    StatusBarSwitch();
}
