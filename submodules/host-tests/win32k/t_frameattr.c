/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Frame attributes of a composed window: colors, layer flags, corners, chrome, resize borders, backdrop, caption buttons
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/frameattr.c"
#include <hostrt.h>
#include "unscaled.h"
#include <string.h>

#define FRAME_INSET 4
#define ICON ((HICON)(ULONG_PTR)0x777)
#define TITLED_STYLE (WS_OVERLAPPEDWINDOW | WS_VISIBLE)

typedef struct _TEST_PROP
{
    PW32K_WINDOW Window;
    PCWSTR Name;
    ULONG_PTR Value;
} TEST_PROP;

static LONG LockDepth;
static BOOLEAN ThemeActive = TRUE;
static UINT CloseState;
static TEST_PROP Props[32];
static ULONG PropCount;
static PW32K_WINDOW Foreground;
static ULONG Dpi = USER_DEFAULT_SCREEN_DPI;
static W32K_WINDOW Main, Popup, Other;
static W32K_REDIRECTION Redirection;
static WCHAR Title[] = L"Ab";
static int RegionObject;

BOOLEAN NTAPI W32kIsUserLockedExclusive(VOID) { return LockDepth > 0; }
BOOLEAN NTAPI W32kIsUserLocked(VOID) { return LockDepth > 0; }

BOOLEAN NTAPI W32kIsThemeActive(VOID) { return ThemeActive; }

UINT W32kGetMenuState(HMENU Handle, UINT Id, UINT Flags)
{
    HOST_CHECK(LockDepth == 1 && Handle == Main.SystemMenu && Id == SC_CLOSE && Flags == MF_BYCOMMAND);
    return CloseState;
}

PW32K_WINDOW W32kGetForegroundWindow(VOID)
{
    HOST_CHECK(LockDepth == 1);
    return Foreground;
}

ULONG NTAPI W32kGetMonitorDpiLocked(HMONITOR Monitor)
{
    HOST_CHECK(LockDepth == 1 && Monitor == NULL);
    return Dpi;
}

BOOLEAN NTAPI W32kGetMonitorRectsLocked(const RECT *Rect, ULONG Flags, PRECT Monitor, PRECT Work)
{
    HOST_CHECK(LockDepth == 1 && Flags == MONITOR_DEFAULTTONEAREST);
    HOST_CHECK(Rect == &Main.WindowRect);
    Monitor->left = 0;
    Monitor->top = 0;
    Monitor->right = 1920;
    Monitor->bottom = 1080;
    Work->left = 0;
    Work->top = 0;
    Work->right = 1920;
    Work->bottom = 1040;
    return TRUE;
}

LONG NTAPI W32kGetSystemMetric(INT Index)
{
    switch (Index)
    {
        case SM_CYCAPTION:
            return 23;
        case SM_CYSMCAPTION:
            return 17;
        case SM_CXBORDER:
        case SM_CYBORDER:
            return 1;
    }
    HOST_CHECK_MSG(FALSE, "unexpected metric %d", Index);
    return 0;
}

VOID W32kNcInsideRect(PW32K_WINDOW Window, PRECT Rect)
{
    HOST_CHECK(LockDepth == 1);
    Rect->left = FRAME_INSET;
    Rect->top = FRAME_INSET;
    Rect->right = Window->WindowRect.right - Window->WindowRect.left - FRAME_INSET;
    Rect->bottom = Window->WindowRect.bottom - Window->WindowRect.top - FRAME_INSET;
}

HICON W32kNcIcon(PW32K_WINDOW Window, BOOLEAN LoadDefault)
{
    HOST_CHECK_MSG(!LoadDefault, "the frame loads the default icon through user mode");
    return Window->Icon;
}

static BOOLEAN SameName(PCWSTR First, PCWSTR Second)
{
    while (*First != UNICODE_NULL && *First == *Second)
    {
        First++;
        Second++;
    }
    return *First == *Second;
}

HANDLE W32kGetPropertyByName(PW32K_WINDOW Window, PCWSTR Name)
{
    ULONG Index;

    HOST_CHECK_MSG(LockDepth == 1, "a frame property is read without the user lock");
    for (Index = 0; Index < PropCount; Index++)
    {
        if (Props[Index].Window == Window && SameName(Props[Index].Name, Name))
            return (HANDLE)Props[Index].Value;
    }
    return NULL;
}

static VOID PutProp(PW32K_WINDOW Window, PCWSTR Name, ULONG_PTR Value)
{
    ULONG Index;

    for (Index = 0; Index < PropCount; Index++)
    {
        if (Props[Index].Window == Window && SameName(Props[Index].Name, Name))
        {
            Props[Index].Value = Value;
            return;
        }
    }
    HOST_CHECK(PropCount < ARRAYSIZE(Props));
    Props[PropCount].Window = Window;
    Props[PropCount].Name = Name;
    Props[PropCount].Value = Value;
    PropCount++;
}

static VOID SetRect4(PRECT Rect, LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    Rect->left = Left;
    Rect->top = Top;
    Rect->right = Right;
    Rect->bottom = Bottom;
}

static VOID Reset(VOID)
{
    ThemeActive = TRUE;
    CloseState = 0;
    Main.SystemMenu = NULL;
    PropCount = 0;
    Foreground = NULL;
    Dpi = USER_DEFAULT_SCREEN_DPI;
    Main.Style = TITLED_STYLE;
    Main.ExStyle = WS_EX_WINDOWEDGE;
    SetRect4(&Main.WindowRect, 100, 100, 500, 400);
    SetRect4(&Main.ClientRect, 104, 131, 496, 396);
    Main.WindowRegion = NULL;
    Main.Icon = ICON;
    RtlInitUnicodeString(&Main.Text, Title);
    Popup.Style = WS_POPUP | WS_BORDER | WS_VISIBLE;
    Popup.ExStyle = 0;
    SetRect4(&Popup.WindowRect, 10, 10, 110, 60);
    SetRect4(&Popup.ClientRect, 11, 11, 109, 59);
    Popup.Icon = NULL;
}

static DWM_WIN Fill(PW32K_WINDOW Window)
{
    DWM_WIN Out;

    RtlZeroMemory(&Out, sizeof(Out));
    Out.cx = Window->WindowRect.right - Window->WindowRect.left;
    Out.cy = Window->WindowRect.bottom - Window->WindowRect.top;
    Out.ClientX = Window->ClientRect.left - Window->WindowRect.left;
    Out.ClientY = Window->ClientRect.top - Window->WindowRect.top;
    Out.ClientWidth = Window->ClientRect.right - Window->ClientRect.left;
    Out.ClientHeight = Window->ClientRect.bottom - Window->ClientRect.top;
    Redirection.Window = Window;
    LockDepth = 1;
    W32kFillFrameAttributes(&Redirection, &Out);
    LockDepth = 0;
    return Out;
}

static BOOLEAN RectIs(const RECTL *Rect, LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    return Rect->left == Left && Rect->top == Top && Rect->right == Right && Rect->bottom == Bottom;
}

static VOID TestColors(VOID)
{
    DWM_WIN Out;

    Reset();
    Out = Fill(&Main);
    HOST_CHECK(Out.CaptionColor == DWM_COLOR_DEFAULT && Out.BorderColor == DWM_COLOR_DEFAULT &&
               Out.TextColor == DWM_COLOR_DEFAULT);
    PutProp(&Main, DWM_PROP_CAPTION_COLOR, DWM_COLOR_PROP_RGB_BIT | 0x123456);
    PutProp(&Main, DWM_PROP_BORDER_COLOR, DWM_COLOR_NONE);
    PutProp(&Main, DWM_PROP_TEXT_COLOR, 5);
    Out = Fill(&Main);
    HOST_CHECK_MSG(Out.CaptionColor == 0x123456, "caption color %08lx", (unsigned long)Out.CaptionColor);
    HOST_CHECK(Out.BorderColor == DWM_COLOR_NONE);
    HOST_CHECK_MSG(Out.TextColor == DWM_COLOR_DEFAULT, "a color without its RGB bit is not the default");
}

static VOID TestLayerFlags(VOID)
{
    DWM_WIN Out;

    Reset();
    Out = Fill(&Main);
    HOST_CHECK_MSG(Out.LayerFlags == DWM_WINDOW_NC_SHADOW, "layer flags %08lx", (unsigned long)Out.LayerFlags);
    Foreground = &Main;
    PutProp(&Main, DWM_PROP_IMMERSIVE_DARK_MODE, 1);
    PutProp(&Main, DWM_PROP_SHEET_OF_GLASS, 1);
    Out = Fill(&Main);
    HOST_CHECK_MSG(Out.LayerFlags == (DWM_WINDOW_NC_SHADOW | DWM_WINDOW_ACTIVE | DWM_WINDOW_DARK),
                   "sheet of glass with a frame is premultiplied, or the active or dark window is not marked");
    Foreground = &Other;
    Main.Style |= WS_MAXIMIZE;
    Out = Fill(&Main);
    HOST_CHECK_MSG(Out.LayerFlags == DWM_WINDOW_DARK, "a maximized or inactive window keeps its shadow or active state");

    PutProp(&Popup, DWM_PROP_SHEET_OF_GLASS, 1);
    Popup.ClientRect = Popup.WindowRect;
    Out = Fill(&Popup);
    HOST_CHECK(Out.LayerFlags == DWM_WINDOW_PREMULTIPLIED_ALPHA);
}

static VOID TestCorners(VOID)
{
    DWM_WIN Out;

    Reset();
    Out = Fill(&Main);
    HOST_CHECK_MSG(Out.CornerRadius == 0, "a caption uxtheme left unthemed is rounded");
    PutProp(&Main, DWM_PROP_THEMED_FRAME, 1);
    Out = Fill(&Main);
    HOST_CHECK(Out.CornerRadius == DWM_CORNER_RADIUS_96);
    Dpi = 144;
    Out = Fill(&Main);
    HOST_CHECK_MSG(Out.CornerRadius == 10, "radius %lu at 144 DPI", (unsigned long)Out.CornerRadius);
    PutProp(&Main, DWM_PROP_WINDOW_CORNER_PREFERENCE, DWM_CORNER_ROUNDSMALL);
    Out = Fill(&Main);
    HOST_CHECK(Out.CornerRadius == 6);
    Dpi = USER_DEFAULT_SCREEN_DPI;
    PutProp(&Main, DWM_PROP_WINDOW_CORNER_PREFERENCE, DWM_CORNER_DONOTROUND);
    Out = Fill(&Main);
    HOST_CHECK(Out.CornerRadius == 0);
    PutProp(&Main, DWM_PROP_CORNER_RADIUS, 12);
    Out = Fill(&Main);
    HOST_CHECK_MSG(Out.CornerRadius == 12, "an explicit radius loses to the preference");
    PutProp(&Main, DWM_PROP_CORNER_RADIUS, DWM_CORNER_RADIUS_MAX + 1);
    PutProp(&Main, DWM_PROP_WINDOW_CORNER_PREFERENCE, DWM_CORNER_DEFAULT);
    Out = Fill(&Main);
    HOST_CHECK(Out.CornerRadius == DWM_CORNER_RADIUS_96);
    Main.WindowRegion = (PW32K_RGN)&RegionObject;
    Out = Fill(&Main);
    HOST_CHECK_MSG(Out.CornerRadius == 0, "a shaped window is rounded");
    Main.WindowRegion = NULL;
    Main.Style |= WS_MINIMIZE;
    Out = Fill(&Main);
    HOST_CHECK(Out.CornerRadius == 0);
    Main.Style &= ~WS_MINIMIZE;
    PutProp(&Main, DWM_PROP_WINDOW_CORNER_PREFERENCE, DWM_CORNER_ROUND);
    PutProp(&Main, DWM_PROP_THEMED_FRAME, 0);
    Out = Fill(&Main);
    HOST_CHECK_MSG(Out.CornerRadius == 0, "a classic caption is rounded on request");

    Out = Fill(&Popup);
    HOST_CHECK(Out.CornerRadius == 0);
    PutProp(&Popup, DWM_PROP_WINDOW_CORNER_PREFERENCE, DWM_CORNER_ROUND);
    Out = Fill(&Popup);
    HOST_CHECK(Out.CornerRadius == DWM_CORNER_RADIUS_96);
    PutProp(&Popup, DWM_PROP_SHEET_OF_GLASS, 1);
    Popup.ClientRect = Popup.WindowRect;
    Out = Fill(&Popup);
    HOST_CHECK_MSG(Out.CornerRadius == 0, "a premultiplied window is rounded");
}

static VOID TestChrome(VOID)
{
    const ULONG Themed = DWM_CHROME_THEMED | DWM_CHROME_SYSMENU | DWM_CHROME_HAS_CAPTION | DWM_CHROME_DWM_CAPTION |
                         DWM_CHROME_HAS_BORDER | DWM_CHROME_DWM_FRAME | DWM_CHROME_KEEP_RESIZE_BORDERS;
    ULONG Stamp;
    DWM_WIN Out;

    Reset();
    PutProp(&Main, DWM_PROP_THEMED_FRAME, 1);
    Out = Fill(&Main);
    HOST_CHECK_MSG(Out.ChromeFlags == Themed, "themed chrome %08lx", (unsigned long)Out.ChromeFlags);
    HOST_CHECK(Out.FrameBorderX == FRAME_INSET && Out.FrameBorderY == FRAME_INSET);
    HOST_CHECK_MSG(Out.CaptionHeight == FRAME_INSET + 23, "caption height %ld", (long)Out.CaptionHeight);
    HOST_CHECK(Out.IconHandle == (ULONGLONG)(ULONG_PTR)ICON);
    Stamp = Out.TitleStamp;
    HOST_CHECK_MSG(Stamp != 0 && (Stamp & 1), "the title is not stamped");
    Title[1] = L'c';
    Out = Fill(&Main);
    HOST_CHECK_MSG(Out.TitleStamp != Stamp && (Out.TitleStamp & 1), "a new title keeps its stamp");
    Title[1] = L'b';
    Main.Text.Length = 0;
    Out = Fill(&Main);
    HOST_CHECK(Out.TitleStamp == 0);
    RtlInitUnicodeString(&Main.Text, Title);

    PutProp(&Main, DWM_PROP_BORDER_COLOR, DWM_COLOR_NONE);
    Out = Fill(&Main);
    HOST_CHECK_MSG(Out.ChromeFlags == (Themed & ~DWM_CHROME_HAS_BORDER), "a window without a border color has a border");
    PutProp(&Main, DWM_PROP_BORDER_COLOR, 0);

    Main.ExStyle |= WS_EX_TOOLWINDOW;
    Out = Fill(&Main);
    HOST_CHECK(Out.ChromeFlags == (Themed | DWM_CHROME_TOOLWINDOW) && Out.CaptionHeight == FRAME_INSET + 17);
    HOST_CHECK_MSG(Out.IconHandle == 0, "a tool window caption shows an icon");
    Main.ExStyle = WS_EX_WINDOWEDGE | WS_EX_LAYOUTRTL;
    Out = Fill(&Main);
    HOST_CHECK(Out.ChromeFlags == (Themed | DWM_CHROME_RTL_LAYOUT));
    Main.ExStyle = WS_EX_WINDOWEDGE;
    PutProp(&Main, DWM_PROP_NC_RTL_LAYOUT, 1);
    Out = Fill(&Main);
    HOST_CHECK(Out.ChromeFlags == (Themed | DWM_CHROME_RTL_LAYOUT));
    PutProp(&Main, DWM_PROP_NC_RTL_LAYOUT, 0);

    Main.ClientRect.top = 110;
    Out = Fill(&Main);
    HOST_CHECK_MSG(Out.CaptionHeight == 10 &&
                       Out.ChromeFlags == (DWM_CHROME_THEMED | DWM_CHROME_SYSMENU | DWM_CHROME_HAS_CAPTION |
                                           DWM_CHROME_HAS_BORDER | DWM_CHROME_KEEP_RESIZE_BORDERS),
                   "a caption shorter than the caption bar is drawn by the compositor");
    HOST_CHECK(Out.TitleStamp == 0 && Out.IconHandle == 0);
    Main.ClientRect.top = 131;

    PutProp(&Main, DWM_PROP_NC_RENDERING_POLICY, DWM_NC_RENDERING_DISABLED);
    Out = Fill(&Main);
    HOST_CHECK_MSG(Out.ChromeFlags == (DWM_CHROME_THEMED | DWM_CHROME_SYSMENU | DWM_CHROME_KEEP_RESIZE_BORDERS) &&
                       Out.CaptionHeight == 0 && Out.FrameBorderX == 0,
                   "a window with non-client rendering disabled keeps its frame");
    PutProp(&Main, DWM_PROP_NC_RENDERING_POLICY, 0);

    Main.Style |= WS_MINIMIZE;
    Out = Fill(&Main);
    HOST_CHECK(Out.ChromeFlags == (DWM_CHROME_THEMED | DWM_CHROME_SYSMENU) && Out.CaptionHeight == 0);
    Main.Style = TITLED_STYLE | WS_MAXIMIZE;
    SetRect4(&Main.WindowRect, -4, -4, 1924, 1044);
    SetRect4(&Main.ClientRect, 0, 23, 1920, 1040);
    Out = Fill(&Main);
    HOST_CHECK_MSG(Out.ChromeFlags == (DWM_CHROME_THEMED | DWM_CHROME_SYSMENU | DWM_CHROME_MAXIMIZED |
                                       DWM_CHROME_HAS_CAPTION | DWM_CHROME_DWM_CAPTION | DWM_CHROME_DWM_FRAME),
                   "maximized chrome %08lx", (unsigned long)Out.ChromeFlags);

    Reset();
    Out = Fill(&Main);
    HOST_CHECK_MSG(Out.ChromeFlags == (DWM_CHROME_SYSMENU | DWM_CHROME_HAS_CAPTION | DWM_CHROME_KEEP_RESIZE_BORDERS),
                   "unthemed chrome %08lx", (unsigned long)Out.ChromeFlags);
    HOST_CHECK(Out.TitleStamp == 0 && Out.IconHandle == 0);
    PutProp(&Main, DWM_PROP_BORDER_COLOR, DWM_COLOR_PROP_RGB_BIT | 0xFF);
    Out = Fill(&Main);
    HOST_CHECK_MSG(Out.ChromeFlags & DWM_CHROME_HAS_BORDER, "a border color does not draw a border");
    PutProp(&Main, DWM_PROP_BORDER_COLOR, 0);
    Main.ExStyle |= WS_EX_NOREDIRECTIONBITMAP;
    Out = Fill(&Main);
    HOST_CHECK_MSG(Out.ChromeFlags == (DWM_CHROME_NO_REDIRECTION | DWM_CHROME_SYSMENU | DWM_CHROME_HAS_CAPTION |
                                       DWM_CHROME_DWM_CAPTION | DWM_CHROME_HAS_BORDER | DWM_CHROME_DWM_FRAME |
                                       DWM_CHROME_KEEP_RESIZE_BORDERS),
                   "the compositor does not draw the frame of a window without a bitmap");
    HOST_CHECK(Out.TitleStamp != 0 && Out.IconHandle == (ULONGLONG)(ULONG_PTR)ICON);

    Out = Fill(&Popup);
    HOST_CHECK_MSG(Out.ChromeFlags == 0 && Out.FrameBorderX == FRAME_INSET && Out.CaptionHeight == 0,
                   "popup chrome %08lx", (unsigned long)Out.ChromeFlags);
}

static VOID TestResizeBorders(VOID)
{
    DWM_WIN Out;

    Reset();
    Out = Fill(&Main);
    HOST_CHECK_MSG(Out.ResizeBorderLeft == 3 && Out.ResizeBorderRight == 3 && Out.ResizeBorderBottom == 3 &&
                       Out.ResizeBorderTop == 0,
                   "resize borders %ld %ld %ld %ld", (long)Out.ResizeBorderLeft, (long)Out.ResizeBorderTop,
                   (long)Out.ResizeBorderRight, (long)Out.ResizeBorderBottom);
    PutProp(&Main, DWM_PROP_RESIZE_ONLY_FRAME, 1);
    Out = Fill(&Main);
    HOST_CHECK(Out.ResizeBorderLeft == 4 && Out.ResizeBorderRight == 4 && Out.ResizeBorderBottom == 4 &&
               Out.ResizeBorderTop == 4);
    HOST_CHECK_MSG(!(Out.ChromeFlags & DWM_CHROME_KEEP_RESIZE_BORDERS), "a resize-only frame keeps the drawn borders");
    PutProp(&Main, DWM_PROP_RESIZE_ONLY_FRAME, 0);

    Main.ClientRect = Main.WindowRect;
    Out = Fill(&Main);
    HOST_CHECK(Out.ResizeBorderLeft == 0 && Out.ResizeBorderBottom == 0);
    HOST_CHECK(!(Out.ChromeFlags & DWM_CHROME_KEEP_RESIZE_BORDERS));
    PutProp(&Main, DWM_PROP_CAPTION_STATE, DWM_CAPTION_STATE_VALID);
    Out = Fill(&Main);
    HOST_CHECK_MSG(Out.ChromeFlags & DWM_CHROME_KEEP_RESIZE_BORDERS, "a custom caption loses its resize borders");
    PutProp(&Main, DWM_PROP_CAPTION_STATE, 0);

    Reset();
    Main.Style |= WS_MAXIMIZE;
    SetRect4(&Main.WindowRect, -4, -4, 1924, 1048);
    Out = Fill(&Main);
    HOST_CHECK_MSG(Out.ResizeBorderLeft == 4 && Out.ResizeBorderTop == 4 && Out.ResizeBorderRight == 4 &&
                       Out.ResizeBorderBottom == 8,
                   "a maximized window does not hide what overhangs the work area");

    Reset();
    Main.Style |= WS_MINIMIZE;
    Out = Fill(&Main);
    HOST_CHECK(Out.ResizeBorderLeft == 0 && Out.ResizeBorderRight == 0 && Out.ResizeBorderBottom == 0);
    Out = Fill(&Popup);
    HOST_CHECK(Out.ResizeBorderLeft == 0 && !(Out.ChromeFlags & DWM_CHROME_KEEP_RESIZE_BORDERS));
}

static VOID CheckBackdrop(PW32K_WINDOW Window, ULONG Type, ULONG Opacity, ULONG Color, ULONG Colorization, ULONG Region,
                          const char *What)
{
    DWM_WIN Out = Fill(Window);

    HOST_CHECK_MSG(Out.BackdropType == Type && Out.BackdropOpacity == Opacity && Out.BackdropColor == Color &&
                       Out.BackdropColorization == Colorization && Out.BackdropRegion == Region,
                   "%s: type %lu opacity %lu color %06lx colorization %06lx region %lu", What,
                   (unsigned long)Out.BackdropType, (unsigned long)Out.BackdropOpacity, (unsigned long)Out.BackdropColor,
                   (unsigned long)Out.BackdropColorization, (unsigned long)Out.BackdropRegion);
}

static VOID TestBackdrop(VOID)
{
    DWM_WIN Out;

    Reset();
    CheckBackdrop(&Main, 0, 255, 0, 0, 0, "no backdrop");
    PutProp(&Main, DWM_PROP_SYSTEM_BACKDROP_TYPE, DWM_BACKDROP_MAIN);
    CheckBackdrop(&Main, DWM_BACKDROP_MAIN, 212, RGB(243, 243, 243), RGB(243, 243, 243), DWM_BACKDROP_REGION_NONCLIENT,
                  "light main");
    PutProp(&Main, DWM_PROP_IMMERSIVE_DARK_MODE, 1);
    CheckBackdrop(&Main, DWM_BACKDROP_MAIN, 216, RGB(32, 32, 32), RGB(32, 32, 32), DWM_BACKDROP_REGION_NONCLIENT,
                  "dark main");
    PutProp(&Main, DWM_PROP_SYSTEM_BACKDROP_TYPE, DWM_BACKDROP_TABBED);
    CheckBackdrop(&Main, DWM_BACKDROP_TABBED, 224, RGB(32, 32, 32), RGB(32, 32, 32), DWM_BACKDROP_REGION_NONCLIENT,
                  "dark tabbed");
    PutProp(&Main, DWM_PROP_SYSTEM_BACKDROP_TYPE, DWM_BACKDROP_TRANSIENT);
    CheckBackdrop(&Main, DWM_BACKDROP_TRANSIENT, 196, RGB(44, 44, 44), RGB(44, 44, 44), DWM_BACKDROP_REGION_NONCLIENT,
                  "dark transient");
    PutProp(&Main, DWM_PROP_IMMERSIVE_DARK_MODE, 0);
    CheckBackdrop(&Main, DWM_BACKDROP_TRANSIENT, 204, RGB(249, 249, 249), RGB(249, 249, 249),
                  DWM_BACKDROP_REGION_NONCLIENT, "light transient");
    PutProp(&Main, DWM_PROP_SYSTEM_BACKDROP_TYPE, DWM_BACKDROP_TABBED);
    CheckBackdrop(&Main, DWM_BACKDROP_TABBED, 220, RGB(218, 224, 232), RGB(218, 224, 232),
                  DWM_BACKDROP_REGION_NONCLIENT, "light tabbed");

    PutProp(&Main, DWM_PROP_BACKDROP_COLORIZATION, 0x654322);
    CheckBackdrop(&Main, DWM_BACKDROP_TABBED, 220, RGB(218, 224, 232), RGB(218, 224, 232),
                  DWM_BACKDROP_REGION_NONCLIENT, "colorization without a color");
    PutProp(&Main, DWM_PROP_BACKDROP_OPACITY, 101);
    PutProp(&Main, DWM_PROP_BACKDROP_COLOR, 0x123457);
    CheckBackdrop(&Main, DWM_BACKDROP_TABBED, 100, 0x123456, 0x654321, DWM_BACKDROP_REGION_NONCLIENT, "encoded colors");
    PutProp(&Main, DWM_PROP_BACKDROP_OPACITY, W32K_ENCODED_OPACITY_MAX + 1);
    PutProp(&Main, DWM_PROP_BACKDROP_COLOR, W32K_ENCODED_COLOR_MAX + 1);
    CheckBackdrop(&Main, DWM_BACKDROP_TABBED, 220, RGB(218, 224, 232), RGB(218, 224, 232),
                  DWM_BACKDROP_REGION_NONCLIENT, "values past their range");
    PutProp(&Main, DWM_PROP_BACKDROP_OPACITY, 0);
    PutProp(&Main, DWM_PROP_BACKDROP_COLOR, 0);
    PutProp(&Main, DWM_PROP_BACKDROP_COLORIZATION, 0);

    PutProp(&Main, DWM_PROP_BACKDROP_REGION, DWM_BACKDROP_REGION_WINDOW);
    CheckBackdrop(&Main, DWM_BACKDROP_TABBED, 220, RGB(218, 224, 232), RGB(218, 224, 232), DWM_BACKDROP_REGION_WINDOW,
                  "window region");
    PutProp(&Main, DWM_PROP_BACKDROP_REGION, 5);
    CheckBackdrop(&Main, DWM_BACKDROP_TABBED, 220, RGB(218, 224, 232), RGB(218, 224, 232),
                  DWM_BACKDROP_REGION_NONCLIENT, "unknown region");
    PutProp(&Main, DWM_PROP_BACKDROP_REGION, DWM_BACKDROP_REGION_NONCLIENT);
    PutProp(&Main, DWM_PROP_SHEET_OF_GLASS, 1);
    CheckBackdrop(&Main, DWM_BACKDROP_TABBED, 220, RGB(218, 224, 232), RGB(218, 224, 232), DWM_BACKDROP_REGION_WINDOW,
                  "sheet of glass with an explicit backdrop");
    PutProp(&Main, DWM_PROP_SYSTEM_BACKDROP_TYPE, 0);
    PutProp(&Main, DWM_PROP_UXTHEME_BACKDROP_TYPE, DWM_BACKDROP_TABBED);
    CheckBackdrop(&Main, DWM_BACKDROP_TABBED, 220, RGB(218, 224, 232), RGB(218, 224, 232),
                  DWM_BACKDROP_REGION_NONCLIENT, "sheet of glass with the theme's backdrop");
    PutProp(&Main, DWM_PROP_BACKDROP_REGION, 0);
    CheckBackdrop(&Main, DWM_BACKDROP_TABBED, 220, RGB(218, 224, 232), RGB(218, 224, 232), DWM_BACKDROP_REGION_WINDOW,
                  "sheet of glass alone");
    PutProp(&Main, DWM_PROP_SHEET_OF_GLASS, 0);
    PutProp(&Main, DWM_PROP_SYSTEM_BACKDROP_TYPE, DWM_BACKDROP_NONE);
    CheckBackdrop(&Main, 0, 255, 0, 0, 0, "no backdrop requested over the theme's");
    PutProp(&Main, DWM_PROP_SYSTEM_BACKDROP_TYPE, 7);
    CheckBackdrop(&Main, DWM_BACKDROP_TABBED, 220, RGB(218, 224, 232), RGB(218, 224, 232),
                  DWM_BACKDROP_REGION_NONCLIENT, "unknown type");
    PutProp(&Main, DWM_PROP_MICA_EFFECT, 1);
    CheckBackdrop(&Main, DWM_BACKDROP_MAIN, 212, RGB(243, 243, 243), RGB(243, 243, 243), DWM_BACKDROP_REGION_NONCLIENT,
                  "mica effect");

    PutProp(&Main, DWM_PROP_CONTENT_BACKDROP, 9);
    PutProp(&Main, DWM_PROP_BACKDROP_NC_EXTEND, 11);
    PutProp(&Main, DWM_PROP_BACKDROP_NC_EXTEND_LEFT, DWM_MAX_NC_EXTEND + 2);
    PutProp(&Main, DWM_PROP_BACKDROP_NC_EXTEND_RIGHT, 21);
    PutProp(&Main, DWM_PROP_BACKDROP_GLASS, DWM_BACKDROP_GLASS(30, 150));
    Out = Fill(&Main);
    HOST_CHECK(Out.ContentBackdrop == 1 && Out.BackdropNcExtend == 10 && Out.BackdropNcExtendLeft == 0);
    HOST_CHECK_MSG(Out.BackdropNcExtendRight == 0, "the right extension shows without frame alpha");
    HOST_CHECK(Out.BackdropGlass == DWM_BACKDROP_GLASS(30, 150));

    Reset();
    Main.ExStyle |= WS_EX_NOREDIRECTIONBITMAP;
    CheckBackdrop(&Main, DWM_BACKDROP_MAIN, 212, RGB(243, 243, 243), RGB(243, 243, 243), DWM_BACKDROP_REGION_NONCLIENT,
                  "caption of a window without a bitmap");
    PutProp(&Main, DWM_PROP_CAPTION_COLOR, DWM_COLOR_PROP_RGB_BIT | 0x10);
    CheckBackdrop(&Main, 0, 255, 0, 0, 0, "colored caption of a window without a bitmap");
    PutProp(&Main, DWM_PROP_CAPTION_COLOR, 0);
    PutProp(&Main, DWM_PROP_SYSTEM_BACKDROP_TYPE, DWM_BACKDROP_NONE);
    CheckBackdrop(&Main, 0, 255, 0, 0, 0, "no backdrop for a window without a bitmap");
}

static VOID TestExtension(VOID)
{
    DWM_WIN Out;

    Reset();
    PutProp(&Main, DWM_PROP_THEMED_FRAME, 1);
    Main.ClientRect.top = 110;
    PutProp(&Main, DWM_PROP_FRAME_ALPHA, 1);
    PutProp(&Main, DWM_PROP_BACKDROP_NC_EXTEND, 21);
    PutProp(&Main, DWM_PROP_BACKDROP_NC_EXTEND_LEFT, 31);
    PutProp(&Main, DWM_PROP_BACKDROP_NC_EXTEND_RIGHT, 41);
    PutProp(&Main, DWM_PROP_BACKDROP_NC_EXTEND_BOTTOM, 51);
    Out = Fill(&Main);
    HOST_CHECK(Out.LayerFlags & DWM_WINDOW_FRAME_ALPHA);
    HOST_CHECK_MSG(Out.ChromeFlags & DWM_CHROME_DWM_FRAME, "an extended themed frame is not drawn by the compositor");
    HOST_CHECK(Out.BackdropNcExtend == 20 && Out.BackdropNcExtendLeft == 30 && Out.BackdropNcExtendRight == 40 &&
               Out.BackdropNcExtendBottom == 50);

    PutProp(&Popup, DWM_PROP_FRAME_ALPHA, 1);
    PutProp(&Popup, DWM_PROP_BACKDROP_NC_EXTEND_BOTTOM, 51);
    Out = Fill(&Popup);
    HOST_CHECK_MSG(!(Out.LayerFlags & DWM_WINDOW_FRAME_ALPHA) && Out.BackdropNcExtendBottom == 0,
                   "a window without a frame is extended");
    Popup.ExStyle = WS_EX_NOREDIRECTIONBITMAP;
    Out = Fill(&Popup);
    HOST_CHECK(Out.LayerFlags & DWM_WINDOW_FRAME_ALPHA);
    HOST_CHECK(Out.BackdropNcExtendBottom == 50);
}

static VOID TestCaptionButtons(VOID)
{
    const ULONG State = DWM_CAPTION_STATE_VALID | DWM_CAPTION_STATE_RIGHT(DWM_CAPTION_BUTTON_CLOSE) |
                        DWM_CAPTION_STATE_HOT(DWM_CAPTION_BUTTON_MAXIMIZE);
    DWM_WIN Out;

    Reset();
    PutProp(&Main, DWM_PROP_CAPTION_STATE, State);
    PutProp(&Main, DWM_PROP_CAPTION_ROW, DWM_CAPTION_PACK(1, 30));
    PutProp(&Main, DWM_PROP_CAPTION_CLOSE, DWM_CAPTION_PACK(0, 46));
    PutProp(&Main, DWM_PROP_CAPTION_MAXIMIZE, DWM_CAPTION_PACK(46, 92));
    Out = Fill(&Main);
    HOST_CHECK_MSG(Out.CaptionState == 0 && RectIs(&Out.CaptionButtons[0], 0, 0, 0, 0),
                   "a frame the window draws itself publishes caption buttons");

    PutProp(&Main, DWM_PROP_THEMED_FRAME, 1);
    Out = Fill(&Main);
    HOST_CHECK(Out.CaptionState == State);
    HOST_CHECK_MSG(RectIs(&Out.CaptionButtons[DWM_CAPTION_BUTTON_CLOSE], 354, 1, 400, 30),
                   "right-aligned close %ld %ld %ld %ld", (long)Out.CaptionButtons[0].left,
                   (long)Out.CaptionButtons[0].top, (long)Out.CaptionButtons[0].right,
                   (long)Out.CaptionButtons[0].bottom);
    HOST_CHECK(RectIs(&Out.CaptionButtons[DWM_CAPTION_BUTTON_MAXIMIZE], 46, 1, 92, 30));
    HOST_CHECK(RectIs(&Out.CaptionButtons[DWM_CAPTION_BUTTON_MINIMIZE], 0, 0, 0, 0));

    PutProp(&Main, DWM_PROP_CAPTION_ROW, 0);
    Out = Fill(&Main);
    HOST_CHECK(Out.CaptionState == 0 && RectIs(&Out.CaptionButtons[DWM_CAPTION_BUTTON_CLOSE], 0, 0, 0, 0));
    PutProp(&Main, DWM_PROP_CAPTION_ROW, DWM_CAPTION_PACK(1, 30));
    PutProp(&Main, DWM_PROP_CAPTION_STATE, State & ~DWM_CAPTION_STATE_VALID);
    Out = Fill(&Main);
    HOST_CHECK_MSG(Out.CaptionState == 0 && RectIs(&Out.CaptionButtons[DWM_CAPTION_BUTTON_MAXIMIZE], 0, 0, 0, 0),
                   "caption buttons without a valid state are published");

    PutProp(&Main, DWM_PROP_THEMED_FRAME, 0);
    PutProp(&Main, DWM_PROP_CAPTION_STATE, State);
    PutProp(&Main, DWM_PROP_FRAME_ALPHA, 1);
    Out = Fill(&Main);
    HOST_CHECK_MSG(Out.CaptionState == State && RectIs(&Out.CaptionButtons[DWM_CAPTION_BUTTON_MAXIMIZE], 46, 1, 92, 30),
                   "an extended frame loses its caption buttons");

    PutProp(&Main, DWM_PROP_FRAME_ALPHA, 0);
    PutProp(&Main, DWM_PROP_THEMED_FRAME, 1);
    PutProp(&Main, DWM_PROP_CAPTION_STATE, (ULONG_PTR)(LONG_PTR)(LONG)State);
    Out = Fill(&Main);
    HOST_CHECK_MSG(Out.CaptionState == State, "the sign-extended state of a 32-bit program is published as %lx",
                   (unsigned long)Out.CaptionState);
    HOST_CHECK_MSG(RectIs(&Out.CaptionButtons[DWM_CAPTION_BUTTON_CLOSE], 354, 1, 400, 30) &&
                   RectIs(&Out.CaptionButtons[DWM_CAPTION_BUTTON_MAXIMIZE], 46, 1, 92, 30),
                   "a 32-bit program has no caption buttons");
}

/* WS_EX_WINDOWEDGE alone is no frame: a dialog that gave its whole area to the client has no edge to draw */
static VOID TestEdgeWithoutFrame(VOID)
{
    DWM_WIN Out;

    Reset();
    Popup.Style = WS_POPUP | WS_SYSMENU | WS_VISIBLE;
    Popup.ExStyle = WS_EX_WINDOWEDGE | WS_EX_DLGMODALFRAME | WS_EX_NOREDIRECTIONBITMAP;
    Popup.ClientRect = Popup.WindowRect;
    Out = Fill(&Popup);
    HOST_CHECK_MSG(!(Out.ChromeFlags & DWM_CHROME_HAS_BORDER), "a window without a frame has an outline");
    HOST_CHECK_MSG(!(Out.LayerFlags & DWM_WINDOW_NC_SHADOW), "a window without a frame has the shadow of one");
    HOST_CHECK(Out.FrameBorderX == 0 && Out.FrameBorderY == 0);
    Popup.Style |= WS_THICKFRAME;
    Out = Fill(&Popup);
    HOST_CHECK_MSG(Out.ChromeFlags & DWM_CHROME_HAS_BORDER, "a resizable window that fills its frame loses its outline");
    HOST_CHECK(Out.LayerFlags & DWM_WINDOW_NC_SHADOW);
    Popup.Style &= ~WS_THICKFRAME;
    SetRect4(&Popup.ClientRect, 13, 13, 107, 57);
    Out = Fill(&Popup);
    HOST_CHECK_MSG(Out.ChromeFlags & DWM_CHROME_HAS_BORDER, "a dialog frame loses its outline");
    HOST_CHECK(Out.LayerFlags & DWM_WINDOW_NC_SHADOW);
}

static VOID TestClassic(VOID)
{
    const ULONG Classic = DWM_CHROME_CLASSIC | DWM_CHROME_SYSMENU | DWM_CHROME_HAS_CAPTION | DWM_CHROME_DWM_CAPTION |
                          DWM_CHROME_HAS_BORDER | DWM_CHROME_DWM_FRAME | DWM_CHROME_KEEP_RESIZE_BORDERS;
    const ULONG Placed = DWM_CAPTION_STATE_VALID | DWM_CAPTION_STATE_RIGHT(DWM_CAPTION_BUTTON_CLOSE) |
                         DWM_CAPTION_STATE_RIGHT(DWM_CAPTION_BUTTON_MAXIMIZE) |
                         DWM_CAPTION_STATE_RIGHT(DWM_CAPTION_BUTTON_MINIMIZE);
    DWM_WIN Out;

    Reset();
    ThemeActive = FALSE;
    PutProp(&Main, DWM_PROP_THEMED_FRAME, 1);
    PutProp(&Main, DWM_PROP_FRAME_ALPHA, 1);
    PutProp(&Main, DWM_PROP_BACKDROP_NC_EXTEND, 9);
    PutProp(&Main, DWM_PROP_UXTHEME_BACKDROP_TYPE, DWM_BACKDROP_MAIN);
    Out = Fill(&Main);
    HOST_CHECK_MSG(Out.ChromeFlags == Classic, "classic chrome %08lx", (unsigned long)Out.ChromeFlags);
    HOST_CHECK_MSG(Out.CornerRadius == 0, "a frame without a theme is rounded");
    HOST_CHECK_MSG(Out.BackdropType == 0, "the backdrop of a theme outlives the theme");
    HOST_CHECK_MSG(!(Out.LayerFlags & DWM_WINDOW_FRAME_ALPHA), "a classic caption is blended");
    HOST_CHECK_MSG(Out.CaptionState == Placed, "classic caption state %08lx", (unsigned long)Out.CaptionState);
    HOST_CHECK(RectIs(&Out.CaptionButtons[DWM_CAPTION_BUTTON_CLOSE], 376, 6, 394, 24));
    HOST_CHECK(RectIs(&Out.CaptionButtons[DWM_CAPTION_BUTTON_MAXIMIZE], 356, 6, 374, 24));
    HOST_CHECK(RectIs(&Out.CaptionButtons[DWM_CAPTION_BUTTON_MINIMIZE], 338, 6, 356, 24));

    Main.SystemMenu = (HMENU)(ULONG_PTR)0x55;
    Out = Fill(&Main);
    HOST_CHECK(Out.CaptionState == Placed);
    CloseState = MF_GRAYED;
    Main.Style &= ~WS_MAXIMIZEBOX;
    Out = Fill(&Main);
    HOST_CHECK(Out.CaptionState == (Placed | DWM_CAPTION_STATE_DISABLED(DWM_CAPTION_BUTTON_CLOSE) |
                                    DWM_CAPTION_STATE_DISABLED(DWM_CAPTION_BUTTON_MAXIMIZE)));
    CloseState = MAXULONG;
    Out = Fill(&Main);
    HOST_CHECK_MSG(Out.CaptionState & DWM_CAPTION_STATE_DISABLED(DWM_CAPTION_BUTTON_CLOSE),
                   "a system menu without the close item leaves the button enabled");

    Reset();
    ThemeActive = FALSE;
    PutProp(&Main, DWM_PROP_FRAME_ALPHA, 1);
    PutProp(&Main, DWM_PROP_BACKDROP_NC_EXTEND, 9);
    Main.ClientRect.top = 104;
    Out = Fill(&Main);
    HOST_CHECK_MSG((Out.LayerFlags & DWM_WINDOW_FRAME_ALPHA) && Out.BackdropNcExtend == 8,
                   "a program that draws its own caption loses the extended frame without a theme");

    Out = Fill(&Popup);
    HOST_CHECK_MSG(!(Out.ChromeFlags & DWM_CHROME_CLASSIC) && Out.CaptionState == 0, "a bare popup got a classic frame");
}

int main(void)
{
    Other.Style = WS_POPUP;
    TestColors();
    TestLayerFlags();
    TestCorners();
    TestChrome();
    TestResizeBorders();
    TestBackdrop();
    TestExtension();
    TestCaptionButtons();
    TestEdgeWithoutFrame();
    TestClassic();
    return HOST_CHECK_DONE();
}
