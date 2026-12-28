/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Where desktop icons go when displays leave and return, also over a restart of Explorer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <wctype.h>
#include <new>
#include <vector>
#define _tcslen wcslen
#define _memicmp(First, Second, Size) memcmp(First, Second, Size)
#define __MINGW_ATTRIB_UNUSED __attribute__((unused))
#include <hostcheck.h>
#define COBJMACROS
#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <wingdi.h>
#include <winuser.h>
#include <shlwapi.h>
#include <shlobj.h>
#include <commctrl.h>
#include <regstr.h>
#include <atlbase.h>
#include <atlcom.h>
#include <atlsimpcoll.h>
#undef ATLASSERT
#define ATLASSERT(Condition) HOST_CHECK(Condition)

#define VIEW ((HWND)2)
#define LIST ((HWND)3)
#define MAX_ICONS 8

struct MONITOR
{
    WCHAR Name[CCHDEVICENAME];
    RECT Area;
};

struct ICON
{
    WCHAR Name[32];
    POINT Place;
};

static std::vector<MONITOR> Monitors;
static std::vector<ICON> Icons;
static std::vector<BYTE> Stored;
static BOOL HaveStored;
static ULONG WritesLeft = ~0u;
static int ViewSaves;

class CStream final : public IStream
{
    LONG m_Refs = 1;
    size_t m_At = 0;
public:
    STDMETHODIMP QueryInterface(REFIID, void **) { return E_NOINTERFACE; }
    STDMETHODIMP_(ULONG) AddRef() { return ++m_Refs; }
    STDMETHODIMP_(ULONG) Release()
    {
        ULONG Refs = --m_Refs;

        if (!Refs)
            delete this;
        return Refs;
    }
    STDMETHODIMP Read(void *Data, ULONG Size, ULONG *Done)
    {
        *Done = min((size_t)Size, Stored.size() - m_At);
        if (*Done)
            memcpy(Data, &Stored[m_At], *Done);
        m_At += *Done;
        return S_OK;
    }
    STDMETHODIMP Write(const void *Data, ULONG Size, ULONG *)
    {
        if (!WritesLeft)
            return E_OUTOFMEMORY;
        WritesLeft--;
        Stored.insert(Stored.end(), (const BYTE *)Data, (const BYTE *)Data + Size);
        return S_OK;
    }
    STDMETHODIMP Seek(LARGE_INTEGER, DWORD, ULARGE_INTEGER *) { return E_NOTIMPL; }
    STDMETHODIMP SetSize(ULARGE_INTEGER) { return E_NOTIMPL; }
    STDMETHODIMP CopyTo(IStream *, ULARGE_INTEGER, ULARGE_INTEGER *, ULARGE_INTEGER *) { return E_NOTIMPL; }
    STDMETHODIMP Commit(DWORD) { return E_NOTIMPL; }
    STDMETHODIMP Revert() { return E_NOTIMPL; }
    STDMETHODIMP LockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) { return E_NOTIMPL; }
    STDMETHODIMP UnlockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) { return E_NOTIMPL; }
    STDMETHODIMP Stat(STATSTG *, DWORD) { return E_NOTIMPL; }
    STDMETHODIMP Clone(IStream **) { return E_NOTIMPL; }
};

struct CView
{
    HRESULT SaveViewState() { ViewSaves++; return S_OK; }
};

static RECT Desktop(void)
{
    RECT Whole = Monitors[0].Area;

    for (const MONITOR &Monitor : Monitors)
    {
        Whole.left = min(Whole.left, Monitor.Area.left);
        Whole.top = min(Whole.top, Monitor.Area.top);
        Whole.right = max(Whole.right, Monitor.Area.right);
        Whole.bottom = max(Whole.bottom, Monitor.Area.bottom);
    }
    return Whole;
}

/* The first place of the main display's grid that no other icon has */
static POINT FreePlace(size_t Icon)
{
    POINT Place = { 13, 2 };

    for (size_t i = 0; i < Icons.size(); i++)
    {
        if (i != Icon && abs(Icons[i].Place.x - Place.x) < 75 && abs(Icons[i].Place.y - Place.y) < 103)
        {
            Place.y += 103;
            i = (size_t)-1;
        }
    }
    return Place;
}

extern "C"
{
WINBASEAPI VOID WINAPI InitializeCriticalSection(LPCRITICAL_SECTION) { }
WINBASEAPI VOID WINAPI DeleteCriticalSection(LPCRITICAL_SECTION) { }
WINBASEAPI BOOL WINAPI GetModuleHandleExW(DWORD, LPCWSTR, HMODULE *Module) { *Module = NULL; return TRUE; }
WINBASEAPI int WINAPI lstrcmpiW(LPCWSTR First, LPCWSTR Second)
{
    while (*First && towupper(*First) == towupper(*Second))
        First++, Second++;
    return (int)towupper(*First) - (int)towupper(*Second);
}
WINBASEAPI int WINAPI lstrcmpW(LPCWSTR First, LPCWSTR Second)
{
    while (*First && *First == *Second)
        First++, Second++;
    return (int)*First - (int)*Second;
}
WINBASEAPI int WINAPI lstrlenW(LPCWSTR Text)
{
    int Length = 0;

    while (Text[Length])
        Length++;
    return Length;
}
WINBASEAPI LPWSTR WINAPI lstrcpynW(LPWSTR To, LPCWSTR From, int Size)
{
    int i;

    for (i = 0; i < Size - 1 && From[i]; i++)
        To[i] = From[i];
    To[i] = 0;
    return To;
}
WINUSERAPI BOOL WINAPI PtInRect(const RECT *Rect, POINT Point)
{
    return Point.x >= Rect->left && Point.x < Rect->right && Point.y >= Rect->top && Point.y < Rect->bottom;
}
WINUSERAPI BOOL WINAPI OffsetRect(LPRECT Rect, int x, int y)
{
    Rect->left += x, Rect->right += x, Rect->top += y, Rect->bottom += y;
    return TRUE;
}
WINUSERAPI BOOL WINAPI SetRect(LPRECT Rect, int Left, int Top, int Right, int Bottom)
{
    *Rect = { Left, Top, Right, Bottom };
    return TRUE;
}
WINUSERAPI int WINAPI GetSystemMetrics(int Index)
{
    RECT Whole = Desktop();

    switch (Index)
    {
        case SM_CMONITORS: return (int)Monitors.size();
        case SM_XVIRTUALSCREEN: return Whole.left;
        case SM_YVIRTUALSCREEN: return Whole.top;
        case SM_CXVIRTUALSCREEN: return Whole.right - Whole.left;
        case SM_CYVIRTUALSCREEN: return Whole.bottom - Whole.top;
    }
    HOST_CHECK(FALSE);
    return 0;
}
WINUSERAPI BOOL WINAPI SystemParametersInfoW(UINT Action, UINT, PVOID Data, UINT)
{
    HOST_CHECK(Action == SPI_GETWORKAREA);
    *(RECT *)Data = Monitors[0].Area;
    return TRUE;
}
/* The main monitor is the first of the list, and it is reported last */
WINUSERAPI BOOL WINAPI EnumDisplayMonitors(HDC, LPCRECT, MONITORENUMPROC Proc, LPARAM Parameter)
{
    for (size_t i = Monitors.size(); i-- > 0;)
        Proc((HMONITOR)(i + 1), NULL, &Monitors[i].Area, Parameter);
    return TRUE;
}
WINUSERAPI BOOL WINAPI GetMonitorInfoW(HMONITOR Monitor, LPMONITORINFO Info)
{
    const size_t i = (size_t)Monitor - 1;

    Info->rcMonitor = Info->rcWork = Monitors[i].Area;
    Info->dwFlags = i == 0 ? MONITORINFOF_PRIMARY : 0;
    memcpy(((LPMONITORINFOEXW)Info)->szDevice, Monitors[i].Name, sizeof(Monitors[i].Name));
    return TRUE;
}
WINUSERAPI LONG_PTR WINAPI GetWindowLongPtrW(HWND, int) { return 0; }
WINUSERAPI BOOL WINAPI MoveWindow(HWND, int, int, int, int, BOOL) { return TRUE; }
WINUSERAPI HWND WINAPI FindWindowExW(HWND Parent, HWND, LPCWSTR, LPCWSTR)
{
    HOST_CHECK(Parent == VIEW);
    return LIST;
}
WINUSERAPI LRESULT WINAPI SendMessageW(HWND List, UINT Message, WPARAM First, LPARAM Last)
{
    HOST_CHECK(List == LIST);
    switch (Message)
    {
        case LVM_GETITEMCOUNT:
            return Icons.size();
        case LVM_GETITEMTEXTW:
            lstrcpynW(((LVITEMW *)Last)->pszText, Icons[First].Name, ((LVITEMW *)Last)->cchTextMax);
            return TRUE;
        case LVM_GETITEMPOSITION:
            *(POINT *)Last = Icons[First].Place;
            return TRUE;
        case LVM_SETITEMPOSITION32:
            Icons[First].Place = *(POINT *)Last;
            if (Icons[First].Place.x == -MAXSHORT)
                Icons[First].Place = FreePlace(First);
            return TRUE;
        case LVM_GETITEMSPACING:
            return MAKELONG(75, 103);
        case LVM_SETWORKAREAS:
            return TRUE;
    }
    HOST_CHECK(FALSE);
    return 0;
}
IStream *WINAPI SHOpenRegStream2W(HKEY Key, LPCWSTR, LPCWSTR, DWORD Mode)
{
    HOST_CHECK(Key == HKEY_CURRENT_USER);
    if (Mode & STGM_WRITE)
    {
        Stored.clear();
        HaveStored = TRUE;
    }
    return HaveStored ? new CStream : NULL;
}
}

#include "desktop_icon_types.h"

class CDesktopBrowser
{
public:
    HWND m_hWnd = (HWND)1, m_hWndShellView = VIEW, m_hWndRaised = NULL;
    BOOL m_bRaised = FALSE;
    CView *m_ShellView;
    CView m_View;
    DESKTOP_WORK_AREAS m_WorkAreas = {};
    CSimpleArray<DESKTOP_ICON_LAYOUT *> m_IconLayouts;
    BOOL m_bIconLayoutsLoaded = FALSE;

    CDesktopBrowser() { m_ShellView = &m_View; }
    ~CDesktopBrowser()
    {
        for (INT i = 0; i < m_IconLayouts.GetSize(); i++)
            delete m_IconLayouts[i];
    }
    HRESULT _Resize();
    DESKTOP_ICON_LAYOUT *_FindIconLayout(const DESKTOP_WORK_AREAS *pMonitors);
    void _SaveIconLayout(HWND hwndListView);
    void _StoreIconLayouts();
    void _LoadIconLayouts();
    void _ForgetMovedIcons(HWND hwndListView);
    void _NoteIconPlaces(HWND hwndListView);
    void _MoveIcons(HWND hwndListView, const DESKTOP_WORK_AREAS *pNew);
    LRESULT OnSaveState(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled);
};

#define SHRestricted(Policy) 0
#include "desktop_icon_places.h"

static const MONITOR First = { L"\\\\.\\DISPLAY1", { 0, 0, 1920, 1040 } };
static const MONITOR Second = { L"\\\\.\\DISPLAY2", { 1920, 0, 3200, 1024 } };
static const MONITOR SecondAlone = { L"\\\\.\\DISPLAY2", { 0, 0, 1280, 1024 } };
static const MONITOR SecondMain = { L"\\\\.\\DISPLAY2", { 0, 0, 1280, 1024 } };
static const MONITOR FirstLeft = { L"\\\\.\\DISPLAY1", { -1920, 0, 0, 1040 } };
static const MONITOR SecondLeft = { L"\\\\.\\DISPLAY2", { -1280, 0, 0, 1024 } };

static CDesktopBrowser *Browser;

static void Start(void)
{
    Browser = new CDesktopBrowser;
    Browser->_Resize();
}

/* Explorer stores the state of the desktop when it ends, the view puts the icons back to where they were */
static void Restart(void)
{
    BOOL Handled = TRUE;
    int Saves = ViewSaves;

    Browser->OnSaveState(0, 0, 0, Handled);
    HOST_CHECK(ViewSaves == Saves + 1);
    delete Browser;
    Start();
}

static void Displays(std::vector<MONITOR> New)
{
    Monitors = New;
    Browser->_Resize();
}

static void End(void)
{
    delete Browser;
    Stored.clear();
    HaveStored = FALSE;
}

static BOOL IsAt(int Icon, LONG x, LONG y)
{
    if (Icons[Icon].Place.x == x && Icons[Icon].Place.y == y)
        return TRUE;
    printf("  %d is at %d,%d and not at %d,%d\n", Icon, (int)Icons[Icon].Place.x, (int)Icons[Icon].Place.y, (int)x, (int)y);
    return FALSE;
}

static void Prepare(void)
{
    Monitors = { First, Second };
    Icons = { { L"one", { 388, 311 } }, { L"two", { 1920 + 238, 208 } } };
    Start();
}

/* "Second screen only" and "Extend", with and without a restart between them, as Windows 11 does it */
static void TestExternal(BOOL Restarts, int Rounds)
{
    Prepare();
    while (Rounds--)
    {
        Displays({ SecondAlone });
        HOST_CHECK(IsAt(0, 388, 311));
        HOST_CHECK(IsAt(1, 13, 2));
        if (Restarts)
            Restart();
        Displays({ First, Second });
        HOST_CHECK(IsAt(0, 388, 311));
        HOST_CHECK(IsAt(1, 1920 + 238, 208));
        if (Restarts)
            Restart();
    }
    End();
}

/* The monitors return in another arrangement: list view coordinates start at the left end of the desktop */
static void TestReturnLeft(void)
{
    Prepare();
    Displays({ SecondAlone });
    Restart();
    Displays({ First, SecondLeft });
    HOST_CHECK(IsAt(0, 1280 + 388, 311));
    HOST_CHECK(IsAt(1, 238, 208));
    Restart();
    Displays({ SecondAlone });
    HOST_CHECK(IsAt(0, 388, 311));
    HOST_CHECK(IsAt(1, 13, 2));
    End();
}

/* Nothing is remembered: the icons are still on the main display, whichever that is */
static void TestNothingStored(void)
{
    Monitors = { SecondAlone };
    Icons = { { L"one", { 388, 311 } }, { L"two", { 13, 2 } } };
    Start();
    Displays({ First, Second });
    HOST_CHECK(IsAt(0, 388, 311));
    HOST_CHECK(IsAt(1, 13, 2));
    Displays({ FirstLeft });
    HOST_CHECK(IsAt(0, 388, 311));
    HOST_CHECK(IsAt(1, 13, 2));
    End();

    Monitors = { SecondAlone };
    Start();
    Displays({ First, SecondLeft });
    HOST_CHECK(IsAt(0, 1280 + 388, 311));
    HOST_CHECK(IsAt(1, 1280 + 13, 2));
    End();
}

/* A third display changes the set while the second becomes main: the icons of the two change places */
static void TestSwap(void)
{
    static const MONITOR Third = { L"\\\\.\\DISPLAY3", { 1280, 0, 2304, 768 } };

    Prepare();
    Displays({ SecondMain, FirstLeft, Third });
    HOST_CHECK(IsAt(0, 1920 + 388, 311));
    HOST_CHECK(IsAt(1, 238, 208));
    End();
}

/* The main display leaves and two stay: an icon moves once, and one of the third display stays there */
static void TestThree(void)
{
    static const MONITOR Third = { L"\\\\.\\DISPLAY3", { 3200, 0, 4224, 768 } };
    static const MONITOR ThirdNext = { L"\\\\.\\DISPLAY3", { 1280, 0, 2304, 768 } };

    Monitors = { First, Second, Third };
    Icons = { { L"one", { 388, 311 } }, { L"two", { 1920 + 238, 208 } }, { L"three", { 3200 + 100, 105 } } };
    Start();
    Displays({ SecondMain, ThirdNext });
    HOST_CHECK(IsAt(0, 388, 311));
    HOST_CHECK(IsAt(1, 13, 2));
    HOST_CHECK(IsAt(2, 1280 + 100, 105));
    Restart();
    Displays({ First, Second, Third });
    HOST_CHECK(IsAt(0, 388, 311));
    HOST_CHECK(IsAt(1, 1920 + 238, 208));
    HOST_CHECK(IsAt(2, 3200 + 100, 105));
    End();
}

/* What the user moved while a monitor was away stays on the main display, before and after a restart */
static void TestMoved(BOOL Before)
{
    Prepare();
    Displays({ SecondAlone });
    if (!Before)
        Restart();
    Icons[1].Place = { 700, 500 };
    if (Before)
        Restart();
    Displays({ First, Second });
    HOST_CHECK(IsAt(0, 388, 311));
    HOST_CHECK(IsAt(1, 700, 500));
    End();
}

/* An icon that is new or renamed has no remembered place, and one that is gone is no trouble */
static void TestOtherIcons(void)
{
    Prepare();
    Displays({ SecondAlone });
    Restart();
    Icons = { { L"new", { 88, 105 } }, { L"two", { 13, 2 } } };
    Displays({ First, Second });
    HOST_CHECK(IsAt(0, 88, 105));
    HOST_CHECK(IsAt(1, 1920 + 238, 208));
    End();
}

/* The work area changes while the view has not placed its icons yet */
static void TestStartingView(void)
{
    MONITOR Smaller = SecondAlone;

    Prepare();
    Displays({ SecondAlone });
    Restart();
    Icons[0].Place = Icons[1].Place = { 0, 0 };
    Smaller.Area.bottom -= 48;
    Displays({ Smaller });
    Icons[0].Place = { 388, 311 };
    Icons[1].Place = { 13, 2 };
    Displays({ First, Second });
    HOST_CHECK(IsAt(0, 388, 311));
    HOST_CHECK(IsAt(1, 1920 + 238, 208));
    End();
}

/* A restart without a change of the monitors keeps what an earlier one stored */
static void TestTwoRestarts(void)
{
    Prepare();
    Displays({ SecondAlone });
    Restart();
    Restart();
    Displays({ First, Second });
    HOST_CHECK(IsAt(0, 388, 311));
    HOST_CHECK(IsAt(1, 1920 + 238, 208));
    End();
}

/* Without its end the store counts for nothing, and one with a changed byte does no harm */
static void TestDamaged(void)
{
    std::vector<BYTE> Good;
    BOOL Handled = TRUE;

    Prepare();
    Displays({ SecondAlone });
    Browser->OnSaveState(0, 0, 0, Handled);
    delete Browser;
    Good = Stored;
    HOST_CHECK(!Good.empty());
    for (size_t i = 0; i < Good.size() * 2; i++)
    {
        const std::vector<ICON> Placed = { { L"one", { 388, 311 } }, { L"two", { 13, 2 } } };

        Stored = Good;
        if (i < Good.size())
            Stored.resize(i);
        else
            Stored[i - Good.size()] ^= 0xFF;
        Icons = Placed;
        Monitors = { SecondAlone };
        HaveStored = TRUE;
        Start();
        Displays({ First, Second });
        if (i < Good.size())
        {
            HOST_CHECK(IsAt(0, 388, 311));
            HOST_CHECK(IsAt(1, 13, 2));
        }
        delete Browser;
    }
    Monitors = { SecondAlone };
    Start();
    End();
}

/* A store that fails halfway leaves less to remember, and no harm */
static void TestFailedWrite(void)
{
    for (ULONG Writes = 0; Writes < 14; Writes++)
    {
        Prepare();
        Displays({ SecondAlone });
        WritesLeft = Writes;
        Restart();
        WritesLeft = ~0u;
        Displays({ First, Second });
        HOST_CHECK(IsAt(0, 388, 311));
        HOST_CHECK(Icons[1].Place.x == 13 || Icons[1].Place.x == 1920 + 238);
        End();
    }
}

int main(void)
{
    TestExternal(FALSE, 3);
    TestExternal(TRUE, 3);
    TestReturnLeft();
    TestNothingStored();
    TestSwap();
    TestThree();
    TestMoved(TRUE);
    TestMoved(FALSE);
    TestOtherIcons();
    TestStartingView();
    TestTwoRestarts();
    TestDamaged();
    TestFailedWrite();
    return HOST_CHECK_DONE();
}
