/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Stop applying volume on mouse moves after the slider loses capture
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../hostwdk/include/hostcheck.h"

unsigned int HostChecks, HostCheckFailures;

using BOOL = int;
using UINT = unsigned int;
using LPARAM = int;
using WPARAM = unsigned int;
using LRESULT = int;
using HWND = int;
enum { FALSE, TRUE, TME_LEAVE };
struct POINT { int x, y; };
struct RECT {};
struct TRACKMOUSEEVENT { UINT Size, Flags; HWND Window; UINT HoverTime; };
struct Slider { RECT rcSlider; };
#define GET_X_LPARAM(value) ((value) & 0xffff)
#define GET_Y_LPARAM(value) ((value) >> 16)

struct VolumeWindow
{
    HWND m_hWnd = 1;
    BOOL m_bTracking = FALSE;
    RECT m_rcMasterSlider;
    int Writes = 0, Redraws = 0;

    void Send_WM_CAPTURECHANGED(LPARAM) {}
    void InvalidateRect(const RECT *, BOOL) { ++Redraws; }
    BOOL TrackMouseEvent(TRACKMOUSEEVENT *) { return TRUE; }
    BOOL PtInRect(const RECT *, POINT) { return FALSE; }
};

#define BEGIN_MSG_MAP(Window) ; using Self = Window;
#define MESSAGE_HANDLER(Message, Handler) \
    template <class T = Self> void Send_##Message(LPARAM Value) \
    { \
        BOOL Handled = TRUE; \
        static_cast<T *>(this)->Handler(0, 0, Value, Handled); \
    }
#define END_MSG_MAP()

struct CTrayVolumeWnd : VolumeWindow
{
    int m_iDragRow = -2, m_iHotRow = -2;
    BOOL m_bHotMute = FALSE, m_bHotMixer = FALSE;
    RECT m_rcMixerLink;
    Slider m_Rows[1];

    void SetCapture() {}
    int SliderPercentFromX(const RECT *, int X) { return X; }
    void ApplyMaster(int) { ++Writes; }
    void ApplySession(int, int) { ++Writes; }
    int RowHitTest(POINT, BOOL *Mute, const RECT **Track)
    {
        *Mute = FALSE;
        *Track = NULL;
        return -2;
    }

#include "CTrayVolumeWnd_drag.inc"
};

struct CVolumeMixerWnd : VolumeWindow
{
    int m_iDragCol = -2;
    BOOL m_bDevHot = FALSE;
    RECT m_rcDevLabel;
    Slider m_Cols[1];

    int PercentFromY(const RECT *, int Y) { return Y; }
    void ApplyColPercent(int, int) { ++Writes; }

#include "CVolumeMixerWnd_drag.inc"
};

template <class Window>
static void CheckCapture(int Window::*Drag, int SliderIndex, HWND Next)
{
    Window Wnd;
    Wnd.*Drag = SliderIndex;
    Wnd.Send_WM_MOUSEMOVE(0x00100010);
    HOST_CHECK(Wnd.Writes == 1);

    Wnd.Send_WM_CAPTURECHANGED(Wnd.m_hWnd);
    HOST_CHECK(Wnd.*Drag == SliderIndex && Wnd.Redraws == 0);
    Wnd.Send_WM_CAPTURECHANGED(Next);
    HOST_CHECK(Wnd.*Drag == -2);
    HOST_CHECK(Wnd.Redraws == 1);
    Wnd.Send_WM_MOUSEMOVE(0x00200020);
    HOST_CHECK(Wnd.Writes == 1);

    int Redraws = Wnd.Redraws;
    Wnd.Send_WM_CAPTURECHANGED(0);
    HOST_CHECK(Wnd.Redraws == Redraws);
}

int main()
{
    for (int Index = -1; Index <= 0; ++Index)
    {
        CheckCapture(&CTrayVolumeWnd::m_iDragRow, Index, 0);
        CheckCapture(&CTrayVolumeWnd::m_iDragRow, Index, 2);
        CheckCapture(&CVolumeMixerWnd::m_iDragCol, Index, 0);
        CheckCapture(&CVolumeMixerWnd::m_iDragCol, Index, 2);
    }
    return HOST_CHECK_DONE();
}
