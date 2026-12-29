/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What is painted of the desktops: the frame of a selection rectangle, and every desktop that is dirty
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/user/ntuser/desktop.c"
#define DbgDefaultChannel PaintingChannel
#include "subsystems/win/win32k/user/ntuser/painting.c"
#include <hostrt.h>

#define WIDTH 200
#define HEIGHT 120
#define TARGET ((HDC)(ULONG_PTR)(GDILoObjType_LO_DC_TYPE | 1))
#define BUFFER ((HDC)(ULONG_PTR)(GDILoObjType_LO_DC_TYPE | 2))

SPIVALUES gspv;
HGDIOBJ StockObjects[NB_STOCK_OBJECTS];
BOOL g_PaintDesktopVersion, g_AlwaysDisplayVersion;
static BOOLEAN DebuggerEnabled;
PBOOLEAN KdDebuggerEnabled = &DebuggerEnabled;
static CLS Class;
static WND DesktopWindow;
static LFONT Font;
static DC_ATTR Attributes;
static DC TargetDc, BufferDc;
static REGION Region;
static POINTL BufferOrigin;
static LONG BufferWidth, BufferHeight, Buffers, Pixels;
static UCHAR Painted[HEIGHT][WIDTH];

PVOID NTAPI GDIOBJ_LockObject(HGDIOBJ Object, UCHAR Type) { return Object == TARGET ? &TargetDc : &BufferDc; }
VOID NTAPI GDIOBJ_vUnlockObject(POBJ Object) { }
static THREADINFO DesktopThread, OtherThread;
static PTHREADINFO CurrentThread;
static USER_SESSION UserSession;

PVOID NTAPI PsGetCurrentThreadWin32Thread(VOID) { return CurrentThread; }
PUSER_SESSION FASTCALL UserGetDesktopThreadSession(PTHREADINFO pti) { return pti == &DesktopThread ? &UserSession : NULL; }
VOID FASTCALL MsqDecPaintCountQueue(PTHREADINFO pti) { pti->cPaintsReady--; }
PVOID NTAPI PsGetCurrentProcessWin32Process(VOID) { return NULL; }
PWND FASTCALL UserGetWindowObject(HWND hWnd) { return hWnd ? (PWND)hWnd : &DesktopWindow; }
LONG NTAPI UserGetSystemMetrics(ULONG Index) { return 0; }
BOOL FASTCALL UserSystemParametersInfo(UINT Action, UINT Param, PVOID Data, UINT Update) { return FALSE; }
BOOL FASTCALL UserIsEnteredExclusive(VOID) { return CurrentThread != NULL; }
HBRUSH APIENTRY NtGdiSelectBrush(HDC hDC, HBRUSH Brush) { return Brush; }
HBITMAP APIENTRY NtGdiSelectBitmap(HDC hDC, HBITMAP Bitmap) { return Bitmap; }
BOOL NTAPI GreDeleteObject(HGDIOBJ Object) { return TRUE; }
BOOL FASTCALL IntGdiDeleteDC(HDC hDC, BOOL Force) { return TRUE; }
HDC APIENTRY NtGdiCreateCompatibleDC(HDC hDC) { return BUFFER; }

BOOL NTAPI GreGetDCOrgEx(HDC hDC, PPOINTL Origin, PRECTL Window)
{
    Origin->x = Origin->y = 0;
    return TRUE;
}

/* The window starts at 1000,500 of the screen */
INT FASTCALL GdiGetClipBox(HDC hDC, PRECTL Rect)
{
    if (hDC == BUFFER)
    {
        RECTL_vSetRect(Rect, -BufferOrigin.x, -BufferOrigin.y, BufferWidth - BufferOrigin.x, BufferHeight - BufferOrigin.y);
        return SIMPLEREGION;
    }
    *Rect = Region.rdh.rcBound;
    RECTL_vOffsetRect(Rect, -1000, -500);
    return Region.rdh.nCount > 1 ? COMPLEXREGION : SIMPLEREGION;
}

HBITMAP APIENTRY NtGdiCreateCompatibleBitmap(HDC hDC, INT Width, INT Height)
{
    HOST_CHECK(Width > 0 && Height > 0);
    BufferWidth = Width;
    BufferHeight = Height;
    Buffers++;
    Pixels += Width * Height;
    return (HBITMAP)1;
}

BOOL FASTCALL GreSetViewportOrgEx(HDC hDC, INT X, INT Y, LPPOINT Point)
{
    BufferOrigin.x = X;
    BufferOrigin.y = Y;
    return TRUE;
}

BOOL APIENTRY NtGdiPatBlt(HDC hDC, INT X, INT Y, INT Width, INT Height, DWORD Rop)
{
    HOST_CHECK(hDC == BUFFER);
    return TRUE;
}

/* What reaches the screen is clipped by the region */
BOOL APIENTRY NtGdiBitBlt(HDC hDC, INT X, INT Y, INT Width, INT Height, HDC Source, INT SourceX, INT SourceY, DWORD Rop,
                          DWORD Color, FLONG Flags)
{
    ULONG i;
    LONG x, y;

    HOST_CHECK(hDC == TARGET && Source == BUFFER && SourceX == X && SourceY == Y);
    HOST_CHECK(Width == BufferWidth && Height == BufferHeight && X == -BufferOrigin.x && Y == -BufferOrigin.y);
    for (i = 0; i < Region.rdh.nCount; i++)
    {
        for (y = Region.Buffer[i].top - 500; y < Region.Buffer[i].bottom - 500; y++)
        {
            for (x = Region.Buffer[i].left - 1000; x < Region.Buffer[i].right - 1000; x++)
            {
                if (x >= X && x < X + Width && y >= Y && y < Y + Height)
                    Painted[y][x]++;
            }
        }
    }
    return TRUE;
}

static void Paint(RECTL *Rects, ULONG Count)
{
    ULONG i, Missing = 0, Twice = 0;
    LONG x, y;

    memset(Painted, 0, sizeof(Painted));
    Buffers = Pixels = 0;
    Region.Buffer = Rects;
    Region.rdh.nCount = Count;
    Region.rdh.rcBound = Rects[0];
    for (i = 1; i < Count; i++)
        RECTL_bUnionRect(&Region.rdh.rcBound, &Region.rdh.rcBound, &Rects[i]);
    HOST_CHECK(IntPaintDesktop(TARGET));
    for (i = 0; i < Count; i++)
    {
        for (y = Rects[i].top - 500; y < Rects[i].bottom - 500; y++)
        {
            for (x = Rects[i].left - 1000; x < Rects[i].right - 1000; x++)
            {
                Missing += !Painted[y][x];
                Twice += Painted[y][x] > 1;
            }
        }
    }
    HOST_CHECK_MSG(!Missing && !Twice, "%u pixels were not painted, %u more than once", Missing, Twice);
}

BOOL FASTCALL RECTL_bUnionRect(RECTL *Dest, const RECTL *First, const RECTL *Second)
{
    Dest->left = min(First->left, Second->left);
    Dest->top = min(First->top, Second->top);
    Dest->right = max(First->right, Second->right);
    Dest->bottom = max(First->bottom, Second->bottom);
    return TRUE;
}

/* The desktop thread owns the windows of all desktops, and it is on one of them at a time */
static void PaintDesktops(void)
{
    static WINSTATION_OBJECT Station;
    static DESKTOP Desktops[3];
    static DESKTOPINFO Information[3];
    static WND Windows[3], Child;
    ULONG Current, Dirty, i;
    MSG Message;

    InitializeListHead(&Station.DesktopListHead);
    UserSession.InputWindowStation = &Station;
    for (i = 0; i < RTL_NUMBER_OF(Desktops); i++)
    {
        Windows[i].head.h = &Windows[i];
        Windows[i].head.pti = &DesktopThread;
        Windows[i].head.rpdesk = &Desktops[i];
        Windows[i].style = WS_VISIBLE;
        Information[i].spwnd = &Windows[i];
        Desktops[i].pDeskInfo = &Information[i];
        Desktops[i].DesktopWindow = (HWND)&Windows[i];
        InsertTailList(&Station.DesktopListHead, &Desktops[i].ListEntry);
    }
    Child.head.h = &Child;
    Child.head.pti = &OtherThread;
    Child.head.rpdesk = &Desktops[1];
    Child.style = WS_VISIBLE | WS_CHILD;
    Child.spwndParent = &Windows[1];
    Windows[1].spwndChild = &Child;

    CurrentThread = &DesktopThread;
    for (Current = 0; Current < RTL_NUMBER_OF(Desktops); Current++)
    {
        DesktopThread.rpdesk = &Desktops[Current];
        DesktopThread.pDeskInfo = &Information[Current];
        for (Dirty = 0; Dirty < 1U << RTL_NUMBER_OF(Desktops); Dirty++)
        {
            ULONG Seen = 0;

            DesktopThread.cPaintsReady = 0;
            for (i = 0; i < RTL_NUMBER_OF(Desktops); i++)
            {
                if (Dirty & (1U << i))
                {
                    Windows[i].state |= WNDS_INTERNALPAINT;
                    DesktopThread.cPaintsReady++;
                }
            }
            for (i = 0; i < RTL_NUMBER_OF(Desktops) && IntGetPaintMessage(NULL, 0, 0, &DesktopThread, &Message, TRUE); i++)
            {
                HOST_CHECK(Message.message == WM_PAINT);
                HOST_CHECK(i || !(Dirty & (1U << Current)) || Message.hwnd == (HWND)&Windows[Current]);
                Seen |= 1U << ((PWND)Message.hwnd - Windows);
            }
            HOST_CHECK_MSG(Seen == Dirty, "on desktop %u: %x are dirty, %x were painted", Current, Dirty, Seen);
            HOST_CHECK(!DesktopThread.cPaintsReady);
            for (i = 0; i < RTL_NUMBER_OF(Desktops); i++)
            {
                HOST_CHECK(!(Windows[i].state & WNDS_INTERNALPAINT));
                Windows[i].state = 0;
            }
        }
    }

    /* Another thread looks at its own desktop only */
    CurrentThread = &OtherThread;
    OtherThread.rpdesk = &Desktops[1];
    OtherThread.pDeskInfo = &Information[1];
    OtherThread.cPaintsReady = 1;
    Child.state = Windows[0].state = WNDS_INTERNALPAINT;
    HOST_CHECK(IntGetPaintMessage(NULL, 0, 0, &OtherThread, &Message, TRUE) && Message.hwnd == (HWND)&Child);
    HOST_CHECK(!OtherThread.cPaintsReady && Windows[0].state == WNDS_INTERNALPAINT);
    CurrentThread = NULL;
}

int main(void)
{
    /* The frame of 10,10-190,110 and of 20,20-190,110, one pixel wide */
    RECTL Frames[] =
    {
        { 1010, 510, 1190, 511 },
        { 1010, 511, 1011, 520 }, { 1189, 511, 1190, 520 },
        { 1010, 520, 1011, 521 }, { 1020, 520, 1190, 521 },
        { 1010, 521, 1011, 609 }, { 1020, 521, 1021, 609 }, { 1189, 521, 1190, 609 },
        { 1010, 609, 1190, 610 },
    };
    RECTL Whole[] = { { 1000, 500, 1200, 620 } };
    RECTL Corner[] = { { 1000, 500, 1200, 520 }, { 1000, 520, 1190, 620 } };
    RECTL Many[60];
    ULONG i;

    DesktopWindow.pcls = &Class;
    gspv.hbmWallpaper = NULL;
    Font.BaseObject.hHmgr = (HGDIOBJ)(ULONG_PTR)(GDILoObjType_LO_FONT_TYPE | 3);
    TargetDc.BaseObject.hHmgr = TARGET;
    BufferDc.BaseObject.hHmgr = BUFFER;
    TargetDc.dclevel.plfnt = BufferDc.dclevel.plfnt = &Font;
    TargetDc.pdcattr = BufferDc.pdcattr = &Attributes;
    TargetDc.dctype = DCTYPE_DIRECT;
    DC_pmxWorldToDevice(&TargetDc)->flAccel = XFORM_SCALE | XFORM_UNITY;
    TargetDc.prgnVis = &Region;

    Paint(Whole, RTL_NUMBER_OF(Whole));
    HOST_CHECK(Buffers == 1 && Pixels == WIDTH * HEIGHT);

    Paint(Frames, RTL_NUMBER_OF(Frames));
    HOST_CHECK_MSG(Pixels < 1000, "%d pixels were painted for two frames", Pixels);

    /* Little to save, or too many pieces: one buffer */
    Paint(Corner, RTL_NUMBER_OF(Corner));
    HOST_CHECK(Buffers == 1);
    for (i = 0; i < RTL_NUMBER_OF(Many); i++)
        RECTL_vSetRect(&Many[i], 1000 + i, 500 + 2 * i, 1010 + i, 501 + 2 * i);
    Paint(Many, RTL_NUMBER_OF(Many));
    HOST_CHECK(Buffers == 1);

    /* The API's own region counts where there is one */
    TargetDc.prgnRao = &Region;
    TargetDc.prgnVis = NULL;
    Paint(Frames, RTL_NUMBER_OF(Frames));
    HOST_CHECK(Pixels < 1000);

    PaintDesktops();
    return HOST_CHECK_DONE();
}
