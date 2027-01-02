/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Stop applying volume after the slider loses capture and keep the height of the flyout in step with the DPI
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostatl.h>
#include "base/shell/explorer/trayflyouts.cpp"
#include <hostcheck.h>
#include <hostkernel32.h>
#include <hostuser32.h>

#define SELF ((HWND)(ULONG_PTR)0x10)
#define OTHER ((HWND)(ULONG_PTR)0x20)

static unsigned Captures, Redraws, Writes;
static int Dpi = 96;

/* The constructors of the ATL module */
extern "C" BOOL WINAPI GetModuleHandleExW(DWORD Options, LPCWSTR Name, HMODULE *Module)
{
    *Module = (HMODULE)1;
    return TRUE;
}
extern "C" VOID WINAPI InitializeCriticalSection(LPCRITICAL_SECTION Section) { }
extern "C" VOID WINAPI DeleteCriticalSection(LPCRITICAL_SECTION Section) { }

extern "C" LPVOID WINAPI VirtualAlloc(LPVOID Address, SIZE_T Size, DWORD Type, DWORD Protect) { return calloc(1, Size); }
extern "C" BOOL WINAPI VirtualFree(LPVOID Address, SIZE_T Size, DWORD Type) { free(Address); return TRUE; }

extern "C" HANDLE WINAPI GetCurrentProcess(VOID) { return (HANDLE)-1; }
extern "C" BOOL WINAPI FlushInstructionCache(HANDLE Process, LPCVOID Address, SIZE_T Size) { return TRUE; }

VOID ShellClosePlasmaStyle(HLNTSTYLE *Style) { }

extern "C" HDC WINAPI GetDC(HWND Window) { return (HDC)1; }
extern "C" int WINAPI ReleaseDC(HWND Window, HDC Dc) { return 1; }
extern "C" int WINAPI GetDeviceCaps(HDC Dc, int Index) { HOST_CHECK(Index == LOGPIXELSX || Index == LOGPIXELSY); return Dpi; }

extern "C" int WINAPI MulDiv(int Number, int Numerator, int Denominator) { return (int)(((LONGLONG)Number * Numerator + Denominator / 2) / Denominator); }
extern "C" BOOL WINAPI InvalidateRect(HWND Window, const RECT *Rect, BOOL Erase) { Redraws++; return TRUE; }
extern "C" BOOL WINAPI UpdateWindow(HWND Window) { return TRUE; }
extern "C" BOOL WINAPI TrackMouseEvent(LPTRACKMOUSEEVENT Event) { return TRUE; }
extern "C" HWND WINAPI SetCapture(HWND Window) { HOST_CHECK(Window == SELF); Captures++; return NULL; }

struct SESSION_VOLUME : public ISimpleAudioVolume
{
    STDMETHODIMP QueryInterface(REFIID Id, void **Object) { return E_NOINTERFACE; }
    STDMETHODIMP_(ULONG) AddRef() { return 1; }
    STDMETHODIMP_(ULONG) Release() { return 1; }
    STDMETHODIMP SetMasterVolume(float Level, LPCGUID Context) { Writes++; return S_OK; }
    STDMETHODIMP GetMasterVolume(float *Level) { return E_NOTIMPL; }
    STDMETHODIMP SetMute(const BOOL Mute, LPCGUID Context) { return S_OK; }
    STDMETHODIMP GetMute(BOOL *Mute) { return E_NOTIMPL; }
};

static SESSION_VOLUME Session;

template <class Window>
static void
Send(Window &Wnd, UINT Message, LPARAM Param)
{
    LRESULT Result = -1;

    HOST_CHECK(Wnd.ProcessWindowMessage(SELF, Message, 0, Param, Result, 0));
    HOST_CHECK(Result == 0);
}

/* The mixer has the master volume as slider -1 and the first program as slider 0; the flyout has the master volume only */
template <class Window, class State>
static void
CheckCapture(Window &Wnd, State Window::*Drag, State Held, State Idle, const int &Percent, unsigned Expected, HWND Next,
             LPARAM Press, LPARAM Move, LPARAM Late)
{
    int Pressed, Moved;

    Wnd.m_hWnd = SELF;
    Wnd.m_bAudioLoaded = TRUE;
    Captures = Writes = 0;
    Send(Wnd, WM_LBUTTONDOWN, Press);
    HOST_CHECK(Captures == 1 && Wnd.*Drag == Held);
    Pressed = Percent;
    Send(Wnd, WM_MOUSEMOVE, Move);
    Moved = Percent;
    HOST_CHECK(Moved != Pressed && Writes == Expected);

    Redraws = 0;
    Send(Wnd, WM_CAPTURECHANGED, (LPARAM)SELF);
    HOST_CHECK(Wnd.*Drag == Held && Redraws == 0);
    Send(Wnd, WM_CAPTURECHANGED, (LPARAM)Next);
    HOST_CHECK(Wnd.*Drag == Idle && Redraws == 1);
    Send(Wnd, WM_MOUSEMOVE, Late);
    HOST_CHECK(Percent == Moved && Writes == Expected);

    Redraws = 0;
    Send(Wnd, WM_CAPTURECHANGED, 0);
    HOST_CHECK(Redraws == 0);
    Wnd.m_hWnd = NULL;
}

static void
CheckFlyout(HWND Next)
{
    CTrayVolumeWnd Wnd;

    SetRect(&Wnd.m_rcMasterRow, 0, 0, 200, 40);
    SetRect(&Wnd.m_rcMasterMute, 0, 0, 20, 40);
    SetRect(&Wnd.m_rcMasterSlider, 50, 18, 150, 22);
    SetRect(&Wnd.m_rcMixerLink, 0, 100, 200, 120);
    SetRect(&Wnd.m_rcDevice, 0, 200, 200, 220);
    CheckCapture(Wnd, &CTrayVolumeWnd::m_bDragging, TRUE, FALSE, Wnd.m_nMaster, 0, Next,
                 MAKELPARAM(70, 20), MAKELPARAM(90, 20), MAKELPARAM(130, 20));
}

static void
CheckMixer(int Slider, HWND Next)
{
    CVolumeMixerWnd Wnd;
    TFYMIXCOL Column = {};
    int X = Slider < 0 ? 20 : 60;

    SetRect(&Wnd.m_rcMasterSlider, 18, 0, 22, 112);
    SetRect(&Wnd.m_rcMasterMute, 0, 120, 40, 140);
    Column.pVolume = &Session;
    SetRect(&Column.rcSlider, 58, 0, 62, 112);
    Wnd.m_Cols.Add(Column);
    CheckCapture(Wnd, &CVolumeMixerWnd::m_iDragCol, Slider, -2, Slider < 0 ? Wnd.m_nMaster : Wnd.m_Cols[0].nPercent,
                 Slider < 0 ? 0 : 2, Next,
                 MAKELPARAM(X, 90), MAKELPARAM(X, 70), MAKELPARAM(X, 30));
}

static void
CheckHeight(int ScreenDpi)
{
    CTrayVolumeWnd Wnd;

    Dpi = ScreenDpi;
    Wnd.Layout();
    HOST_CHECK(Wnd.m_size.cy == MulDiv(114, ScreenDpi, 96));
    HOST_CHECK(Wnd.m_rcDevice.bottom <= Wnd.m_rcMasterRow.top + 1 && Wnd.m_rcMasterRow.bottom < Wnd.m_rcMixerLink.top);
    HOST_CHECK(Wnd.m_rcMixerLink.bottom < Wnd.m_size.cy);
    Dpi = 96;
}

int
main(void)
{
    static const int Dpis[] = { 96, 120, 144, 168, 192 };

    for (int ScreenDpi : Dpis)
        CheckHeight(ScreenDpi);
    CheckFlyout(NULL);
    CheckFlyout(OTHER);
    for (int Slider = -1; Slider <= 0; ++Slider)
    {
        CheckMixer(Slider, NULL);
        CheckMixer(Slider, OTHER);
    }
    return HOST_CHECK_DONE();
}
