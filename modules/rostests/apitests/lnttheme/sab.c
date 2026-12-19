/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the Sab themes are offered and apply completely
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wingdi.h>
#include <winuser.h>
#include <dlgs.h>
#include <commctrl.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <libernt/lnttheme.h>
#include <libernt/lntspi.h>
#include <libernt/dwmframe.h>
#include <libernt/colorscheme.h>

typedef struct _SAB_THEME
{
    PCWSTR Global;
    PCWSTR Name;
    PCWSTR Style;
    PCWSTR Scheme;
    BOOL Dark;
    COLORREF Window;
    COLORREF Accent;
    UINT Seen;
} SAB_THEME;

static BOOL CALLBACK
CollectSab(LNT_THEME_KIND Kind, PCWSTR Id, PCWSTR Name, PVOID Context)
{
    SAB_THEME *Theme = Context;

    if ((Kind == LntThemeKindGlobal && !lstrcmpW(Id, Theme->Global) && !lstrcmpW(Name, Theme->Name)) ||
        ((Kind == LntThemeKindPlasmaStyle || Kind == LntThemeKindDecoration) && !lstrcmpW(Id, Theme->Style)) ||
        ((Kind == LntThemeKindColorScheme || Kind == LntThemeKindWidgets) && !lstrcmpW(Id, Theme->Scheme)))
        Theme->Seen |= 1 << Kind;
    return TRUE;
}

static DWORD SchemeTold;

static LRESULT CALLBACK
SchemeProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_SETTINGCHANGE && lParam && !lstrcmpiW((LPCWSTR)lParam, L"ImmersiveColorSet"))
        SchemeTold = DwmSettingsReadColorScheme();
    return DefWindowProcW(Window, Message, wParam, lParam);
}

/* Programs read the light or dark mode again when they are told, so they must be told after it was written */
static VOID
TestSchemeIsTold(HRESULT (WINAPI *pApply)(PCWSTR))
{
    static const struct
    {
        PCWSTR Id;
        DWORD Scheme;
    } Steps[] = { { L"org.libernt.sabdark", DWM_COLOR_SCHEME_DARK }, { L"org.libernt.sab", DWM_COLOR_SCHEME_LIGHT },
                  { L"org.libernt.earzudark", DWM_COLOR_SCHEME_DARK }, { L"org.libernt.earzu", DWM_COLOR_SCHEME_LIGHT } };
    WNDCLASSW Class = { 0 };
    HWND Window;

    Class.lpfnWndProc = SchemeProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"LntSabScheme";
    RegisterClassW(&Class);
    Window = CreateWindowExW(0, Class.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, NULL, NULL,
                             Class.hInstance, NULL);
    ok(Window != NULL, "The window was not created\n");
    for (UINT i = 0; Window && i < _countof(Steps); i++)
    {
        SchemeTold = ~0u;
        ok(pApply(Steps[i].Id) == S_OK, "%ls was not applied\n", Steps[i].Id);
        ok(SchemeTold == Steps[i].Scheme, "%ls: programs were last told mode %ld instead of %lu\n", Steps[i].Id,
           (LONG)SchemeTold, Steps[i].Scheme);
    }
    if (Window)
        DestroyWindow(Window);
    UnregisterClassW(Class.lpszClassName, Class.hInstance);
}

START_TEST(lntsab)
{
    SAB_THEME Themes[] = {
        { L"org.libernt.sab", L"Sab", L"sab", L"Sab", FALSE, RGB(240, 245, 250), RGB(1, 97, 182), 0 },
        { L"org.libernt.sabdark", L"Sab Dark", L"sab-dark", L"SabDark", TRUE, RGB(32, 39, 47), RGB(114, 170, 238), 0 },
    };
    const UINT All = 1 << LntThemeKindGlobal | 1 << LntThemeKindPlasmaStyle | 1 << LntThemeKindDecoration |
                     1 << LntThemeKindColorScheme | 1 << LntThemeKindWidgets;
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    HRESULT (WINAPI *pEnum)(LNT_ENUM_THEME_PROC, PVOID) =
        Engine ? (PVOID)GetProcAddress(Engine, "LntThemeEnumThemes") : NULL;
    HRESULT (WINAPI *pApply)(PCWSTR) = Engine ? (PVOID)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    HRESULT (WINAPI *pClear)(VOID) = Engine ? (PVOID)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    HRESULT (WINAPI *pPanel)(PLNT_PANEL_LAYOUT) =
        Engine ? (PVOID)GetProcAddress(Engine, "LntThemeGetActivePanelLayout") : NULL;
    HRESULT (WINAPI *pShell)(PLNT_SHELL_COLORS) =
        Engine ? (PVOID)GetProcAddress(Engine, "LntThemeGetShellColors") : NULL;

    HRESULT (WINAPI *pLoad)(PCWSTR, HLNTCOLORS *) =
        Engine ? (PVOID)GetProcAddress(Engine, "LntThemeLoadGlobalColorScheme") : NULL;
    HRESULT (WINAPI *pColor)(HLNTCOLORS, LNT_COLOR_SET, LNT_COLOR_STATE, LNT_COLOR_ROLE, COLORREF *) =
        Engine ? (PVOID)GetProcAddress(Engine, "LntThemeGetSchemeColor") : NULL;
    VOID (WINAPI *pClose)(HLNTCOLORS) = Engine ? (PVOID)GetProcAddress(Engine, "LntThemeCloseColorScheme") : NULL;
    HRESULT (WINAPI *pPreview)(PCWSTR, PLNT_THEME_PREVIEW) =
        Engine ? (PVOID)GetProcAddress(Engine, "LntThemeGetGlobalPreview") : NULL;
    LNT_THEME_PREVIEW Preview = { { 0 } };
    HLNTCOLORS Scheme = (HLNTCOLORS)1;

    ok(pEnum && pApply && pClear && pPanel && pShell && pLoad && pColor && pClose, "lnttheme.dll misses an export\n");
    if (!pEnum || !pApply || !pClear || !pPanel || !pShell || !pLoad || !pColor || !pClose)
        return;
    TestSchemeIsTold(pApply);
    /* Another theme's accent must not change the colours read below */
    ok(pApply(L"org.libernt.earzu") == S_OK, "Earzu was not applied\n");
    ok(pLoad(L"org.libernt.missing", &Scheme) == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) && !Scheme,
       "A missing theme has colours\n");
    ok(pLoad(L"..\\org.libernt.sab", &Scheme) == E_INVALIDARG && !Scheme, "A path was taken as a theme\n");
    /* The shape of a theme can be read without applying it */
    ok(pPreview != NULL, "LntThemeGetGlobalPreview is missing\n");
    if (pPreview)
    {
        ok(pPreview(NULL, &Preview) == E_INVALIDARG && pPreview(L"", &Preview) == E_INVALIDARG &&
               pPreview(L"..\\org.libernt.sab", &Preview) == E_INVALIDARG,
           "A name that is not a theme was taken\n");
        ok(pPreview(L"org.libernt.missing", &Preview) == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND),
           "A missing theme has a preview\n");
        for (UINT i = 0; i < _countof(Themes); i++)
        {
            ok(pPreview(Themes[i].Global, &Preview) == S_OK && Preview.CornerRadius == 16 && !Preview.Shadow &&
                   !Preview.Glass && Preview.RunningDots == 1 && Preview.Caption == LntCaptionPlain,
               "%ls: radius %ld, shadow %d, glass %d, dots %ld, caption %d\n", Themes[i].Name, Preview.CornerRadius,
               Preview.Shadow, Preview.Glass, Preview.RunningDots, Preview.Caption);
            ok(Preview.Panel.LengthMode == LntPanelLengthFill && Preview.Panel.Alignment == LntPanelAlignLeft &&
                   Preview.Panel.Height == 48 && Preview.HasShellColors && Preview.Window == Themes[i].Window,
               "%ls: length %d, alignment %d, height %d, window 0x%06lx\n", Themes[i].Name, Preview.Panel.LengthMode,
               Preview.Panel.Alignment, Preview.Panel.Height, (ULONG)Preview.Window);
        }
        ok(pPreview(L"org.libernt.earzu", &Preview) == S_OK && Preview.Panel.LengthMode == LntPanelLengthFit &&
               Preview.Panel.Alignment == LntPanelAlignCenter && Preview.Glass && Preview.Shadow && !Preview.CornerRadius,
           "Earzu: length %d, alignment %d, glass %d, shadow %d, radius %ld\n", Preview.Panel.LengthMode,
           Preview.Panel.Alignment, Preview.Glass, Preview.Shadow, Preview.CornerRadius);
        ok(pPreview(L"org.kde.breeze.desktop", &Preview) == S_OK && Preview.Caption == LntCaptionBreeze &&
               !Preview.HasShellColors,
           "Breeze: caption %d, shell colours %d\n", Preview.Caption, Preview.HasShellColors);
        ok(pPreview(L"org.kde.oxygen", &Preview) == S_OK && Preview.Caption == LntCaptionOxygen,
           "Oxygen: caption %d\n", Preview.Caption);
    }
    /* The colours of a theme can be read without applying it */
    for (UINT i = 0; i < _countof(Themes); i++)
    {
        COLORREF Window = CLR_INVALID, Accent = CLR_INVALID;

        ok(pLoad(Themes[i].Global, &Scheme) == S_OK && Scheme, "%ls: the colours were not loaded\n", Themes[i].Name);
        if (!Scheme)
            continue;
        ok(pColor(Scheme, LntColorSetWindow, LntColorStateActive, LntBackgroundNormal, &Window) == S_OK &&
               Window == Themes[i].Window,
           "%ls: the window colour is 0x%06lx\n", Themes[i].Name, (ULONG)Window);
        ok(pColor(Scheme, LntColorSetSelection, LntColorStateActive, LntBackgroundNormal, &Accent) == S_OK &&
               Accent == Themes[i].Accent,
           "%ls: the accent is 0x%06lx instead of 0x%06lx\n", Themes[i].Name, (ULONG)Accent, (ULONG)Themes[i].Accent);
        pClose(Scheme);
    }
    for (UINT i = 0; i < _countof(Themes); i++)
    {
        LNTWINDOWSHADOW Shadow = { sizeof(Shadow) };
        LNT_SHELL_COLORS Colors = { 0 };
        LNT_PANEL_LAYOUT Panel = { 0 };
        HWND Before = FindWindowW(L"Shell_TrayWnd", NULL);
        ULONG Radius;

        ok(pEnum(CollectSab, &Themes[i]) == S_OK, "The themes could not be listed\n");
        ok(Themes[i].Seen == All, "%ls: the parts offered are 0x%x instead of 0x%x\n", Themes[i].Name, Themes[i].Seen,
           All);
        ok(pApply(Themes[i].Global) == S_OK, "%ls was not applied\n", Themes[i].Name);
        ok(SystemParametersInfoW(SPI_GETLNTWINDOWSHADOW, 0, &Shadow, 0) && Shadow.bNone,
           "%ls leaves the window shadow on\n", Themes[i].Name);
        Radius = (ULONG)(ULONG_PTR)GetPropW(GetDesktopWindow(), DWM_PROP_THEME_CORNER_RADIUS);
        ok(Radius == 16, "%ls: the corner radius is %lu instead of 16\n", Themes[i].Name, Radius);
        ok(!GetPropW(GetDesktopWindow(), DWM_PROP_GLASS_CLIP), "%ls asks for a glass blur\n", Themes[i].Name);
        ok(pPanel(&Panel) == S_OK && Panel.Location == LntPanelBottom && Panel.LengthMode == LntPanelLengthFill &&
               Panel.Alignment == LntPanelAlignLeft && LntPanelIsDock(&Panel),
           "%ls: the taskbar is at %d, length %d, alignment %d, flags 0x%lx\n", Themes[i].Name, Panel.Location,
           Panel.LengthMode, Panel.Alignment, (ULONG)Panel.Flags);
        ok(Panel.Height == 48, "%ls: the taskbar layout height is %d instead of 48\n", Themes[i].Name, Panel.Height);
        if (Before)
        {
            HWND Tray;
            RECT Bar = { 0 };

            Sleep(4000);
            Tray = FindWindowW(L"Shell_TrayWnd", NULL);
            ok(Tray == Before, "%ls: Explorer ended when the theme was applied\n", Themes[i].Name);
            GetWindowRect(Tray, &Bar);
            ok(Bar.bottom - Bar.top == 48 * GetDpiForWindow(Tray) / 96,
               "%ls: the taskbar is %ld px tall instead of %d\n", Themes[i].Name, Bar.bottom - Bar.top,
               48 * GetDpiForWindow(Tray) / 96);
        }
        ok(pShell(&Colors) == S_OK && !Colors.Dark == !Themes[i].Dark && Colors.Window == Themes[i].Window &&
               Colors.Accent == Themes[i].Accent,
           "%ls: dark %d, window 0x%06lx, accent 0x%06lx\n", Themes[i].Name, Colors.Dark, (ULONG)Colors.Window,
           (ULONG)Colors.Accent);
    }
    ok(pClear() == S_OK, "The theme could not be cleared\n");
}

static HWND
FindChildClass(HWND Parent, PCWSTR Class)
{
    HWND Child = NULL;

    while ((Child = FindWindowExW(Parent, Child, NULL, NULL)) != NULL)
    {
        WCHAR Name[64];
        HWND Found;

        GetClassNameW(Child, Name, ARRAYSIZE(Name));
        if (!lstrcmpiW(Name, Class))
            return Child;
        Found = FindChildClass(Child, Class);
        if (Found)
            return Found;
    }
    return NULL;
}

static BOOL CALLBACK
CabinetVisible(HWND Window, LPARAM Param)
{
    WCHAR Name[64];

    GetClassNameW(Window, Name, ARRAYSIZE(Name));
    if (!lstrcmpW(Name, L"CabinetWClass") && IsWindowVisible(Window))
    {
        *(HWND *)Param = Window;
        return FALSE;
    }
    return TRUE;
}

/* The File Explorer sidebar of Sab: the list is 8 px inside the window and its icons are 21 px inside the list */
static BOOL
RowInk(HDC Screen, const RECT *List, LONG Left, LONG Right, LONG Top, LONG Bottom, LONG *First, LONG *Last)
{
    const COLORREF Back = GetPixel(Screen, List->left + 2, List->top + Top + 2);

    *First = *Last = -1;
    for (LONG x = Left; x < Right; x++)
    {
        for (LONG y = Top; y < Bottom; y++)
        {
            COLORREF Color = GetPixel(Screen, List->left + x, List->top + y);

            if (abs(GetRValue(Color) - GetRValue(Back)) + abs(GetGValue(Color) - GetGValue(Back)) +
                    abs(GetBValue(Color) - GetBValue(Back)) > 60)
            {
                if (*First < 0)
                    *First = x;
                *Last = x;
                break;
            }
        }
    }
    return *First >= 0;
}

/* The file list of Sab: the pane starts 168 px inside the window, the rows 7 px inside the pane */
static VOID
CheckFileList(HWND Cabinet, LONG Dpi)
{
    HWND View = FindChildClass(Cabinet, L"SHELLDLL_DefView");
    HWND List = View ? FindWindowExW(View, NULL, L"SysListView32", NULL) : NULL, Header = List ? ListView_GetHeader(List) : NULL;
    POINT Origin = { 0, 0 };
    RECT Rect, Client, Bar;
    LONG Widths[4], First, Last, Top;
    HDC Screen;

    ok(List && Header, "The file list was not found\n");
    if (!List || !Header)
        return;
    ClientToScreen(Cabinet, &Origin);
    GetWindowRect(List, &Rect);
    GetClientRect(List, &Client);
    if (GetWindowLongPtrW(List, GWL_STYLE) & WS_VSCROLL)
        Client.right += GetSystemMetrics(SM_CXVSCROLL);
    GetWindowRect(Header, &Bar);
    Top = Bar.bottom - Rect.top;
    ok(Rect.left - Origin.x == MulDiv(168, Dpi, 96), "The list starts %ld px from the window's edge\n", Rect.left - Origin.x);
    ok(Top == MulDiv(32, Dpi, 96), "The column titles are %ld px high\n", Top);
    ok(HIWORD(SendMessageW(List, LVM_GETITEMSPACING, TRUE, 0)) == MulDiv(32, Dpi, 96), "The rows are %d px apart\n",
       HIWORD(SendMessageW(List, LVM_GETITEMSPACING, TRUE, 0)));
    for (INT i = 0; i < 4; i++)
        Widths[i] = (LONG)SendMessageW(List, LVM_GETCOLUMNWIDTH, i, 0);
    ok(Widths[0] + Widths[1] + Widths[2] + Widths[3] == Client.right - MulDiv(16, Dpi, 96) - (MulDiv(8, Dpi, 96) - 5),
       "The columns are %ld, %ld, %ld and %ld px wide in a list of %ld\n", Widths[0], Widths[1], Widths[2], Widths[3],
       Client.right);
    Screen = GetDC(NULL);
    ok(RowInk(Screen, &Rect, 4, Widths[0] / 2, MulDiv(8, Dpi, 96), MulDiv(24, Dpi, 96), &First, &Last) &&
           abs(First - MulDiv(7 + 8, Dpi, 96)) <= 2,
       "The first column title starts %ld px inside the list instead of 15\n", First);
    ok(RowInk(Screen, &Rect, 4, MulDiv(33, Dpi, 96), Top + MulDiv(38, Dpi, 96), Top + MulDiv(58, Dpi, 96), &First, &Last) &&
           First >= MulDiv(15, Dpi, 96) && First <= MulDiv(18, Dpi, 96),
       "The icons start %ld px inside the list instead of 15\n", First);
    {
        /* A clicked row: the accent at 10% over white, read where the name column has no text */
        const COLORREF Want = RGB(0xE5, 0xEF, 0xF8);
        const LONG y = Rect.top + Top + MulDiv(48, Dpi, 96);
        COLORREF Row, Outside;

        SetForegroundWindow(Cabinet);
        SetCursorPos(Rect.left + MulDiv(60, Dpi, 96), y);
        mouse_event(MOUSEEVENTF_LEFTDOWN, 0, 0, 0, 0);
        mouse_event(MOUSEEVENTF_LEFTUP, 0, 0, 0, 0);
        Sleep(1500);
        SetCursorPos(Rect.left + Client.right / 2, Rect.bottom + MulDiv(10, Dpi, 96));
        Sleep(1000);
        Row = GetPixel(Screen, Rect.left + Widths[0] - MulDiv(20, Dpi, 96), y);
        Outside = GetPixel(Screen, Rect.left + MulDiv(3, Dpi, 96), y);
        ok(abs(GetRValue(Row) - GetRValue(Want)) <= 2 && abs(GetGValue(Row) - GetGValue(Want)) <= 2 &&
               abs(GetBValue(Row) - GetBValue(Want)) <= 2 && Outside == RGB(255, 255, 255),
           "The selected row is 0x%06lx and 0x%06lx beside it\n", Row, Outside);
    }
    ReleaseDC(NULL, Screen);
}

START_TEST(lntsidebar)
{
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    HRESULT (WINAPI *pApply)(PCWSTR) = Engine ? (PVOID)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    LONG (WINAPI *pInset)(VOID) = Engine ? (PVOID)GetProcAddress(Engine, "LntThemeGetSidebarInset") : NULL;
    HWND Cabinet = NULL, Tree;
    WCHAR Path[MAX_PATH];
    POINT Client = { 0, 0 };
    RECT Rect;
    COLORREF Back;
    LONG Dpi, Row, Icon;
    HDC Screen;

    ExpandEnvironmentStringsW(L"%SystemRoot%", Path, ARRAYSIZE(Path));
    /* The column widths of another theme, saved when its window closes, are not kept */
    ok(pApply && pApply(L"org.libernt.earzu") == S_OK, "The Earzu theme was not applied\n");
    ShellExecuteW(NULL, L"open", L"explorer.exe", Path, NULL, SW_SHOWNORMAL);
    for (INT i = 0; i < 40 && !Cabinet; i++)
    {
        Sleep(500);
        EnumWindows(CabinetVisible, (LPARAM)&Cabinet);
    }
    ok(Cabinet != NULL, "File Explorer did not open in Earzu\n");
    Sleep(3000);
    if (Cabinet)
        PostMessageW(Cabinet, WM_CLOSE, 0, 0);
    for (INT i = 0; i < 20 && Cabinet && IsWindow(Cabinet); i++)
        Sleep(500);
    Cabinet = NULL;

    ok(pApply && pApply(L"org.libernt.sab") == S_OK, "The Sab theme was not applied\n");
    ok(pInset && pInset() == 21, "The Sab sidebar inset is %ld instead of 21\n", pInset ? pInset() : -1);
    ShellExecuteW(NULL, L"open", L"explorer.exe", Path, NULL, SW_SHOWNORMAL);
    for (INT i = 0; i < 40 && !Cabinet; i++)
    {
        Sleep(500);
        EnumWindows(CabinetVisible, (LPARAM)&Cabinet);
    }
    ok(Cabinet != NULL, "File Explorer did not open\n");
    if (!Cabinet)
        return;
    SetForegroundWindow(Cabinet);
    Sleep(3000);
    Tree = FindChildClass(Cabinet, L"SysTreeView32");
    ok(Tree != NULL, "The sidebar tree was not found\n");
    if (!Tree)
        return;
    Dpi = GetDpiForWindow(Cabinet);
    ClientToScreen(Cabinet, &Client);
    GetWindowRect(Tree, &Rect);
    Row = TreeView_GetItemHeight(Tree);
    ok(Rect.left - Client.x == MulDiv(8, Dpi, 96), "The list starts %ld px from the window's edge\n",
       Rect.left - Client.x);
    ok(Row == MulDiv(30, Dpi, 96), "The rows are %ld px high\n", Row);

    /* The first drawn column of the second row is its icon's; an icon file may leave up to 3 px empty at its side */
    Screen = GetDC(NULL);
    Back = GetPixel(Screen, Rect.left + 1, Rect.top + Row + Row / 2);
    for (Icon = 1; Icon < Rect.right - Rect.left; Icon++)
    {
        LONG y;

        for (y = Row + 6; y < 2 * Row - 6 && GetPixel(Screen, Rect.left + Icon, Rect.top + y) == Back; y++);
        if (y < 2 * Row - 6)
            break;
    }
    ReleaseDC(NULL, Screen);
    trace("the icon is drawn %ld px from the list's edge, %ld from the window's\n", Icon, Rect.left + Icon - Client.x);
    ok(Icon >= MulDiv(21, Dpi, 96) && Icon <= MulDiv(24, Dpi, 96), "The icon is drawn %ld px from the list's edge\n", Icon);
    CheckFileList(Cabinet, Dpi);
    PostMessageW(Cabinet, WM_CLOSE, 0, 0);
}

static HWND
FindTrayWindow(PCWSTR Class)
{
    HWND Bar = FindWindowW(L"Shell_TrayWnd", NULL), Panel = NULL, Found = Bar ? FindChildClass(Bar, Class) : NULL;

    while (!Found && (Panel = FindWindowExW(NULL, Panel, L"PlasmaTrayPanel", NULL)) != NULL)
        Found = FindChildClass(Panel, Class);
    return Found;
}

/* The columns of a screen area that hold a colour other than the one in its corner */
static BOOL
InkSpan(const RECT *Area, LONG *First, LONG *Last)
{
    HDC Screen = GetDC(NULL);
    COLORREF Back = GetPixel(Screen, Area->left, Area->top);

    *First = *Last = -1;
    for (LONG x = Area->left; x < Area->right; x++)
    {
        for (LONG y = Area->top; y < Area->bottom; y++)
        {
            if (GetPixel(Screen, x, y) == Back)
                continue;
            if (*First < 0)
                *First = x;
            *Last = x;
            break;
        }
    }
    ReleaseDC(NULL, Screen);
    return *First >= 0;
}

static VOID
CheckSabBar(PCWSTR Name, HWND Cabinet, COLORREF Accent)
{
    HWND Bar = FindWindowW(L"Shell_TrayWnd", NULL), Start, Tasks, Quick, Clock, Pager, Chevron;
    RECT BarRect, Rect, ClockRect, QuickRect, Area;
    LONG Dpi, First, Last, x, y;
    DWORD Size;
    HDC Screen;

    ok(Bar != NULL, "%ls: no taskbar\n", Name);
    if (!Bar)
        return;
    Dpi = GetDpiForWindow(Bar);
#define PX(Value) MulDiv(Value, Dpi, 96)
    GetWindowRect(Bar, &BarRect);
    Start = FindWindowExW(Bar, NULL, L"Button", NULL);
    /* The notification area has a toolbar of its own */
    Tasks = FindChildClass(Bar, L"MSTaskSwWClass");
    if (Tasks)
        Tasks = FindChildClass(Tasks, L"ToolbarWindow32");
    Quick = FindTrayWindow(L"TrayQuickSettingsButton");
    Clock = FindTrayWindow(L"TrayClockWClass");
    Pager = FindTrayWindow(L"SysPager");
    Chevron = FindTrayWindow(L"TrayChevronButton");
    ok(Start && Quick && Clock && Pager && Chevron, "%ls: start %p, quick settings %p, clock %p, icons %p, chevron %p\n",
       Name, Start, Quick, Clock, Pager, Chevron);
    if (!Start || !Quick || !Clock || !Pager || !Chevron)
        return;

    /* The left end: 40 px buttons 8 px from the edge and 4 px apart */
    GetWindowRect(Start, &Rect);
    ok(Rect.left - BarRect.left == PX(8) && Rect.top - BarRect.top == PX(4) && Rect.right - Rect.left == PX(40) &&
           Rect.bottom - Rect.top == PX(40),
       "%ls: Start is %ld,%ld and %ldx%ld\n", Name, Rect.left - BarRect.left, Rect.top - BarRect.top,
       Rect.right - Rect.left, Rect.bottom - Rect.top);
    SetRect(&Area, Rect.left + PX(2), Rect.top + PX(2), Rect.right - PX(2), Rect.bottom - PX(2));
    ok(InkSpan(&Area, &First, &Last) && abs(Last - First + 1 - PX(26)) <= 1 &&
           abs((First - Area.left) - (Area.right - 1 - Last)) <= 1,
       "%ls: the logo is drawn at %ld-%ld of 40\n", Name, First - Rect.left, Last - Rect.left);
    /* The middle of the logo's lower left corner, in the blue of the logo file */
    Screen = GetDC(NULL);
    x = First + PX(26) * 45 / 409;
    y = (Rect.top + Rect.bottom) / 2 + PX(26) * 135 / 409;
    ok(GetPixel(Screen, x, y) == RGB(0x01, 0x61, 0xB6), "%ls: the logo is 0x%06lx\n", Name, GetPixel(Screen, x, y));
    ReleaseDC(NULL, Screen);
    ok(Tasks != NULL, "%ls: no task buttons\n", Name);
    if (Tasks)
    {
        GetWindowRect(Tasks, &Area);
        Size = (DWORD)SendMessageW(Tasks, TB_GETBUTTONSIZE, 0, 0);
        ok(Area.left - Rect.right == PX(4), "%ls: the tasks start %ld px after Start\n", Name, Area.left - Rect.right);
        if (Size)
            ok(LOWORD(Size) == PX(40), "%ls: a task button is %u px wide\n", Name, LOWORD(Size));
    }
    if (Cabinet)
    {
        SetForegroundWindow(Cabinet);
        Sleep(1000);
        /* The active task has a 16 px mark in the accent colour at the bottom of its button */
        Screen = GetDC(NULL);
        y = BarRect.top + PX(42);
        for (First = Last = -1, x = BarRect.left + PX(50); x < BarRect.left + PX(400); x++)
        {
            if (GetPixel(Screen, x, y) != Accent)
                continue;
            if (First < 0)
                First = x;
            Last = x;
        }
        ReleaseDC(NULL, Screen);
        /* The round ends of the mark are blended with the button */
        ok(First >= 0 && Last - First + 1 >= PX(16) - 4 && Last - First + 1 <= PX(16) &&
               (First + Last + 1 - 2 * BarRect.left - 2 * PX(52) - PX(40)) % (2 * PX(44)) == 0,
           "%ls: the active mark is at %ld-%ld\n", Name, First - BarRect.left, Last - BarRect.left);
    }

    /* The right end: the buttons of the notification area are in the bar, 2 px apart, the last 16 px from the edge */
    ok(IsChild(Bar, Clock) && IsChild(Bar, Quick), "%ls: the notification area is outside the bar\n", Name);
    GetWindowRect(Clock, &ClockRect);
    GetWindowRect(Quick, &QuickRect);
    ok(BarRect.right - ClockRect.right == PX(16), "%ls: the bell ends %ld px from the edge\n", Name,
       BarRect.right - ClockRect.right);
    ok(ClockRect.left - QuickRect.right == PX(2) && QuickRect.right - QuickRect.left == PX(32),
       "%ls: quick settings is %ld px wide, %ld px before the clock\n", Name, QuickRect.right - QuickRect.left,
       ClockRect.left - QuickRect.right);
    GetWindowRect(Pager, &Rect);
    if (Rect.right > Rect.left)
    {
        ok(QuickRect.left - Rect.right == PX(2), "%ls: the icons end %ld px before quick settings\n", Name,
           QuickRect.left - Rect.right);
        ok((Rect.right - Rect.left + PX(2)) % (PX(32) + PX(2)) == 0, "%ls: the icons take %ld px\n", Name,
           Rect.right - Rect.left);
    }
    else
    {
        skip("%ls: no system icons\n", Name);
    }
    if (IsWindowVisible(Chevron))
    {
        LONG Next = Rect.right > Rect.left ? Rect.left : QuickRect.left;

        GetWindowRect(Chevron, &Rect);
        ok(Next - Rect.right == PX(2), "%ls: the chevron ends %ld px before the next button\n", Name, Next - Rect.right);
    }

    /* An earlier test can leave the pointer on the clock, which is highlighted then */
    SetCursorPos(BarRect.right / 2, BarRect.top / 2);
    Sleep(500);

    /* The glyphs are drawn and centred: the bell in the last 32 px, quick settings in its button */
    SetRect(&Area, ClockRect.right - PX(32), BarRect.top + PX(8), ClockRect.right, BarRect.bottom - PX(8));
    ok(InkSpan(&Area, &First, &Last) && abs((First - Area.left) - (Area.right - 1 - Last)) <= 2 &&
           Last - First + 1 >= PX(14) && Last - First + 1 <= PX(20),
       "%ls: the bell is drawn at %ld-%ld of 32\n", Name, First - Area.left, Last - Area.left);
    SetRect(&Area, QuickRect.left, BarRect.top + PX(8), QuickRect.right, BarRect.bottom - PX(8));
    ok(InkSpan(&Area, &First, &Last) && abs((First - Area.left) - (Area.right - 1 - Last)) <= 2 &&
           Last - First + 1 >= PX(15) && Last - First + 1 <= PX(20),
       "%ls: the quick settings glyph is drawn at %ld-%ld of 32\n", Name, First - Area.left, Last - Area.left);
    /* The time ends 8 px inside its button, which ends 2 px before the bell's */
    SetRect(&Area, ClockRect.left, BarRect.top + PX(6), ClockRect.right - PX(34), BarRect.bottom - PX(6));
    ok(InkSpan(&Area, &First, &Last) && Area.right - 1 - Last >= PX(7) && Area.right - 1 - Last <= PX(10) &&
           First - Area.left >= PX(7),
       "%ls: the time is drawn at %ld-%ld of %ld\n", Name, First - Area.left, Last - Area.left, Area.right - Area.left);

    /* Only the part under the pointer is highlighted */
    {
        POINT Old;
        COLORREF Time[2], Bell[2];

        GetCursorPos(&Old);
        for (INT i = 0; i < 2; i++)
        {
            SetCursorPos(i ? ClockRect.right - PX(16) : ClockRect.left + PX(20), (ClockRect.top + ClockRect.bottom) / 2);
            Sleep(700);
            Screen = GetDC(NULL);
            Time[i] = GetPixel(Screen, ClockRect.left + PX(20), BarRect.top + PX(6));
            Bell[i] = GetPixel(Screen, ClockRect.right - PX(16), BarRect.top + PX(6));
            ReleaseDC(NULL, Screen);
        }
        SetCursorPos(Old.x, Old.y);
        ok(Time[0] != Time[1] && Bell[0] != Bell[1] && Time[0] == Bell[1] && Time[1] == Bell[0],
           "%ls: over the time 0x%06lx 0x%06lx, over the bell 0x%06lx 0x%06lx\n", Name, (ULONG)Time[0], (ULONG)Bell[0],
           (ULONG)Time[1], (ULONG)Bell[1]);
    }

    /* Quick settings and the calendar open 12 px above the bar and from the display's edge */
    for (INT i = 0; i < 2; i++)
    {
        HWND Button = i ? Clock : Quick, Flyout;
        PCWSTR Class = i ? L"TrayCalendar" : L"TrayQuickSettingsFlyout";

        PostMessageW(Button, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(PX(16), PX(20)));
        PostMessageW(Button, WM_LBUTTONUP, 0, MAKELPARAM(PX(16), PX(20)));
        Sleep(2000);
        Flyout = FindWindowW(Class, NULL);
        ok(Flyout && IsWindowVisible(Flyout), "%ls: %ls did not open\n", Name, Class);
        if (Flyout && GetWindowRect(Flyout, &Rect))
            ok(BarRect.top - Rect.bottom == PX(12) && BarRect.right - Rect.right == PX(12),
               "%ls: %ls ends %ld px above the bar and %ld px from the edge\n", Name, Class, BarRect.top - Rect.bottom,
               BarRect.right - Rect.right);
        PostMessageW(Button, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(PX(16), PX(20)));
        PostMessageW(Button, WM_LBUTTONUP, 0, MAKELPARAM(PX(16), PX(20)));
        Sleep(1500);
    }
#undef PX
}

/* The pixels of the taskbar near a colour, left of the notification area */
static UINT
CountBarPixels(COLORREF Color)
{
    HWND Bar = FindWindowW(L"Shell_TrayWnd", NULL);
    UINT Count = 0;
    RECT Rect;
    HDC Screen;

    if (!GetWindowRect(Bar, &Rect))
        return 0;
    Screen = GetDC(NULL);
    for (LONG y = Rect.top; y < Rect.bottom; y++)
    {
        for (LONG x = Rect.left + 50; x < Rect.left + 450; x++)
        {
            COLORREF Pixel = GetPixel(Screen, x, y);

            if (abs(GetRValue(Pixel) - GetRValue(Color)) <= 12 && abs(GetGValue(Pixel) - GetGValue(Color)) <= 12 &&
                abs(GetBValue(Pixel) - GetBValue(Color)) <= 12)
                Count++;
        }
    }
    ReleaseDC(NULL, Screen);
    return Count;
}

/* The icon's pixel in the middle and its transparent corner, as 0xAARRGGBB */
static BOOL
ReadIcon(HICON Icon, INT Size, DWORD *Middle, DWORD *Corner)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), 0, 0, 1, 32, BI_RGB } };
    ICONINFO Parts;
    BITMAP Bitmap = { 0 };
    DWORD Bits[64 * 64];
    HDC Dc;
    BOOL Read;

    if (!Icon || Size > 64 || !GetIconInfo(Icon, &Parts))
        return FALSE;
    GetObjectW(Parts.hbmColor, sizeof(Bitmap), &Bitmap);
    Info.bmiHeader.biWidth = Size;
    Info.bmiHeader.biHeight = -Size;
    Dc = GetDC(NULL);
    Read = Bitmap.bmWidth == Size && Bitmap.bmHeight == Size &&
           GetDIBits(Dc, Parts.hbmColor, 0, Size, Bits, &Info, DIB_RGB_COLORS) == Size;
    ReleaseDC(NULL, Dc);
    DeleteObject(Parts.hbmColor);
    DeleteObject(Parts.hbmMask);
    *Middle = Read ? Bits[(Size / 2 + Size / 8) * Size + Size / 2] : 0;
    *Corner = Read ? Bits[0] : 0xFFFFFFFF;
    return Read;
}

START_TEST(lntsabicons)
{
    static const PCWSTR Names[] = {
        L"app-explorer", L"app-systemsettings", L"app-iexplore", L"app-terminal", L"app-cmd", L"app-notepad",
        L"app-mspaint", L"app-calc", L"app-camera", L"app-charmap", L"app-magnify", L"app-sndvol", L"app-regedit",
        L"app-msinfo32", L"app-devmgmt", L"app-servman", L"app-eventvwr", L"app-diskmgmt", L"app-lntdrv", L"app-oobe",
        L"app-lxterm", L"app-kbswitch", L"app-utilman", L"app-fontview", L"app-osk", L"app-dfrgui", L"app-control", L"app-msconfig",
        L"tray-expand", L"tray-collapse", L"tray-settings", L"tray-bell", L"tray-bell-unread", L"tray-volume",
        L"tray-volume-silent", L"tray-volume-muted", L"tray-bluetooth", L"tray-wifi-1", L"tray-wifi-2",
        L"tray-wifi-3", L"tray-wifi-4", L"tray-wifi-limited", L"tray-wifi-off", L"tray-wired",
        L"tray-wired-limited", L"tray-wired-off", L"tray-battery-0", L"tray-battery-25", L"tray-battery-50",
        L"menu-sleep", L"menu-restart", L"menu-shutdown", L"menu-logoff", L"menu-lock",
        L"menu-open", L"menu-cut", L"menu-copy", L"menu-clipboard_paste", L"menu-delete", L"menu-rename", L"menu-wrench",
        L"menu-arrow_clockwise", L"menu-grid", L"menu-arrow_sort", L"menu-add_circle",
        L"tray-battery-75", L"tray-battery-100", L"tray-battery-charging",
        L"shell-archive", L"shell-bin-empty", L"shell-bin-full", L"shell-computer", L"shell-desktop",
        L"shell-disc", L"shell-documents", L"shell-downloads", L"shell-drive", L"shell-file", L"shell-folder",
        L"shell-fonts", L"shell-help", L"shell-installer", L"shell-music", L"shell-network", L"shell-people",
        L"shell-pictures", L"shell-printer", L"shell-program", L"shell-recent", L"shell-script",
        L"shell-search", L"shell-settings", L"shell-videos", L"shell-webpage",
    };
    /* The folder is filled with the second tone, mixed with a tenth of the surface colour */
    static const struct { PCWSTR Global; COLORREF Tone; } Themes[] = {
        { L"org.libernt.sab", RGB(0xFF, 0xD3, 0x61) }, { L"org.libernt.sabdark", RGB(0x9B, 0x69, 0x06) },
    };
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    HRESULT (WINAPI *pApply)(PCWSTR) = Engine ? (PVOID)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    HICON (WINAPI *pIcon)(PCWSTR, INT) = Engine ? (PVOID)GetProcAddress(Engine, "LntThemeLoadIcon") : NULL;
    DWORD Middle = 0, Corner = 0;
    HICON Icon;

    if (!pApply || !pIcon)
    {
        skip("No theme engine\n");
        return;
    }
    for (UINT t = 0; t < ARRAYSIZE(Themes); t++)
    {
        ok(pApply(Themes[t].Global) == S_OK, "%ls was not applied\n", Themes[t].Global);
        for (UINT i = 0; i < ARRAYSIZE(Names); i++)
        {
            Icon = pIcon(Names[i], 20);
            ok(Icon != NULL, "%ls: no %ls\n", Themes[t].Global, Names[i]);
            if (Icon)
                DestroyIcon(Icon);
        }
        for (INT Size = 16; Size <= 48; Size += 8)
        {
            Icon = pIcon(L"app-explorer", Size);
            ok(ReadIcon(Icon, Size, &Middle, &Corner), "%ls: the folder is not %d px\n", Themes[t].Global, Size);
            ok(Corner >> 24 == 0, "%ls: the corner at %d px is 0x%08lx\n", Themes[t].Global, Size, Corner);
            ok(Middle >> 24 == 0xFF &&
                   abs((INT)(Middle >> 16 & 0xFF) - GetRValue(Themes[t].Tone)) <= 2 &&
                   abs((INT)(Middle >> 8 & 0xFF) - GetGValue(Themes[t].Tone)) <= 2 &&
                   abs((INT)(Middle & 0xFF) - GetBValue(Themes[t].Tone)) <= 2,
               "%ls: the folder at %d px is 0x%08lx\n", Themes[t].Global, Size, Middle);
            if (Icon)
                DestroyIcon(Icon);
        }
        ok(!pIcon(L"app-none", 20), "an unknown icon loaded\n");
        ok(!pIcon(L"..\\icons\\app-explorer", 20), "a path loaded\n");
        ok(!pIcon(L"app-explorer", 0) && !pIcon(L"app-explorer", 2000) && !pIcon(L"", 20) && !pIcon(NULL, 20),
           "a wrong argument loaded an icon\n");
    }
    ok(pApply(L"org.libernt.earzu") == S_OK, "Earzu was not applied\n");
    ok(!pIcon(L"app-explorer", 20) && !pIcon(L"tray-bell", 20), "Earzu has icons of Sab\n");
}

/* The shell gives out the theme's folder at every size, from every function, and the standard one afterwards */
static void
CheckShellFolder(PCWSTR Name, BOOL Themed, COLORREF Tone)
{
    static const INT Lists[] = { SHIL_SMALL, SHIL_LARGE, SHIL_EXTRALARGE };
    HRESULT (WINAPI *pGetList)(INT, REFIID, void **) =
        (PVOID)GetProcAddress(GetModuleHandleW(L"shell32.dll"), "SHGetImageList");
    static const GUID ListId = { 0x46EB5926, 0x582E, 0x4017, { 0x9F, 0xDF, 0xE8, 0x99, 0x8D, 0xAA, 0x09, 0x50 } };
    WCHAR Path[MAX_PATH], Shell[MAX_PATH];
    SHSTOCKICONINFO Stock = { sizeof(Stock) };
    SHFILEINFOW Info = { 0 };
    DWORD Middle = 0, Corner = 0;
    HICON Icon = NULL;
    INT Size;

#define IS_TONE(p) (abs((INT)((p) >> 16 & 0xFF) - GetRValue(Tone)) <= 4 && \
                    abs((INT)((p) >> 8 & 0xFF) - GetGValue(Tone)) <= 4 && abs((INT)((p) & 0xFF) - GetBValue(Tone)) <= 4)
    ExpandEnvironmentStringsW(L"%SystemRoot%\\system32", Path, ARRAYSIZE(Path));
    ExpandEnvironmentStringsW(L"%SystemRoot%\\system32\\shell32.dll", Shell, ARRAYSIZE(Shell));
    ok(SHGetFileInfoW(Path, 0, &Info, sizeof(Info), SHGFI_SYSICONINDEX) != 0, "%ls: no icon index\n", Name);
    for (UINT i = 0; i < ARRAYSIZE(Lists); i++)
    {
        HIMAGELIST List = NULL;

        if (!pGetList || pGetList(Lists[i], &ListId, (void **)&List) != S_OK || !ImageList_GetIconSize(List, &Size, &Size))
        {
            ok(FALSE, "%ls: no list %d\n", Name, Lists[i]);
            continue;
        }
        Icon = ImageList_GetIcon(List, Info.iIcon, ILD_NORMAL);
        ok(ReadIcon(Icon, Size, &Middle, &Corner) && !IS_TONE(Middle) == !Themed,
           "%ls: the folder at %d px is 0x%08lx\n", Name, Size, Middle);
        if (Icon)
            DestroyIcon(Icon);
    }
    ok(SHGetStockIconInfo(SIID_FOLDER, SHGSI_ICON, &Stock) == S_OK, "%ls: no stock icon\n", Name);
    ok(ReadIcon(Stock.hIcon, GetSystemMetrics(SM_CXICON), &Middle, &Corner) && !IS_TONE(Middle) == !Themed,
       "%ls: the stock folder is 0x%08lx\n", Name, Middle);
    if (Stock.hIcon)
        DestroyIcon(Stock.hIcon);
    Icon = NULL;
    ok(SHDefExtractIconW(Shell, -4, 0, &Icon, NULL, MAKELONG(40, 40)) == S_OK, "%ls: no extracted icon\n", Name);
    ok(ReadIcon(Icon, 40, &Middle, &Corner) && !IS_TONE(Middle) == !Themed, "%ls: the extracted folder is 0x%08lx\n",
       Name, Middle);
    if (Icon)
        DestroyIcon(Icon);
#undef IS_TONE
}

static VOID
ClickAt(LONG x, LONG y)
{
    SetCursorPos(x, y);
    Sleep(300);
    mouse_event(MOUSEEVENTF_LEFTDOWN, 0, 0, 0, 0);
    mouse_event(MOUSEEVENTF_LEFTUP, 0, 0, 0, 0);
}

static HWND
WaitVisible(PCWSTR Class)
{
    HWND Window;

    for (INT i = 0; i < 20; i++)
    {
        Window = FindWindowW(Class, NULL);
        if (Window && IsWindowVisible(Window))
            return Window;
        Sleep(250);
    }
    return NULL;
}

/* The power menu in Start: the colours of the theme, 32 px rows, an icon in each row and Shut down */
static VOID
CheckPowerMenu(PCWSTR Name, COLORREF Back)
{
    HWND Bar = FindWindowW(L"Shell_TrayWnd", NULL), Button = Bar ? FindWindowExW(Bar, NULL, L"Button", NULL) : NULL;
    HWND Start, Menu;
    LONG Dpi, Rows, First, Last;
    RECT Rect, Owner, Area;
    COLORREF Pixel;
    HDC Screen;

    ok(Button != NULL, "%ls: no Start button\n", Name);
    if (!Button)
        return;
    Dpi = GetDpiForWindow(Bar);
    GetWindowRect(Button, &Rect);
    ClickAt((Rect.left + Rect.right) / 2, (Rect.top + Rect.bottom) / 2);
    Start = WaitVisible(L"StartMenu2");
    ok(Start != NULL, "%ls: Start did not open\n", Name);
    if (!Start)
        return;
    Sleep(1500);
    GetWindowRect(Start, &Owner);
    ClickAt(Owner.right - MulDiv(56, Dpi, 96), Owner.bottom - MulDiv(33, Dpi, 96));
    Menu = WaitVisible(L"StartMenu2Flyout");
    ok(Menu != NULL, "%ls: the power menu did not open\n", Name);
    if (Menu)
    {
        Sleep(1000);
        GetWindowRect(Menu, &Rect);
        Rows = (Rect.bottom - Rect.top - MulDiv(10, Dpi, 96)) / MulDiv(32, Dpi, 96);
        ok(Rect.right - Rect.left >= MulDiv(168, Dpi, 96) && Rect.bottom - Rect.top == Rows * MulDiv(32, Dpi, 96) + MulDiv(10, Dpi, 96),
           "%ls: the menu is %ldx%ld\n", Name, Rect.right - Rect.left, Rect.bottom - Rect.top);
        /* Restart, Shut down, Log off and Lock are always there */
        ok(Rows >= 4 && Rows <= 6, "%ls: %ld rows\n", Name, Rows);
        ok(Owner.right - Rect.right == MulDiv(20, Dpi, 96) && Owner.bottom - Rect.bottom == MulDiv(60, Dpi, 96),
           "%ls: the menu ends %ld,%ld px inside Start\n", Name, Owner.right - Rect.right, Owner.bottom - Rect.bottom);
        Screen = GetDC(NULL);
        Pixel = GetPixel(Screen, Rect.right - MulDiv(12, Dpi, 96), Rect.top + MulDiv(21, Dpi, 96));
        ReleaseDC(NULL, Screen);
        ok(abs(GetRValue(Pixel) - GetRValue(Back)) <= 4 && abs(GetGValue(Pixel) - GetGValue(Back)) <= 4 &&
               abs(GetBValue(Pixel) - GetBValue(Back)) <= 4, "%ls: the menu is 0x%06lx\n", Name, Pixel);
        for (LONG i = 0; i < Rows; i++)
        {
            SetRect(&Area, Rect.left + MulDiv(9, Dpi, 96), Rect.top + MulDiv(5 + 32 * i + 4, Dpi, 96),
                    Rect.left + MulDiv(37, Dpi, 96), Rect.top + MulDiv(5 + 32 * i + 28, Dpi, 96));
            ok(InkSpan(&Area, &First, &Last) && Last - First >= MulDiv(10, Dpi, 96) && Last - First < MulDiv(18, Dpi, 96),
               "%ls: the icon of row %ld is at %ld-%ld\n", Name, i, First - Area.left, Last - Area.left);
        }
        keybd_event(VK_ESCAPE, 0, 0, 0);
        keybd_event(VK_ESCAPE, 0, KEYEVENTF_KEYUP, 0);
        Sleep(500);
        ok(!IsWindow(Menu), "%ls: Escape left the menu open\n", Name);
    }
    keybd_event(VK_ESCAPE, 0, 0, 0);
    keybd_event(VK_ESCAPE, 0, KEYEVENTF_KEYUP, 0);
    Sleep(1000);
}

static BOOL
Near(COLORREF Pixel, COLORREF Wanted)
{
    return abs(GetRValue(Pixel) - GetRValue(Wanted)) <= 2 && abs(GetGValue(Pixel) - GetGValue(Wanted)) <= 2 &&
           abs(GetBValue(Pixel) - GetBValue(Wanted)) <= 2;
}

/* The desktop's right-click menu as it is on the screen */
static VOID
CheckDesktopMenu(PCWSTR Name, COLORREF Back, COLORREF Border, COLORREF Separator, COLORREF Accent)
{
    LONG Dpi = GetDpiForSystem(), Lines = 0, Thick = 0, Ink = 0, Other = 0, Side;
    LNTMENUMETRICS Metrics = { sizeof(Metrics) };
    BOOL Inside = FALSE;
    HWND Menu;
    RECT Rect;
    HDC Screen;

    ok(SystemParametersInfoW(SPI_GETLNTMENUMETRICS, 0, &Metrics, 0) && Metrics.iRadius == 8 && Metrics.iPadding == 5 &&
           Metrics.iItemHeight == 32 && Metrics.iItemPadding == 8 && Metrics.iIconGap == 12 && Metrics.iSeparatorHeight == 9 &&
           Metrics.iItemTint != 0 && Metrics.ulShortcut != 0,
       "%ls: menu metrics radius %d, padding %d, rows %d, %d, %d, %d, tint %d, shortcut 0x%lx\n", Name, Metrics.iRadius,
       Metrics.iPadding, Metrics.iItemHeight, Metrics.iItemPadding, Metrics.iIconGap, Metrics.iSeparatorHeight,
       Metrics.iItemTint, Metrics.ulShortcut);
    ok(Metrics.ulIcon == LNT_MENU_COLOR(Accent), "%ls: icons in 0x%lx\n", Name, Metrics.ulIcon);
    ok(GetSysColor(COLOR_MENU) == Back, "%ls: COLOR_MENU is 0x%06lx\n", Name, GetSysColor(COLOR_MENU));
    SetCursorPos(GetSystemMetrics(SM_CXSCREEN) * 9 / 10, GetSystemMetrics(SM_CYSCREEN) / 10);
    Sleep(300);
    mouse_event(MOUSEEVENTF_RIGHTDOWN, 0, 0, 0, 0);
    mouse_event(MOUSEEVENTF_RIGHTUP, 0, 0, 0, 0);
    Menu = WaitVisible(L"#32768");
    ok(Menu != NULL, "%ls: the desktop menu did not open\n", Name);
    if (!Menu)
        return;
    Sleep(1000);
    GetWindowRect(Menu, &Rect);
    ok((ULONG_PTR)GetPropW(Menu, DWM_PROP_CORNER_RADIUS) == (ULONG_PTR)MulDiv(8, Dpi, 96), "%ls: the corner radius is %Iu\n",
       Name, (SIZE_T)GetPropW(Menu, DWM_PROP_CORNER_RADIUS));
    Screen = GetDC(NULL);
    ok(Near(GetPixel(Screen, (Rect.left + Rect.right) / 2, Rect.top), Border) &&
           Near(GetPixel(Screen, Rect.left, (Rect.top + Rect.bottom) / 2), Border),
       "%ls: the border is 0x%06lx and 0x%06lx\n", Name, GetPixel(Screen, (Rect.left + Rect.right) / 2, Rect.top),
       GetPixel(Screen, Rect.left, (Rect.top + Rect.bottom) / 2));
    ok(!Near(GetPixel(Screen, Rect.left, Rect.top), Border) && !Near(GetPixel(Screen, Rect.left, Rect.top), Back),
       "%ls: the corner is square\n", Name);
    /* Two pixels inside the rows at the right: only separators are there */
    Side = Rect.right - MulDiv(7, Dpi, 96);
    for (LONG y = Rect.top + MulDiv(5, Dpi, 96); y < Rect.bottom - MulDiv(5, Dpi, 96); y++)
    {
        COLORREF Pixel = GetPixel(Screen, Side, y);

        if (Near(Pixel, Separator))
        {
            Thick++;
            Lines += !Inside;
            Inside = TRUE;
            if (!Near(GetPixel(Screen, Rect.left + MulDiv(3, Dpi, 96), y), Back))
                Other++;
        }
        else
        {
            Inside = FALSE;
            Other += !Near(Pixel, Back);
        }
        for (LONG x = Rect.left + MulDiv(13, Dpi, 96); x < Rect.left + MulDiv(29, Dpi, 96); x++)
        {
            /* Thin smoothed lines hold few pixels of the pure accent, but all of them are clearly blue */
            COLORREF Icon = GetPixel(Screen, x, y);

            Ink += GetBValue(Icon) - GetRValue(Icon) >= 60;
        }
    }
    ReleaseDC(NULL, Screen);
    ok(Lines > 0 && Thick == Lines && Other == 0, "%ls: %ld separators of %ld px together, %ld pixels of other colours\n", Name,
       Lines, Thick, Other);
    ok(Ink >= 200, "%ls: only %ld blue icon pixels\n", Name, Ink);
    keybd_event(VK_ESCAPE, 0, 0, 0);
    keybd_event(VK_ESCAPE, 0, KEYEVENTF_KEYUP, 0);
    Sleep(500);
    ok(!IsWindow(Menu) || !IsWindowVisible(Menu), "%ls: Escape left the menu open\n", Name);
}

START_TEST(lntsabmenu)
{
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    HRESULT (WINAPI *pApply)(PCWSTR) = Engine ? (PVOID)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    LNTMENUMETRICS Metrics = { sizeof(Metrics) };

    if (!pApply || !FindWindowW(L"Progman", NULL))
    {
        skip("No theme engine or no desktop\n");
        return;
    }
    ok(pApply(L"org.libernt.sab") == S_OK, "Sab was not applied\n");
    Sleep(4000);
    CheckDesktopMenu(L"Sab", RGB(0xF7, 0xF9, 0xFC), RGB(0xCB, 0xD3, 0xDE), RGB(0xE1, 0xE7, 0xEE), RGB(0x01, 0x61, 0xB6));
    ok(pApply(L"org.libernt.sabdark") == S_OK, "Sab Dark was not applied\n");
    Sleep(4000);
    CheckDesktopMenu(L"Sab Dark", RGB(0x2C, 0x34, 0x3F), RGB(0x4D, 0x57, 0x63), RGB(0x3A, 0x43, 0x4F), RGB(0x72, 0xAA, 0xEE));
    ok(pApply(L"org.libernt.earzu") == S_OK, "Earzu was not applied\n");
    ok(SystemParametersInfoW(SPI_GETLNTMENUMETRICS, 0, &Metrics, 0) && Metrics.iPadding == 4 && !Metrics.iItemTint &&
           !Metrics.ulBorder && !Metrics.ulSeparator && !Metrics.ulShortcut && !Metrics.ulIcon,
       "Earzu after Sab keeps padding %d, tint %d, colours 0x%lx 0x%lx 0x%lx 0x%lx\n", Metrics.iPadding, Metrics.iItemTint,
       Metrics.ulBorder, Metrics.ulSeparator, Metrics.ulShortcut, Metrics.ulIcon);
}

/* A pop-up of the taskbar: 16 px corners, a 1 px line, 12 px from the edge of the display and from the bar */
static HWND
CheckPanel(PCWSTR Name, PCWSTR Class, BOOL Layered, LONG Width, LONG Height, COLORREF Border, COLORREF Back)
{
    HWND Window = WaitVisible(Class), Bar = FindWindowW(L"Shell_TrayWnd", NULL);
    LONG Dpi = GetDpiForSystem();
    RECT Rect, BarRect;
    HDC Screen;

    ok(Window != NULL, "%ls: %ls did not open\n", Name, Class);
    if (!Window)
        return NULL;
    Sleep(1200);
    GetWindowRect(Window, &Rect);
    GetWindowRect(Bar, &BarRect);
    ok(Layered || (ULONG_PTR)GetPropW(Window, DWM_PROP_CORNER_RADIUS) == (ULONG_PTR)MulDiv(16, Dpi, 96), "%ls: %ls has radius %Iu\n",
       Name, Class, (SIZE_T)GetPropW(Window, DWM_PROP_CORNER_RADIUS));
    ok(Rect.right - Rect.left == MulDiv(Width, Dpi, 96) && (!Height || Rect.bottom - Rect.top == MulDiv(Height, Dpi, 96)),
       "%ls: %ls is %ldx%ld\n", Name, Class, Rect.right - Rect.left, Rect.bottom - Rect.top);
    ok(BarRect.right - Rect.right == MulDiv(12, Dpi, 96) && (!Height || BarRect.top - Rect.bottom == MulDiv(12, Dpi, 96)),
       "%ls: %ls ends %ld,%ld px before the edge and the bar\n", Name, Class, BarRect.right - Rect.right,
       BarRect.top - Rect.bottom);
    Screen = GetDC(NULL);
    ok(Near(GetPixel(Screen, Rect.left, (Rect.top + Rect.bottom) / 2), Border), "%ls: the line of %ls is 0x%06lx\n", Name, Class,
       GetPixel(Screen, Rect.left, (Rect.top + Rect.bottom) / 2));
    ok(Near(GetPixel(Screen, Rect.left + MulDiv(5, Dpi, 96), (Rect.top + Rect.bottom) / 2), Back), "%ls: %ls is 0x%06lx\n", Name,
       Class, GetPixel(Screen, Rect.left + MulDiv(5, Dpi, 96), (Rect.top + Rect.bottom) / 2));
    ReleaseDC(NULL, Screen);
    return Window;
}

static BOOL
HasNetworkAdapter(VOID)
{
    HMODULE Module = LoadLibraryW(L"iphlpapi.dll");
    DWORD (WINAPI *pCount)(PDWORD) = Module ? (PVOID)GetProcAddress(Module, "GetNumberOfInterfaces") : NULL;
    DWORD Count = 0;

    /* The loopback interface is always there */
    return pCount && pCount(&Count) == NO_ERROR && Count > 1;
}

static VOID
CheckPanels(PCWSTR Name, COLORREF Border, COLORREF Back, COLORREF Tile, COLORREF Accent)
{
    LONG Dpi = GetDpiForSystem(), Cards = 0, Blue = 0;
    HWND Bar = FindWindowW(L"Shell_TrayWnd", NULL), Window;
    RECT Rect, BarRect;
    HDC Screen;

    GetWindowRect(Bar, &BarRect);
    /* The quick settings button is left of the clock, the clock left of the bell */
    ClickAt(BarRect.right - MulDiv(150, Dpi, 96), (BarRect.top + BarRect.bottom) / 2);
    Window = CheckPanel(Name, L"TrayQuickSettingsFlyout", FALSE, 384, 0, Border, Back);
    if (Window)
    {
        GetWindowRect(Window, &Rect);
        Screen = GetDC(NULL);
        for (LONG y = Rect.top; y < Rect.bottom; y += 2)
        {
            Cards += Near(GetPixel(Screen, Rect.left + MulDiv(16, Dpi, 96), y), Tile);
            Blue += Near(GetPixel(Screen, Rect.left + MulDiv(70, Dpi, 96), y), Accent);
        }
        ReleaseDC(NULL, Screen);
        ok(Cards >= 60, "%ls: only %ld card pixels in quick settings\n", Name, Cards);
        ok(Blue >= 8, "%ls: only %ld slider pixels in the accent colour\n", Name, Blue);
    }
    /* Volume and network share one window; each is as high as its list */
    for (LONG Offset = 183; Offset <= 218; Offset += 35)
    {
        if (Offset == 218 && !HasNetworkAdapter())
        {
            skip("No network adapter, so no network icon\n");
            break;
        }
        ClickAt(BarRect.right - MulDiv(Offset, Dpi, 96), (BarRect.top + BarRect.bottom) / 2);
        Window = CheckPanel(Name, L"PlasmaSystemTray", TRUE, 360, 0, Border, Back);
        if (Window)
        {
            GetWindowRect(Window, &Rect);
            ok(BarRect.top - Rect.bottom == MulDiv(12, Dpi, 96) && Rect.bottom - Rect.top < MulDiv(420, Dpi, 96),
               "%ls: the panel at %ld is %ld px high, %ld px above the bar\n", Name, Offset, Rect.bottom - Rect.top,
               BarRect.top - Rect.bottom);
        }
        keybd_event(VK_ESCAPE, 0, 0, 0);
        keybd_event(VK_ESCAPE, 0, KEYEVENTF_KEYUP, 0);
        Sleep(800);
    }
    ClickAt(BarRect.right - MulDiv(90, Dpi, 96), (BarRect.top + BarRect.bottom) / 2);
    CheckPanel(Name, L"TrayCalendar", FALSE, 348, 363, Border, Back);
    CheckPanel(Name, L"TrayNotificationCenter", FALSE, 348, 0, Border, Back);
    keybd_event(VK_ESCAPE, 0, 0, 0);
    keybd_event(VK_ESCAPE, 0, KEYEVENTF_KEYUP, 0);
    Sleep(800);
}

START_TEST(lntsabpanels)
{
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    HRESULT (WINAPI *pApply)(PCWSTR) = Engine ? (PVOID)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    HRESULT (WINAPI *pPanel)(PLNT_PANEL_COLORS) = Engine ? (PVOID)GetProcAddress(Engine, "LntThemeGetPanelColors") : NULL;
    LNT_PANEL_COLORS Panel;

    if (!pApply || !pPanel || !FindWindowW(L"Shell_TrayWnd", NULL))
    {
        skip("No theme engine or no taskbar\n");
        return;
    }
    ok(pApply(L"org.libernt.sab") == S_OK, "Sab was not applied\n");
    ok(pPanel(&Panel) == S_OK && Panel.Back == RGB(0xF7, 0xF9, 0xFC) && Panel.Tile == RGB(0xFF, 0xFF, 0xFF) && Panel.Line == RGB(0xD6, 0xDE, 0xE8) &&
           Panel.Hover == RGB(0xE6, 0xED, 0xF6), "Sab has other panel colours\n");
    Sleep(4000);
    CheckPanels(L"Sab", RGB(0xCB, 0xD3, 0xDE), RGB(0xF7, 0xF9, 0xFC), RGB(0xFF, 0xFF, 0xFF), RGB(0x01, 0x61, 0xB6));
    ok(pApply(L"org.libernt.sabdark") == S_OK, "Sab Dark was not applied\n");
    Sleep(4000);
    CheckPanels(L"Sab Dark", RGB(0x4D, 0x57, 0x63), RGB(0x26, 0x2D, 0x36), RGB(0x30, 0x39, 0x45), RGB(0x72, 0xAA, 0xEE));
    ok(pApply(L"org.libernt.earzu") == S_OK, "Earzu was not applied\n");
    ok(pPanel(&Panel) == S_FALSE, "Earzu has panel colours\n");
}

START_TEST(lntsabpower)
{
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    HRESULT (WINAPI *pApply)(PCWSTR) = Engine ? (PVOID)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;

    if (!pApply)
    {
        skip("No theme engine\n");
        return;
    }
    ok(pApply(L"org.libernt.sab") == S_OK, "Sab was not applied\n");
    Sleep(4000);
    CheckPowerMenu(L"Sab", RGB(0xF7, 0xF9, 0xFC));
    ok(pApply(L"org.libernt.sabdark") == S_OK, "Sab Dark was not applied\n");
    Sleep(4000);
    CheckPowerMenu(L"Sab Dark", RGB(0x2C, 0x34, 0x3F));
}

START_TEST(lntsabshell)
{
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    HRESULT (WINAPI *pApply)(PCWSTR) = Engine ? (PVOID)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;

    if (!pApply)
    {
        skip("No theme engine\n");
        return;
    }
    CoInitialize(NULL);
    ok(pApply(L"org.libernt.earzu") == S_OK, "Earzu was not applied\n");
    CheckShellFolder(L"Earzu", FALSE, RGB(0xFF, 0xD3, 0x61));
    ok(pApply(L"org.libernt.sab") == S_OK, "Sab was not applied\n");
    CheckShellFolder(L"Sab", TRUE, RGB(0xFF, 0xD3, 0x61));
    ok(pApply(L"org.libernt.sabdark") == S_OK, "Sab Dark was not applied\n");
    CheckShellFolder(L"Sab Dark", TRUE, RGB(0x9B, 0x69, 0x06));
    ok(pApply(L"org.libernt.earzu") == S_OK, "Earzu was not applied\n");
    CheckShellFolder(L"Earzu again", FALSE, RGB(0x9B, 0x69, 0x06));
    CoUninitialize();
}

START_TEST(lntsabbar)
{
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    HRESULT (WINAPI *pApply)(PCWSTR) = Engine ? (PVOID)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    HWND Before = FindWindowW(L"Shell_TrayWnd", NULL), Cabinet = NULL, Clock;
    WCHAR Path[MAX_PATH];

    if (!pApply || !Before)
    {
        skip("No theme engine or no taskbar\n");
        return;
    }
    ok(pApply(L"org.libernt.sab") == S_OK, "Sab was not applied\n");
    ExpandEnvironmentStringsW(L"%SystemRoot%", Path, ARRAYSIZE(Path));
    ShellExecuteW(NULL, L"open", L"explorer.exe", Path, NULL, SW_SHOWNORMAL);
    for (INT i = 0; i < 40 && !Cabinet; i++)
    {
        Sleep(500);
        EnumWindows(CabinetVisible, (LPARAM)&Cabinet);
    }
    ok(Cabinet != NULL, "File Explorer did not open\n");
    Sleep(4000);
    CheckSabBar(L"Sab", Cabinet, RGB(1, 97, 182));
    /* File Explorer's button has the folder of the theme: a yellow area in an
       amber line, of which few pixels are free of blending */
    ok(CountBarPixels(RGB(0xA8, 0x6F, 0x00)) >= 8 && CountBarPixels(RGB(0xFF, 0xD3, 0x61)) >= 80,
       "Sab: the folder has %u and %u pixels\n", CountBarPixels(RGB(0xA8, 0x6F, 0x00)),
       CountBarPixels(RGB(0xFF, 0xD3, 0x61)));
    ok(pApply(L"org.libernt.sabdark") == S_OK, "Sab Dark was not applied\n");
    Sleep(5000);
    CheckSabBar(L"Sab Dark", Cabinet, RGB(114, 170, 238));
    ok(CountBarPixels(RGB(0xFF, 0xCE, 0x4F)) >= 8 && CountBarPixels(RGB(0x9B, 0x69, 0x06)) >= 80,
       "Sab Dark: the folder has %u and %u pixels\n", CountBarPixels(RGB(0xFF, 0xCE, 0x4F)),
       CountBarPixels(RGB(0x9B, 0x69, 0x06)));

    /* A theme with a floating dock gets its own panel for the notification area back */
    ok(pApply(L"org.libernt.earzu") == S_OK, "Earzu was not applied\n");
    Sleep(5000);
    Clock = FindTrayWindow(L"TrayClockWClass");
    ok(Clock && !IsChild(FindWindowW(L"Shell_TrayWnd", NULL), Clock), "Earzu: the clock stayed in the bar\n");
    ok(FindWindowW(L"Shell_TrayWnd", NULL) == Before, "Explorer ended while the themes changed\n");
    if (Cabinet)
        PostMessageW(Cabinet, WM_CLOSE, 0, 0);
}
