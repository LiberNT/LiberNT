/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Where desktop icons go when displays leave and return, also over a restart of Explorer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdlib.h>
#include <string.h>
#include <vector>
#ifdef __linux__
#include <malloc.h>
#endif
#include <hostatl.h>
extern "C" void *TestRealloc(void *Data, size_t Size);
#define realloc TestRealloc
#include "dll/win32/shell32/shelldesktop/CDesktopBrowser.cpp"
#include <hostcheck.h>

#define VIEW ((HWND)2)
#define LIST ((HWND)3)
#define MAX_ICONS 16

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
static BOOL HaveStored, OtherType, NoMonitor, AutoArrange;
static SIZE View;
static std::vector<RECT> ListAreas;
static int ViewSaves;
static ULONG Operations, FailFirst, FailLast;
static ULONG Moves[MAX_ICONS];

/* Each allocation and each access to the registry of the tested code is one operation */
static BOOL Fails(void)
{
    Operations++;
    return Operations >= FailFirst && Operations <= FailLast;
}

#undef realloc
extern "C" void *TestRealloc(void *Data, size_t Size)
{
    return Fails() ? NULL : realloc(Data, Size);
}
#define realloc TestRealloc

struct CView : IShellView
{
    STDMETHOD(QueryInterface)(REFIID, void **) override { return E_NOINTERFACE; }
    STDMETHOD_(ULONG, AddRef)() override { return 1; }
    STDMETHOD_(ULONG, Release)() override { return 1; }
    STDMETHOD(GetWindow)(HWND *) override { return E_NOTIMPL; }
    STDMETHOD(ContextSensitiveHelp)(BOOL) override { return E_NOTIMPL; }
    STDMETHOD(TranslateAccelerator)(MSG *) override { return E_NOTIMPL; }
    STDMETHOD(EnableModeless)(BOOL) override { return E_NOTIMPL; }
    STDMETHOD(UIActivate)(UINT) override { return E_NOTIMPL; }
    STDMETHOD(Refresh)() override { return E_NOTIMPL; }
    STDMETHOD(CreateViewWindow)(IShellView *, LPCFOLDERSETTINGS, IShellBrowser *, RECT *, HWND *) override { return E_NOTIMPL; }
    STDMETHOD(DestroyViewWindow)() override { return S_OK; }
    STDMETHOD(GetCurrentInfo)(LPFOLDERSETTINGS) override { return E_NOTIMPL; }
    STDMETHOD(AddPropertySheetPages)(DWORD, LPFNSVADDPROPSHEETPAGE, LPARAM) override { return E_NOTIMPL; }
    STDMETHOD(SaveViewState)() override { ViewSaves++; return S_OK; }
    STDMETHOD(SelectItem)(PCUITEMID_CHILD, SVSIF) override { return E_NOTIMPL; }
    STDMETHOD(GetItemObject)(UINT, REFIID, void **) override { return E_NOTIMPL; }
};

static CView DesktopView;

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

static BOOL Cover(const ICON &One, const ICON &Other)
{
    return abs(One.Place.x - Other.Place.x) < 75 && abs(One.Place.y - Other.Place.y) < 103;
}

static BOOL IsOn(const std::vector<RECT> &Areas, POINT Place)
{
    for (const RECT &Area : Areas)
    {
        if (Place.x >= Area.left && Place.x < Area.right && Place.y >= Area.top && Place.y < Area.bottom)
            return TRUE;
    }
    return FALSE;
}

/* CDefView gives each icon outside the work areas the first free place of the main display when its size changes */
static void SizeView(void)
{
    std::vector<RECT> Areas = ListAreas;

    if (Areas.empty())
        Areas.push_back({ 0, 0, View.cx, View.cy });
    for (ICON &Icon : Icons)
    {
        if (IsOn(Areas, Icon.Place))
            continue;
        POINT Place = { Areas[0].left + 13, Areas[0].top + 2 };
        for (size_t i = 0; i < Icons.size(); i++)
        {
            if (&Icons[i] != &Icon && Cover(Icons[i], { {}, Place }))
            {
                Place.y += 103;
                i = (size_t)-1;
            }
        }
        Icon.Place = Place;
    }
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
    for (size_t i = NoMonitor ? 0 : Monitors.size(); i-- > 0;)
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
WINUSERAPI LONG_PTR WINAPI GetWindowLongPtrW(HWND, int) { return AutoArrange ? LVS_AUTOARRANGE : 0; }
WINUSERAPI BOOL WINAPI GetWindowRect(HWND Window, LPRECT Rect)
{
    HOST_CHECK(Window == VIEW);
    *Rect = { 0, 0, View.cx, View.cy };
    return TRUE;
}
WINUSERAPI BOOL WINAPI MoveWindow(HWND Window, int, int, int Width, int Height, BOOL)
{
    if (Window == VIEW && (View.cx != Width || View.cy != Height))
    {
        View = { Width, Height };
        SizeView();
    }
    return TRUE;
}
WINUSERAPI HWND WINAPI FindWindowExW(HWND Parent, HWND, LPCWSTR, LPCWSTR)
{
    HOST_CHECK(Parent == VIEW);
    return LIST;
}
WINUSERAPI LRESULT WINAPI SendMessageW(HWND List, UINT Message, WPARAM First, LPARAM Last)
{
    if (List == VIEW)
    {
        HOST_CHECK(Message == WM_DISPLAYCHANGE || (Message == WM_SIZE && LOWORD(Last) == View.cx && HIWORD(Last) == View.cy));
        SizeView();
        return 0;
    }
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
            Moves[First]++;
            return TRUE;
        case LVM_ARRANGE:
            for (size_t i = 0; i < Icons.size(); i++)
                Icons[i].Place = { 13, 2 + 103 * (LONG)i };
            return TRUE;
        case LVM_GETITEMSPACING:
            return MAKELONG(75, 103);
        case LVM_SETWORKAREAS:
            ListAreas.assign((const RECT *)Last, (const RECT *)Last + First);
            return TRUE;
    }
    HOST_CHECK(FALSE);
    return 0;
}
LSTATUS WINAPI RegGetValueW(HKEY Key, LPCWSTR, LPCWSTR, DWORD Flags, LPDWORD, PVOID Data, LPDWORD Size)
{
    HOST_CHECK(Key == HKEY_CURRENT_USER && Flags == RRF_RT_REG_BINARY);
    if (Fails())
        return ERROR_NOT_ENOUGH_MEMORY;
    if (!HaveStored)
        return ERROR_FILE_NOT_FOUND;
    if (OtherType)
        return ERROR_UNSUPPORTED_TYPE;
    if (Data)
    {
        HOST_CHECK(*Size >= Stored.size());
        memcpy(Data, Stored.data(), Stored.size());
    }
    *Size = Stored.size();
    return ERROR_SUCCESS;
}
DWORD WINAPI SHSetValueW(HKEY Key, LPCWSTR, LPCWSTR, DWORD Type, LPCVOID Data, DWORD Size)
{
    HOST_CHECK(Key == HKEY_CURRENT_USER && Type == REG_BINARY);
    if (Fails())
        return ERROR_NOT_ENOUGH_MEMORY;
    Stored.assign((const BYTE *)Data, (const BYTE *)Data + Size);
    HaveStored = TRUE;
    OtherType = FALSE;
    return ERROR_SUCCESS;
}
WINBASEAPI LPVOID WINAPI VirtualAlloc(LPVOID, SIZE_T Size, DWORD, DWORD) { return calloc(1, Size); }
WINBASEAPI BOOL WINAPI VirtualFree(LPVOID Data, SIZE_T, DWORD) { free(Data); return TRUE; }
WINBASEAPI DWORD WINAPI GetLogicalDrives(void) { return 0; }
WINUSERAPI BOOL WINAPI RedrawWindow(HWND, const RECT *, HRGN, UINT) { return TRUE; }
WINUSERAPI BOOL WINAPI DestroyWindow(HWND) { return TRUE; }
DWORD WINAPI SHRestricted(RESTRICTIONS) { return 0; }
LPVOID WINAPI CoTaskMemAlloc(SIZE_T Size) { return Fails() ? NULL : malloc(Size); }
void WINAPI CoTaskMemFree(LPVOID Data) { free(Data); }
}

struct CTestBrowser : CDesktopBrowser
{
    CTestBrowser() { m_hWnd = (HWND)1; m_hWndShellView = VIEW; m_ShellView = &DesktopView; }
    STDMETHOD(QueryInterface)(REFIID, void **) override { return E_NOINTERFACE; }
    STDMETHOD_(ULONG, AddRef)() override { return 1; }
    STDMETHOD_(ULONG, Release)() override { return 1; }
};

static const MONITOR First = { L"\\\\.\\DISPLAY1", { 0, 0, 1920, 1040 } };
static const MONITOR Second = { L"\\\\.\\DISPLAY2", { 1920, 0, 3200, 1024 } };
static const MONITOR SecondAlone = { L"\\\\.\\DISPLAY2", { 0, 0, 1280, 1024 } };
static const MONITOR SecondMain = { L"\\\\.\\DISPLAY2", { 0, 0, 1280, 1024 } };
static const MONITOR FirstLeft = { L"\\\\.\\DISPLAY1", { -1920, 0, 0, 1040 } };
static const MONITOR SecondLeft = { L"\\\\.\\DISPLAY2", { -1280, 0, 0, 1024 } };

static CTestBrowser *Browser;

static void Start(void)
{
    const RECT Whole = Desktop();

    View = { Whole.right - Whole.left, Whole.bottom - Whole.top };
    Browser = new CTestBrowser;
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

/* Without the stored places and without a record of where the icons were, this session goes on without them */
static BOOL GaveUp(void)
{
    return Browser->m_bIconLayoutsLate && !Browser->m_bIconLayoutsLoaded && !Browser->m_pUnmoved;
}

static void ReportChange(void)
{
    BOOL Handled = TRUE;

    Browser->OnDisplayChange(WM_DISPLAYCHANGE, 0, 0, Handled);
}

static void Displays(std::vector<MONITOR> New)
{
    const RECT Whole = (Monitors = New, Desktop());
    const std::vector<ICON> Before = Icons;
    std::vector<RECT> Areas;

    memset(Moves, 0, sizeof(Moves));
    ReportChange();
    for (const MONITOR &Monitor : Monitors)
        Areas.push_back({ Monitor.Area.left - Whole.left, Monitor.Area.top - Whole.top,
                          Monitor.Area.right - Whole.left, Monitor.Area.bottom - Whole.top });
    HOST_CHECK(Browser->m_WorkAreas.Count == Areas.size() && !memcmp(Browser->m_WorkAreas.Areas, Areas.data(), sizeof(RECT)));
    for (size_t i = 0; i < Icons.size(); i++)
    {
        HOST_CHECK(Moves[i] <= 1);
        HOST_CHECK(IsOn(Areas, Icons[i].Place));
        for (size_t j = 0; j < i; j++)
            HOST_CHECK(Cover(Before[i], Before[j]) || !Cover(Icons[i], Icons[j]));
    }
    for (INT i = 0; i < Browser->m_IconLayouts.GetSize(); i++)
        HOST_CHECK(Browser->_FindIconLayout(&Browser->m_IconLayouts[i]->Monitors) == Browser->m_IconLayouts[i]);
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

/* The snapshot of the places is refused, then the same displays are reported once more */
static void TestRefusedSnapshot(void)
{
    ULONG All;

    Prepare();
    Operations = 0;
    Displays({ First });
    All = Operations;
    HOST_CHECK(IsAt(0, 388, 311));
    HOST_CHECK(IsAt(1, 238, 208));
    End();
    for (ULONG i = 1; i <= All; i++)
    {
        Prepare();
        Operations = 0;
        FailFirst = FailLast = i;
        Displays({ First });
        FailFirst = FailLast = 0;
        HOST_CHECK(IsAt(0, 388, 311));
        Displays({ First });
        HOST_CHECK(IsAt(0, 388, 311));
        End();
    }
}

/* The layouts cannot be read when the displays return, and can be when they leave again or when Explorer ends */
static void TestLateLayouts(BOOL Ends)
{
    BOOL Handled = TRUE;

    Prepare();
    Displays({ SecondAlone });
    Restart();
    Operations = 0;
    FailFirst = FailLast = 1;
    Displays({ First, Second });
    FailFirst = FailLast = 0;
    HOST_CHECK(IsAt(0, 388, 311));
    HOST_CHECK(IsAt(1, 13, 2));
    if (Ends)
    {
        Browser->OnSaveState(0, 0, 0, Handled);
        HOST_CHECK(Stored.size() > 2 * sizeof(DWORD) && ((const DWORD *)Stored.data())[1] == 2);
    }
    else
    {
        Displays({ SecondAlone });
        Displays({ First, Second });
        HOST_CHECK(IsAt(0, 388, 311));
        HOST_CHECK(IsAt(1, 1920 + 238, 208));
    }
    End();
}

/* Reading stops after the first of two layouts and starts again at the next change */
static void TestPartOfLayouts(void)
{
    std::vector<ICON> Placed;
    std::vector<BYTE> Kept;

    Prepare();
    Displays({ SecondAlone });
    Displays({ First });
    Restart();
    Placed = Icons;
    Kept = Stored;
    End();
    for (ULONG i = 1, Used = i; Used >= i; i++)
    {
        Icons = Placed;
        Monitors = { First };
        Stored = Kept;
        HaveStored = TRUE;
        Start();
        Operations = 0;
        FailFirst = FailLast = i;
        Displays({ First, Second });
        Used = Operations;
        FailFirst = FailLast = 0;
        Displays({ First, Second });
        HOST_CHECK(IsAt(0, 388, 311));
        HOST_CHECK(IsAt(1, 1920 + 238, 208));
        End();
    }
}

/* Two changes in a row cannot read or save the layouts, with each operation refused in each of them. Then it ends or not */
static void TestTwoFailures(BOOL Ends, BOOL AllFirst, BOOL AllSecond)
{
    std::vector<ICON> Placed;
    std::vector<BYTE> Kept;

    Prepare();
    Displays({ SecondAlone });
    Restart();
    Placed = Icons;
    Kept = Stored;
    End();
    for (ULONG i = 1, FirstUsed = i; FirstUsed >= i; i++)
    {
        for (ULONG j = 1, Used = j; Used >= j; j++)
        {
            Icons = Placed;
            Monitors = { SecondAlone };
            Stored = Kept;
            HaveStored = TRUE;
            Start();
            Operations = 0;
            FailFirst = i;
            FailLast = AllFirst ? ~0u : i;
            Displays({ First, Second });
            FirstUsed = Operations;
            Operations = 0;
            FailFirst = j;
            FailLast = AllSecond ? ~0u : j;
            Displays({ SecondAlone });
            Used = Operations;
            FailFirst = FailLast = 0;
            if (GaveUp())
            {
                Displays({ First, Second });
                Restart();
                Displays({ SecondAlone });
            }
            else if (Ends)
            {
                Restart();
            }
            Displays({ First, Second });
            HOST_CHECK(IsAt(0, 388, 311));
            HOST_CHECK(IsAt(1, 1920 + 238, 208));
            End();
        }
    }
}

/* The layouts are read when Explorer ends, too late for this session. The next one starts with both displays */
static void TestLateForNextSession(BOOL GoesOn)
{
    BOOL Handled = TRUE;

    Prepare();
    Displays({ SecondAlone });
    Restart();
    Operations = 0;
    FailFirst = FailLast = 1;
    Displays({ First, Second });
    FailFirst = FailLast = 0;
    if (GoesOn)
        Browser->OnSaveState(0, 0, 0, Handled);
    else
        Restart();
    Displays({ SecondAlone });
    Displays({ First, Second });
    HOST_CHECK(IsAt(0, 388, 311));
    HOST_CHECK(IsAt(1, 1920 + 238, 208));
    End();
}

/* The places of this session are newer than the stored ones, also when those can only be read later */
static void TestNewerThanStored(int Failures, LONG x)
{
    static const std::vector<MONITOR> Both = { First, Second }, Alone = { SecondAlone };

    Prepare();
    Displays(Alone);
    Displays(Both);
    Restart();
    if (x != 238)
        Icons[1].Place = { 1920 + x, 208 };
    for (int i = 0; i < Failures; i++)
    {
        Operations = 0;
        FailFirst = FailLast = 1;
        Displays(i & 1 ? Both : Alone);
    }
    FailFirst = FailLast = 0;
    Displays(Failures & 1 ? Both : Alone);
    Displays(Failures & 1 ? Alone : Both);
    Displays(Both);
    HOST_CHECK(IsAt(0, 388, 311));
    HOST_CHECK(IsAt(1, 1920 + x, 208));
    End();
}

/* The user moves an icon between a change that could not read the layouts and one that can */
static void TestMovedBeforeRead(void)
{
    Prepare();
    Operations = 0;
    FailFirst = FailLast = 1;
    Displays({ SecondAlone });
    FailFirst = FailLast = 0;
    HOST_CHECK(!Browser->m_bIconLayoutsLoaded && Browser->m_IconLayouts.GetSize() == 1);
    Icons[1].Place = { 700, 500 };
    Displays({ First, Second });
    HOST_CHECK(IsAt(0, 388, 311));
    HOST_CHECK(IsAt(1, 700, 500));
    End();
}

/* The layouts could not be read when the display returned. What the user moves before or after that stays, at the change
 * that reads them and after it. 'w': the work area changes, 'e': Explorer ends, 'a': the view arranged the icons, 'n': an
 * icon is new and a second change cannot read them either */
static void TestMovedWhileLate(char Step, BOOL Before, BOOL All)
{
    static const std::vector<MONITOR> Both = { First, Second }, Alone = { SecondAlone };
    MONITOR Smaller = First;
    const POINT To = !Before ? POINT{ 1920 + 700, 500 } : Step == 'a' ? POINT{ 13, 105 } : POINT{ 700, 500 };

    Prepare();
    Displays(Alone);
    Restart();
    if (Before)
        Icons[1].Place = { 700, 500 };
    AutoArrange = Step == 'a';
    FailFirst = 1;
    FailLast = All ? ~0u : 1;
    Operations = 0;
    if (AutoArrange)
        Monitors = Both, Browser->_Resize();
    else
        Displays(Both);
    AutoArrange = FALSE;
    if (!Before)
        Icons[1].Place = To;
    if (Step == 'n')
    {
        FailLast = 1;
        Icons.push_back({ L"new", { 1920 + 300, 700 } });
        Operations = 0;
        Displays(Alone);
    }
    FailFirst = FailLast = 0;
    if (Step == 'w')
    {
        Smaller.Area.bottom -= 48;
        Displays({ Smaller, Second });
        HOST_CHECK(IsAt(1, To.x, To.y));
    }
    if (Step == 'e')
        Restart();
    if (Step != 'n')
        Displays(Alone);
    Displays(Both);
    HOST_CHECK(IsAt(1, To.x, To.y));
    if (Step == 'n')
        HOST_CHECK(IsAt(2, 1920 + 300, 700));
    if (Step != 'a')
        HOST_CHECK(IsAt(0, 388, 311));
    End();
}

/* Reading them fails once more, at each operation, after a layout was saved without them */
static void TestThirdFailure(void)
{
    static const std::vector<MONITOR> Both = { First, Second }, Alone = { SecondAlone };

    for (ULONG i = 1, Used = i; Used >= i; i++)
    {
        Prepare();
        Displays(Alone);
        Restart();
        FailFirst = FailLast = 1;
        Operations = 0;
        Displays(Both);
        for (int k = 0; k < 8; k++)
        {
            const WCHAR Name[] = { (WCHAR)(L'a' + k), 0 };

            Icons.push_back({ {}, { 1920 + 300 + 80 * k, 700 } });
            lstrcpynW(Icons.back().Name, Name, 2);
        }
        Operations = 0;
        Displays(Alone);
        FailFirst = FailLast = i;
        Operations = 0;
        Displays(Both);
        Used = Operations;
        FailFirst = FailLast = 0;
        Displays(Alone);
        Displays(Both);
        HOST_CHECK(IsAt(0, 388, 311));
        HOST_CHECK(IsAt(1, 1920 + 238, 208));
        for (int k = 0; k < 8; k++)
            HOST_CHECK(IsAt(2 + k, 1920 + 300 + 80 * k, 700));
        End();
    }
}

/* More sets of displays than are stored: the oldest ones are left out */
static void TestManySets(void)
{
    const auto Set = [](int i)
    {
        MONITOR Monitor = Second;

        Monitor.Name[11] = L'0' + i / 10;
        Monitor.Name[12] = L'0' + i % 10;
        return Monitor;
    };

    Prepare();
    for (int i = 10; i < 80; i++)
    {
        Displays({ First, Set(i) });
        Icons[1].Place = { 1920 + 238, 208 };
    }
    Displays({ First });
    Restart();
    HOST_CHECK(Stored.size() > 2 * sizeof(DWORD) && ((const DWORD *)Stored.data())[1] == 64);
    Displays({ First, Set(79) });
    HOST_CHECK(IsAt(1, 1920 + 238, 208));
    End();
}

/* Between two layouts there can be no monitor at all */
static void TestNoMonitor(void)
{
    Prepare();
    NoMonitor = TRUE;
    ReportChange();
    NoMonitor = FALSE;
    HOST_CHECK(View.cx == 3200 && ListAreas.size() == 2);
    HOST_CHECK(IsAt(0, 388, 311));
    HOST_CHECK(IsAt(1, 1920 + 238, 208));
    Displays({ First, Second });
    HOST_CHECK(IsAt(1, 1920 + 238, 208));
    Displays({ SecondAlone });
    Displays({ First, Second });
    HOST_CHECK(IsAt(1, 1920 + 238, 208));
    End();
}

/* The layout of a session that could not read the stored one at first does not replace a place that is still right */
static void TestStoredIsBetter(void)
{
    BOOL Handled = TRUE;

    Prepare();
    Displays({ SecondAlone });
    Restart();
    FailFirst = FailLast = 1;
    Operations = 0;
    Displays({ First, Second });
    FailFirst = FailLast = 0;
    Restart();
    FailFirst = FailLast = 1;
    Operations = 0;
    Displays({ SecondAlone });
    FailFirst = FailLast = 0;
    Browser->OnSaveState(0, 0, 0, Handled);
    Displays({ First, Second });
    HOST_CHECK(IsAt(0, 388, 311));
    HOST_CHECK(IsAt(1, 1920 + 238, 208));
    End();
}

/* A late read finds an icon in the same column but not at its place, one that the view put at its place, and a layout
 * saved in the meantime for another arrangement of the same displays */
static void TestLateDetails(void)
{
    Prepare();
    Displays({ SecondAlone });
    Restart();
    Icons[1].Place = { 13, 105 };
    FailFirst = FailLast = 1;
    Operations = 0;
    Displays({ First, Second });
    FailFirst = FailLast = 0;
    Displays({ SecondAlone });
    Displays({ First, Second });
    HOST_CHECK(IsAt(1, 13, 105));
    End();

    Monitors = { First, Second };
    Icons = { { L"two", { 1920 + 238, 208 } }, { L"one", { 388, 311 } } };
    Start();
    Displays({ SecondAlone });
    Restart();
    AutoArrange = TRUE;
    FailFirst = FailLast = 1;
    Operations = 0;
    Monitors = { First, Second };
    ReportChange();
    FailFirst = FailLast = 0;
    AutoArrange = FALSE;
    Displays({ SecondAlone });
    Displays({ First, Second });
    HOST_CHECK(IsAt(0, 13, 2));
    End();

    Prepare();
    Displays({ SecondAlone });
    Restart();
    FailFirst = FailLast = 1;
    Operations = 0;
    Displays({ First, SecondLeft });
    Icons.push_back({ L"new", { 100, 700 } });
    Operations = 0;
    Displays({ SecondAlone });
    FailFirst = FailLast = 0;
    Displays({ First, Second });
    HOST_CHECK(IsAt(1, 1920 + 238, 208));
    HOST_CHECK(IsAt(2, 1920 + 100, 700));
    End();
}

/* A display on the left was narrower when its layout was stored. An icon that is new since then is on the wider part */
static void TestLateAndWider(void)
{
    static const MONITOR Wider = { L"\\\\.\\DISPLAY2", { -1920, 0, 0, 1024 } };

    Monitors = { First, SecondLeft };
    Icons = { { L"one", { 1280 + 388, 311 } }, { L"two", { 238, 208 } } };
    Start();
    Displays({ First });
    Displays({ First, SecondLeft });
    Displays({ First, Wider });
    HOST_CHECK(IsAt(0, 1920 + 388, 311));
    Icons.push_back({ L"new", { 1700, 500 } });
    Restart();
    FailFirst = FailLast = 1;
    Operations = 0;
    Displays({ First });
    FailFirst = FailLast = 0;
    Displays({ First, Wider });
    HOST_CHECK(IsAt(0, 1920 + 388, 311));
    HOST_CHECK(IsAt(2, 1700, 500));
    End();
}

/* A damaged value has a layout with one display twice, which is no layout for two displays */
static void TestRepeatedDisplay(void)
{
    Prepare();
    Displays({ SecondAlone });
    Restart();
    HOST_CHECK(Stored.size() > 2 * sizeof(DWORD) + sizeof(DESKTOP_WORK_AREAS));
    if (Stored.size() > 2 * sizeof(DWORD) + sizeof(DESKTOP_WORK_AREAS))
    {
        DESKTOP_WORK_AREAS *Areas = (DESKTOP_WORK_AREAS *)(Stored.data() + 2 * sizeof(DWORD));

        memcpy(Areas->Devices[1], Areas->Devices[0], sizeof(Areas->Devices[0]));
    }
    Icons.push_back({ L"new", { 700, 500 } });
    Monitors = { First, Second };
    delete Browser;
    Start();
    Icons[1].Place = { 1920 + 238, 208 };
    FailFirst = FailLast = 1;
    Operations = 0;
    Displays({ SecondAlone });
    FailFirst = FailLast = 0;
    Displays({ First, Second });
    HOST_CHECK(IsAt(1, 1920 + 238, 208));
    End();
}

/* The same layout is twice in a damaged value */
static void TestStoredTwice(void)
{
    std::vector<BYTE> Layout;

    Prepare();
    Displays({ SecondAlone });
    Restart();
    HOST_CHECK(Stored.size() > 2 * sizeof(DWORD));
    if (Stored.size() > 2 * sizeof(DWORD))
    {
        Layout.assign(Stored.begin() + 2 * sizeof(DWORD), Stored.end());
        Stored.insert(Stored.end(), Layout.begin(), Layout.end());
        ((DWORD *)Stored.data())[1] = 2;
    }
    Displays({ First, Second });
    HOST_CHECK(IsAt(1, 1920 + 238, 208));
    End();
}

/* A late read finds the most layouts that are stored, and the one of this session is the newest of them */
static void TestLateAndFull(void)
{
    MONITOR Monitor = Second;

    Prepare();
    for (int i = 10; i < 74; i++)
    {
        Monitor.Name[11] = L'0' + i / 10;
        Monitor.Name[12] = L'0' + i % 10;
        Displays({ First, Monitor });
        Icons[1].Place = { 1920 + 238, 208 };
    }
    Displays({ First, Second });
    Restart();
    Monitor.Name[11] = L'9';
    Displays({ First, Monitor });
    delete Browser;
    Start();
    Icons[1].Place = { 1920 + 700, 500 };
    FailFirst = FailLast = 1;
    Operations = 0;
    Displays({ First });
    FailFirst = FailLast = 0;
    Restart();
    HOST_CHECK(Stored.size() > 2 * sizeof(DWORD) && ((const DWORD *)Stored.data())[1] == 64);
    Displays({ First, Monitor });
    HOST_CHECK(IsAt(1, 1920 + 700, 500));
    End();
}

/* Every order of seven steps: the display leaves or returns, with nothing, the first operation or all of them refused,
 * Explorer ends and starts, also without being able to store, the user moves an icon, and no display is there. The
 * icon never goes to a place that it had before the user moved it last */
static void TestEveryOrder(BOOL Begun)
{
    static const std::vector<MONITOR> Both = { First, Second }, Alone = { SecondAlone };
    enum { CHANGE, CHANGE_ONE, CHANGE_ALL, RESTART, RESTART_ALL, MOVE, NONE, STEPS };
    ULONG Orders = 1;

    for (int i = 0; i < 6; i++)
        Orders *= STEPS;
    for (ULONG Order = 0; Order < Orders; Order++)
    {
        std::vector<LONG> Older;
        LONG Now = 1920 + 238;
        BOOL IsAlone = Begun, NowAlone = FALSE, Refused = FALSE;
        ULONG Rest = Order;

        Prepare();
        if (Begun)
        {
            Displays(Alone);
            Restart();
        }
        for (int i = 0; i < 6; i++, Rest /= STEPS)
        {
            const int Step = Rest % STEPS;

            Operations = 0;
            FailFirst = Step == CHANGE_ONE || Step == CHANGE_ALL || Step == RESTART_ALL;
            FailLast = Step == CHANGE_ONE ? 1 : FailFirst ? ~0u : 0;
            Refused |= FailFirst != 0;
            switch (Step)
            {
                case RESTART:
                case RESTART_ALL:
                    /* What this session knows is not stored: the next one has the places from before it */
                    if (Step == RESTART_ALL || GaveUp())
                        Older.clear();
                    Restart();
                    break;
                case MOVE:
                    Older.push_back(Now);
                    NowAlone = IsAlone;
                    Now = (IsAlone ? 0 : 1920) + 100 + 80 * (i + 1);
                    Icons[1].Place = { Now, 500 };
                    break;
                case NONE:
                    NoMonitor = TRUE;
                    ReportChange();
                    NoMonitor = FALSE;
                    break;
                default:
                    IsAlone = !IsAlone;
                    Displays(IsAlone ? Alone : Both);
            }
            FailFirst = FailLast = 0;
            HOST_CHECK(IsAt(0, 388, 311));
            if (NowAlone || (!IsAlone && !Refused))
                HOST_CHECK(Icons[1].Place.x == Now);
            for (LONG Place : Older)
                HOST_CHECK(Icons[1].Place.x != Place);
        }
        End();
    }
}

/* What the view arranged itself has no place to go back to */
static void TestAutoArrange(void)
{
    Prepare();
    Displays({ SecondAlone });
    Displays({ First, Second });
    AutoArrange = TRUE;
    Monitors = { SecondAlone };
    Browser->_Resize();
    Monitors = { First, Second };
    Browser->_Resize();
    AutoArrange = FALSE;
    Displays({ SecondAlone });
    Displays({ First, Second });
    HOST_CHECK(IsAt(0, 13, 2));
    HOST_CHECK(IsAt(1, 13, 105));
    End();
}

/* A layout that is there is replaced by the places of today, and stays when there is no memory for new ones */
static void TestSavedAgain(BOOL Fails)
{
    Prepare();
    Displays({ SecondAlone });
    Displays({ First, Second });
    Icons[1].Place = { 1920 + 700, 500 };
    Operations = 0;
    FailFirst = FailLast = Fails;
    Displays({ SecondAlone });
    FailFirst = FailLast = 0;
    Displays({ First, Second });
    HOST_CHECK(IsAt(0, 388, 311));
    if (!Fails)
        HOST_CHECK(IsAt(1, 1920 + 700, 500));
    End();
}

/* A value of another type counts as nothing stored, and is replaced */
static void TestOtherType(void)
{
    BOOL Handled = TRUE;

    Prepare();
    HaveStored = OtherType = TRUE;
    Displays({ SecondAlone });
    Browser->OnSaveState(0, 0, 0, Handled);
    HOST_CHECK(!OtherType && !Stored.empty());
    End();
}

static BOOL SamePlaces(const std::vector<ICON> &Expected)
{
    for (size_t i = 0; i < Icons.size(); i++)
    {
        if (Icons[i].Place.x != Expected[i].Place.x || Icons[i].Place.y != Expected[i].Place.y)
            return FALSE;
    }
    return TRUE;
}

static BOOL Has(const std::vector<MONITOR> &Set, const std::vector<MONITOR> &Part)
{
    for (const MONITOR &Wanted : Part)
    {
        BOOL Found = FALSE;

        for (const MONITOR &Monitor : Set)
            Found |= !lstrcmpiW(Monitor.Name, Wanted.Name);
        if (!Found)
            return FALSE;
    }
    return TRUE;
}

/* Every operation is refused, once and with all that follow. Each change of the displays leaves every icon on one of
 * them, and what is remembered is not lost when it could not be read or written */
static void TestRefusals(const std::vector<MONITOR> &Home, const std::vector<MONITOR> &Away, const std::vector<MONITOR> &Next)
{
    static const char Steps[] = { 'a', 'h', 'r', 's' };
    std::vector<ICON> AtHome, AtAway, Back;
    std::vector<BYTE> Kept;

    const auto Begin = [&]()
    {
        const RECT Whole = (Monitors = Home, Desktop());

        Icons.clear();
        for (const MONITOR &Monitor : Home)
        {
            const POINT Place = { Monitor.Area.left - Whole.left + 100, Monitor.Area.top - Whole.top + 105 };

            Icons.push_back({ {}, Place });
            Icons.push_back({ {}, { Place.x + 300 + 80 * (LONG)Icons.size(), Place.y + 200 } });
        }
        for (size_t i = 0; i < Icons.size(); i++)
            Icons[i].Name[0] = L'a' + i;
        Start();
    };

    Begin();
    AtHome = Icons;
    Displays(Away);
    AtAway = Icons;
    Restart();
    Kept = Stored;
    Displays(Home);
    Back = Icons;
    HOST_CHECK(SamePlaces(AtHome));
    End();
    for (char Step : Steps)
    {
        for (int All = 0; All < 2; All++)
        {
            for (ULONG i = 1, Used = i; Used >= i; i++)
            {
                BOOL Saved = FALSE;

                /* 'a' and 's': the displays leave or the layouts are written; 'h' and 'r': they return after a restart */
                if (Step == 'a' || Step == 's')
                {
                    Begin();
                }
                else
                {
                    Icons = AtAway;
                    Monitors = Away;
                    Stored = Kept;
                    HaveStored = TRUE;
                    Start();
                }
                if (Step == 's')
                    Displays(Away);
                Operations = 0;
                FailFirst = i;
                FailLast = All ? ~0u : i;
                if (Step == 'a')
                {
                    Displays(Away);
                    Saved = Browser->m_IconLayouts.GetSize() != 0;
                }
                else if (Step == 's')
                {
                    BOOL Handled = TRUE;

                    Browser->OnSaveState(0, 0, 0, Handled);
                    Saved = HaveStored;
                }
                else
                {
                    Displays(Home);
                    if (Step == 'r')
                    {
                        BOOL Handled = TRUE;

                        Browser->OnSaveState(0, 0, 0, Handled);
                    }
                }
                Used = Operations;
                FailFirst = FailLast = 0;
                if (Step == 's')
                {
                    delete Browser;
                    Start();
                    Displays(Home);
                    if (Saved)
                        HOST_CHECK(SamePlaces(Back));
                }
                else if (Step == 'a')
                {
                    Displays(Next);
                    Displays(Home);
                    /* The same displays in another arrangement keep their icons with the main one */
                    if (Saved && Has(Next, Away) && !Has(Next, Home))
                        HOST_CHECK(SamePlaces(AtHome));
                }
                else if (Step == 'h')
                {
                    if (GaveUp())
                    {
                        Restart();
                        Displays(Away);
                    }
                    Displays(Home);
                    if (Has(Home, Away))
                        HOST_CHECK(SamePlaces(Back));
                }
                else
                {
                    /* The next session reads what is stored */
                    std::vector<BYTE> Now = Stored;

                    HOST_CHECK(HaveStored && Now.size() >= Kept.size());
                    delete Browser;
                    if (Now == Kept)
                    {
                        Icons = AtAway;
                        Monitors = Away;
                    }
                    Start();
                    if (Now != Kept)
                        Displays(Away);
                    Displays(Home);
                    if (Now == Kept)
                        HOST_CHECK(SamePlaces(Back));
                }
                End();
            }
        }
    }
}

static void TestAllRefusals(void)
{
    static const MONITOR Third = { L"\\\\.\\DISPLAY3", { 3200, 0, 4224, 768 } };
    static const MONITOR ThirdSecond = { L"\\\\.\\DISPLAY3", { 1920, 0, 3200, 1024 } };
    const std::vector<std::vector<MONITOR>> Sets =
    {
        { First }, { SecondAlone }, { First, Second }, { First, SecondLeft }, { SecondMain, FirstLeft },
        { First, ThirdSecond }, { First, Second, Third },
    };

    for (const auto &Home : Sets)
    {
        for (const auto &Away : Sets)
        {
            if (Has(Home, Away) && Has(Away, Home))
                continue;
            for (const auto &Next : Sets)
                TestRefusals(Home, Away, Next);
        }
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
    TestRefusedSnapshot();
    TestLateLayouts(FALSE);
    TestLateLayouts(TRUE);
    TestPartOfLayouts();
    for (int i = 0; i < 8; i++)
        TestTwoFailures(i & 1, i & 2, i & 4);
    TestLateForNextSession(FALSE);
    TestLateForNextSession(TRUE);
    for (int i = 0; i < 5; i++)
    {
        TestNewerThanStored(i, 700);
        TestNewerThanStored(i, 238);
    }
    TestMovedBeforeRead();
    for (char Step : { 'l', 'w', 'e', 'a', 'n' })
    {
        for (int i = 0; i < 4; i++)
        {
            if (Step != 'n' || i < 2)
                TestMovedWhileLate(Step, i & 1, i & 2);
        }
    }
    TestThirdFailure();
    TestManySets();
    TestNoMonitor();
    TestStoredIsBetter();
    TestLateDetails();
    TestLateAndWider();
    TestRepeatedDisplay();
    TestStoredTwice();
    TestLateAndFull();
    TestEveryOrder(FALSE);
    TestEveryOrder(TRUE);
    TestAutoArrange();
    TestSavedAgain(FALSE);
    TestSavedAgain(TRUE);
    TestOtherType();
    TestAllRefusals();
    return HOST_CHECK_DONE();
}
