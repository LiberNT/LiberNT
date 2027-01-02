/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Measure and draw the menus of a visual style
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"
#include "menup.h"
#include <libernt/dwmframe.h>

#define W32K_MENU_THEME_CHECK_SIZE 16
#define W32K_MENU_THEME_CHECK_MARGIN 3
#define W32K_MENU_THEME_CHECK_RIGHT 6
#define W32K_MENU_THEME_TEXT_LEFT 4
#define W32K_MENU_THEME_TEXT_RIGHT 20
#define W32K_MENU_THEME_ITEM_MARGIN 1
#define W32K_MENU_THEME_SEPARATOR_HEIGHT 5
#define W32K_MENU_THEME_ARROW_RIGHT 7
#define W32K_MENU_THEME_ARROW_SIZE 9
#define W32K_MENU_THEME_BAR_MARGIN 7

#define W32K_MENU_GUTTER_SHADE 27
#define W32K_MENU_SEPARATOR_SHADE 20
#define W32K_MENU_HOT_SHADE 11
#define W32K_MENU_BORDER_SHADE 95

#define W32K_MENU_TRANSITION_MS 150
#define W32K_MENU_SLIDE_DISTANCE 12
#define W32K_MENU_GLASS_STEP 48
#define W32K_MENU_GLASS_SAMPLES 10
#define W32K_MENU_GLASS_DARK_LUMA 170
#define W32K_MENU_GLASS_LEVEL_STEP (LNT_GLASS_LUMA_MAX / (LNT_GLASS_LEVELS - 1))

static const struct
{
    COLORREF Border;
    BYTE BorderAlpha;
    COLORREF Fill;
    BYTE FillAlpha;
} W32kMenuBoxArt[] =
{
    { RGB(0x00, 0x36, 0x6D), 0x80, RGB(0x00, 0x11, 0x21), 0x21 },
    { RGB(0x36, 0x36, 0x36), 0x80, RGB(0x10, 0x10, 0x10), 0x21 },
    { RGB(0x00, 0x41, 0x82), 0x99, RGB(0x00, 0x20, 0x40), 0x40 },
};

C_ASSERT(RTL_NUMBER_OF(W32kMenuBoxArt) == W32kMenuBoxPushed + 1);

LONG
W32kMenuScale(
    _In_ LONG Value)
{
    LONG Dpi = (LONG)W32kGetMonitorDpiLocked(NULL);

    ASSERT(Value >= 0);
    ASSERT(Dpi > 0);
    return (Value * Dpi + USER_DEFAULT_SCREEN_DPI / 2) / USER_DEFAULT_SCREEN_DPI;
}

COLORREF
W32kMixMenuColor(
    _In_ COLORREF From,
    _In_ COLORREF To,
    _In_ INT Weight)
{
    ASSERT(Weight >= 0);
    ASSERT(Weight <= 255);
    return RGB(GetRValue(From) + ((INT)GetRValue(To) - (INT)GetRValue(From)) * Weight / 255,
               GetGValue(From) + ((INT)GetGValue(To) - (INT)GetGValue(From)) * Weight / 255,
               GetBValue(From) + ((INT)GetBValue(To) - (INT)GetBValue(From)) * Weight / 255);
}

/* Art is premultiplied */
static
COLORREF
W32kBlendMenuColor(
    _In_ COLORREF Back,
    _In_ COLORREF Art,
    _In_ BYTE Alpha)
{
    return RGB(min(255, GetRValue(Art) + (GetRValue(Back) * (255 - Alpha) + 127) / 255),
               min(255, GetGValue(Art) + (GetGValue(Back) * (255 - Alpha) + 127) / 255),
               min(255, GetBValue(Art) + (GetBValue(Back) * (255 - Alpha) + 127) / 255));
}

/* A visual style does not draw menus with owner-drawn items, several columns or callback bitmaps */
BOOLEAN
W32kIsMenuThemed(
    _In_ const W32K_MENU *Menu)
{
    UINT Index;

    ASSERT(W32kIsUserLocked());

    if (W32kGetSystemParameterLocked(SPI_GETFLATMENU) == 0)
        return FALSE;
    for (Index = 0; Index < Menu->ItemCount; Index++)
    {
        if ((Menu->Items[Index].Type & (MF_OWNERDRAW | MF_MENUBREAK | MF_MENUBARBREAK)) ||
            Menu->Items[Index].Bitmap == HBMMENU_CALLBACK)
        {
            return FALSE;
        }
    }
    return TRUE;
}

/* The metrics the active theme published, or NULL: the menus then keep the layout of the MENU class */
static
const LNTMENUMETRICS *
W32kThemeMenuMetrics(VOID)
{
    const LNTMENUMETRICS *Metrics = W32kLntMenuMetrics();

    return Metrics->iItemHeight > 0 ? Metrics : NULL;
}

LONG
W32kMenuPopupMargin(
    _In_ const W32K_MENU *Menu)
{
    const LNTMENUMETRICS *Metrics = W32kIsMenuThemed(Menu) ? W32kThemeMenuMetrics() : NULL;

    return Metrics != NULL ? max(W32kMenuScale(Metrics->iPadding), W32K_MENU_MARGIN) : W32K_MENU_MARGIN;
}

LONG
W32kThemedMenuMinWidth(VOID)
{
    const LNTMENUMETRICS *Metrics = W32kThemeMenuMetrics();

    return Metrics != NULL ? W32kMenuScale(Metrics->iMinWidth) : 0;
}

LONG
W32kThemedMenuBarMargin(VOID)
{
    return W32kMenuScale(W32K_MENU_THEME_BAR_MARGIN);
}

static
LONG
W32kThemedCheckMargin(VOID)
{
    return W32kThemeMenuMetrics() != NULL ? 0 : W32kMenuScale(W32K_MENU_THEME_CHECK_MARGIN);
}

static
LONG
W32kThemedCheckWidth(
    _In_ const W32K_MENU *Menu)
{
    return max(W32kMenuScale(W32K_MENU_THEME_CHECK_SIZE), (LONG)Menu->TextOffset) + 2 * W32kThemedCheckMargin();
}

static
LONG
W32kThemedCheckLeft(VOID)
{
    const LNTMENUMETRICS *Metrics = W32kThemeMenuMetrics();

    return Metrics != NULL ? W32kMenuScale(Metrics->iItemPadding) : 0;
}

static
LONG
W32kThemedGutter(
    _In_ const W32K_MENU *Menu)
{
    const LNTMENUMETRICS *Metrics = W32kThemeMenuMetrics();

    if ((Menu->Style & MNS_NOCHECK) && Menu->TextOffset == 0)
        return W32kThemedCheckLeft();
    return W32kThemedCheckLeft() + W32kThemedCheckWidth(Menu) +
           W32kMenuScale(Metrics != NULL ? Metrics->iIconGap : W32K_MENU_THEME_CHECK_RIGHT);
}

static
LONG
W32kThemedTextLeft(VOID)
{
    return W32kThemeMenuMetrics() != NULL ? 0 : W32kMenuScale(W32K_MENU_THEME_TEXT_LEFT);
}

VOID
W32kMeasureThemedMenuBitmaps(
    _Inout_ PW32K_MENU Menu,
    _In_opt_ PW32K_WINDOW Owner)
{
    SIZE Size;
    UINT Index;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32kIsMenuThemed(Menu));

    Menu->TextOffset = 0;
    for (Index = 0; Index < Menu->ItemCount; Index++)
    {
        if (Menu->Items[Index].Bitmap == NULL)
            continue;
        ASSERT(Menu->Items[Index].Bitmap != HBMMENU_CALLBACK);
        W32kGetBitmapItemSize(&Menu->Items[Index], &Size, Owner);
        Menu->TextOffset = (USHORT)max((LONG)Menu->TextOffset, min(Size.cx, MAXUSHORT));
    }
}

VOID
W32kCalcThemedMenuItemSize(
    _In_ HDC Dc,
    _Inout_ PW32K_MENU_ITEM Item,
    _In_reads_opt_(TextLength) PCWSTR Text,
    _In_ ULONG TextLength,
    _In_opt_ PW32K_WINDOW Owner,
    _In_ const W32K_MENU *Menu)
{
    const LNTMENUMETRICS *Metrics = W32kThemeMenuMetrics();
    LONG ItemMargin = Metrics != NULL ? 0 : W32kMenuScale(W32K_MENU_THEME_ITEM_MARGIN);
    LONG TextRight = W32kMenuScale(W32K_MENU_THEME_TEXT_RIGHT);
    LONG ItemHeight, TextHeight, TabHeight;
    HFONT PreviousFont = NULL;
    ULONG Before;
    RECT Extent;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Item->Rect.left == Item->Rect.right);
    ASSERT(Item->Rect.top == Item->Rect.bottom);

    Item->TabX = 0;
    Item->Rect.right += W32kThemedGutter(Menu);
    if (Item->Type & MF_SEPARATOR)
    {
        Item->Rect.bottom += Metrics != NULL ? W32kMenuScale(Metrics->iSeparatorHeight) :
                                               W32kMenuScale(W32K_MENU_THEME_SEPARATOR_HEIGHT + 2 * W32K_MENU_THEME_ITEM_MARGIN);
        return;
    }

    ItemHeight = W32kMenuScale(W32K_MENU_THEME_CHECK_SIZE);
    if (Item->Bitmap != NULL)
    {
        W32kGetBitmapItemSize(Item, &Item->BitmapSize, Owner);
        ItemHeight = max(ItemHeight, Item->BitmapSize.cy);
    }
    ItemHeight += 2 * W32kThemedCheckMargin();
    if (Metrics != NULL)
        ItemHeight = max(ItemHeight, W32kMenuScale(Metrics->iItemHeight));

    Item->Rect.right += W32kThemedTextLeft() + TextRight;
    if (Text != NULL && !(Item->Type & MF_SYSMENU))
    {
        if (Item->State & MFS_DEFAULT)
            PreviousFont = W32kKSelectFont(Dc, W32kGetMenuFont(TRUE));
        for (Before = 0; Before < TextLength; Before++)
        {
            if (Text[Before] == L'\t')
                break;
        }
        RtlZeroMemory(&Extent, sizeof(Extent));
        TextHeight = W32kKDrawText(Dc, Text, (INT)Before, &Extent, DT_SINGLELINE | DT_CALCRECT);
        Item->Rect.right += Extent.right - Extent.left;
        Item->TabX = (UINT)Item->Rect.right;
        if (Before < TextLength)
        {
            RtlZeroMemory(&Extent, sizeof(Extent));
            TabHeight = W32kKDrawText(Dc, Text + Before + 1, (INT)(TextLength - Before - 1), &Extent, DT_SINGLELINE | DT_CALCRECT);
            TextHeight = max(TextHeight, TabHeight);
            Item->Rect.right += Extent.right - Extent.left + TextRight;
        }
        ItemHeight = max(ItemHeight, TextHeight + 2 * ItemMargin);
        if (PreviousFont != NULL)
            W32kKSelectFont(Dc, PreviousFont);
    }
    Item->Rect.bottom += ItemHeight;
}

VOID
W32kFillMenuColor(
    _In_ HDC Dc,
    _In_ const RECT *Rect,
    _In_ COLORREF Color)
{
    HBRUSH Brush = NtGdiCreateSolidBrush(Color, NULL);

    if (Brush == NULL)
        return;
    W32kKFillRect(Dc, Rect, Brush);
    NtGdiDeleteObjectApp(Brush);
}

static
VOID
W32kDrawMenuBox(
    _In_ HDC Dc,
    _In_ const RECT *Rect,
    _In_ COLORREF Border,
    _In_ COLORREF Fill)
{
    RECT Inner;

    W32kFillMenuColor(Dc, Rect, Border);
    Inner.left = Rect->left + 1;
    Inner.top = Rect->top + 1;
    Inner.right = Rect->right - 1;
    Inner.bottom = Rect->bottom - 1;
    if (Inner.left < Inner.right && Inner.top < Inner.bottom)
        W32kFillMenuColor(Dc, &Inner, Fill);
}

VOID
W32kDrawThemedMenuBox(
    _In_ HDC Dc,
    _In_ const RECT *Rect,
    _In_ COLORREF Back,
    _In_ W32K_MENU_BOX Box)
{
    ASSERT((ULONG)Box < RTL_NUMBER_OF(W32kMenuBoxArt));

    W32kDrawMenuBox(Dc, Rect,
                    W32kBlendMenuColor(Back, W32kMenuBoxArt[Box].Border, W32kMenuBoxArt[Box].BorderAlpha),
                    W32kBlendMenuColor(Back, W32kMenuBoxArt[Box].Fill, W32kMenuBoxArt[Box].FillAlpha));
}

/* The colour the compositor replaces by glass, set on the popup by W32kPrepareThemedPopup */
static
BOOLEAN
W32kMenuGlassKey(
    _In_opt_ PW32K_WINDOW Window,
    _Out_ COLORREF *Key)
{
    ULONG_PTR Value = Window != NULL ? (ULONG_PTR)W32kGetPropertyByName(Window, DWM_PROP_BACKDROP_COLOR) : 0;

    *Key = 0;
    if (Value == 0)
        return FALSE;
    *Key = (COLORREF)(Value - 1);
    return TRUE;
}

VOID
W32kDrawThemedMenuFrame(
    _In_ PW32K_WINDOW Window,
    _In_ HDC Dc,
    _In_ const RECT *Rect,
    _In_opt_ HBRUSH Background)
{
    HBRUSH Frame;
    COLORREF Key;

    if (W32kMenuGlassKey(Window, &Key))
    {
        W32kFillMenuColor(Dc, Rect, Key);
        return;
    }
    W32kKFillRect(Dc, Rect, Background != NULL ? Background : W32kGetSysColorBrush(COLOR_MENU));
    Frame = NtGdiCreateSolidBrush(W32kMixMenuColor(W32kGetSysColor(COLOR_MENU), W32kGetSysColor(COLOR_MENUTEXT),
                                                   W32K_MENU_BORDER_SHADE), NULL);
    if (Frame == NULL)
        return;
    W32kKFrameRect(Dc, Rect, Frame);
    NtGdiDeleteObjectApp(Frame);
}

static
VOID
W32kDrawThemedSeparator(
    _In_ HDC Dc,
    _In_ const RECT *Rect,
    _In_ LONG Gutter,
    _In_ LONG Margin,
    _In_ COLORREF Back,
    _In_ COLORREF Text)
{
    LONG Height = Rect->bottom - Rect->top;
    RECT Line = *Rect;

    if (W32kThemeMenuMetrics() != NULL)
    {
        Line.left -= Margin;
        Line.right += Margin;
        Line.top += Height / 2;
        Line.bottom = Line.top + 1;
        W32kFillMenuColor(Dc, &Line, W32kMixMenuColor(Back, Text, W32K_MENU_SEPARATOR_SHADE));
        return;
    }
    Line.left += Gutter;
    Line.top += W32kMenuScale(W32K_MENU_THEME_ITEM_MARGIN) + W32kMenuScale(2) +
                (Height - W32kMenuScale(W32K_MENU_THEME_SEPARATOR_HEIGHT + 2 * W32K_MENU_THEME_ITEM_MARGIN)) / 2;
    Line.bottom = Line.top + 1;
    W32kFillMenuColor(Dc, &Line, W32kMixMenuColor(Back, Text, W32K_MENU_GUTTER_SHADE));
}

static
VOID
W32kDrawThemedHighlight(
    _In_ HDC Dc,
    _In_ const RECT *Rect,
    _In_ LONG Gutter,
    _In_ BOOLEAN Grayed,
    _In_ COLORREF Back,
    _In_ COLORREF Text)
{
    const LNTMENUMETRICS *Metrics = W32kThemeMenuMetrics();
    W32K_MENU_BOX Box = Grayed ? W32kMenuBoxDisabledHot : W32kMenuBoxHot;
    HGDIOBJ PreviousBrush;
    HGDIOBJ PreviousPen;
    LONG Diameter;
    HBRUSH Brush;
    RECT Line;

    if (Metrics == NULL)
    {
        W32kDrawThemedMenuBox(Dc, Rect, Back, Box);
        if (Gutter == 0)
            return;
        Line = *Rect;
        Line.left += Gutter - 1;
        Line.right = Line.left + 1;
        Line.top++;
        Line.bottom--;
        W32kFillMenuColor(Dc, &Line, W32kBlendMenuColor(W32kMixMenuColor(Back, Text, W32K_MENU_GUTTER_SHADE),
                                                        W32kMenuBoxArt[Box].Fill, W32kMenuBoxArt[Box].FillAlpha));
        return;
    }

    Brush = NtGdiCreateSolidBrush(W32kMixMenuColor(Back, Text, W32K_MENU_HOT_SHADE), NULL);
    if (Brush == NULL)
        return;
    Diameter = 2 * W32kMenuScale(Metrics->iItemRadius);
    PreviousPen = NtGdiSelectPen(Dc, (HPEN)W32kKStockObject(NULL_PEN));
    PreviousBrush = NtGdiSelectBrush(Dc, Brush);
    NtGdiRoundRect(Dc, Rect->left, Rect->top, Rect->right + 1, Rect->bottom + 1, Diameter, Diameter);
    if (PreviousBrush != NULL)
        NtGdiSelectBrush(Dc, PreviousBrush);
    if (PreviousPen != NULL)
        NtGdiSelectPen(Dc, PreviousPen);
    NtGdiDeleteObjectApp(Brush);
}

static
VOID
W32kDrawThemedCheck(
    _In_ HDC Dc,
    _In_ const W32K_MENU_ITEM *Item,
    _In_ const RECT *Check,
    _In_ COLORREF Back,
    _In_ COLORREF Text)
{
    LONG Size = W32kMenuScale(W32K_MENU_THEME_CHECK_SIZE);
    COLORREF OldBack;
    COLORREF OldText;
    HGDIOBJ Previous;
    HBITMAP Bitmap;
    RECT Mark;
    HDC Memory;
    LONG X;
    LONG Y;

    Mark.left = 0;
    Mark.top = 0;
    Mark.right = Size;
    Mark.bottom = Size;
    Bitmap = NtGdiCreateBitmap(Size, Size, 1, 1, NULL);
    if (Bitmap == NULL)
        return;
    Memory = NtGdiCreateCompatibleDC(Dc);
    if (Memory != NULL)
    {
        Previous = NtGdiSelectBitmap(Memory, Bitmap);
        W32kDrawFrameMenu(Memory, &Mark, (Item->Type & MFT_RADIOCHECK) ? DFCS_MENUBULLET : DFCS_MENUCHECK);
        X = Check->left + (Check->right - Check->left - Size) / 2;
        Y = Check->top + (Check->bottom - Check->top - Size) / 2;
        OldText = W32kKSetTextColor(Dc, RGB(0, 0, 0));
        OldBack = W32kKSetBkColor(Dc, RGB(255, 255, 255));
        NtGdiBitBlt(Dc, X, Y, Size, Size, Memory, 0, 0, SRCAND, CLR_INVALID, 0);
        W32kKSetTextColor(Dc, W32kMixMenuColor(Text, Back, (Item->State & MF_GRAYED) ? 119 : 36));
        W32kKSetBkColor(Dc, RGB(0, 0, 0));
        NtGdiBitBlt(Dc, X, Y, Size, Size, Memory, 0, 0, SRCPAINT, CLR_INVALID, 0);
        W32kKSetTextColor(Dc, OldText);
        W32kKSetBkColor(Dc, OldBack);
        if (Previous != NULL)
            NtGdiSelectBitmap(Memory, Previous);
        NtGdiDeleteObjectApp(Memory);
    }
    NtGdiDeleteObjectApp(Bitmap);
}

static
VOID
W32kDrawThemedCheckBitmap(
    _In_ HDC Dc,
    _In_ HBITMAP Bitmap,
    _In_ const RECT *Check)
{
    LONG Width = W32kGetSystemMetric(SM_CXMENUCHECK);
    LONG Height = W32kGetSystemMetric(SM_CYMENUCHECK);
    HDC Memory = NtGdiCreateCompatibleDC(Dc);
    HGDIOBJ Previous;

    if (Memory == NULL)
        return;
    Previous = NtGdiSelectBitmap(Memory, Bitmap);
    NtGdiBitBlt(Dc, Check->left + (Check->right - Check->left - Width) / 2,
                Check->top + (Check->bottom - Check->top - Height) / 2, Width, Height, Memory, 0, 0, SRCCOPY, CLR_INVALID, 0);
    if (Previous != NULL)
        NtGdiSelectBitmap(Memory, Previous);
    NtGdiDeleteObjectApp(Memory);
}

static
VOID
W32kDrawThemedArrow(
    _In_ HDC Dc,
    _In_ const RECT *Rect,
    _In_ BOOLEAN Grayed,
    _In_ COLORREF Back,
    _In_ COLORREF Text)
{
    const LNTMENUMETRICS *Metrics = W32kThemeMenuMetrics();
    const LNTMENUARROW *Arrow = W32kLntMenuArrow();
    LONG Height = Rect->bottom - Rect->top;
    LONG Size, Half, Column, X, Y;
    COLORREF Color;
    RECT Line;

    if (Arrow->iSize > 0)
    {
        ASSERT(Arrow->iSize <= LNT_MENU_ARROW_MAX);
        X = Rect->right - W32kMenuScale(Metrics != NULL ? Metrics->iItemPadding : W32K_MENU_THEME_ARROW_RIGHT) - Arrow->iSize;
        W32kKDrawAlphaPixels(Dc, X, Rect->top + (Height - Arrow->iSize) / 2, Arrow->iSize, Arrow->iSize,
                             Grayed ? Arrow->ulDisabled : Arrow->ulNormal);
        return;
    }

    Half = W32kMenuScale(3);
    Size = W32kMenuScale(W32K_MENU_THEME_ARROW_SIZE);
    X = Rect->right - W32kMenuScale(W32K_MENU_THEME_ARROW_RIGHT + W32K_MENU_THEME_ARROW_SIZE) + Half;
    Y = Rect->top + (Height - Size) / 2 + Size / 2;
    Color = W32kMixMenuColor(Text, Back, Grayed ? 119 : 43);
    for (Column = 0; Column <= Half; Column++)
    {
        Line.left = X + Column;
        Line.right = Line.left + 1;
        Line.top = Y - (Half - Column);
        Line.bottom = Y + (Half - Column) + 1;
        W32kFillMenuColor(Dc, &Line, Color);
    }
}

static
VOID
W32kDrawThemedItemText(
    _In_ HDC Dc,
    _In_ const W32K_MENU_ITEM *Item,
    _In_reads_(TextLength) PCWSTR Text,
    _In_ ULONG TextLength,
    _In_ const RECT *Rect,
    _In_ LONG Left,
    _In_ UINT Prefix)
{
    UINT Format = DT_LEFT | DT_VCENTER | DT_SINGLELINE | Prefix;
    HFONT PreviousFont = NULL;
    RECT Area = *Rect;
    ULONG Before;

    for (Before = 0; Before < TextLength; Before++)
    {
        if (Text[Before] == L'\t' || Text[Before] == L'\b')
            break;
    }
    if (Item->State & MFS_DEFAULT)
        PreviousFont = W32kKSelectFont(Dc, W32kGetMenuFont(TRUE));
    W32kKSetTextColor(Dc, W32kGetSysColor((Item->State & MF_GRAYED) ? COLOR_GRAYTEXT : COLOR_MENUTEXT));
    Area.left += Left;
    if (W32kThemeMenuMetrics() == NULL)
    {
        Area.top += W32kMenuScale(W32K_MENU_THEME_ITEM_MARGIN);
        Area.bottom -= W32kMenuScale(W32K_MENU_THEME_ITEM_MARGIN);
    }
    W32kKDrawText(Dc, Text, (INT)Before, &Area, Format);
    if (Before < TextLength)
    {
        if (Text[Before] == L'\t')
        {
            Area.left = Rect->left - Item->Rect.left + (LONG)Item->TabX;
        }
        else
        {
            Area.right = Rect->left - Item->Rect.left + (LONG)Item->TabX;
            Format = DT_RIGHT | DT_VCENTER | DT_SINGLELINE | Prefix;
        }
        W32kKDrawText(Dc, Text + Before + 1, (INT)(TextLength - Before - 1), &Area, Format);
    }
    if (PreviousFont != NULL)
        W32kKSelectFont(Dc, PreviousFont);
}

/* The text comes last: measuring and drawing it runs in user32, which may destroy the menu */
VOID
W32kDrawThemedMenuItem(
    _In_opt_ PW32K_WINDOW Window,
    _In_ PW32K_MENU Menu,
    _In_opt_ PW32K_WINDOW Owner,
    _In_ HDC Dc,
    _In_ const W32K_MENU_ITEM *Item,
    _In_reads_opt_(TextLength) PCWSTR Text,
    _In_ ULONG TextLength,
    _In_ const RECT *Rect,
    _In_ UINT Action)
{
    const LNTMENUMETRICS *Metrics = W32kThemeMenuMetrics();
    COLORREF Back = W32kGetSysColor(COLOR_MENU);
    COLORREF Fore = W32kGetSysColor(COLOR_MENUTEXT);
    BOOLEAN Grayed = (Item->State & MF_GRAYED) != 0;
    BOOLEAN Checked = (Item->State & MF_CHECKED) != 0 && !(Menu->Style & MNS_NOCHECK);
    HBITMAP Mark = (Menu->Style & MNS_NOCHECK) ? NULL :
                   ((Item->State & MF_CHECKED) ? Item->CheckBitmap : Item->UncheckBitmap);
    BOOLEAN DrawBitmap = Item->Bitmap != NULL && !(Checked && (Menu->Style & MNS_CHECKORBMP));
    LONG Gutter = W32kThemedGutter(Menu);
    LONG Margin = W32kThemedCheckMargin();
    UINT Prefix = W32kMenuPrefixFormat(Menu);
    LONG CheckHeight;
    COLORREF Key;
    RECT Check;
    RECT Part;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(!(Item->Type & MF_OWNERDRAW));

    if (W32kMenuGlassKey(Window, &Key))
    {
        Back = Key;
        W32kFillMenuColor(Dc, Rect, Key);
    }
    else
    {
        W32kKFillRect(Dc, Rect, Menu->Background != NULL ? Menu->Background : W32kGetSysColorBrush(COLOR_MENU));
    }
    if (Gutter != 0 && Metrics == NULL)
    {
        Part = *Rect;
        Part.left += Gutter - 1;
        Part.right = Part.left + 1;
        W32kFillMenuColor(Dc, &Part, W32kMixMenuColor(Back, Fore, W32K_MENU_GUTTER_SHADE));
    }
    if (Item->Type & MF_SEPARATOR)
    {
        W32kDrawThemedSeparator(Dc, Rect, Gutter, W32kMenuPopupMargin(Menu), Back, Fore);
        return;
    }
    if (Item->State & MF_HILITE)
        W32kDrawThemedHighlight(Dc, Rect, Gutter, Grayed, Back, Fore);
    W32kKSetBkMode(Dc, TRANSPARENT);

    CheckHeight = W32kMenuScale(W32K_MENU_THEME_CHECK_SIZE);
    if (Item->Bitmap != NULL)
        CheckHeight = max(CheckHeight, Item->BitmapSize.cy);
    CheckHeight += 2 * Margin;
    Check.left = Rect->left + W32kThemedCheckLeft();
    Check.right = Check.left + W32kThemedCheckWidth(Menu);
    Check.top = Rect->top + (Rect->bottom - Rect->top - CheckHeight) / 2;
    Check.bottom = Check.top + CheckHeight;
    if (Checked && Mark == NULL)
    {
        W32kDrawMenuBox(Dc, &Check, Grayed ? W32kMixMenuColor(Back, Fore, 24) : RGB(0x26, 0xA0, 0xDA),
                        W32kBlendMenuColor(Back, Grayed ? RGB(0x34, 0x34, 0x34) : RGB(0x09, 0x26, 0x34), 0x3D));
    }
    Check.left += Margin;
    Check.top += Margin;
    Check.right -= Margin;
    Check.bottom -= Margin;
    if (Mark != NULL)
        W32kDrawThemedCheckBitmap(Dc, Mark, &Check);
    else if (Checked && !DrawBitmap)
        W32kDrawThemedCheck(Dc, Item, &Check, Back, Fore);
    if (DrawBitmap)
    {
        Part = Check;
        Part.left += (Check.right - Check.left - Item->BitmapSize.cx) / 2;
        Part.right = Part.left + Item->BitmapSize.cx;
        W32kDrawBitmapItem(Window, Dc, Item, &Part, Menu, Owner, Action);
    }
    if (Item->Type & MF_POPUP)
        W32kDrawThemedArrow(Dc, Rect, Grayed, Back, Fore);
    if (Text != NULL)
        W32kDrawThemedItemText(Dc, Item, Text, TextLength, Rect, Gutter + W32kThemedTextLeft(), Prefix);
}

static
BOOLEAN
W32kGlassShowsWindow(
    _In_ PW32K_WINDOW Window,
    _In_ PW32K_WINDOW Popup)
{
    return Window != Popup && Window->Fnid != (W32K_FNID_BUILTIN | W32kProcMenu) && (Window->Style & WS_VISIBLE) &&
           !(Window->Style & WS_MINIMIZE) && !(Window->ExStyle & WS_EX_TOOLWINDOW) && !W32kIsShellWindow(Window) &&
           !W32kIsCompositorOwned(Window);
}

static
ULONG
W32kMenuGlassSample(
    _In_ PW32K_WINDOW Popup,
    _In_ const LNTMENUGLASS *Glass,
    _In_ LONG X,
    _In_ LONG Y)
{
    PLIST_ENTRY Head = &Popup->Parent->Children;
    PW32K_WINDOW Window;
    PLIST_ENTRY Entry;
    LONG Column;
    LONG Row;

    for (Entry = Head->Flink; Entry != Head; Entry = Entry->Flink)
    {
        Window = CONTAINING_RECORD(Entry, W32K_WINDOW, SiblingLink);
        if (W32kGlassShowsWindow(Window, Popup) && X >= Window->WindowRect.left && X < Window->WindowRect.right &&
            Y >= Window->WindowRect.top && Y < Window->WindowRect.bottom)
        {
            return W32kGetPropertyByName(Window, DWM_PROP_IMMERSIVE_DARK_MODE) != NULL ? W32K_MENU_GLASS_DARK_LUMA :
                                                                                        Glass->ulWindowLuma;
        }
    }
    Column = (X - Glass->rcGrid.left) * LNT_GLASS_GRID_COLUMNS / (Glass->rcGrid.right - Glass->rcGrid.left);
    Row = (Y - Glass->rcGrid.top) * LNT_GLASS_GRID_ROWS / (Glass->rcGrid.bottom - Glass->rcGrid.top);
    Column = min(max(Column, 0), LNT_GLASS_GRID_COLUMNS - 1);
    Row = min(max(Row, 0), LNT_GLASS_GRID_ROWS - 1);
    return Glass->bLuma[Row][Column] * 4;
}

/* The tint follows the brightness of what the popup covers */
static
VOID
W32kSetMenuGlass(
    _Inout_ PW32K_WINDOW Window,
    _In_ const LNTMENUGLASS *Glass,
    _In_ const RECT *Position)
{
    LONG Width = Position->right - Position->left;
    LONG Height = Position->bottom - Position->top;
    LONG Columns = min(W32K_MENU_GLASS_SAMPLES, max(2, (Width + W32K_MENU_GLASS_STEP / 2) / W32K_MENU_GLASS_STEP));
    LONG Rows = min(W32K_MENU_GLASS_SAMPLES, max(2, (Height + W32K_MENU_GLASS_STEP / 2) / W32K_MENU_GLASS_STEP));
    LONG Column, Row;
    ULONG Sum = 0;
    ULONG Level;

    ASSERT(Glass->ulGlass != 0);
    ASSERT(Glass->rcGrid.right > Glass->rcGrid.left);
    ASSERT(Glass->rcGrid.bottom > Glass->rcGrid.top);

    for (Row = 0; Row < Rows; Row++)
    {
        for (Column = 0; Column < Columns; Column++)
        {
            Sum += W32kMenuGlassSample(Window, Glass, Position->left + (2 * Column + 1) * Width / (2 * Columns),
                                       Position->top + (2 * Row + 1) * Height / (2 * Rows));
        }
    }
    Level = (Sum / (ULONG)(Columns * Rows) + W32K_MENU_GLASS_LEVEL_STEP / 2) / W32K_MENU_GLASS_LEVEL_STEP;
    ASSERT(Level < LNT_GLASS_LEVELS);
    W32kSetPropertyByName(Window, DWM_PROP_SYSTEM_BACKDROP_TYPE, (HANDLE)(ULONG_PTR)DWM_BACKDROP_TRANSIENT);
    W32kSetPropertyByName(Window, DWM_PROP_BACKDROP_REGION, (HANDLE)(ULONG_PTR)DWM_BACKDROP_REGION_WINDOW);
    W32kSetPropertyByName(Window, DWM_PROP_BACKDROP_COLOR, (HANDLE)((ULONG_PTR)Glass->crKey + 1));
    W32kSetPropertyByName(Window, DWM_PROP_BACKDROP_COLORIZATION, (HANDLE)((ULONG_PTR)Glass->crTint[Level] + 1));
    W32kSetPropertyByName(Window, DWM_PROP_BACKDROP_OPACITY, (HANDLE)((ULONG_PTR)Glass->bAlpha[Level] + 1));
    W32kSetPropertyByName(Window, DWM_PROP_BACKDROP_GLASS, (HANDLE)(ULONG_PTR)Glass->ulGlass);
}

/* The compositor plays the transition when it sees a new sequence number: a fade, a slide, or the theme's growth from the anchor */
static
VOID
W32kSetMenuTransition(
    _Inout_ PW32K_WINDOW Window,
    _In_ const W32K_MENU_TRANSITION *Transition)
{
    PW32K_WINDOW Desktop = Window->Desktop != NULL ? W32kGetDesktopWindow(Window->Desktop) : NULL;
    ULONG Theme = Desktop != NULL ? (ULONG)(ULONG_PTR)W32kGetPropertyByName(Desktop, DWM_PROP_MENU_TRANSITION) : 0;
    LONG Scale = (LONG)(Theme & 0x3FF);
    ULONG Units = (Theme >> 10) & 0xFF;
    ULONG Duration = W32K_MENU_TRANSITION_MS;
    LONG Distance;
    RECT From = Transition->Position;
    POINT Origin;

    ASSERT(Transition->Sequence != 0);

    if (Scale != 0 && Scale <= 1000 && Units != 0)
    {
        Origin.x = min(max(Transition->Anchor.x, From.left), From.right);
        Origin.y = min(max(Transition->Anchor.y, From.top), From.bottom);
        From.left = Origin.x + (From.left - Origin.x) * Scale / 1000;
        From.right = Origin.x + (From.right - Origin.x) * Scale / 1000;
        From.top = Origin.y + (From.top - Origin.y) * Scale / 1000;
        From.bottom = Origin.y + (From.bottom - Origin.y) * Scale / 1000;
        W32kOffsetRect(&From, 0, (LONG)(CHAR)((Theme >> 18) & 0xFF));
        Duration = Units * DWM_TRANSITION_UNIT_MS;
        W32kSetPropertyByName(Window, DWM_PROP_TRANSITION_CURVE,
                              W32kGetPropertyByName(Desktop, DWM_PROP_MENU_TRANSITION_CURVE));
    }
    else if (W32kGetSystemParameterLocked(SPI_GETMENUFADE) == 0)
    {
        Distance = min(From.bottom - From.top, W32K_MENU_SLIDE_DISTANCE);
        if (Transition->Flags & TPM_HORPOSANIMATION)
            W32kOffsetRect(&From, -Distance, 0);
        else if (Transition->Flags & TPM_HORNEGANIMATION)
            W32kOffsetRect(&From, Distance, 0);
        else if (Transition->Flags & TPM_VERNEGANIMATION)
            W32kOffsetRect(&From, 0, Distance);
        else
            W32kOffsetRect(&From, 0, -Distance);
    }
    W32kSetPropertyByName(Window, DWM_PROP_TRANSITION_FROM_LT, (HANDLE)(ULONG_PTR)DWM_TRANSITION_POINT(From.left, From.top));
    W32kSetPropertyByName(Window, DWM_PROP_TRANSITION_FROM_RB, (HANDLE)(ULONG_PTR)DWM_TRANSITION_POINT(From.right, From.bottom));
    W32kSetPropertyByName(Window, DWM_PROP_TRANSITION,
                          (HANDLE)(ULONG_PTR)DWM_TRANSITION_PACK(Transition->Sequence, 0, 255, Duration));
}

/* Called before the popup is shown, so that its first composed frame already has the theme's shape and glass */
VOID
W32kPrepareThemedPopup(
    _Inout_ PW32K_WINDOW Window,
    _In_ const W32K_MENU *Menu,
    _In_ const W32K_MENU_TRANSITION *Transition)
{
    const LNTMENUMETRICS *Metrics = W32kIsMenuThemed(Menu) ? W32kThemeMenuMetrics() : NULL;
    const LNTMENUGLASS *Glass = W32kLntMenuGlass();

    ASSERT(W32kIsUserLockedExclusive());

    if (Metrics != NULL && Metrics->iRadius > 0)
        W32kSetPropertyByName(Window, DWM_PROP_CORNER_RADIUS, (HANDLE)(ULONG_PTR)W32kMenuScale(Metrics->iRadius));
    if (Metrics != NULL && Menu->Background == NULL && Glass->ulGlass != 0 && Window->Parent != NULL)
        W32kSetMenuGlass(Window, Glass, &Transition->Position);
    if (!(Transition->Flags & TPM_NOANIMATION) && W32kGetSystemParameterLocked(SPI_GETMENUANIMATION) != 0)
        W32kSetMenuTransition(Window, Transition);
}
