/*
 * Default window procedure: the non-client area
 *
 * Copyright 1993, 1996 Alexandre Julliard
 * Copyright 1995 Alex Korobka
 * Copyright 2022 Jacek Caban for CodeWeavers
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include "userp.h"
#include "dpivirt.h"

#define W32K_TAG_NC 'cN3W'
#define W32K_CAPTION_TEXT 256
#define W32K_CAPTION_STRING_MAX 0x7FFF

INT W32kGetAppClipBox(_In_ HDC Handle, _Out_ PRECT Result, _Out_opt_ PRECT VisRect);
HBRUSH APIENTRY NtGdiCreatePatternBrushInternal(_In_ HBITMAP Bitmap, _In_ BOOL Pen, _In_ BOOL Dib);

static
BOOLEAN
W32kHasDialogFrame(
    _In_ ULONG Style,
    _In_ ULONG ExStyle)
{
    return (ExStyle & WS_EX_DLGMODALFRAME) || ((Style & WS_DLGFRAME) && !(Style & WS_THICKFRAME));
}

static
BOOLEAN
W32kHasThickFrame(
    _In_ ULONG Style,
    _In_ ULONG ExStyle)
{
    UNREFERENCED_PARAMETER(ExStyle);
    return (Style & WS_THICKFRAME) && (Style & (WS_DLGFRAME | WS_BORDER)) != WS_DLGFRAME;
}

static
BOOLEAN
W32kHasThinFrame(
    _In_ ULONG Style)
{
    return (Style & WS_BORDER) || !(Style & (WS_CHILD | WS_POPUP));
}

static
BOOLEAN
W32kHasBigFrame(
    _In_ ULONG Style,
    _In_ ULONG ExStyle)
{
    return (Style & (WS_THICKFRAME | WS_DLGFRAME)) || (ExStyle & WS_EX_DLGMODALFRAME);
}

static
BOOLEAN
W32kHasStaticOuterFrame(
    _In_ ULONG ExStyle)
{
    return (ExStyle & (WS_EX_STATICEDGE | WS_EX_DLGMODALFRAME)) == WS_EX_STATICEDGE;
}

BOOLEAN
W32kWindowHasMenu(
    _In_ PW32K_WINDOW Window)
{
    return (Window->Style & (WS_CHILD | WS_POPUP)) != WS_CHILD && W32kWindowMenuHandle(Window) != NULL;
}

VOID
W32kInflate(
    _Inout_ PRECT Rect,
    _In_ LONG X,
    _In_ LONG Y)
{
    Rect->left -= X;
    Rect->top -= Y;
    Rect->right += X;
    Rect->bottom += Y;
}

static
BOOLEAN
W32kPtInRect(
    _In_ const RECT *Rect,
    _In_ POINT Point)
{
    return Point.x >= Rect->left && Point.x < Rect->right && Point.y >= Rect->top && Point.y < Rect->bottom;
}

static
BOOLEAN
W32kIntersectRect(
    _Out_ PRECT Result,
    _In_ const RECT *First,
    _In_ const RECT *Second)
{
    Result->left = max(First->left, Second->left);
    Result->top = max(First->top, Second->top);
    Result->right = min(First->right, Second->right);
    Result->bottom = min(First->bottom, Second->bottom);
    if (Result->left >= Result->right || Result->top >= Result->bottom)
    {
        RtlZeroMemory(Result, sizeof(*Result));
        return FALSE;
    }
    return TRUE;
}

static const signed char W32kLtInnerNormal[] = {
    -1, -1,                 -1,                 -1,
    -1, COLOR_BTNHIGHLIGHT, COLOR_BTNHIGHLIGHT, -1,
    -1, COLOR_3DDKSHADOW,   COLOR_3DDKSHADOW,   -1,
    -1, -1,                 -1,                 -1
};

static const signed char W32kLtOuterNormal[] = {
    -1,                 COLOR_3DLIGHT, COLOR_BTNSHADOW, -1,
    COLOR_BTNHIGHLIGHT, COLOR_3DLIGHT, COLOR_BTNSHADOW, -1,
    COLOR_3DDKSHADOW,   COLOR_3DLIGHT, COLOR_BTNSHADOW, -1,
    -1,                 COLOR_3DLIGHT, COLOR_BTNSHADOW, -1
};

static const signed char W32kRbInnerNormal[] = {
    -1, -1,              -1,              -1,
    -1, COLOR_BTNSHADOW, COLOR_BTNSHADOW, -1,
    -1, COLOR_3DLIGHT,   COLOR_3DLIGHT,   -1,
    -1, -1,              -1,              -1
};

static const signed char W32kRbOuterNormal[] = {
    -1,              COLOR_3DDKSHADOW, COLOR_BTNHIGHLIGHT, -1,
    COLOR_BTNSHADOW, COLOR_3DDKSHADOW, COLOR_BTNHIGHLIGHT, -1,
    COLOR_3DLIGHT,   COLOR_3DDKSHADOW, COLOR_BTNHIGHLIGHT, -1,
    -1,              COLOR_3DDKSHADOW, COLOR_BTNHIGHLIGHT, -1
};

static const signed char W32kLtrbOuterMono[] = {
    -1,           COLOR_WINDOWFRAME, COLOR_WINDOWFRAME, COLOR_WINDOWFRAME,
    COLOR_WINDOW, COLOR_WINDOWFRAME, COLOR_WINDOWFRAME, COLOR_WINDOWFRAME,
    COLOR_WINDOW, COLOR_WINDOWFRAME, COLOR_WINDOWFRAME, COLOR_WINDOWFRAME,
    COLOR_WINDOW, COLOR_WINDOWFRAME, COLOR_WINDOWFRAME, COLOR_WINDOWFRAME,
};

static const signed char W32kLtrbInnerMono[] = {
    -1, -1,           -1,           -1,
    -1, COLOR_WINDOW, COLOR_WINDOW, COLOR_WINDOW,
    -1, COLOR_WINDOW, COLOR_WINDOW, COLOR_WINDOW,
    -1, COLOR_WINDOW, COLOR_WINDOW, COLOR_WINDOW,
};

static
HBRUSH
W32kEdgeBrush(
    _In_ signed char Color)
{
    if (Color == -1)
        return (HBRUSH)W32kKStockObject(NULL_BRUSH);
    return W32kGetSysColorBrush(Color);
}

BOOL
W32kDrawRectEdge(
    _In_ HDC Dc,
    _Inout_ PRECT Rect,
    _In_ UINT Type,
    _In_ UINT Flags,
    _In_ UINT Width)
{
    LONG LbiOffset = 0, LtiOffset = 0, RtiOffset = 0, RbiOffset = 0;
    HBRUSH LtiBrush, LtoBrush, RbiBrush, RboBrush;
    RECT Inner = *Rect, Part;
    UINT Index = Type & (BDR_INNER | BDR_OUTER);
    LONG W = (LONG)Width;
    BOOL Result;
    LONG Add;

    Result = !((Type & BDR_INNER) == BDR_INNER || (Type & BDR_OUTER) == BDR_OUTER) && !(Flags & (BF_FLAT | BF_MONO));

    if ((Flags & BF_BOTTOMLEFT) == BF_BOTTOMLEFT)
        LbiOffset = W;
    if ((Flags & BF_TOPRIGHT) == BF_TOPRIGHT)
        RtiOffset = W;
    if ((Flags & BF_BOTTOMRIGHT) == BF_BOTTOMRIGHT)
        RbiOffset = W;
    if ((Flags & BF_TOPLEFT) == BF_TOPLEFT)
        LtiOffset = W;

    LtiBrush = W32kEdgeBrush(W32kLtInnerNormal[Index]);
    LtoBrush = W32kEdgeBrush(W32kLtOuterNormal[Index]);
    RbiBrush = W32kEdgeBrush(W32kRbInnerNormal[Index]);
    RboBrush = W32kEdgeBrush(W32kRbOuterNormal[Index]);

    if (Flags & BF_TOP)
    {
        Part = Inner;
        Part.bottom = Part.top + W;
        W32kKFillRect(Dc, &Part, LtoBrush);
    }
    if (Flags & BF_LEFT)
    {
        Part = Inner;
        Part.right = Part.left + W;
        W32kKFillRect(Dc, &Part, LtoBrush);
    }
    if (Flags & BF_BOTTOM)
    {
        Part = Inner;
        Part.top = Part.bottom - W;
        W32kKFillRect(Dc, &Part, RboBrush);
    }
    if (Flags & BF_RIGHT)
    {
        Part = Inner;
        Part.left = Part.right - W;
        W32kKFillRect(Dc, &Part, RboBrush);
    }

    if (Flags & BF_TOP)
    {
        Part.left = Inner.left + LtiOffset;
        Part.top = Inner.top + W;
        Part.right = Inner.right - RtiOffset;
        Part.bottom = Inner.top + 2 * W;
        W32kKFillRect(Dc, &Part, LtiBrush);
    }
    if (Flags & BF_LEFT)
    {
        Part.left = Inner.left + W;
        Part.top = Inner.top + LtiOffset;
        Part.right = Inner.left + 2 * W;
        Part.bottom = Inner.bottom - LbiOffset;
        W32kKFillRect(Dc, &Part, LtiBrush);
    }
    if (Flags & BF_BOTTOM)
    {
        Part.left = Inner.left + LbiOffset;
        Part.top = Inner.bottom - 2 * W;
        Part.right = Inner.right - RbiOffset;
        Part.bottom = Inner.bottom - W;
        W32kKFillRect(Dc, &Part, RbiBrush);
    }
    if (Flags & BF_RIGHT)
    {
        Part.left = Inner.right - 2 * W;
        Part.top = Inner.top + RtiOffset;
        Part.right = Inner.right - W;
        Part.bottom = Inner.bottom - RbiOffset;
        W32kKFillRect(Dc, &Part, RbiBrush);
    }

    if (((Flags & BF_MIDDLE) && Result) || (Flags & BF_ADJUST))
    {
        Add = (W32kLtrbInnerMono[Index] != -1 ? W : 0) + (W32kLtrbOuterMono[Index] != -1 ? W : 0);
        if (Flags & BF_LEFT)
            Inner.left += Add;
        if (Flags & BF_RIGHT)
            Inner.right -= Add;
        if (Flags & BF_TOP)
            Inner.top += Add;
        if (Flags & BF_BOTTOM)
            Inner.bottom -= Add;
        if ((Flags & BF_MIDDLE) && Result)
            W32kKFillRect(Dc, &Inner, W32kGetSysColorBrush((Flags & BF_MONO) ? COLOR_WINDOW : COLOR_BTNFACE));
        if (Flags & BF_ADJUST)
            *Rect = Inner;
    }
    return Result;
}

static
LONG
W32kSizingBorderWidth(
    _In_ PW32K_WINDOW Window)
{
    return W32kWindowMetric(Window, SM_CXFRAME) + W32kWindowMetric(Window, SM_CXPADDEDBORDER);
}

static
BOOLEAN
W32kHasPaddedCaption(
    _In_ ULONG Style)
{
    return (Style & WS_CAPTION) == WS_CAPTION && W32kGetSystemMetric(SM_CXPADDEDBORDER) != 0;
}

/* The window rectangle without the frame, relative to the window */
VOID
W32kNcInsideRect(
    _In_ PW32K_WINDOW Window,
    _Out_ PRECT Rect)
{
    ULONG Style = Window->Style;
    ULONG ExStyle = Window->ExStyle;

    Rect->left = 0;
    Rect->top = 0;
    Rect->right = Window->WindowRect.right - Window->WindowRect.left;
    Rect->bottom = Window->WindowRect.bottom - Window->WindowRect.top;

    if (W32kHasThickFrame(Style, ExStyle) || W32kHasPaddedCaption(Style))
        W32kInflate(Rect, -W32kSizingBorderWidth(Window), -W32kSizingBorderWidth(Window));
    else if (W32kHasDialogFrame(Style, ExStyle))
        W32kInflate(Rect, -W32kWindowMetric(Window, SM_CXDLGFRAME), -W32kWindowMetric(Window, SM_CYDLGFRAME));
    else if (W32kHasThinFrame(Style))
        W32kInflate(Rect, -W32kWindowMetric(Window, SM_CXBORDER), -W32kWindowMetric(Window, SM_CYBORDER));

    if ((Style & WS_CHILD) && !(ExStyle & WS_EX_MDICHILD))
    {
        if (ExStyle & WS_EX_CLIENTEDGE)
            W32kInflate(Rect, -W32kWindowMetric(Window, SM_CXEDGE), -W32kWindowMetric(Window, SM_CYEDGE));
        if (ExStyle & WS_EX_STATICEDGE)
            W32kInflate(Rect, -W32kWindowMetric(Window, SM_CXBORDER), -W32kWindowMetric(Window, SM_CYBORDER));
    }
}

/* The screen rectangle of the system menu button, where the system menu pops up */
VOID
W32kGetSysPopupPos(
    _In_ PW32K_WINDOW Window,
    _Out_ PRECT Rect)
{
    if (Window->Style & WS_MINIMIZE)
    {
        *Rect = Window->WindowRect;
        return;
    }
    W32kNcInsideRect(Window, Rect);
    Rect->right = Rect->left + W32kWindowMetric(Window, SM_CYCAPTION) - 1;
    Rect->bottom = Rect->top + W32kWindowMetric(Window, SM_CYCAPTION) - 1;
    W32kOffsetRect(Rect, Window->WindowRect.left, Window->WindowRect.top);
}

static
VOID
W32kDrawNcFrame(
    _In_ PW32K_WINDOW Window,
    _In_ HDC Dc,
    _Inout_ PRECT Rect,
    _In_ BOOLEAN Active,
    _In_ ULONG Style,
    _In_ ULONG ExStyle)
{
    INT Width, Height;
    INT Color;

    if ((Style & WS_THICKFRAME) || W32kHasPaddedCaption(Style))
    {
        Width = W32kSizingBorderWidth(Window) - W32kWindowMetric(Window, SM_CXDLGFRAME);
        Height = W32kSizingBorderWidth(Window) - W32kWindowMetric(Window, SM_CYDLGFRAME);
        NtGdiSelectBrush(Dc, W32kGetSysColorBrush(Active ? COLOR_ACTIVEBORDER : COLOR_INACTIVEBORDER));
        NtGdiPatBlt(Dc, Rect->left, Rect->top, Rect->right - Rect->left, Height, PATCOPY);
        NtGdiPatBlt(Dc, Rect->left, Rect->top, Width, Rect->bottom - Rect->top, PATCOPY);
        NtGdiPatBlt(Dc, Rect->left, Rect->bottom - 1, Rect->right - Rect->left, -Height, PATCOPY);
        NtGdiPatBlt(Dc, Rect->right - 1, Rect->top, -Width, Rect->bottom - Rect->top, PATCOPY);
        W32kInflate(Rect, -Width, -Height);
    }

    if ((Style & (WS_BORDER | WS_DLGFRAME)) || (ExStyle & WS_EX_DLGMODALFRAME))
    {
        Width = W32kWindowMetric(Window, SM_CXDLGFRAME) - W32kWindowMetric(Window, SM_CXEDGE);
        Height = W32kWindowMetric(Window, SM_CYDLGFRAME) - W32kWindowMetric(Window, SM_CYEDGE);
        if (ExStyle & (WS_EX_DLGMODALFRAME | WS_EX_CLIENTEDGE))
            Color = COLOR_3DFACE;
        else if (ExStyle & WS_EX_STATICEDGE)
            Color = COLOR_WINDOWFRAME;
        else if (Style & (WS_DLGFRAME | WS_THICKFRAME))
            Color = COLOR_3DFACE;
        else
            Color = COLOR_WINDOWFRAME;
        NtGdiSelectBrush(Dc, W32kGetSysColorBrush(Color));
        NtGdiPatBlt(Dc, Rect->left, Rect->top, Rect->right - Rect->left, Height, PATCOPY);
        NtGdiPatBlt(Dc, Rect->left, Rect->top, Width, Rect->bottom - Rect->top, PATCOPY);
        NtGdiPatBlt(Dc, Rect->left, Rect->bottom - 1, Rect->right - Rect->left, -Height, PATCOPY);
        NtGdiPatBlt(Dc, Rect->right - 1, Rect->top, -Width, Rect->bottom - Rect->top, PATCOPY);
        W32kInflate(Rect, -Width, -Height);
    }
}

static
HANDLE
W32kCallImageClient(
    _In_ W32K_CALLBACK Callback,
    _In_reads_bytes_(Length) PVOID Params,
    _In_ ULONG Length)
{
    ULONG OutputLength;
    PVOID Output;
    HANDLE Handle = NULL;
    NTSTATUS Status;

    ASSERT(W32kIsUserLockedExclusive());

    Status = W32kCallClient(Callback, Params, Length, &Output, &OutputLength);
    ASSERT(W32kIsUserLockedExclusive());
    if (!NT_SUCCESS(Status) || Output == NULL || OutputLength < sizeof(HANDLE))
        return NULL;
    _SEH2_TRY
    {
        ProbeForRead(Output, sizeof(HANDLE), sizeof(UCHAR));
        Handle = *(volatile HANDLE *)Output;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Handle = NULL;
    }
    _SEH2_END;
    return Handle;
}

HICON
W32kLoadDefaultWindowIcon(VOID)
{
    W32K_LOAD_IMAGE_PARAMS Params;

    ASSERT(W32kIsUserLockedExclusive());

    RtlZeroMemory(&Params, sizeof(Params));
    Params.Name = (const WCHAR *)(ULONG_PTR)IDI_WINLOGO;
    Params.Type = IMAGE_ICON;
    Params.Width = W32kGetSystemMetric(SM_CXSMICON);
    Params.Height = W32kGetSystemMetric(SM_CYSMICON);
    Params.Flags = LR_DEFAULTCOLOR | LR_SHARED;
    return (HICON)W32kCallImageClient(W32kCallbackLoadImage, &Params, sizeof(Params));
}

HICON
W32kDefaultWindowIcon(VOID)
{
    HICON Icon;

    ASSERT(W32kIsUserLockedExclusive());

    Icon = W32kSystemWindowIcon();
    return Icon != NULL ? Icon : W32kLoadDefaultWindowIcon();
}

HICON
NTAPI
NtUserInternalGetWindowIcon(
    _In_ HWND Handle,
    _In_ UINT Type)
{
    W32K_LOAD_IMAGE_PARAMS Load;
    W32K_COPY_IMAGE_PARAMS Copy;
    PW32K_WINDOW Window;
    HICON Icon;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return NULL;
    }

    switch (Type)
    {
        case ICON_BIG:
            Icon = Window->Icon;
            if (Icon == NULL && Window->Class != NULL)
                Icon = (HICON)Window->Class->Icon;
            break;
        case ICON_SMALL:
        case ICON_SMALL2:
            Icon = Window->SmallIcon;
            if (Icon == NULL)
                Icon = Window->SystemSmallIcon;
            if (Icon == NULL && Window->Class != NULL)
                Icon = (HICON)W32kClassSmallIcon(Window->Class);
            if (Icon == NULL && Window->Class != NULL)
                Icon = (HICON)Window->Class->Icon;
            break;
        default:
            W32kLeaveUser();
            W32kSetLastError(ERROR_INVALID_PARAMETER);
            return NULL;
    }

    if (Icon == NULL)
    {
        RtlZeroMemory(&Load, sizeof(Load));
        Load.Name = (const WCHAR *)(ULONG_PTR)IDI_APPLICATION;
        Load.Type = IMAGE_ICON;
        Load.Flags = LR_SHARED | LR_DEFAULTSIZE;
        Icon = (HICON)W32kCallImageClient(W32kCallbackLoadImage, &Load, sizeof(Load));
    }
    if (Icon != NULL)
    {
        RtlZeroMemory(&Copy, sizeof(Copy));
        Copy.Image = Icon;
        Copy.Type = IMAGE_ICON;
        Icon = (HICON)W32kCallImageClient(W32kCallbackCopyImage, &Copy, sizeof(Copy));
    }
    W32kLeaveUser();
    return Icon;
}

/* The icon of the caption: the window's, then its class's, then the default one; the default one calls user32 until the session has its own */
HICON
W32kNcIcon(
    _In_ PW32K_WINDOW Window,
    _In_ BOOLEAN LoadDefault)
{
    HICON Icon;

    Icon = Window->SmallIcon;
    if (Icon == NULL)
        Icon = Window->SystemSmallIcon;
    if (Icon == NULL)
        Icon = Window->Icon;
    if (Icon == NULL && Window->Class != NULL)
        Icon = (HICON)W32kClassSmallIcon(Window->Class);
    if (Icon == NULL && Window->Class != NULL)
        Icon = (HICON)Window->Class->Icon;
    if (Icon == NULL && !(Window->ExStyle & WS_EX_DLGMODALFRAME))
        Icon = LoadDefault ? W32kDefaultWindowIcon() : W32kSystemWindowIcon();
    return Icon;
}

static
VOID
W32kDrawCaptionBar(
    _In_ HDC Dc,
    _In_ const RECT *Rect,
    _In_ ULONG Style,
    _In_ BOOLEAN Active,
    _In_ BOOLEAN Gradient)
{
    COLORREF Left, Right;
    LONG Buttons;
    RECT Part;

    if (!Gradient)
    {
        W32kKFillRect(Dc, Rect, W32kGetSysColorBrush(Active ? COLOR_ACTIVECAPTION : COLOR_INACTIVECAPTION));
        return;
    }

    Left = W32kGetSysColor(Active ? COLOR_ACTIVECAPTION : COLOR_INACTIVECAPTION);
    Right = W32kGetSysColor(Active ? COLOR_GRADIENTACTIVECAPTION : COLOR_GRADIENTINACTIVECAPTION);
    Buttons = W32kGetSystemMetric(SM_CYCAPTION) - 1;
    if ((Style & WS_SYSMENU) && (Style & (WS_MAXIMIZEBOX | WS_MINIMIZEBOX)))
        Buttons += 2 * (W32kGetSystemMetric(SM_CXSIZE) + 1);

    Part = *Rect;
    Part.right = (Style & WS_SYSMENU) ? min(Rect->left + W32kGetSystemMetric(SM_CXSMICON), Rect->right) : Rect->left;
    if (Part.right > Part.left)
        W32kKFillRect(Dc, &Part, W32kGetSysColorBrush(Active ? COLOR_ACTIVECAPTION : COLOR_INACTIVECAPTION));
    Part.left = Part.right;
    Part.right = max(Part.left, Rect->right - Buttons);
    if (Part.right > Part.left)
        W32kKGradientFillH(Dc, &Part, Left, Right);
    Part.left = Part.right;
    Part.right = Rect->right;
    if (Part.right > Part.left)
        W32kKFillRect(Dc, &Part,
                      W32kGetSysColorBrush(Active ? COLOR_GRADIENTACTIVECAPTION : COLOR_GRADIENTINACTIVECAPTION));
}

BOOLEAN
W32kDrawNcSysButton(
    _In_ PW32K_WINDOW Window,
    _In_ HDC Dc,
    _In_ BOOLEAN Down)
{
    HICON Icon;
    RECT Rect;

    ASSERT(W32kIsUserLockedExclusive());

    UNREFERENCED_PARAMETER(Down);

    Icon = W32kNcIcon(Window, TRUE);
    if (Icon == NULL || !W32kWindowAlive(Window))
        return FALSE;
    W32kNcInsideRect(Window, &Rect);
    W32kDrawIcon(Dc, Rect.left + 2, Rect.top + (W32kWindowMetric(Window, SM_CYCAPTION) - W32kWindowMetric(Window, SM_CYSMICON)) / 2,
                 Icon, W32kWindowMetric(Window, SM_CXSMICON), W32kWindowMetric(Window, SM_CYSMICON), 0, NULL, DI_NORMAL);
    return TRUE;
}

static
INT
W32kMakeSquareRect(
    _In_ const RECT *Source,
    _Out_ PRECT Target)
{
    INT Width = Source->right - Source->left;
    INT Height = Source->bottom - Source->top;
    INT Small = Width > Height ? Height : Width;

    *Target = *Source;
    if (Width < Height)
    {
        Target->top += (Height - Width) / 2;
        Target->bottom = Target->top + Small;
    }
    else if (Width > Height)
    {
        Target->left += (Width - Height) / 2;
        Target->right = Target->left + Small;
    }
    return Small;
}

/* A 50% dither brush; the caller deletes it */
HBRUSH
W32kCreate55AABrush(VOID)
{
    static const WORD Pattern[] = { 0x5555, 0xAAAA, 0x5555, 0xAAAA, 0x5555, 0xAAAA, 0x5555, 0xAAAA };
    HBITMAP Bitmap;
    HBRUSH Brush;

    Bitmap = W32kKCreateMonoBitmap(8, 8, Pattern, sizeof(Pattern));
    if (Bitmap == NULL)
        return NULL;
    Brush = NtGdiCreatePatternBrushInternal(Bitmap, FALSE, FALSE);
    NtGdiDeleteObjectApp(Bitmap);
    return Brush;
}

static
VOID
W32kDrawCheckedRect(
    _In_ HDC Dc,
    _In_ const RECT *Rect)
{
    HGDIOBJ PreviousBrush;
    COLORREF PreviousBk;
    HBRUSH Brush;

    if (W32kGetSysColor(COLOR_BTNHIGHLIGHT) != RGB(255, 255, 255))
    {
        W32kKFillRect(Dc, Rect, W32kGetSysColorBrush(COLOR_BTNHIGHLIGHT));
        return;
    }
    W32kKFillRect(Dc, Rect, W32kGetSysColorBrush(COLOR_BTNFACE));
    Brush = W32kCreate55AABrush();
    if (Brush == NULL)
        return;
    PreviousBk = W32kKSetBkColor(Dc, RGB(255, 255, 255));
    PreviousBrush = NtGdiSelectBrush(Dc, Brush);
    NtGdiPatBlt(Dc, Rect->left, Rect->top, Rect->right - Rect->left, Rect->bottom - Rect->top, 0x00FA0089);
    if (PreviousBrush != NULL)
        NtGdiSelectBrush(Dc, PreviousBrush);
    W32kKSetBkColor(Dc, PreviousBk);
    NtGdiDeleteObjectApp(Brush);
}

static
BOOL
W32kDrawPushButton(
    _In_ HDC Dc,
    _Inout_ PRECT Rect,
    _In_ UINT Flags)
{
    RECT Inner = *Rect;
    UINT Edge;
    UINT EdgeFlags;

    Edge = (Flags & (DFCS_PUSHED | DFCS_CHECKED | DFCS_FLAT)) ? EDGE_SUNKEN : EDGE_RAISED;
    if (Flags & DFCS_CHECKED)
    {
        if (Flags & DFCS_MONO)
            W32kDrawRectEdge(Dc, &Inner, Edge, BF_MONO | BF_RECT | BF_ADJUST, 1);
        else
            W32kDrawRectEdge(Dc, &Inner, Edge, (Flags & DFCS_FLAT) | BF_RECT | BF_SOFT | BF_ADJUST, 1);
        if (!(Flags & DFCS_TRANSPARENT))
            W32kDrawCheckedRect(Dc, &Inner);
    }
    else if (Flags & DFCS_MONO)
    {
        W32kDrawRectEdge(Dc, &Inner, Edge, BF_MONO | BF_RECT | BF_ADJUST, 1);
        if (!(Flags & DFCS_TRANSPARENT))
            W32kKFillRect(Dc, &Inner, W32kGetSysColorBrush(COLOR_BTNFACE));
    }
    else
    {
        EdgeFlags = BF_RECT | BF_SOFT | (Flags & DFCS_FLAT);
        if (!(Flags & DFCS_TRANSPARENT))
            EdgeFlags |= BF_MIDDLE;
        W32kDrawRectEdge(Dc, Rect, Edge, EdgeFlags, 1);
    }
    if (Flags & DFCS_ADJUSTRECT)
        W32kInflate(Rect, -2, -2);
    return TRUE;
}

/* A glyph of the Marlett font centered in a rectangle */
VOID
W32kDrawMarlettGlyph(
    _In_ HDC Dc,
    _In_ const RECT *Rect,
    _In_ WCHAR Glyph,
    _In_ LONG Height,
    _In_ COLORREF Color,
    _In_ BOOLEAN Embossed)
{
    static const WCHAR Marlett[] = L"Marlett";
    LOGFONTW Logical;
    HFONT Font, Previous;
    COLORREF PreviousColor;
    UINT PreviousAlign;
    INT PreviousMode;
    SIZE Size;
    INT X, Y;

    RtlZeroMemory(&Logical, sizeof(Logical));
    Logical.lfHeight = Height;
    Logical.lfWeight = FW_NORMAL;
    Logical.lfCharSet = SYMBOL_CHARSET;
    Logical.lfPitchAndFamily = FIXED_PITCH | FF_DONTCARE;
    RtlCopyMemory(Logical.lfFaceName, Marlett, sizeof(Marlett));
    Font = W32kKCreateFont(&Logical);
    if (Font == NULL)
        return;
    PreviousAlign = W32kKSetTextAlign(Dc, TA_TOP | TA_LEFT);
    PreviousMode = W32kKSetBkMode(Dc, TRANSPARENT);
    Previous = W32kKSelectFont(Dc, Font);
    W32kKGetTextExtent(Dc, &Glyph, 1, &Size);
    X = (Rect->left + Rect->right) / 2 - Size.cx / 2;
    Y = (Rect->top + Rect->bottom) / 2 - Size.cy / 2;
    if (Embossed)
    {
        PreviousColor = W32kKSetTextColor(Dc, W32kGetSysColor(COLOR_BTNHIGHLIGHT));
        W32kKTextOut(Dc, X + 1, Y + 1, 0, NULL, &Glyph, 1);
        W32kKSetTextColor(Dc, Color);
    }
    else
    {
        PreviousColor = W32kKSetTextColor(Dc, Color);
    }
    W32kKTextOut(Dc, X, Y, 0, NULL, &Glyph, 1);
    if (Previous != NULL)
        W32kKSelectFont(Dc, Previous);
    W32kKSetTextColor(Dc, PreviousColor);
    if (PreviousAlign != GDI_ERROR)
        W32kKSetTextAlign(Dc, PreviousAlign);
    if (PreviousMode != 0)
        W32kKSetBkMode(Dc, PreviousMode);
    NtGdiDeleteObjectApp(Font);
}

static
BOOL
W32kDrawFrameCaption(
    _In_ HDC Dc,
    _Inout_ PRECT Rect,
    _In_ UINT Flags)
{
    RECT Square;
    INT Small = W32kMakeSquareRect(Rect, &Square) - 2;
    WCHAR Glyph;

    W32kDrawPushButton(Dc, Rect, Flags & 0xFF00);
    switch (Flags & 0xF)
    {
        case DFCS_CAPTIONCLOSE:
            Glyph = 0x72;
            break;
        case DFCS_CAPTIONHELP:
            Glyph = 0x73;
            break;
        case DFCS_CAPTIONMIN:
            Glyph = 0x30;
            break;
        case DFCS_CAPTIONMAX:
            Glyph = 0x31;
            break;
        case DFCS_CAPTIONRESTORE:
            Glyph = 0x32;
            break;
        default:
            return FALSE;
    }
    W32kDrawMarlettGlyph(Dc, &Square, Glyph, -Small,
                         W32kGetSysColor((Flags & DFCS_INACTIVE) ? COLOR_BTNSHADOW : COLOR_BTNTEXT),
                         (Flags & DFCS_INACTIVE) != 0);
    return TRUE;
}

VOID
W32kDrawMenuButton(
    _In_ PW32K_WINDOW Window,
    _In_ HDC Dc,
    _In_ const RECT *Rect,
    _In_ INT Type,
    _In_ BOOLEAN Down,
    _In_ BOOLEAN Grayed)
{
    W32K_DRAW_NC_BUTTON_PARAMS Params;
    ULONG OutputLength;
    PVOID Output;

    ASSERT(W32kIsUserLockedExclusive());

    Params.Window = W32kWindowHandle(Window);
    Params.Dc = Dc;
    Params.Type = Type;
    Params.Rect = *Rect;
    Params.Down = Down;
    Params.Grayed = Grayed;
    W32kCallClient(W32kCallbackDrawNonClientButton, &Params, sizeof(Params), &Output, &OutputLength);
}

BOOL
W32kDrawFrameMenu(
    _In_ HDC Dc,
    _In_ const RECT *Rect,
    _In_ UINT Flags)
{
    HGDIOBJ PreviousBrush, PreviousPen;
    POINT Points[6];
    RECT Square;
    INT Small = W32kMakeSquareRect(Rect, &Square);
    INT Xe, Ye, Xc, Yc, I;
    BOOL Result = TRUE;

    W32kKFillRect(Dc, Rect, (HBRUSH)W32kKStockObject(WHITE_BRUSH));
    PreviousBrush = NtGdiSelectBrush(Dc, (HBRUSH)W32kKStockObject(BLACK_BRUSH));
    PreviousPen = NtGdiSelectPen(Dc, (HPEN)W32kKStockObject(BLACK_PEN));
    switch (Flags & 0xFF)
    {
        case DFCS_MENUARROW:
            I = 187 * Small / 750;
            Points[2].x = Square.left + 468 * Small / 750;
            Points[2].y = Square.top + 352 * Small / 750 + 1;
            Points[0].y = Points[2].y - I;
            Points[1].y = Points[2].y + I;
            Points[0].x = Points[1].x = Points[2].x - I;
            W32kKPolygon(Dc, Points, 3);
            break;

        case DFCS_MENUBULLET:
            Xe = Square.left;
            Ye = Square.top + Small - Small / 2;
            Xc = Square.left + Small - Small / 2;
            Yc = Square.top + Small - Small / 2;
            I = 234 * Small / 750;
            I = I < 1 ? 1 : I;
            Square.left = Xc - I + I / 2;
            Square.top = Yc - I + I / 2;
            Square.right = Xc + I / 2;
            Square.bottom = Yc + I / 2;
            NtGdiArcInternal(W32K_GDI_PIE, Dc, Square.left, Square.top, Square.right, Square.bottom, Xe, Ye, Xe, Ye);
            break;

        case DFCS_MENUCHECK:
            Points[0].x = Square.left + 253 * Small / 1000;
            Points[0].y = Square.top + 445 * Small / 1000;
            Points[1].x = Square.left + 409 * Small / 1000;
            Points[1].y = Points[0].y + (Points[1].x - Points[0].x);
            Points[2].x = Square.left + 690 * Small / 1000;
            Points[2].y = Points[1].y - (Points[2].x - Points[1].x);
            Points[3].x = Points[2].x;
            Points[3].y = Points[2].y + 3 * Small / 16;
            Points[4].x = Points[1].x;
            Points[4].y = Points[1].y + 3 * Small / 16;
            Points[5].x = Points[0].x;
            Points[5].y = Points[0].y + 3 * Small / 16;
            W32kKPolygon(Dc, Points, 6);
            break;

        default:
            Result = FALSE;
            break;
    }
    if (PreviousPen != NULL)
        NtGdiSelectPen(Dc, PreviousPen);
    if (PreviousBrush != NULL)
        NtGdiSelectBrush(Dc, PreviousBrush);
    return Result;
}

/* Windows draws the close button of a tool window 11 pixels wide whatever SM_CXSMSIZE says */
#define W32K_SMALL_CLOSE_SIZE 11

static
VOID
W32kDrawCloseButton(
    _In_ PW32K_WINDOW Window,
    _In_ HDC Dc,
    _In_ BOOLEAN Down,
    _In_ BOOLEAN Grayed)
{
    UINT Flags = DFCS_CAPTIONCLOSE;
    LONG Bitmap, Caption;
    RECT Rect;

    W32kNcInsideRect(Window, &Rect);
    if (Window->ExStyle & WS_EX_TOOLWINDOW)
    {
        Bitmap = W32K_SMALL_CLOSE_SIZE;
        Caption = W32kWindowMetric(Window, SM_CYSMCAPTION);
        Rect.top = Rect.top + (Caption - 1 - Bitmap) / 2;
        Rect.left = Rect.right - (Caption + 1 + Bitmap) / 2;
        Rect.bottom = Rect.top + Bitmap;
        Rect.right = Rect.left + Bitmap;
    }
    else
    {
        Rect.left = Rect.right - W32kWindowMetric(Window, SM_CXSIZE);
        Rect.bottom = Rect.top + W32kWindowMetric(Window, SM_CYSIZE) - 2;
        Rect.top += 2;
        Rect.right -= 2;
    }
    if (Down)
        Flags |= DFCS_PUSHED;
    if (Grayed)
        Flags |= DFCS_INACTIVE;
    W32kDrawFrameCaption(Dc, &Rect, Flags);
}

static
VOID
W32kDrawMaxButton(
    _In_ PW32K_WINDOW Window,
    _In_ HDC Dc,
    _In_ BOOLEAN Down,
    _In_ BOOLEAN Grayed)
{
    UINT Flags;
    RECT Rect;

    if (Window->ExStyle & WS_EX_TOOLWINDOW)
        return;
    Flags = (Window->Style & WS_MAXIMIZE) ? DFCS_CAPTIONRESTORE : DFCS_CAPTIONMAX;
    W32kNcInsideRect(Window, &Rect);
    if (Window->Style & WS_SYSMENU)
        Rect.right -= W32kWindowMetric(Window, SM_CXSIZE);
    Rect.left = Rect.right - W32kWindowMetric(Window, SM_CXSIZE);
    Rect.bottom = Rect.top + W32kWindowMetric(Window, SM_CYSIZE) - 2;
    Rect.top += 2;
    Rect.right -= 2;
    if (Down)
        Flags |= DFCS_PUSHED;
    if (Grayed)
        Flags |= DFCS_INACTIVE;
    W32kDrawFrameCaption(Dc, &Rect, Flags);
}

static
VOID
W32kDrawMinButton(
    _In_ PW32K_WINDOW Window,
    _In_ HDC Dc,
    _In_ BOOLEAN Down,
    _In_ BOOLEAN Grayed)
{
    UINT Flags;
    RECT Rect;

    if (Window->ExStyle & WS_EX_TOOLWINDOW)
        return;
    Flags = (Window->Style & WS_MINIMIZE) ? DFCS_CAPTIONRESTORE : DFCS_CAPTIONMIN;
    W32kNcInsideRect(Window, &Rect);
    if (Window->Style & WS_SYSMENU)
        Rect.right -= W32kWindowMetric(Window, SM_CXSIZE);
    if (Window->Style & (WS_MAXIMIZEBOX | WS_MINIMIZEBOX))
        Rect.right -= W32kWindowMetric(Window, SM_CXSIZE) - 2;
    Rect.left = Rect.right - W32kWindowMetric(Window, SM_CXSIZE);
    Rect.bottom = Rect.top + W32kWindowMetric(Window, SM_CYSIZE) - 2;
    Rect.top += 2;
    Rect.right -= 2;
    if (Down)
        Flags |= DFCS_PUSHED;
    if (Grayed)
        Flags |= DFCS_INACTIVE;
    W32kDrawFrameCaption(Dc, &Rect, Flags);
}

/* Draws one of the caption buttons in its pressed or released state, for the tracking loops */
VOID
W32kDrawCaptionButton(
    _In_ PW32K_WINDOW Window,
    _In_ HDC Dc,
    _In_ UINT HitTest,
    _In_ BOOLEAN Down,
    _In_ BOOLEAN Grayed)
{
    switch (HitTest)
    {
        case HTCLOSE:
            W32kDrawCloseButton(Window, Dc, Down, Grayed);
            break;
        case HTMAXBUTTON:
            W32kDrawMaxButton(Window, Dc, Down, Grayed);
            break;
        case HTMINBUTTON:
            W32kDrawMinButton(Window, Dc, Down, Grayed);
            break;
        default:
            break;
    }
}

static
ULONG
W32kCopyWindowText(
    _In_ PW32K_WINDOW Window,
    _Out_writes_(Count) PWCHAR Buffer,
    _In_ ULONG Count)
{
    ULONG Length;

    ASSERT(Count != 0);
    Length = min((ULONG)(Window->Text.Length / sizeof(WCHAR)), Count - 1);
    if (Length != 0)
        RtlCopyMemory(Buffer, Window->Text.Buffer, Length * sizeof(WCHAR));
    Buffer[Length] = UNICODE_NULL;
    return Length;
}

static
BOOLEAN
W32kGradientCaptions(VOID)
{
    return W32kGetSystemParameterLocked(SPI_GETGRADIENTCAPTIONS) != 0;
}

static
VOID
W32kDrawNcCaption(
    _In_ HDC Dc,
    _In_ const RECT *Rect,
    _In_ PW32K_WINDOW Window,
    _In_ ULONG Style,
    _In_ ULONG ExStyle,
    _In_ BOOLEAN Active)
{
    NONCLIENTMETRICSW Metrics;
    WCHAR Text[W32K_CAPTION_TEXT];
    HGDIOBJ PreviousPen;
    HFONT Font, PreviousFont;
    RECT Part = *Rect;
    UINT PenColor = COLOR_3DFACE;
    UINT State;
    HMENU SystemMenu;
    ULONG Length;

    ASSERT(W32kIsUserLockedExclusive());

    if ((ExStyle & (WS_EX_STATICEDGE | WS_EX_CLIENTEDGE | WS_EX_DLGMODALFRAME)) == WS_EX_STATICEDGE)
        PenColor = COLOR_WINDOWFRAME;
    PreviousPen = NtGdiSelectPen(Dc, W32kGetSysColorPen(PenColor));
    NtGdiMoveTo(Dc, Part.left, Part.bottom - 1, NULL);
    NtGdiLineTo(Dc, Part.right, Part.bottom - 1);
    if (PreviousPen != NULL)
        NtGdiSelectPen(Dc, PreviousPen);
    Part.bottom--;

    W32kDrawCaptionBar(Dc, &Part, Style, Active, W32kGradientCaptions());

    if ((Style & WS_SYSMENU) && !(ExStyle & WS_EX_TOOLWINDOW))
    {
        if (W32kDrawNcSysButton(Window, Dc, FALSE))
            Part.left += W32kWindowMetric(Window, SM_CXSMICON) + 2;
        if (!W32kWindowAlive(Window))
            return;
    }

    if (Style & WS_SYSMENU)
    {
        SystemMenu = W32kGetSystemMenu(Window, FALSE);
        State = W32kGetMenuState(SystemMenu, SC_CLOSE, MF_BYCOMMAND);
        if (!W32kWindowAlive(Window))
            return;
        W32kDrawCloseButton(Window, Dc, FALSE, (State & (MF_DISABLED | MF_GRAYED)) || State == 0xFFFFFFFF);
        Part.right -= W32kWindowMetric(Window, SM_CYCAPTION) - 1;
        if (Style & (WS_MAXIMIZEBOX | WS_MINIMIZEBOX))
        {
            W32kDrawMaxButton(Window, Dc, FALSE, !(Style & WS_MAXIMIZEBOX));
            Part.right -= W32kWindowMetric(Window, SM_CXSIZE) + 1;
            W32kDrawMinButton(Window, Dc, FALSE, !(Style & WS_MINIMIZEBOX));
            Part.right -= W32kWindowMetric(Window, SM_CXSIZE) + 1;
        }
    }

    Length = W32kCopyWindowText(Window, Text, RTL_NUMBER_OF(Text));
    if (Length == 0)
        return;
    W32kGetNonClientMetricsLocked(&Metrics, 0);
    Font = W32kKCreateFont((ExStyle & WS_EX_TOOLWINDOW) ? &Metrics.lfSmCaptionFont : &Metrics.lfCaptionFont);
    PreviousFont = Font != NULL ? W32kKSelectFont(Dc, Font) : NULL;
    W32kKSetTextColor(Dc, W32kGetSysColor(Active ? COLOR_CAPTIONTEXT : COLOR_INACTIVECAPTIONTEXT));
    W32kKSetBkMode(Dc, TRANSPARENT);
    Part.left += 2;
    W32kKDrawText(Dc, Text, (INT)Length, &Part, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_LEFT);
    if (PreviousFont != NULL)
        W32kKSelectFont(Dc, PreviousFont);
    if (Font != NULL)
        NtGdiDeleteObjectApp(Font);
}

BOOL
W32kDrawCaptionTemp(
    _In_opt_ PW32K_WINDOW Window,
    _In_ HDC Dc,
    _In_ const RECT *Rect,
    _In_opt_ HFONT Font,
    _In_opt_ HICON Icon,
    _In_opt_ PCWSTR String,
    _In_ ULONG StringLength,
    _In_ UINT Flags)
{
    NONCLIENTMETRICSW Metrics;
    WCHAR Text[128];
    HGDIOBJ PreviousBrush;
    HFONT Created = NULL, PreviousFont;
    HBRUSH Brush;
    RECT Part = *Rect;
    INT X, Y;
    INT Color;
    ULONG Length;

    ASSERT(W32kIsUserLockedExclusive());

    if (Flags & DC_INBUTTON)
    {
        W32kKFillRect(Dc, &Part, W32kGetSysColorBrush(COLOR_3DFACE));
        if (Flags & DC_ACTIVE)
        {
            Brush = W32kCreate55AABrush();
            if (Brush != NULL)
            {
                PreviousBrush = NtGdiSelectBrush(Dc, Brush);
                NtGdiPatBlt(Dc, Part.left, Part.top, Part.right - Part.left, Part.bottom - Part.top, 0x00FA0089);
                if (PreviousBrush != NULL)
                    NtGdiSelectBrush(Dc, PreviousBrush);
                NtGdiDeleteObjectApp(Brush);
            }
        }
    }
    else
    {
        W32kDrawCaptionBar(Dc, &Part, Window != NULL ? Window->Style : 0, (Flags & DC_ACTIVE) != 0,
                           (Flags & DC_GRADIENT) != 0);
    }

    if ((Flags & DC_ICON) && !(Flags & DC_SMALLCAP))
    {
        X = Part.left + 2;
        Y = (Part.bottom + Part.top - W32kGetSystemMetric(SM_CYSMICON)) / 2;
        if (Icon == NULL && Window != NULL)
            Icon = W32kNcIcon(Window, TRUE);
        if (Icon != NULL)
            W32kDrawIcon(Dc, X, Y, Icon, W32kGetSystemMetric(SM_CXSMICON), W32kGetSystemMetric(SM_CYSMICON), 0, NULL,
                         DI_NORMAL);
        Part.left = X + W32kGetSystemMetric(SM_CXSMICON);
    }

    if (Flags & DC_TEXT)
    {
        if (Flags & DC_INBUTTON)
            Color = COLOR_BTNTEXT;
        else if (Flags & DC_ACTIVE)
            Color = COLOR_CAPTIONTEXT;
        else
            Color = COLOR_INACTIVECAPTIONTEXT;
        W32kKSetTextColor(Dc, W32kGetSysColor(Color));
        W32kKSetBkMode(Dc, TRANSPARENT);
        if (Font == NULL)
        {
            W32kGetNonClientMetricsLocked(&Metrics, 0);
            Created = W32kKCreateFont((Flags & DC_SMALLCAP) ? &Metrics.lfSmCaptionFont : &Metrics.lfCaptionFont);
            Font = Created;
        }
        PreviousFont = Font != NULL ? W32kKSelectFont(Dc, Font) : NULL;
        if (String == NULL)
        {
            Length = Window != NULL && W32kWindowAlive(Window) ? W32kCopyWindowText(Window, Text, RTL_NUMBER_OF(Text)) : 0;
            String = Text;
            StringLength = Length;
        }
        Part.left += 2;
        /* TODO: the undocumented DrawCaptionTemp flag 0x2000 */
        W32kKDrawText(Dc, String, (INT)StringLength, &Part,
                      ((Flags & 0x4000) ? DT_CENTER : DT_LEFT) | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX |
                      DT_END_ELLIPSIS);
        if (PreviousFont != NULL)
            W32kKSelectFont(Dc, PreviousFont);
        if (Created != NULL)
            NtGdiDeleteObjectApp(Created);
    }
    return TRUE;
}

/* The frame of a window drawn into a DC whose origin is the top-left corner of the window */
VOID
W32kDrawWindowFrame(
    _In_ PW32K_WINDOW Window,
    _In_ HDC Dc)
{
    W32K_THREAD_LOCK Lock;
    RECT Rect, ClipRect, Part, Fuzz;
    ULONG Style = Window->Style;
    ULONG ExStyle = Window->ExStyle;
    BOOLEAN Active = (Window->Flags & W32K_WINDOW_NCACTIVATED) != 0;
    HMENU Menu;

    ASSERT(W32kIsUserLockedExclusive());

    W32kThreadLock(Window, &Lock);
    Rect.left = 0;
    Rect.top = 0;
    Rect.right = Window->WindowRect.right - Window->WindowRect.left;
    Rect.bottom = Window->WindowRect.bottom - Window->WindowRect.top;
    W32kGetAppClipBox(Dc, &ClipRect, NULL);
    NtGdiSelectPen(Dc, W32kGetSysColorPen(COLOR_WINDOWFRAME));

    if (W32kHasStaticOuterFrame(ExStyle))
        W32kDrawRectEdge(Dc, &Rect, BDR_SUNKENOUTER, BF_RECT | BF_ADJUST, 1);
    else if (W32kHasBigFrame(Style, ExStyle))
        W32kDrawRectEdge(Dc, &Rect, EDGE_RAISED, BF_RECT | BF_ADJUST, 1);
    W32kDrawNcFrame(Window, Dc, &Rect, Active, Style, ExStyle);

    if ((Style & WS_CAPTION) == WS_CAPTION)
    {
        Part = Rect;
        if (ExStyle & WS_EX_TOOLWINDOW)
        {
            Part.bottom = Rect.top + W32kWindowMetric(Window, SM_CYSMCAPTION);
            Rect.top += W32kWindowMetric(Window, SM_CYSMCAPTION);
        }
        else
        {
            Part.bottom = Rect.top + W32kWindowMetric(Window, SM_CYCAPTION);
            Rect.top += W32kWindowMetric(Window, SM_CYCAPTION);
        }
        if (W32kIntersectRect(&Fuzz, &Part, &ClipRect))
            W32kDrawNcCaption(Dc, &Part, Window, Style, ExStyle, Active);
    }

    if (W32kWindowAlive(Window) && W32kWindowHasMenu(Window))
    {
        Part = Rect;
        Part.bottom = Rect.top + W32kWindowMetric(Window, SM_CYMENU);
        Menu = W32kWindowMenuHandle(Window);
        if (!W32kIsUsedMenu(Menu))
            Rect.top += W32kWindowMetric(Window, SM_CYMENU);
        else
            Rect.top += W32kDrawMenuBarTemp(Window, Dc, &Part, Menu, NULL);
    }

    if (W32kWindowAlive(Window))
    {
        if (ExStyle & WS_EX_CLIENTEDGE)
            W32kDrawRectEdge(Dc, &Rect, EDGE_SUNKEN, BF_RECT | BF_ADJUST, 1);

        W32kDrawNcScrollBars(Window, Dc, (Style & WS_HSCROLL) != 0, (Style & WS_VSCROLL) != 0);

        if ((Style & WS_VSCROLL) && (Style & WS_HSCROLL))
        {
            Part = Rect;
            if (ExStyle & WS_EX_LEFTSCROLLBAR)
                Part.right = Part.left + W32kWindowMetric(Window, SM_CXVSCROLL) + 1;
            else
                Part.left = Part.right - W32kWindowMetric(Window, SM_CXVSCROLL) + 1;
            Part.top = Part.bottom - W32kWindowMetric(Window, SM_CYHSCROLL) + 1;
            W32kKFillRect(Dc, &Part, W32kGetSysColorBrush(COLOR_BTNFACE));
        }
    }
    W32kThreadUnlock(&Lock);
}

static
VOID
W32kNcPaint(
    _In_ PW32K_WINDOW Window,
    _In_opt_ HRGN Clip)
{
    W32K_THREAD_LOCK Lock;
    HRGN Region;
    HDC Dc;

    ASSERT(W32kIsUserLockedExclusive());

    Region = NtGdiCreateRectRgn(Window->ClientRect.left, Window->ClientRect.top, Window->ClientRect.right,
                                Window->ClientRect.bottom);
    if (Region == NULL)
        return;
    if ((ULONG_PTR)Clip > 1)
    {
        NtGdiCombineRgn(Region, Clip, Region, RGN_DIFF);
        Dc = W32kGetDcEx(Window, Region, W32K_DCX_USESTYLE | DCX_WINDOW | DCX_INTERSECTRGN);
    }
    else
    {
        Dc = W32kGetDcEx(Window, Region, W32K_DCX_USESTYLE | DCX_WINDOW | DCX_EXCLUDERGN);
    }
    if (Dc == NULL)
    {
        NtGdiDeleteObjectApp(Region);
        return;
    }

    W32kThreadLock(Window, &Lock);
    W32kDrawWindowFrame(Window, Dc);
    W32kReleaseDc(Dc, FALSE);
    W32kThreadUnlock(&Lock);
}

static
VOID
W32kNotifyDesktopParent(
    _In_ PW32K_WINDOW Window,
    _In_ UINT Code)
{
    PW32K_WINDOW Desktop;

    if (!W32kWindowAlive(Window) || Window->Desktop == NULL)
        return;
    Desktop = W32kGetDesktopWindow(Window->Desktop);
    if (Desktop == NULL || Window->Parent != Desktop || Desktop->Thread == NULL)
        return;
    W32kPostMessage(W32kThreadQueue(Desktop->Thread), W32kWindowHandle(Desktop), WM_PARENTNOTIFY, Code,
                    (LPARAM)W32kWindowHandle(Window));
}

LRESULT
W32kDefNcPaint(
    _In_ PW32K_WINDOW Window,
    _In_opt_ HRGN Clip)
{
    ASSERT(W32kIsUserLockedExclusive());

    if (!(Window->Style & WS_VISIBLE))
        return 0;
    W32kNcPaint(Window, Clip);
    W32kNotifyDesktopParent(Window, WM_NCPAINT);
    return 0;
}

LRESULT
W32kDefNcActivate(
    _In_ PW32K_WINDOW Window,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam)
{
    ASSERT(W32kIsUserLockedExclusive());

    if (WParam)
        Window->Flags |= W32K_WINDOW_NCACTIVATED;
    else
        Window->Flags &= ~W32K_WINDOW_NCACTIVATED;
    W32kUpdateWindowView(Window);

    /* Windows repaints the frame unless lParam is -1, which Outlook relies on */
    if (LParam != -1)
    {
        W32kNcPaint(Window, (HRGN)1);
        W32kNotifyDesktopParent(Window, WM_NCACTIVATE);
    }
    return TRUE;
}

/* Turns a window rectangle into its client rectangle; the menu bar sizing may call user32 */
UCHAR
W32kNcCalcClientRect(
    _In_ PW32K_WINDOW Window,
    _Inout_ PRECT WindowRect)
{
    RECT Frame = { 0, 0, 0, 0 };
    ULONG Style = Window->Style;
    ULONG ExStyle = Window->ExStyle;
    UCHAR Parts = 0;

    ASSERT(W32kIsUserLockedExclusive());

    if (Style & WS_MINIMIZE)
    {
        WindowRect->right = WindowRect->left;
        WindowRect->bottom = WindowRect->top;
        return 0;
    }

    W32kInflate(&Frame, W32kWindowBorderWidth(Window, Style, ExStyle), W32kWindowBorderWidth(Window, Style, ExStyle));
    if ((Style & WS_CAPTION) == WS_CAPTION)
        Frame.top -= W32kWindowMetric(Window, (ExStyle & WS_EX_TOOLWINDOW) ? SM_CYSMCAPTION : SM_CYCAPTION);
    WindowRect->left -= Frame.left;
    WindowRect->top -= Frame.top;
    WindowRect->right -= Frame.right;
    WindowRect->bottom -= Frame.bottom;

    if ((Style & (WS_CHILD | WS_POPUP)) != WS_CHILD && W32kWindowMenuHandle(Window) != NULL)
    {
        WindowRect->top += W32kMenuBarHeight(Window, WindowRect->right - WindowRect->left, -Frame.left, -Frame.top);
        Parts |= W32K_FRAME_MENU;
    }

    if ((ExStyle & WS_EX_CLIENTEDGE) && WindowRect->right - WindowRect->left > 2 * W32kWindowMetric(Window, SM_CXEDGE) &&
        WindowRect->bottom - WindowRect->top > 2 * W32kWindowMetric(Window, SM_CYEDGE))
    {
        W32kInflate(WindowRect, -W32kWindowMetric(Window, SM_CXEDGE), -W32kWindowMetric(Window, SM_CYEDGE));
    }

    if ((Style & WS_VSCROLL) && WindowRect->right - WindowRect->left >= W32kWindowMetric(Window, SM_CXVSCROLL))
    {
        if (ExStyle & WS_EX_LAYOUTRTL)
            ExStyle ^= WS_EX_LEFTSCROLLBAR;
        if (ExStyle & WS_EX_LEFTSCROLLBAR)
            WindowRect->left += W32kWindowMetric(Window, SM_CXVSCROLL);
        else
            WindowRect->right -= W32kWindowMetric(Window, SM_CXVSCROLL);
        Parts |= W32K_FRAME_VSCROLL;
    }
    if ((Style & WS_HSCROLL) && WindowRect->bottom - WindowRect->top > W32kWindowMetric(Window, SM_CYHSCROLL))
    {
        WindowRect->bottom -= W32kWindowMetric(Window, SM_CYHSCROLL);
        Parts |= W32K_FRAME_HSCROLL;
    }

    if (WindowRect->top > WindowRect->bottom)
        WindowRect->bottom = WindowRect->top;
    if (WindowRect->left > WindowRect->right)
        WindowRect->right = WindowRect->left;
    return Parts;
}

/* The button at the start of the caption that opens the system menu, empty in a tool window or a modal frame without an icon */
VOID
W32kSystemMenuButtonRect(
    _Inout_ PW32K_WINDOW Window,
    _Out_ PRECT Rect)
{
    LONG Size = W32kWindowMetric(Window, SM_CYCAPTION) - 1;
    ULONG ExStyle = Window->ExStyle;
    LONG Border;

    ASSERT(W32kIsUserLockedExclusive());

    RtlZeroMemory(Rect, sizeof(*Rect));
    if ((ExStyle & WS_EX_TOOLWINDOW) || (W32kNcIcon(Window, FALSE) == NULL && (ExStyle & WS_EX_DLGMODALFRAME)))
        return;

    Border = W32kWindowBorderWidth(Window, Window->Style & ~WS_MINIMIZE, ExStyle);
    *Rect = Window->WindowRect;
    W32kInflate(Rect, -Border, -Border);
    if (ExStyle & WS_EX_LAYOUTRTL)
        Rect->left = Rect->right - Size;
    else
        Rect->right = Rect->left + Size;
    Rect->bottom = Rect->top + Size;
}

LRESULT
W32kDefNcHitTest(
    _In_ PW32K_WINDOW Window,
    _In_ POINT Point)
{
    RECT Outer = Window->WindowRect;
    RECT Client = Window->ClientRect;
    ULONG Style = Window->Style;
    ULONG ExStyle = Window->ExStyle;
    BOOLEAN HasIcon;
    BOOLEAN Box;

    ASSERT(W32kIsUserLocked());

    if (!W32kPtInRect(&Outer, Point))
        return HTNOWHERE;
    if (Style & WS_MINIMIZE)
        return HTCAPTION;
    if (W32kPtInRect(&Client, Point))
        return HTCLIENT;

    if (W32kHasThickFrame(Style, ExStyle))
    {
        W32kInflate(&Outer, -W32kSizingBorderWidth(Window), -W32kSizingBorderWidth(Window));
        if (!W32kPtInRect(&Outer, Point))
        {
            /* The padded border above a caption belongs to the caption */
            if (Point.y < Outer.top - (((Style & WS_CAPTION) == WS_CAPTION) ? W32kWindowMetric(Window, SM_CXPADDEDBORDER) : 0))
            {
                if (Point.x < Outer.left + W32kWindowMetric(Window, SM_CXSIZE))
                    return HTTOPLEFT;
                if (Point.x >= Outer.right - W32kWindowMetric(Window, SM_CXSIZE))
                    return HTTOPRIGHT;
                return HTTOP;
            }
            if (Point.y >= Outer.bottom)
            {
                if (Point.x < Outer.left + W32kWindowMetric(Window, SM_CXSIZE))
                    return HTBOTTOMLEFT;
                if (Point.x >= Outer.right - W32kWindowMetric(Window, SM_CXSIZE))
                    return HTBOTTOMRIGHT;
                return HTBOTTOM;
            }
            if (Point.x < Outer.left)
            {
                if (Point.y < Outer.top + W32kWindowMetric(Window, SM_CYSIZE))
                    return HTTOPLEFT;
                if (Point.y >= Outer.bottom - W32kWindowMetric(Window, SM_CYSIZE))
                    return HTBOTTOMLEFT;
                return HTLEFT;
            }
            if (Point.x >= Outer.right)
            {
                if (Point.y < Outer.top + W32kWindowMetric(Window, SM_CYSIZE))
                    return HTTOPRIGHT;
                if (Point.y >= Outer.bottom - W32kWindowMetric(Window, SM_CYSIZE))
                    return HTBOTTOMRIGHT;
                return HTRIGHT;
            }
        }
    }
    else
    {
        if (W32kHasPaddedCaption(Style))
            W32kInflate(&Outer, -W32kSizingBorderWidth(Window), -W32kSizingBorderWidth(Window));
        else if (W32kHasDialogFrame(Style, ExStyle))
            W32kInflate(&Outer, -W32kWindowMetric(Window, SM_CXDLGFRAME), -W32kWindowMetric(Window, SM_CYDLGFRAME));
        else if (W32kHasThinFrame(Style))
            W32kInflate(&Outer, -W32kWindowMetric(Window, SM_CXBORDER), -W32kWindowMetric(Window, SM_CYBORDER));
        if (!W32kPtInRect(&Outer, Point))
            return HTBORDER;
    }

    if ((Style & WS_CAPTION) == WS_CAPTION)
    {
        Outer.top += W32kWindowMetric(Window, (ExStyle & WS_EX_TOOLWINDOW) ? SM_CYSMCAPTION : SM_CYCAPTION) - 1;
        if (!W32kPtInRect(&Outer, Point))
        {
            Box = (Style & WS_SYSMENU) && (Style & (WS_MINIMIZEBOX | WS_MAXIMIZEBOX));
            /* The default icon always loads, so its presence needs no call to user32 */
            HasIcon = W32kNcIcon(Window, FALSE) != NULL || !(ExStyle & WS_EX_DLGMODALFRAME);
            if (ExStyle & WS_EX_LAYOUTRTL)
            {
                if ((Style & WS_SYSMENU) && !(ExStyle & WS_EX_TOOLWINDOW) && HasIcon)
                {
                    Outer.right -= W32kWindowMetric(Window, SM_CYCAPTION) - 1;
                    if (Point.x > Outer.right)
                        return HTSYSMENU;
                }
                if (Style & WS_SYSMENU)
                {
                    Outer.left += W32kWindowMetric(Window, SM_CYCAPTION);
                    if (Point.x < Outer.left)
                        return HTCLOSE;
                }
                if (Box && !(ExStyle & WS_EX_TOOLWINDOW))
                {
                    Outer.left += W32kWindowMetric(Window, SM_CXSIZE);
                    if (Point.x < Outer.left)
                        return HTMAXBUTTON;
                    Outer.left += W32kWindowMetric(Window, SM_CXSIZE);
                    if (Point.x < Outer.left)
                        return HTMINBUTTON;
                }
            }
            else
            {
                if ((Style & WS_SYSMENU) && !(ExStyle & WS_EX_TOOLWINDOW) && HasIcon)
                {
                    Outer.left += W32kWindowMetric(Window, SM_CYCAPTION) - 1;
                    if (Point.x < Outer.left)
                        return HTSYSMENU;
                }
                if (Style & WS_SYSMENU)
                {
                    Outer.right -= W32kWindowMetric(Window, SM_CYCAPTION);
                    if (Point.x > Outer.right)
                        return HTCLOSE;
                }
                if (Box && !(ExStyle & WS_EX_TOOLWINDOW))
                {
                    Outer.right -= W32kWindowMetric(Window, SM_CXSIZE);
                    if (Point.x > Outer.right)
                        return HTMAXBUTTON;
                    Outer.right -= W32kWindowMetric(Window, SM_CXSIZE);
                    if (Point.x > Outer.right)
                        return HTMINBUTTON;
                }
            }
            return HTCAPTION;
        }
    }

    if (W32kWindowAlive(Window) && W32kWindowHasMenu(Window) && Point.y < Client.top && Point.x >= Client.left &&
        Point.x < Client.right)
    {
        return HTMENU;
    }

    if (ExStyle & WS_EX_LAYOUTRTL)
        ExStyle ^= WS_EX_LEFTSCROLLBAR;
    if (Style & WS_VSCROLL)
    {
        if (ExStyle & WS_EX_LEFTSCROLLBAR)
            Client.left -= W32kWindowMetric(Window, SM_CXVSCROLL);
        else
            Client.right += W32kWindowMetric(Window, SM_CXVSCROLL);
        if (W32kPtInRect(&Client, Point))
            return HTVSCROLL;
    }
    if (Style & WS_HSCROLL)
    {
        Client.bottom += W32kWindowMetric(Window, SM_CYHSCROLL);
        if (W32kPtInRect(&Client, Point))
        {
            if ((Style & WS_VSCROLL) &&
                ((ExStyle & WS_EX_LEFTSCROLLBAR) ? (Point.x <= Client.left + W32kWindowMetric(Window, SM_CXVSCROLL)) :
                                                   (Point.x >= Client.right - W32kWindowMetric(Window, SM_CXVSCROLL))))
            {
                return HTSIZE;
            }
            return HTHSCROLL;
        }
    }
    return HTNOWHERE;
}

HICON
W32kGetWindowIcon(
    _In_ PW32K_WINDOW Window,
    _In_ WPARAM Type)
{
    ASSERT(W32kIsUserLocked());

    switch (Type)
    {
        case ICON_SMALL:
            return Window->SmallIcon;
        case ICON_BIG:
            return Window->Icon;
        case ICON_SMALL2:
            return Window->SmallIcon != NULL ? Window->SmallIcon : Window->SystemSmallIcon;
        default:
            return NULL;
    }
}

VOID
W32kDestroySystemIcon(
    _In_opt_ HICON Icon)
{
    PVOID Cursor;

    ASSERT(W32kIsUserLockedExclusive());

    if (Icon == NULL)
        return;
    Cursor = W32kValidateUserHandle(Icon, W32kUserCursor);
    if (Cursor != NULL)
        W32kDestroyUserObject(Cursor);
}

/* The small icon the system makes from a big icon; the user lock is left during the copy */
HICON
W32kCopySmallIcon(
    _In_ HICON Big)
{
    W32K_COPY_IMAGE_PARAMS Copy;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Big != NULL);

    RtlZeroMemory(&Copy, sizeof(Copy));
    Copy.Image = Big;
    Copy.Type = IMAGE_ICON;
    /* TODO: remaking the system small icons when the small icon size changes */
    Copy.Width = W32kGetSystemMetric(SM_CXSMICON);
    Copy.Height = W32kGetSystemMetric(SM_CYSMICON);
    /* FIXME: the copy flags are not measured; the copy is scaled from the image of the big icon */
    Copy.Flags = LR_DEFAULTCOLOR;
    return (HICON)W32kCallImageClient(W32kCallbackCopyImage, &Copy, sizeof(Copy));
}

static
VOID
W32kDestroySystemSmallIcon(
    _Inout_ PW32K_WINDOW Window)
{
    HICON Icon = Window->SystemSmallIcon;

    ASSERT(W32kIsUserLockedExclusive());

    Window->SystemSmallIcon = NULL;
    W32kDestroySystemIcon(Icon);
}

/* The small icon the system makes from the big icon of a window that has no small icon of its own */
static
VOID
W32kCreateSystemSmallIcon(
    _Inout_ PW32K_WINDOW Window)
{
    W32K_THREAD_LOCK Lock;
    HICON Big = Window->Icon;
    HICON Small;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Window->SystemSmallIcon == NULL);

    if (Big == NULL || Window->SmallIcon != NULL)
        return;
    W32kThreadLock(Window, &Lock);
    Small = W32kCopySmallIcon(Big);
    if (Small != NULL)
    {
        if (W32kWindowAlive(Window) && Window->Icon == Big && Window->SmallIcon == NULL &&
            Window->SystemSmallIcon == NULL)
        {
            Window->SystemSmallIcon = Small;
        }
        else
        {
            W32kDestroySystemIcon(Small);
        }
    }
    W32kThreadUnlock(&Lock);
}

VOID
W32kFreeWindowIcons(
    _Inout_ PW32K_WINDOW Window)
{
    ASSERT(W32kIsUserLockedExclusive());

    W32kDestroySystemSmallIcon(Window);
}

HICON
W32kSetWindowIcon(
    _Inout_ PW32K_WINDOW Window,
    _In_ WPARAM Type,
    _In_opt_ HICON Icon)
{
    HICON Previous = NULL;

    ASSERT(W32kIsUserLockedExclusive());

    switch (Type)
    {
        case ICON_SMALL:
            Previous = Window->SmallIcon;
            Window->SmallIcon = Icon;
            break;
        case ICON_BIG:
            Previous = Window->Icon;
            Window->Icon = Icon;
            break;
        default:
            return NULL;
    }
    W32kDestroySystemSmallIcon(Window);
    W32kCreateSystemSmallIcon(Window);
    return Previous;
}

/* The buttons of the caption that W32kDrawCaptionButton draws, in screen coordinates; empty for one that is not there */
static
VOID
W32kTitleBarButtonRect(
    _In_ PW32K_WINDOW Window,
    _In_ LONG HitTest,
    _Out_ PRECT Rect)
{
    LONG Width = W32kWindowMetric(Window, SM_CXSIZE);
    LONG Caption, Right;

    W32kNcInsideRect(Window, Rect);
    if (Window->ExStyle & WS_EX_TOOLWINDOW)
    {
        ASSERT(HitTest == HTCLOSE);
        Caption = W32kWindowMetric(Window, SM_CYSMCAPTION);
        Rect->top += (Caption - 1 - W32K_SMALL_CLOSE_SIZE) / 2;
        Rect->left = Rect->right - (Caption + 1 + W32K_SMALL_CLOSE_SIZE) / 2;
        Rect->bottom = Rect->top + W32K_SMALL_CLOSE_SIZE;
        Rect->right = Rect->left + W32K_SMALL_CLOSE_SIZE;
    }
    else
    {
        if (HitTest != HTCLOSE)
            Rect->right -= Width;
        if (HitTest == HTMINBUTTON)
            Rect->right -= Width - 2;
        Rect->left = Rect->right - Width;
        Rect->bottom = Rect->top + W32kWindowMetric(Window, SM_CYSIZE) - 2;
        Rect->top += 2;
        Rect->right -= 2;
    }
    if (Window->ExStyle & WS_EX_LAYOUTRTL)
    {
        Right = Window->WindowRect.right - Window->WindowRect.left - Rect->left;
        Rect->left = Window->WindowRect.right - Window->WindowRect.left - Rect->right;
        Rect->right = Right;
    }
    W32kOffsetRect(Rect, Window->WindowRect.left, Window->WindowRect.top);
}

VOID
W32kGetTitleBarInfo(
    _In_ PW32K_WINDOW Window,
    _Out_ PTITLEBARINFOEX Info)
{
    ULONG Style = Window->Style;
    ULONG ExStyle = Window->ExStyle;
    LONG Menu = 0;
    ULONG i;

    ASSERT(W32kIsUserLocked());

    RtlZeroMemory(Info, sizeof(*Info));
    Info->cbSize = sizeof(*Info);
    W32kNcInsideRect(Window, &Info->rcTitleBar);
    Info->rcTitleBar.bottom = Info->rcTitleBar.top +
                              W32kWindowMetric(Window, (ExStyle & WS_EX_TOOLWINDOW) ? SM_CYSMCAPTION : SM_CYCAPTION);
    /* The title bar starts behind the system menu */
    if ((Style & WS_SYSMENU) && !(ExStyle & WS_EX_TOOLWINDOW))
        Menu = W32kWindowMetric(Window, SM_CYSIZE);
    if (ExStyle & WS_EX_LAYOUTRTL)
        Info->rcTitleBar.right -= Menu;
    else
        Info->rcTitleBar.left += Menu;
    W32kOffsetRect(&Info->rcTitleBar, Window->WindowRect.left, Window->WindowRect.top);
    Info->rgrect[0] = Info->rcTitleBar;

    Info->rgstate[0] = STATE_SYSTEM_FOCUSABLE;
    if ((Style & WS_CAPTION) != WS_CAPTION)
    {
        Info->rgstate[0] |= STATE_SYSTEM_INVISIBLE;
        return;
    }
    for (i = 1; i <= CCHILDREN_TITLEBAR; i++)
        Info->rgstate[i] = STATE_SYSTEM_INVISIBLE;
    if (!(Style & WS_SYSMENU))
        return;
    if (Style & (WS_MINIMIZEBOX | WS_MAXIMIZEBOX))
    {
        Info->rgstate[2] = (Style & WS_MINIMIZEBOX) ? 0 : STATE_SYSTEM_UNAVAILABLE;
        Info->rgstate[3] = (Style & WS_MAXIMIZEBOX) ? 0 : STATE_SYSTEM_UNAVAILABLE;
    }
    if (ExStyle & WS_EX_CONTEXTHELP)
        Info->rgstate[4] = 0;
    Info->rgstate[5] = (Window->Class != NULL && (Window->Class->Style & CS_NOCLOSE)) ? STATE_SYSTEM_UNAVAILABLE : 0;

    W32kTitleBarButtonRect(Window, HTCLOSE, &Info->rgrect[5]);
    if (ExStyle & WS_EX_TOOLWINDOW)
        return;
    if (Style & (WS_MINIMIZEBOX | WS_MAXIMIZEBOX))
    {
        W32kTitleBarButtonRect(Window, HTMINBUTTON, &Info->rgrect[2]);
        W32kTitleBarButtonRect(Window, HTMAXBUTTON, &Info->rgrect[3]);
    }
    else if (ExStyle & WS_EX_CONTEXTHELP)
    {
        W32kTitleBarButtonRect(Window, HTHELP, &Info->rgrect[4]);
    }
}

BOOL
APIENTRY
NtUserGetTitleBarInfo(
    _In_ HWND Handle,
    _Inout_ PTITLEBARINFO UserInfo)
{
    TITLEBARINFOEX Info;
    PW32K_WINDOW Window;
    ULONG Dpi;

    PAGED_CODE();

    if (UserInfo == NULL)
    {
        W32kSetLastError(ERROR_NOACCESS);
        return FALSE;
    }
    _SEH2_TRY
    {
        ProbeForWrite(UserInfo, sizeof(*UserInfo), sizeof(ULONG));
        Info.cbSize = UserInfo->cbSize;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;
    if (Info.cbSize != sizeof(*UserInfo))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    W32kGetTitleBarInfo(Window, &Info);
    Dpi = W32kCallerVirtualDpi();
    if (Dpi != 0)
        W32kDpiConvertTitleBar(&Info, Dpi);
    Info.cbSize = sizeof(*UserInfo);
    W32kLeaveUser();

    _SEH2_TRY
    {
        ProbeForWrite(UserInfo, sizeof(*UserInfo), sizeof(ULONG));
        RtlCopyMemory(UserInfo, &Info, sizeof(*UserInfo));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;
    return TRUE;
}

BOOL
APIENTRY
NtUserDrawCaptionTemp(
    _In_opt_ HWND Handle,
    _In_ HDC Dc,
    _In_ const RECT *UserRect,
    _In_opt_ HFONT Font,
    _In_opt_ HICON Icon,
    _In_opt_ const WCHAR *UserString,
    _In_ UINT Flags)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Window;
    PWSTR String = NULL;
    SIZE_T Length = 0;
    RECT Rect;
    BOOL Result;

    PAGED_CODE();

    _SEH2_TRY
    {
        ProbeForRead(UserRect, sizeof(*UserRect), sizeof(ULONG));
        Rect = *UserRect;
        if (UserString != NULL)
        {
            ProbeForRead(UserString, sizeof(WCHAR), sizeof(WCHAR));
            Length = wcsnlen(UserString, W32K_CAPTION_STRING_MAX);
            ProbeForRead(UserString, Length * sizeof(WCHAR), sizeof(WCHAR));
            String = ExAllocatePoolWithTag(PagedPool, (Length + 1) * sizeof(WCHAR), W32K_TAG_NC);
            if (String != NULL)
            {
                RtlCopyMemory(String, UserString, Length * sizeof(WCHAR));
                String[Length] = UNICODE_NULL;
            }
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        if (String != NULL)
            ExFreePoolWithTag(String, W32K_TAG_NC);
        W32kSetLastNtError(_SEH2_GetExceptionCode());
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;
    if (UserString != NULL && String == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }

    W32kEnterUserExclusive();
    Window = Handle != NULL ? W32kValidateWindow(Handle) : NULL;
    if (Window != NULL)
        W32kThreadLock(Window, &Lock);
    Result = W32kDrawCaptionTemp(Window, Dc, &Rect, Font, Icon, String, (ULONG)Length, Flags);
    if (Window != NULL)
        W32kThreadUnlock(&Lock);
    W32kLeaveUser();
    if (String != NULL)
        ExFreePoolWithTag(String, W32K_TAG_NC);
    return Result;
}

BOOL
APIENTRY
NtUserDrawCaption(
    _In_opt_ HWND Handle,
    _In_ HDC Dc,
    _In_ const RECT *UserRect,
    _In_ UINT Flags)
{
    PAGED_CODE();

    return NtUserDrawCaptionTemp(Handle, Dc, UserRect, NULL, NULL, NULL,
                                 Flags & (DC_ACTIVE | DC_SMALLCAP | DC_ICON | DC_TEXT | DC_INBUTTON | DC_GRADIENT |
                                          DC_BUTTONS));
}

BOOL
APIENTRY
NtUserDrawAnimatedRects(
    _In_opt_ HWND Handle,
    _In_ INT Animation,
    _In_ const RECT *From,
    _In_ const RECT *To)
{
    RECT Rects[2];

    PAGED_CODE();

    if (Animation != IDANI_CAPTION || From == NULL || To == NULL)
    {
        /* FIXME: the last error of a refused call stands in until measured */
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    _SEH2_TRY
    {
        ProbeForRead(From, sizeof(*From), sizeof(ULONG));
        Rects[0] = *From;
        ProbeForRead(To, sizeof(*To), sizeof(ULONG));
        Rects[1] = *To;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastNtError(_SEH2_GetExceptionCode());
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;

    if (Handle != NULL)
    {
        W32kEnterUserShared();
        if (W32kValidateWindow(Handle) == NULL)
        {
            W32kLeaveUser();
            W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
            return FALSE;
        }
        W32kLeaveUser();
    }
    /* TODO: the wireframe caption animation from Rects[0] to Rects[1] on a desktop drawn without the compositor */
    return TRUE;
}

/* FIXME: the argument shapes, results and last errors of the services below stand in until measured */
static
PW32K_WINDOW
W32kNcServiceWindow(
    _In_ HWND Handle)
{
    PW32K_WINDOW Window;

    ASSERT(W32kIsUserLockedExclusive());

    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
    return Window;
}

HBRUSH
W32kDefControlColor(
    _In_ HDC Dc,
    _In_ UINT Type)
{
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Type <= CTLCOLOR_STATIC);

    if (Type == CTLCOLOR_SCROLLBAR)
    {
        W32kKSetTextColor(Dc, W32kGetSysColor(COLOR_3DFACE));
        W32kKSetBkColor(Dc, W32kGetSysColor(COLOR_3DHILIGHT));
        if (W32kGetSysColor(COLOR_3DHILIGHT) == W32kGetSysColor(COLOR_WINDOW))
            return W32kGetGrayBrush();
        return W32kGetSysColorBrush(COLOR_SCROLLBAR);
    }
    W32kKSetTextColor(Dc, W32kGetSysColor(COLOR_WINDOWTEXT));
    if (Type == CTLCOLOR_EDIT || Type == CTLCOLOR_LISTBOX)
    {
        W32kKSetBkColor(Dc, W32kGetSysColor(COLOR_WINDOW));
        return W32kGetSysColorBrush(COLOR_WINDOW);
    }
    W32kKSetBkColor(Dc, W32kGetSysColor(COLOR_3DFACE));
    return W32kGetSysColorBrush(COLOR_3DFACE);
}

static
HBRUSH
W32kGetControlColorLocked(
    _In_ PW32K_WINDOW Parent,
    _In_ PW32K_WINDOW Window,
    _In_ HDC Dc,
    _In_ UINT Message)
{
    W32K_THREAD_LOCK Lock;
    HBRUSH Brush = NULL;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Message >= WM_CTLCOLORMSGBOX && Message <= WM_CTLCOLORSTATIC);

    if (Parent->Thread == W32kGetCurrentThread())
    {
        W32kThreadLock(Parent, &Lock);
        Brush = (HBRUSH)W32kSendMessage(Parent, Message, (WPARAM)Dc, (LPARAM)W32kWindowHandle(Window), FALSE);
        W32kThreadUnlock(&Lock);
    }
    /* FIXME: a returned value that is not a brush handle also takes the default colours */
    if (Brush == NULL)
        Brush = W32kDefControlColor(Dc, Message - WM_CTLCOLORMSGBOX);
    return Brush;
}

static
PW32K_WINDOW
W32kControlColorTarget(
    _In_ PW32K_WINDOW Window)
{
    PW32K_WINDOW Target;

    Target = (Window->Style & WS_POPUP) ? Window->Owner : Window->Parent;
    if (Target == NULL || Target == W32kGetDesktopWindow(Window->Desktop))
        Target = Window;
    return Target;
}

HBRUSH
APIENTRY
NtUserGetControlColor(
    _In_ HWND ParentHandle,
    _In_ HWND Handle,
    _In_ HDC Dc,
    _In_ UINT Message)
{
    PW32K_WINDOW Parent;
    PW32K_WINDOW Window;
    HBRUSH Brush;

    PAGED_CODE();

    if (Message < WM_CTLCOLORMSGBOX || Message > WM_CTLCOLORSTATIC)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    W32kEnterUserExclusive();
    Parent = W32kNcServiceWindow(ParentHandle);
    Window = Parent != NULL ? W32kNcServiceWindow(Handle) : NULL;
    Brush = Window != NULL ? W32kGetControlColorLocked(Parent, Window, Dc, Message) : NULL;
    W32kLeaveUser();
    return Brush;
}

HBRUSH
APIENTRY
NtUserGetControlBrush(
    _In_ HWND Handle,
    _In_ HDC Dc,
    _In_ UINT Message)
{
    PW32K_WINDOW Window;
    HBRUSH Brush = NULL;

    PAGED_CODE();

    if (Message < WM_CTLCOLORMSGBOX || Message > WM_CTLCOLORSTATIC)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    W32kEnterUserExclusive();
    Window = W32kNcServiceWindow(Handle);
    if (Window != NULL)
        Brush = W32kGetControlColorLocked(W32kControlColorTarget(Window), Window, Dc, Message);
    W32kLeaveUser();
    return Brush;
}

BOOL
APIENTRY
NtUserFillWindow(
    _In_opt_ HWND ParentHandle,
    _In_ HWND Handle,
    _In_ HDC Dc,
    _In_ HBRUSH Brush)
{
    PW32K_WINDOW Parent = NULL;
    PW32K_WINDOW Window;
    RECT Rect;
    BOOL Done = FALSE;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kNcServiceWindow(Handle);
    if (Window != NULL && ParentHandle != NULL)
        Parent = W32kNcServiceWindow(ParentHandle);
    if (Window != NULL && (ParentHandle == NULL || Parent != NULL))
    {
        if ((ULONG_PTR)Brush < CTLCOLOR_MAX)
        {
            if (Parent == NULL)
                Parent = W32kControlColorTarget(Window);
            Brush = W32kGetControlColorLocked(Parent, Window, Dc, WM_CTLCOLORMSGBOX + (UINT)(ULONG_PTR)Brush);
        }
        Rect.left = 0;
        Rect.top = 0;
        Rect.right = Window->ClientRect.right - Window->ClientRect.left;
        Rect.bottom = Window->ClientRect.bottom - Window->ClientRect.top;
        Done = W32kKFillRect(Dc, &Rect, Brush);
    }
    W32kLeaveUser();
    return Done;
}

BOOL
APIENTRY
NtUserRedrawFrame(
    _In_ HWND Handle)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Window;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kNcServiceWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    if (Window->Style & WS_VISIBLE)
    {
        W32kThreadLock(Window, &Lock);
        W32kSendMessage(Window, WM_NCPAINT, 1, 0, FALSE);
        W32kThreadUnlock(&Lock);
    }
    W32kLeaveUser();
    return TRUE;
}

BOOL
APIENTRY
NtUserRedrawFrameAndHook(
    _In_ HWND Handle)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Window;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kNcServiceWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    W32kThreadLock(Window, &Lock);
    if (Window->Style & WS_VISIBLE)
        W32kSendMessage(Window, WM_NCPAINT, 1, 0, FALSE);
    if (W32kWindowAlive(Window) && W32kIsTaskWindow(Window))
        W32kShellNotifyWindow(Window, HSHELL_REDRAW, FALSE, FALSE);
    W32kThreadUnlock(&Lock);
    W32kLeaveUser();
    return TRUE;
}

BOOL
APIENTRY
NtUserRedrawTitle(
    _In_ HWND Handle,
    _In_ UINT Flags)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Window;

    PAGED_CODE();
    /* FIXME: the whole frame is repainted instead of the caption parts the DC_ flags name */
    UNREFERENCED_PARAMETER(Flags);

    W32kEnterUserExclusive();
    Window = W32kNcServiceWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    if ((Window->Style & (WS_VISIBLE | WS_CAPTION)) == (WS_VISIBLE | WS_CAPTION))
    {
        W32kThreadLock(Window, &Lock);
        W32kNcPaint(Window, (HRGN)1);
        W32kThreadUnlock(&Lock);
    }
    W32kLeaveUser();
    return TRUE;
}

BOOL
APIENTRY
NtUserUpdateClientRect(
    _In_ HWND Handle)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Window;
    BOOL Done;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kNcServiceWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    W32kThreadLock(Window, &Lock);
    Done = W32kSetWindowPos(Window, NULL, 0, 0, 0, 0,
                            SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    W32kThreadUnlock(&Lock);
    W32kLeaveUser();
    return Done;
}
