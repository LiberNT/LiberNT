/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The frame attributes the compositor draws a window with: colors, corners, chrome and backdrop
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"
#include "composep.h"
#include "dpivirt.h"

#define W32K_ENCODED_OPACITY_MAX 256u
#define W32K_ENCODED_COLOR_MAX 0x01000000u
#define W32K_COLOR_RGB_MASK 0x00FFFFFFu

typedef struct _W32K_BACKDROP_DEFAULT
{
    ULONG Opacity[2];
    ULONG Color[2];
} W32K_BACKDROP_DEFAULT;

static const W32K_BACKDROP_DEFAULT W32kBackdropDefaults[] =
{
    { { 212, 216 }, { RGB(243, 243, 243), RGB(32, 32, 32) } },
    { { 204, 196 }, { RGB(249, 249, 249), RGB(44, 44, 44) } },
    { { 220, 224 }, { RGB(218, 224, 232), RGB(32, 32, 32) } },
};

C_ASSERT(RTL_NUMBER_OF(W32kBackdropDefaults) == DWM_BACKDROP_TABBED - DWM_BACKDROP_MAIN + 1);

static
ULONG_PTR
W32kFrameProperty(
    _In_ PW32K_WINDOW Window,
    _In_ PCWSTR Name)
{
    return (ULONG_PTR)W32kGetPropertyByName(Window, Name);
}

static
ULONG
W32kFrameColor(
    _In_ PW32K_WINDOW Window,
    _In_ PCWSTR Name)
{
    ULONG_PTR Encoded = W32kFrameProperty(Window, Name);

    if (Encoded == DWM_COLOR_NONE)
        return DWM_COLOR_NONE;
    if (Encoded & DWM_COLOR_PROP_RGB_BIT)
        return (ULONG)(Encoded & W32K_COLOR_RGB_MASK);
    return DWM_COLOR_DEFAULT;
}

/* TODO: scale the caption and extension units of a DPI-unaware window once its coordinates are virtualized */
static
ULONG
W32kFrameExtent(
    _In_ PW32K_WINDOW Window,
    _In_ PCWSTR Name)
{
    ULONG_PTR Encoded = W32kFrameProperty(Window, Name);

    if (Encoded == 0 || Encoded > DWM_MAX_NC_EXTEND + 1)
        return 0;
    return (ULONG)(Encoded - 1);
}

static
ULONG
W32kTitleStamp(
    _In_ PW32K_WINDOW Window)
{
    const UCHAR *Bytes = (const UCHAR *)Window->Text.Buffer;
    ULONG Hash = 2166136261u;
    USHORT Index;

    ASSERT((Window->Text.Length % sizeof(WCHAR)) == 0);
    ASSERT(Window->Text.Length <= Window->Text.MaximumLength);

    if (Window->Text.Length == 0 || Bytes == NULL)
        return 0;
    for (Index = 0; Index < Window->Text.Length; Index++)
    {
        Hash ^= Bytes[Index];
        Hash *= 16777619u;
    }
    return Hash | 1u;
}

/* WS_EX_WINDOWEDGE and WS_BORDER name an edge, which a window that is all client area does not have */
static
BOOLEAN
W32kHasFrameEdge(
    _In_ PW32K_WINDOW Window)
{
    ASSERT(W32kIsUserLocked());

    if ((Window->Style & WS_CAPTION) == WS_CAPTION || (Window->Style & WS_THICKFRAME))
        return TRUE;
    return ((Window->ExStyle & WS_EX_WINDOWEDGE) || (Window->Style & WS_BORDER)) &&
           !RtlEqualMemory(&Window->ClientRect, &Window->WindowRect, sizeof(RECT));
}

static
VOID
W32kFillFrameLayerFlags(
    _In_ PW32K_WINDOW Window,
    _Inout_ PDWM_WIN Out)
{
    if (W32kFrameProperty(Window, DWM_PROP_SHEET_OF_GLASS) != 0 &&
        RtlEqualMemory(&Window->ClientRect, &Window->WindowRect, sizeof(RECT)))
    {
        Out->LayerFlags |= DWM_WINDOW_PREMULTIPLIED_ALPHA;
    }
    if (!(Window->Style & (WS_MINIMIZE | WS_MAXIMIZE)) &&
        (((Window->ExStyle & WS_EX_WINDOWEDGE) && W32kHasFrameEdge(Window)) || Window->Fnid == (W32K_FNID_BUILTIN | W32kProcMenu)))
    {
        Out->LayerFlags |= DWM_WINDOW_NC_SHADOW;
        if (Window->BehaviorFlags & W32K_BEHAVIOR_MOUSE_DRAG)
            Out->LayerFlags |= DWM_WINDOW_MOUSE_DRAG;
    }
    if (W32kGetForegroundWindow() == Window)
        Out->LayerFlags |= DWM_WINDOW_ACTIVE;
    if (Window->DisplayAffinity == WDA_EXCLUDEFROMCAPTURE)
        Out->LayerFlags |= DWM_WINDOW_CAPTURE_EXCLUDED;
    if (W32kFrameProperty(Window, DWM_PROP_IMMERSIVE_DARK_MODE) != 0)
        Out->LayerFlags |= DWM_WINDOW_DARK;
}

static
ULONG
W32kFrameCornerRadius(
    _In_ PW32K_WINDOW Window,
    _In_ const DWM_WIN *Out,
    _In_ BOOLEAN ThemedFrame)
{
    ULONG_PTR Radius = W32kFrameProperty(Window, DWM_PROP_CORNER_RADIUS);
    BOOLEAN Captioned = (Window->Style & WS_CAPTION) == WS_CAPTION;
    BOOLEAN Classic = !W32kIsThemeActive() || (Captioned && !ThemedFrame);
    ULONG Dpi;

    if (Radius != 0 && Radius <= DWM_CORNER_RADIUS_MAX)
        return (ULONG)Radius;
    if ((Window->Style & (WS_MINIMIZE | WS_MAXIMIZE)) || Window->Arrangement != 0 || Window->WindowRegion != NULL)
        return 0;
    if (Out->LayerFlags & DWM_WINDOW_PREMULTIPLIED_ALPHA)
        return 0;

    Dpi = W32kGetMonitorDpiLocked(NULL);
    ASSERT(Dpi != 0);
    switch (W32kFrameProperty(Window, DWM_PROP_WINDOW_CORNER_PREFERENCE))
    {
        case DWM_CORNER_DONOTROUND:
            return 0;
        case DWM_CORNER_ROUND:
            return Classic ? 0 : DWM_CORNER_RADIUS_96 * Dpi / USER_DEFAULT_SCREEN_DPI;
        case DWM_CORNER_ROUNDSMALL:
            return Classic ? 0 : DWM_CORNER_RADIUS_SMALL_96 * Dpi / USER_DEFAULT_SCREEN_DPI;
        default:
            return Captioned && !Classic ? DWM_CORNER_RADIUS_96 * Dpi / USER_DEFAULT_SCREEN_DPI : 0;
    }
}

static
LONG
W32kCaptionBarHeight(
    _In_ PW32K_WINDOW Window)
{
    return W32kWindowMetric(Window, (Window->ExStyle & WS_EX_TOOLWINDOW) ? SM_CYSMCAPTION : SM_CYCAPTION);
}

/* Whether the compositor draws the caption and the borders of a window */
BOOLEAN
W32kHasComposedFrame(
    _In_ PW32K_WINDOW Window)
{
    return !(Window->Style & WS_MINIMIZE) && (Window->Style & WS_CAPTION) == WS_CAPTION &&
           W32kFrameProperty(Window, DWM_PROP_NC_RENDERING_POLICY) != DWM_NC_RENDERING_DISABLED;
}

/* Whether a pixel, in window coordinates, lies in the caption or in a border */
BOOLEAN
W32kIsPixelInFrame(
    _In_ PW32K_WINDOW Window,
    _In_ const POINT *Pixel)
{
    LONG ClientY = Window->ClientRect.top - Window->WindowRect.top;
    LONG CaptionHeight = 0;
    LONG BorderX;
    LONG BorderY;
    RECT Inside;

    ASSERT(W32kIsUserLocked());

    W32kNcInsideRect(Window, &Inside);
    BorderX = max(0L, Inside.left);
    BorderY = max(0L, Inside.top);
    if (ClientY > 0)
        CaptionHeight = min(ClientY, BorderY + max(1L, W32kCaptionBarHeight(Window)));
    return Pixel->y < CaptionHeight || Pixel->x < BorderX ||
           Pixel->x >= Window->WindowRect.right - Window->WindowRect.left - BorderX ||
           Pixel->y >= Window->WindowRect.bottom - Window->WindowRect.top - BorderY;
}

static
VOID
W32kFillFrameChrome(
    _In_ PW32K_WINDOW Window,
    _Inout_ PDWM_WIN Out,
    _In_ BOOLEAN ThemedFrame)
{
    ULONG Style = Window->Style;
    ULONG ExStyle = Window->ExStyle;
    BOOLEAN NoRedirection = (ExStyle & WS_EX_NOREDIRECTIONBITMAP) != 0;
    BOOLEAN Drawn = !(Style & WS_MINIMIZE) &&
                    W32kFrameProperty(Window, DWM_PROP_NC_RENDERING_POLICY) != DWM_NC_RENDERING_DISABLED;
    BOOLEAN HasCaption = Drawn && (Style & WS_CAPTION) == WS_CAPTION;
    BOOLEAN HasFrame = Drawn && W32kHasFrameEdge(Window);
    BOOLEAN ClassicFrame = !W32kIsThemeActive() && !(Style & WS_CHILD) && (HasCaption || (HasFrame && NoRedirection));
    ULONG Chrome = 0;
    RECT Inside;

    if (HasFrame && !(Style & WS_CHILD))
    {
        W32kNcInsideRect(Window, &Inside);
        Out->FrameBorderX = max(0L, Inside.left);
        Out->FrameBorderY = max(0L, Inside.top);
    }
    if (HasCaption && Out->ClientY > 0)
        Out->CaptionHeight = min(Out->ClientY, Out->FrameBorderY + max(1L, W32kCaptionBarHeight(Window)));
    ASSERT(Out->CaptionHeight >= 0);
    ASSERT(Out->CaptionHeight <= max(0L, Out->ClientY));

    if (NoRedirection)
        Chrome |= DWM_CHROME_NO_REDIRECTION;
    if (ThemedFrame)
        Chrome |= DWM_CHROME_THEMED;
    if (ClassicFrame)
        Chrome |= DWM_CHROME_CLASSIC;
    if (Style & WS_MAXIMIZE)
        Chrome |= DWM_CHROME_MAXIMIZED;
    if (Style & WS_SYSMENU)
        Chrome |= DWM_CHROME_SYSMENU;
    if (ExStyle & WS_EX_TOOLWINDOW)
        Chrome |= DWM_CHROME_TOOLWINDOW;
    if ((ExStyle & WS_EX_LAYOUTRTL) || W32kFrameProperty(Window, DWM_PROP_NC_RTL_LAYOUT) != 0)
        Chrome |= DWM_CHROME_RTL_LAYOUT;
    if (Out->CaptionHeight > 0)
    {
        Chrome |= DWM_CHROME_HAS_CAPTION;
        if ((ThemedFrame || NoRedirection || ClassicFrame) && !(Style & WS_CHILD) &&
            (NoRedirection || Out->ClientY >= W32kCaptionBarHeight(Window)))
        {
            Chrome |= DWM_CHROME_DWM_CAPTION;
        }
    }
    if (HasFrame && !(Style & WS_MAXIMIZE) && Out->BorderColor != DWM_COLOR_NONE &&
        (ThemedFrame || NoRedirection || ClassicFrame || Out->CornerRadius != 0 || Out->BorderColor != DWM_COLOR_DEFAULT))
    {
        Chrome |= DWM_CHROME_HAS_BORDER;
    }
    if (Chrome & (DWM_CHROME_DWM_CAPTION | DWM_CHROME_CLASSIC | DWM_CHROME_NO_REDIRECTION))
        Chrome |= DWM_CHROME_DWM_FRAME;
    Out->ChromeFlags = Chrome;

    if ((Chrome & DWM_CHROME_HAS_CAPTION) && (Chrome & (DWM_CHROME_NO_REDIRECTION | DWM_CHROME_DWM_CAPTION)))
    {
        Out->TitleStamp = W32kTitleStamp(Window);
        if ((Chrome & DWM_CHROME_SYSMENU) && !(Chrome & DWM_CHROME_TOOLWINDOW))
            Out->IconHandle = (ULONGLONG)(ULONG_PTR)W32kNcIcon(Window, FALSE);
    }
}

static
VOID
W32kFillFrameResizeBorders(
    _In_ PW32K_WINDOW Window,
    _Inout_ PDWM_WIN Out)
{
    ULONG Style = Window->Style;
    RECT Monitor;
    RECT Work;
    RECT Inside;
    BOOLEAN ResizeOnly;
    LONG EdgeX;
    LONG EdgeY;

    if ((Style & (WS_CHILD | WS_MINIMIZE)) || (!(Style & WS_THICKFRAME) && (Style & WS_CAPTION) != WS_CAPTION))
        return;

    if (Style & WS_MAXIMIZE)
    {
        W32kGetMonitorRectsLocked(&Window->WindowRect, MONITOR_DEFAULTTONEAREST, &Monitor, &Work);
        Out->ResizeBorderLeft = max(0L, Work.left - Window->WindowRect.left);
        Out->ResizeBorderTop = max(0L, Work.top - Window->WindowRect.top);
        Out->ResizeBorderRight = max(0L, Window->WindowRect.right - Work.right);
        Out->ResizeBorderBottom = max(0L, Window->WindowRect.bottom - Work.bottom);
        return;
    }

    ResizeOnly = W32kFrameProperty(Window, DWM_PROP_RESIZE_ONLY_FRAME) != 0;
    EdgeX = ResizeOnly ? 0 : W32kWindowMetric(Window, SM_CXBORDER);
    EdgeY = ResizeOnly ? 0 : W32kWindowMetric(Window, SM_CYBORDER);
    W32kNcInsideRect(Window, &Inside);
    if (!ResizeOnly &&
        (Out->ClientY > ((Style & WS_CAPTION) == WS_CAPTION ? Inside.top : 0) ||
         (W32kFrameProperty(Window, DWM_PROP_CAPTION_STATE) & DWM_CAPTION_STATE_VALID)))
    {
        Out->ChromeFlags |= DWM_CHROME_KEEP_RESIZE_BORDERS;
    }

    Out->ResizeBorderLeft = max(0L, min(Inside.left, Out->ClientX) - EdgeX);
    Out->ResizeBorderRight = max(0L, min(Inside.left, Out->cx - Out->ClientX - Out->ClientWidth) - EdgeX);
    Out->ResizeBorderBottom = max(0L, min(Inside.top, Out->cy - Out->ClientY - Out->ClientHeight) - EdgeY);
    if (ResizeOnly)
        Out->ResizeBorderTop = max(0L, min(Inside.top, Out->ClientY));
}

static
ULONG
W32kEffectiveBackdropType(
    _In_ PW32K_WINDOW Window,
    _In_ ULONG_PTR Public)
{
    ULONG_PTR Theme;

    if (Public == DWM_BACKDROP_NONE)
        return 0;
    if (Public >= DWM_BACKDROP_MAIN && Public <= DWM_BACKDROP_TABBED)
        return (ULONG)Public;
    if (W32kFrameProperty(Window, DWM_PROP_MICA_EFFECT) != 0)
        return DWM_BACKDROP_MAIN;
    Theme = W32kFrameProperty(Window, DWM_PROP_UXTHEME_BACKDROP_TYPE);
    if (W32kIsThemeActive() && Theme >= DWM_BACKDROP_MAIN && Theme <= DWM_BACKDROP_TABBED &&
        W32kFrameColor(Window, DWM_PROP_CAPTION_COLOR) != DWM_COLOR_NONE)
        return (ULONG)Theme;
    return 0;
}

static
VOID
W32kFillFrameBackdrop(
    _In_ PW32K_WINDOW Window,
    _Inout_ PDWM_WIN Out)
{
    ULONG_PTR Public = W32kFrameProperty(Window, DWM_PROP_SYSTEM_BACKDROP_TYPE);
    ULONG_PTR Glass = W32kFrameProperty(Window, DWM_PROP_BACKDROP_GLASS);
    BOOLEAN SheetOfGlass = W32kFrameProperty(Window, DWM_PROP_SHEET_OF_GLASS) != 0;
    BOOLEAN Explicit;
    BOOLEAN HasColor;
    ULONG Dark = (Out->LayerFlags & DWM_WINDOW_DARK) ? 1 : 0;
    ULONG Type = W32kEffectiveBackdropType(Window, Public);
    const W32K_BACKDROP_DEFAULT *Default;
    ULONG_PTR Encoded;
    ULONG_PTR Region;

    Out->BackdropGlass = Glass <= MAXULONG ? (ULONG)Glass : 0;
    Out->BackdropOpacity = 255;
    if (Type == 0 && Public != DWM_BACKDROP_NONE &&
        (Out->ChromeFlags & (DWM_CHROME_NO_REDIRECTION | DWM_CHROME_HAS_CAPTION)) ==
            (DWM_CHROME_NO_REDIRECTION | DWM_CHROME_HAS_CAPTION) &&
        Out->CaptionColor == DWM_COLOR_DEFAULT)
    {
        Type = DWM_BACKDROP_MAIN;
    }
    if (Type < DWM_BACKDROP_MAIN || Type > DWM_BACKDROP_TABBED)
        return;

    Default = &W32kBackdropDefaults[Type - DWM_BACKDROP_MAIN];
    Out->BackdropType = Type;
    Encoded = W32kFrameProperty(Window, DWM_PROP_BACKDROP_OPACITY);
    Out->BackdropOpacity = (Encoded != 0 && Encoded <= W32K_ENCODED_OPACITY_MAX) ? (ULONG)(Encoded - 1) : Default->Opacity[Dark];
    Encoded = W32kFrameProperty(Window, DWM_PROP_BACKDROP_COLOR);
    HasColor = Encoded != 0 && Encoded <= W32K_ENCODED_COLOR_MAX;
    Out->BackdropColor = HasColor ? (ULONG)(Encoded - 1) : Default->Color[Dark];
    Encoded = W32kFrameProperty(Window, DWM_PROP_BACKDROP_COLORIZATION);
    Out->BackdropColorization = (HasColor && Encoded != 0 && Encoded <= W32K_ENCODED_COLOR_MAX) ?
                                (ULONG)(Encoded - 1) : Out->BackdropColor;

    Explicit = (Public >= DWM_BACKDROP_MAIN && Public <= DWM_BACKDROP_TABBED) ||
               (Public == 0 && W32kFrameProperty(Window, DWM_PROP_MICA_EFFECT) != 0);
    Region = W32kFrameProperty(Window, DWM_PROP_BACKDROP_REGION);
    if (Explicit && SheetOfGlass)
        Out->BackdropRegion = DWM_BACKDROP_REGION_WINDOW;
    else if (Region == DWM_BACKDROP_REGION_NONCLIENT || Region == DWM_BACKDROP_REGION_WINDOW)
        Out->BackdropRegion = (ULONG)Region;
    else
        Out->BackdropRegion = SheetOfGlass ? DWM_BACKDROP_REGION_WINDOW : DWM_BACKDROP_REGION_NONCLIENT;
    Out->ContentBackdrop = W32kFrameProperty(Window, DWM_PROP_CONTENT_BACKDROP) != 0;
    Out->BackdropNcExtend = W32kFrameExtent(Window, DWM_PROP_BACKDROP_NC_EXTEND);
    Out->BackdropNcExtendLeft = W32kFrameExtent(Window, DWM_PROP_BACKDROP_NC_EXTEND_LEFT);
}

static
VOID
W32kFillCaptionButtons(
    _In_ PW32K_WINDOW Window,
    _Inout_ PDWM_WIN Out)
{
    static PCWSTR const Names[DWM_CAPTION_BUTTONS] =
    {
        DWM_PROP_CAPTION_CLOSE,
        DWM_PROP_CAPTION_MAXIMIZE,
        DWM_PROP_CAPTION_MINIMIZE,
    };
    ULONG_PTR State = W32kFrameProperty(Window, DWM_PROP_CAPTION_STATE);
    ULONG_PTR Row = W32kFrameProperty(Window, DWM_PROP_CAPTION_ROW);
    ULONG_PTR Span;
    PRECTL Button;
    ULONG Index;

    C_ASSERT(DWM_CAPTION_BUTTON_CLOSE == 0 && DWM_CAPTION_BUTTON_MAXIMIZE == 1 && DWM_CAPTION_BUTTON_MINIMIZE == 2);

    if (!(State & DWM_CAPTION_STATE_VALID) || State > MAXULONG || Row == 0)
        return;
    for (Index = 0; Index < DWM_CAPTION_BUTTONS; Index++)
    {
        Span = W32kFrameProperty(Window, Names[Index]);
        if (Span == 0)
            continue;
        Button = &Out->CaptionButtons[Index];
        if (State & DWM_CAPTION_STATE_RIGHT(Index))
        {
            Button->left = Out->cx - (SHORT)HIWORD(Span);
            Button->right = Out->cx - (SHORT)LOWORD(Span);
        }
        else
        {
            Button->left = (SHORT)LOWORD(Span);
            Button->right = (SHORT)HIWORD(Span);
        }
        Button->top = (SHORT)LOWORD(Row);
        Button->bottom = (SHORT)HIWORD(Row);
    }
    Out->CaptionState = (ULONG)State;
}

static
VOID
W32kSetClassicButton(
    _Inout_ PDWM_WIN Out,
    _In_ ULONG Button,
    _In_ LONG Right,
    _In_ LONG Top,
    _In_ LONG Size,
    _In_ BOOLEAN Disabled)
{
    PRECTL Rect = &Out->CaptionButtons[Button];

    ASSERT(Button < DWM_CAPTION_BUTTONS);
    ASSERT(Size > 0);

    Rect->left = Right - Size;
    Rect->right = Right;
    Rect->top = Top;
    Rect->bottom = Top + Size;
    Out->CaptionState |= DWM_CAPTION_STATE_RIGHT(Button);
    if (Disabled)
        Out->CaptionState |= DWM_CAPTION_STATE_DISABLED(Button);
}

/* The system menu is only looked at: creating it would call user32 on the compositor's thread */
static
BOOLEAN
W32kIsCloseDisabled(
    _In_ PW32K_WINDOW Window)
{
    UINT State;

    ASSERT(W32kIsUserLockedExclusive());

    if (Window->Class != NULL && (Window->Class->Style & CS_NOCLOSE))
        return TRUE;
    if (Window->SystemMenu == NULL)
        return FALSE;
    State = W32kGetMenuState(Window->SystemMenu, SC_CLOSE, MF_BYCOMMAND);
    return State == MAXULONG || (State & (MF_GRAYED | MF_DISABLED));
}

static
VOID
W32kFillClassicCaptionButtons(
    _In_ PW32K_WINDOW Window,
    _Inout_ PDWM_WIN Out)
{
    BOOLEAN ToolWindow = (Window->ExStyle & WS_EX_TOOLWINDOW) != 0;
    RECT Inside;
    LONG Top, Height, Margin, Size, Right;

    ASSERT(!W32kIsThemeActive());

    if (!(Window->Style & WS_SYSMENU) || Out->CaptionHeight <= 0)
        return;

    W32kNcInsideRect(Window, &Inside);
    Top = max(0L, Inside.top);
    Height = min(Out->CaptionHeight, Top + max(1L, W32kCaptionBarHeight(Window) - max(1L, W32kWindowMetric(Window, SM_CYBORDER)))) - Top;
    Height = max(1L, Height);
    Margin = max(1L, (Height + 4) / 9);
    Size = max(4L, Height - 2 * Margin);
    Right = min((LONG)Out->cx, Inside.right) - Margin;
    if (Right - Size < Inside.left)
        return;

    Out->CaptionState = DWM_CAPTION_STATE_VALID;
    if (ToolWindow)
        Out->CaptionState |= DWM_CAPTION_STATE_TOOLWINDOW;
    if (Window->Style & WS_MAXIMIZE)
        Out->CaptionState |= DWM_CAPTION_STATE_RESTORE;
    W32kSetClassicButton(Out, DWM_CAPTION_BUTTON_CLOSE, Right, Top + Margin, Size, W32kIsCloseDisabled(Window));
    if (ToolWindow || !(Window->Style & (WS_MAXIMIZEBOX | WS_MINIMIZEBOX)))
        return;
    Right -= Size + Margin;
    W32kSetClassicButton(Out, DWM_CAPTION_BUTTON_MAXIMIZE, Right, Top + Margin, Size, !(Window->Style & WS_MAXIMIZEBOX));
    Right -= Size;
    W32kSetClassicButton(Out, DWM_CAPTION_BUTTON_MINIMIZE, Right, Top + Margin, Size, !(Window->Style & WS_MINIMIZEBOX));
}

static
VOID
W32kFillFrameExtension(
    _In_ PW32K_WINDOW Window,
    _Inout_ PDWM_WIN Out)
{
    if (!W32kIsThemeActive())
    {
        if (!(Out->ChromeFlags & DWM_CHROME_CLASSIC))
            return;
        if ((Out->ChromeFlags & DWM_CHROME_NO_REDIRECTION) || Out->ClientY > Out->FrameBorderY ||
            W32kFrameExtent(Window, DWM_PROP_BACKDROP_NC_EXTEND) == 0 ||
            W32kFrameProperty(Window, DWM_PROP_FRAME_ALPHA) == 0)
        {
            if (Out->ChromeFlags & DWM_CHROME_HAS_CAPTION)
                W32kFillClassicCaptionButtons(Window, Out);
            return;
        }
    }

    if (W32kFrameProperty(Window, DWM_PROP_FRAME_ALPHA) != 0 &&
        (Window->ExStyle & (WS_EX_WINDOWEDGE | WS_EX_NOREDIRECTIONBITMAP)))
    {
        Out->LayerFlags |= DWM_WINDOW_FRAME_ALPHA;
        if (Out->ChromeFlags & DWM_CHROME_THEMED)
            Out->ChromeFlags |= DWM_CHROME_DWM_FRAME;
        if (W32kFrameProperty(Window, DWM_PROP_OPAQUE_FRAME_PAINT) != 0)
            Out->ChromeFlags |= DWM_CHROME_OPAQUE_PAINT;
        Out->BackdropNcExtend = W32kFrameExtent(Window, DWM_PROP_BACKDROP_NC_EXTEND);
        Out->BackdropNcExtendLeft = W32kFrameExtent(Window, DWM_PROP_BACKDROP_NC_EXTEND_LEFT);
        Out->BackdropNcExtendRight = W32kFrameExtent(Window, DWM_PROP_BACKDROP_NC_EXTEND_RIGHT);
        Out->BackdropNcExtendBottom = W32kFrameExtent(Window, DWM_PROP_BACKDROP_NC_EXTEND_BOTTOM);
    }
    if ((Out->LayerFlags & DWM_WINDOW_FRAME_ALPHA) ||
        (Out->ChromeFlags & (DWM_CHROME_NO_REDIRECTION | DWM_CHROME_DWM_CAPTION)))
    {
        W32kFillCaptionButtons(Window, Out);
    }
}

VOID
W32kFillFrameAttributes(
    _In_ PW32K_REDIRECTION Redirection,
    _Inout_ PDWM_WIN Out)
{
    PW32K_WINDOW Window = Redirection->Window;
    BOOLEAN ThemedFrame;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Window != NULL);
    ASSERT(Out->ChromeFlags == 0);
    ASSERT(Out->CornerRadius == 0);

    Out->CaptionColor = W32kFrameColor(Window, DWM_PROP_CAPTION_COLOR);
    Out->BorderColor = W32kFrameColor(Window, DWM_PROP_BORDER_COLOR);
    Out->TextColor = W32kFrameColor(Window, DWM_PROP_TEXT_COLOR);
    W32kFillFrameLayerFlags(Window, Out);
    ThemedFrame = W32kIsThemeActive() && W32kFrameProperty(Window, DWM_PROP_THEMED_FRAME) != 0;
    Out->CornerRadius = W32kFrameCornerRadius(Window, Out, ThemedFrame);
    W32kFillFrameChrome(Window, Out, ThemedFrame);
    W32kFillFrameResizeBorders(Window, Out);
    W32kFillFrameBackdrop(Window, Out);
    W32kFillFrameExtension(Window, Out);
}
