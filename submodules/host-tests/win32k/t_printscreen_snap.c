/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Verify PrintScreen (SnapWindow) captures the composed screen DC with CAPTUREBLT and DWM sync (LNT-20)
 * COPYRIGHT:   Copyright 2026 Numan Bashir <kemnem56@gmail.com>
 */

#include "subsystems/win/win32k/user/ntuser/keyboard.c"
#include <hostrt.h>

static WND ActiveWnd;
static HDC FakeScreenDc = (HDC)(ULONG_PTR)0x1111;
static HDC FakeWindowDc = (HDC)(ULONG_PTR)0x2222;
static HDC FakeMemDc    = (HDC)(ULONG_PTR)0x3333;
static HBITMAP FakeBmp  = (HBITMAP)(ULONG_PTR)0x4444;

static PWND LastGetDcWnd;
static DWORD LastGetDcFlags;
static HDC LastPrepareDc;
static ULONG PrepareCallOrder;
static ULONG BitBltCallOrder;
static ULONG CallSeq;
static DWORD LastBitBltRop;
static INT LastBitBltXSrc, LastBitBltYSrc, LastBitBltW, LastBitBltH;
static HDC LastBitBltSrcDc;
static HBITMAP ClipboardBitmap;

PVOID
NTAPI
PsGetCurrentProcessWin32Process(VOID)
{
    return NULL;
}

PWND FASTCALL
UserGetWindowObject(HWND hWnd)
{
    return (hWnd == (HWND)&ActiveWnd) ? &ActiveWnd : NULL;
}

HDC FASTCALL
UserGetDCEx(PWND Window, HANDLE ClipRegion, ULONG Flags)
{
    UNREFERENCED_PARAMETER(ClipRegion);
    LastGetDcWnd = Window;
    LastGetDcFlags = Flags;
    return (Window == NULL) ? FakeScreenDc : FakeWindowDc;
}

INT FASTCALL
UserReleaseDC(PWND Window, HDC hDC, BOOL EndPaint)
{
    UNREFERENCED_PARAMETER(Window);
    UNREFERENCED_PARAMETER(hDC);
    UNREFERENCED_PARAMETER(EndPaint);
    return 1;
}

INT FASTCALL
UserGetSystemMetrics(ULONG Index)
{
    switch (Index)
    {
        case SM_XVIRTUALSCREEN:  return -1920;
        case SM_YVIRTUALSCREEN:  return 0;
        case SM_CXVIRTUALSCREEN: return 3840;
        case SM_CYVIRTUALSCREEN: return 1080;
        default:                 return 0;
    }
}

VOID
IntCompositionPrepareScreenReadFromSnap(_In_opt_ HDC hDC)
{
    LastPrepareDc = hDC;
    PrepareCallOrder = ++CallSeq;
}

HBITMAP APIENTRY
NtGdiCreateCompatibleBitmap(HDC hDC, INT Width, INT Height)
{
    UNREFERENCED_PARAMETER(hDC);
    UNREFERENCED_PARAMETER(Width);
    UNREFERENCED_PARAMETER(Height);
    return FakeBmp;
}

HDC APIENTRY
NtGdiCreateCompatibleDC(HDC hDC)
{
    UNREFERENCED_PARAMETER(hDC);
    return FakeMemDc;
}

HBITMAP APIENTRY
NtGdiSelectBitmap(HDC hDC, HBITMAP hBmp)
{
    UNREFERENCED_PARAMETER(hDC);
    UNREFERENCED_PARAMETER(hBmp);
    return NULL;
}

BOOL APIENTRY
NtGdiBitBlt(HDC hDCDest, INT XDest, INT YDest, INT Width, INT Height,
            HDC hDCSrc, INT XSrc, INT YSrc, DWORD dwRop, DWORD crBackColor, FLONG fl)
{
    UNREFERENCED_PARAMETER(hDCDest);
    UNREFERENCED_PARAMETER(XDest);
    UNREFERENCED_PARAMETER(YDest);
    UNREFERENCED_PARAMETER(crBackColor);
    UNREFERENCED_PARAMETER(fl);
    BitBltCallOrder = ++CallSeq;
    LastBitBltSrcDc = hDCSrc;
    LastBitBltXSrc = XSrc;
    LastBitBltYSrc = YSrc;
    LastBitBltW = Width;
    LastBitBltH = Height;
    LastBitBltRop = dwRop;
    return TRUE;
}

BOOL FASTCALL
IntGdiDeleteDC(HDC hDC, BOOL Force)
{
    UNREFERENCED_PARAMETER(hDC);
    UNREFERENCED_PARAMETER(Force);
    return TRUE;
}

BOOL NTAPI
UserOpenClipboard(HWND hWnd)
{
    UNREFERENCED_PARAMETER(hWnd);
    return TRUE;
}

BOOL NTAPI
UserEmptyClipboard(VOID)
{
    ClipboardBitmap = NULL;
    return TRUE;
}

HANDLE NTAPI
UserSetClipboardData(UINT fmt, HANDLE hData, PSETCLIPBDATA scd)
{
    UNREFERENCED_PARAMETER(scd);
    if (fmt == CF_BITMAP)
        ClipboardBitmap = (HBITMAP)hData;
    return hData;
}

BOOL NTAPI
UserCloseClipboard(VOID)
{
    return TRUE;
}

int
main(void)
{
    /* 1. Full-screen PrintScreen (hWnd == NULL): must use screen DC, prepare DWM read, CAPTUREBLT, virtual screen rect */
    CallSeq = 0;
    PrepareCallOrder = 0;
    BitBltCallOrder = 0;
    ClipboardBitmap = NULL;

    SnapWindow(NULL);

    HOST_CHECK_MSG(LastGetDcWnd == NULL, "full-screen PrintScreen must acquire screen DC (NULL window)");
    HOST_CHECK_MSG(LastGetDcFlags == (DCX_CACHE | DCX_WINDOW), "screen DC flags: got %#x", LastGetDcFlags);
    HOST_CHECK_MSG(LastPrepareDc == FakeScreenDc && PrepareCallOrder != 0 && PrepareCallOrder < BitBltCallOrder,
                   "DWM screen read must be prepared before BitBlt");
    HOST_CHECK_MSG(LastBitBltSrcDc == FakeScreenDc, "BitBlt must read from screen DC");
    HOST_CHECK_MSG(LastBitBltXSrc == -1920 && LastBitBltYSrc == 0 && LastBitBltW == 3840 && LastBitBltH == 1080,
                   "BitBlt must cover virtual screen (-1920,0 3840x1080), got (%d,%d %dx%d)",
                   LastBitBltXSrc, LastBitBltYSrc, LastBitBltW, LastBitBltH);
    HOST_CHECK_MSG(LastBitBltRop == (SRCCOPY | CAPTUREBLT), "BitBlt ROP must include CAPTUREBLT, got %#x", LastBitBltRop);
    HOST_CHECK(ClipboardBitmap == FakeBmp);

    /* 2. Active-window Alt+PrintScreen (hWnd != NULL): captures window DC with CAPTUREBLT */
    RtlZeroMemory(&ActiveWnd, sizeof(ActiveWnd));
    ActiveWnd.rcWindow.left = 100;
    ActiveWnd.rcWindow.top = 50;
    ActiveWnd.rcWindow.right = 740;
    ActiveWnd.rcWindow.bottom = 530;
    CallSeq = 0;
    PrepareCallOrder = 0;
    BitBltCallOrder = 0;
    ClipboardBitmap = NULL;

    SnapWindow((HWND)&ActiveWnd);

    HOST_CHECK(LastGetDcWnd == &ActiveWnd);
    HOST_CHECK(LastGetDcFlags == (DCX_USESTYLE | DCX_WINDOW));
    HOST_CHECK(PrepareCallOrder == 0);
    HOST_CHECK(LastBitBltSrcDc == FakeWindowDc);
    HOST_CHECK(LastBitBltXSrc == 0 && LastBitBltYSrc == 0 && LastBitBltW == 640 && LastBitBltH == 480);
    HOST_CHECK(LastBitBltRop == (SRCCOPY | CAPTUREBLT));
    HOST_CHECK(ClipboardBitmap == FakeBmp);

    return HOST_CHECK_DONE();
}
