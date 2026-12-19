/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Picking, dragging and moving displays in the arrangement picture of the Display page
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#define COBJMACROS
#include <windows.h>
#include <oleacc.h>
#include "systemsettings/arrangectl.h"

#define PICTURE_WIDTH 560
#define PICTURE_HEIGHT 200
#define SETTINGS_TIMER_SETTING 2

static HWND Parent, Picture;
static LONG Selects, Moves, DragsDone;

static LRESULT CALLBACK
ParentProc(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_COMMAND && (HWND)lParam == Picture)
    {
        if (HIWORD(wParam) == ACN_SELECT)
            Selects++;
        else if (HIWORD(wParam) == ACN_MOVED)
            Moves++;
        else if (HIWORD(wParam) == ACN_DRAGDONE)
            DragsDone++;
    }
    return DefWindowProcW(Window, Message, wParam, lParam);
}

static void
ShowLayout(const RECTL *Rects, ULONG Count, ULONG Main, LONG Selected)
{
    ARRANGE_LAYOUT Layout;
    ULONG Index;

    ZeroMemory(&Layout, sizeof(Layout));
    Layout.Count = Count;
    Layout.Main = Main;
    Layout.Selected = Selected;
    for (Index = 0; Index < Count; Index++)
    {
        Layout.Rects[Index] = Rects[Index];
        Layout.Numbers[Index] = Index + 1;
    }
    ok(SendMessageW(Picture, ACM_SETLAYOUT, 0, (LPARAM)&Layout), "the picture refused the layout\n");
    Selects = Moves = DragsDone = 0;
}

static void
TestLayout(PCSTR Name, const RECTL *Expected, ULONG Count)
{
    ARRANGE_LAYOUT Layout;
    ULONG Index;

    ZeroMemory(&Layout, sizeof(Layout));
    ok(SendMessageW(Picture, ACM_GETLAYOUT, 0, (LPARAM)&Layout), "%s: the picture gave no layout\n", Name);
    ok(Layout.Count == Count, "%s: %lu displays in the picture\n", Name, Layout.Count);
    for (Index = 0; Index < Count && Index < Layout.Count; Index++)
    {
        ok(MultiLayoutSame(&Layout.Rects[Index], &Expected[Index]),
           "%s: display %lu is at (%ld,%ld)-(%ld,%ld), expected (%ld,%ld)-(%ld,%ld)\n", Name, Index + 1,
           Layout.Rects[Index].left, Layout.Rects[Index].top, Layout.Rects[Index].right, Layout.Rects[Index].bottom,
           Expected[Index].left, Expected[Index].top, Expected[Index].right, Expected[Index].bottom);
    }
}

static POINT
TileCenter(ULONG Index)
{
    LRESULT Center = SendMessageW(Picture, ACM_GETTILECENTER, Index, 0);
    POINT Point;

    Point.x = (SHORT)LOWORD(Center);
    Point.y = (SHORT)HIWORD(Center);
    return Point;
}

static void
Mouse(UINT Message, LONG x, LONG y)
{
    SendMessageW(Picture, Message, Message == WM_LBUTTONUP ? 0 : MK_LBUTTON, MAKELPARAM(x, y));
}

static void
Key(WPARAM Key, BOOL Control)
{
    BYTE Keys[256];

    GetKeyboardState(Keys);
    Keys[VK_CONTROL] = Control ? 0x80 : 0;
    SetKeyboardState(Keys);
    SendMessageW(Picture, WM_KEYDOWN, Key, 1);
    Keys[VK_CONTROL] = 0;
    SetKeyboardState(Keys);
}

static void
PictureFit(const RECTL *Rects, ULONG Count, ARRANGE_FIT *Fit)
{
    ArrangeFit(Rects, Count, PICTURE_WIDTH, PICTURE_HEIGHT, ARRANGE_PICTURE_MARGIN, Fit);
}

static const RECTL Two[2] = { { 0, 0, 1920, 1080 }, { 1920, 0, 3200, 1024 } };

static void
TestTiles(void)
{
    POINT Main, Other;

    ShowLayout(Two, 2, 0, 0);
    ok(SendMessageW(Picture, ACM_GETCOUNT, 0, 0) == 2, "%ld displays in the picture\n",
       (long)SendMessageW(Picture, ACM_GETCOUNT, 0, 0));
    ok(SendMessageW(Picture, ACM_GETNUMBER, 0, 0) == 1 && SendMessageW(Picture, ACM_GETNUMBER, 1, 0) == 2,
       "the tiles are numbered %ld and %ld\n", (long)SendMessageW(Picture, ACM_GETNUMBER, 0, 0),
       (long)SendMessageW(Picture, ACM_GETNUMBER, 1, 0));
    ok(SendMessageW(Picture, ACM_GETNUMBER, 2, 0) == 0, "a third tile has a number\n");
    ok(SendMessageW(Picture, ACM_GETTILECENTER, 2, 0) == -1, "a third tile has a place\n");
    Main = TileCenter(0);
    Other = TileCenter(1);
    ok(Main.x < Other.x && Main.x > 0 && Other.x < PICTURE_WIDTH && Main.y > 0 && Main.y < PICTURE_HEIGHT,
       "the tiles are centred at (%ld,%ld) and (%ld,%ld)\n", Main.x, Main.y, Other.x, Other.y);
    ok(SendMessageW(Picture, ACM_GETSELECTED, 0, 0) == 0, "display %ld is selected\n",
       (long)SendMessageW(Picture, ACM_GETSELECTED, 0, 0) + 1);
    ok((SendMessageW(Picture, WM_GETDLGCODE, 0, 0) & (DLGC_WANTARROWS | DLGC_WANTALLKEYS)) == DLGC_WANTARROWS,
       "the picture asks for keys %#lx\n", (long)SendMessageW(Picture, WM_GETDLGCODE, 0, 0));
}

static void
TestClick(void)
{
    POINT Center;

    ShowLayout(Two, 2, 0, 0);
    Center = TileCenter(1);
    Mouse(WM_LBUTTONDOWN, Center.x, Center.y);
    ok(SendMessageW(Picture, ACM_ISDRAGGING, 0, 0), "pressing a tile did not start a drag\n");
    ok(GetCapture() == Picture, "the picture did not capture the pointer\n");
    ok(Selects == 0, "the selection was reported while the button was down\n");
    Mouse(WM_MOUSEMOVE, Center.x + GetSystemMetrics(SM_CXDRAG), Center.y);
    Mouse(WM_LBUTTONUP, Center.x + GetSystemMetrics(SM_CXDRAG), Center.y);
    ok(!SendMessageW(Picture, ACM_ISDRAGGING, 0, 0), "the drag did not end\n");
    ok(GetCapture() != Picture, "the picture kept the pointer\n");
    ok(SendMessageW(Picture, ACM_GETSELECTED, 0, 0) == 1, "clicking display 2 selected display %ld\n",
       (long)SendMessageW(Picture, ACM_GETSELECTED, 0, 0) + 1);
    ok(Selects == 1 && Moves == 0 && DragsDone == 1, "a click reported %ld selections, %ld moves, %ld drag ends\n",
       Selects, Moves, DragsDone);
    TestLayout("click", Two, 2);
}

static void
TestDrag(PCSTR Name, LONG ToLeft, LONG ToTop)
{
    RECTL Expected[2];
    RECTL Tile, Target;
    ARRANGE_FIT Fit;
    POINT Center;
    LONG dx, dy;

    ShowLayout(Two, 2, 0, 0);
    PictureFit(Two, 2, &Fit);
    ArrangeToPicture(&Fit, &Two[1], &Tile);
    Target.left = ToLeft;
    Target.top = ToTop;
    Target.right = ToLeft + (Two[1].right - Two[1].left);
    Target.bottom = ToTop + (Two[1].bottom - Two[1].top);
    ArrangeToPicture(&Fit, &Target, &Target);
    dx = Target.left - Tile.left;
    dy = Target.top - Tile.top;
    Expected[0] = Two[0];
    Expected[1] = Two[1];
    ok(ArrangePlace(Expected, 2, 1, 0, Fit.Origin.x + ArrangeScale(Tile.left + dx - Fit.Offset.x, Fit.Den, Fit.Num),
                    Fit.Origin.y + ArrangeScale(Tile.top + dy - Fit.Offset.y, Fit.Den, Fit.Num),
                    ArrangeToDesktop(&Fit, ARRANGE_SNAP)), "%s: the model has no place\n", Name);

    Center = TileCenter(1);
    Mouse(WM_LBUTTONDOWN, Center.x, Center.y);
    Mouse(WM_MOUSEMOVE, Center.x + dx / 2, Center.y + dy / 2);
    Mouse(WM_MOUSEMOVE, Center.x + dx, Center.y + dy);
    ok(SendMessageW(Picture, ACM_ISDRAGGING, 0, 0), "%s: the drag stopped while moving\n", Name);
    ok((SendMessageW(Picture, WM_GETDLGCODE, 0, 0) & DLGC_WANTALLKEYS) != 0, "%s: Escape does not reach the drag\n", Name);
    Mouse(WM_LBUTTONUP, Center.x + dx, Center.y + dy);
    ok(Selects == 1 && Moves == 1 && DragsDone == 1, "%s: %ld selections, %ld moves, %ld drag ends\n", Name, Selects,
       Moves, DragsDone);
    TestLayout(Name, Expected, 2);
}

static void
TestCancel(BOOL LoseCapture)
{
    PCSTR Name = LoseCapture ? "lost capture" : "Escape";
    POINT Center;

    ShowLayout(Two, 2, 0, 0);
    Center = TileCenter(1);
    Mouse(WM_LBUTTONDOWN, Center.x, Center.y);
    Mouse(WM_MOUSEMOVE, Center.x - 80, Center.y + 60);
    ok(SendMessageW(Picture, ACM_ISDRAGGING, 0, 0), "%s: no drag\n", Name);
    if (LoseCapture)
    {
        SetCapture(Parent);
        ReleaseCapture();
    }
    else
    {
        Key(VK_ESCAPE, FALSE);
    }
    ok(!SendMessageW(Picture, ACM_ISDRAGGING, 0, 0), "%s did not end the drag\n", Name);
    ok(GetCapture() != Picture, "%s: the picture kept the pointer\n", Name);
    ok(SendMessageW(Picture, ACM_GETSELECTED, 0, 0) == 0, "%s left display %ld selected\n", Name,
       (long)SendMessageW(Picture, ACM_GETSELECTED, 0, 0) + 1);
    Mouse(WM_LBUTTONUP, Center.x - 80, Center.y + 60);
    ok(Selects == 0 && Moves == 0 && DragsDone == 1, "%s: %ld selections, %ld moves, %ld drag ends\n", Name, Selects,
       Moves, DragsDone);
    TestLayout(Name, Two, 2);
}

static void
TestKeys(void)
{
    RECTL Expected[2];
    ARRANGE_FIT Fit;

    ShowLayout(Two, 2, 0, 1);
    Key(VK_LEFT, FALSE);
    ok(SendMessageW(Picture, ACM_GETSELECTED, 0, 0) == 0 && Selects == 1, "Left selected display %ld, %ld selections\n",
       (long)SendMessageW(Picture, ACM_GETSELECTED, 0, 0) + 1, Selects);
    Key(VK_LEFT, FALSE);
    ok(SendMessageW(Picture, ACM_GETSELECTED, 0, 0) == 0 && Selects == 1,
       "Left past the first display selected display %ld, %ld selections\n",
       (long)SendMessageW(Picture, ACM_GETSELECTED, 0, 0) + 1, Selects);
    Key(VK_RIGHT, FALSE);
    ok(SendMessageW(Picture, ACM_GETSELECTED, 0, 0) == 1 && Selects == 2, "Right selected display %ld, %ld selections\n",
       (long)SendMessageW(Picture, ACM_GETSELECTED, 0, 0) + 1, Selects);
    ok(Moves == 0, "picking a display moved one\n");
    TestLayout("arrows", Two, 2);

    Expected[0] = Two[0];
    Expected[1] = Two[1];
    PictureFit(Two, 2, &Fit);
    ok(ArrangeNudge(Expected, 2, 1, 0, 0, 1, ArrangeToDesktop(&Fit, ARRANGE_SNAP)), "the model cannot nudge down\n");
    ok(Expected[1].left == 1920 && Expected[1].top > 0, "the model nudged display 2 to (%ld,%ld)\n", Expected[1].left,
       Expected[1].top);
    Key(VK_DOWN, TRUE);
    ok(Moves == 1, "Ctrl+Down reported %ld moves\n", Moves);
    TestLayout("Ctrl+Down", Expected, 2);
    Key(VK_RIGHT, TRUE);
    ok(Moves == 1, "Ctrl+Right away from the main display reported %ld moves\n", Moves);
    TestLayout("Ctrl+Right", Expected, 2);
}

static void
TestDuplicated(void)
{
    static const RECTL Same[2] = { { 0, 0, 1920, 1080 }, { 0, 0, 1920, 1080 } };
    POINT First, Second;

    ShowLayout(Same, 2, 0, 1);
    ok(SendMessageW(Picture, ACM_GETSELECTED, 0, 0) == 0, "the second of two duplicated displays has its own tile\n");
    First = TileCenter(0);
    Second = TileCenter(1);
    ok(First.x == Second.x && First.y == Second.y, "duplicated displays have tiles at (%ld,%ld) and (%ld,%ld)\n",
       First.x, First.y, Second.x, Second.y);
    Mouse(WM_LBUTTONDOWN, First.x, First.y);
    ok(!SendMessageW(Picture, ACM_ISDRAGGING, 0, 0), "duplicated displays can be dragged\n");
    Mouse(WM_LBUTTONUP, First.x, First.y);
    Key(VK_RIGHT, TRUE);
    Key(VK_DOWN, TRUE);
    ok(Moves == 0 && Selects == 0, "duplicated displays: %ld moves, %ld selections\n", Moves, Selects);
    TestLayout("duplicated", Same, 2);
}

static ULONG EventCount;
static struct
{
    DWORD Event;
    LONG Child;
} Events[16];

static void CALLBACK
EventProc(HWINEVENTHOOK Hook, DWORD Event, HWND Window, LONG Object, LONG Child, DWORD Thread, DWORD Time)
{
    if (Window != Picture || Object != OBJID_CLIENT || EventCount >= ARRAYSIZE(Events))
        return;
    Events[EventCount].Event = Event;
    Events[EventCount++].Child = Child;
}

static void
TestEvents(PCSTR Name, DWORD Event, LONG Child)
{
    ULONG Index, Found = 0;

    for (Index = 0; Index < EventCount; Index++)
        Found += Events[Index].Event == Event && Events[Index].Child == Child;
    ok(Found == 1, "%s: event %#lx for child %ld came %lu times\n", Name, Event, Child, Found);
    EventCount = 0;
}

static VARIANT
ChildId(LONG Id)
{
    VARIANT Child;

    V_VT(&Child) = VT_I4;
    V_I4(&Child) = Id;
    return Child;
}

static void
TestTileObject(IAccessible *Object, LONG Id, ULONG Index, PCWSTR Expected, BOOL Selected)
{
    LONG Left = 0, Top = 0, Width = 0, Height = 0;
    POINT Center = TileCenter(Index);
    VARIANT Value;
    BSTR Name = NULL;
    HRESULT Result;

    Result = IAccessible_get_accName(Object, ChildId(Id), &Name);
    ok(Result == S_OK && Name != NULL && !lstrcmpW(Name, Expected), "tile %ld: name %s, result %#lx\n", Id,
       wine_dbgstr_w(Name), Result);
    SysFreeString(Name);
    VariantInit(&Value);
    Result = IAccessible_get_accRole(Object, ChildId(Id), &Value);
    ok(Result == S_OK && V_VT(&Value) == VT_I4 && V_I4(&Value) == ROLE_SYSTEM_LISTITEM, "tile %ld: role %ld, result %#lx\n",
       Id, V_I4(&Value), Result);
    VariantInit(&Value);
    Result = IAccessible_get_accState(Object, ChildId(Id), &Value);
    ok(Result == S_OK && V_VT(&Value) == VT_I4 && !!(V_I4(&Value) & STATE_SYSTEM_SELECTED) == Selected &&
       (V_I4(&Value) & STATE_SYSTEM_SELECTABLE), "tile %ld: state %#lx, result %#lx\n", Id, V_I4(&Value), Result);
    Result = IAccessible_accLocation(Object, &Left, &Top, &Width, &Height, ChildId(Id));
    ClientToScreen(Picture, &Center);
    ok(Result == S_OK && Width > 0 && Height > 0 && Left + Width / 2 == Center.x && Top + Height / 2 == Center.y,
       "tile %ld: at (%ld,%ld) size %ldx%ld, its center is (%ld,%ld), result %#lx\n", Id, Left, Top, Width, Height,
       Center.x, Center.y, Result);
    VariantInit(&Value);
    Result = IAccessible_accHitTest(Object, Center.x, Center.y, &Value);
    ok(Result == S_OK && V_VT(&Value) == VT_I4 && V_I4(&Value) == Id, "tile %ld: the hit test found %ld, result %#lx\n", Id,
       V_I4(&Value), Result);
}

/* A script knows the object as IDispatch only and calls its members by name */
static HRESULT
ScriptGet(IDispatch *Script, PCWSTR Member, LONG Child, VARIANT *Value)
{
    LPOLESTR Name = (LPOLESTR)Member;
    VARIANT Argument = ChildId(Child);
    DISPPARAMS Parameters = { &Argument, NULL, 1, 0 };
    DISPID Id;
    HRESULT Result;

    VariantInit(Value);
    Result = IDispatch_GetIDsOfNames(Script, &IID_NULL, &Name, 1, LOCALE_USER_DEFAULT, &Id);
    if (FAILED(Result))
        return Result;
    if (Child == CHILDID_SELF)
        Parameters.cArgs = 0;
    return IDispatch_Invoke(Script, Id, &IID_NULL, LOCALE_USER_DEFAULT, DISPATCH_PROPERTYGET, &Parameters, Value, NULL, NULL);
}

static void
TestScript(IAccessible *Object)
{
    IDispatch *Script = NULL;
    VARIANT Value;
    BSTR Name = NULL;
    HRESULT Result;

    Result = IAccessible_QueryInterface(Object, &IID_IDispatch, (void **)&Script);
    ok(Result == S_OK, "the object has no IDispatch, %#lx\n", Result);
    if (FAILED(Result))
        return;
    Result = ScriptGet(Script, L"accChildCount", CHILDID_SELF, &Value);
    ok(Result == S_OK && V_VT(&Value) == VT_I4 && V_I4(&Value) == 2, "a script sees %ld tiles, %#lx\n",
       SUCCEEDED(Result) ? V_I4(&Value) : -1, Result);
    VariantClear(&Value);
    Result = ScriptGet(Script, L"accRole", 2, &Value);
    ok(Result == S_OK && V_VT(&Value) == VT_I4 && V_I4(&Value) == ROLE_SYSTEM_LISTITEM, "a script sees role %ld, %#lx\n",
       SUCCEEDED(Result) ? V_I4(&Value) : -1, Result);
    VariantClear(&Value);
    IAccessible_get_accName(Object, ChildId(2), &Name);
    Result = ScriptGet(Script, L"accName", 2, &Value);
    ok(Result == S_OK && V_VT(&Value) == VT_BSTR && Name != NULL && V_BSTR(&Value) != NULL && !wcscmp(V_BSTR(&Value), Name),
       "a script sees the name %s instead of %s, %#lx\n",
       wine_dbgstr_w(SUCCEEDED(Result) && V_VT(&Value) == VT_BSTR ? V_BSTR(&Value) : NULL), wine_dbgstr_w(Name), Result);
    VariantClear(&Value);
    SysFreeString(Name);
    IDispatch_Release(Script);
}

static void
TestAccessible(void)
{
    static const RECTL Same[2] = { { 0, 0, 1920, 1080 }, { 0, 0, 1920, 1080 } };
    IAccessible *Object = NULL;
    HWINEVENTHOOK Hook;
    ARRANGE_STYLE Style;
    HRESULT Result;
    VARIANT Value;
    LONG Count = 0;

    CoInitialize(NULL);
    ZeroMemory(&Style, sizeof(Style));
    Style.Dpi = 96;
    lstrcpyW(Style.NameFormat, L"Display %d");
    ok(SendMessageW(Picture, ACM_SETSTYLE, 0, (LPARAM)&Style), "the picture refused the style\n");
    ShowLayout(Two, 2, 0, 0);
    Result = AccessibleObjectFromWindow(Picture, OBJID_CLIENT, &IID_IAccessible, (void **)&Object);
    ok(Result == S_OK && Object != NULL, "no accessible object: %#lx\n", Result);
    if (Object == NULL)
    {
        CoUninitialize();
        return;
    }
    Result = IAccessible_get_accChildCount(Object, &Count);
    ok(Result == S_OK && Count == 2, "%ld children for two displays, result %#lx\n", Count, Result);
    if (Count != 2)
    {
        IAccessible_Release(Object);
        CoUninitialize();
        return;
    }
    TestTileObject(Object, 1, 0, L"Display 1", TRUE);
    TestTileObject(Object, 2, 1, L"Display 2", FALSE);
    VariantInit(&Value);
    ok(IAccessible_get_accRole(Object, ChildId(3), &Value) == E_INVALIDARG, "a third tile has a role\n");

    Hook = SetWinEventHook(EVENT_MIN, EVENT_MAX, GetModuleHandleW(NULL), EventProc, GetCurrentProcessId(),
                           GetCurrentThreadId(), WINEVENT_INCONTEXT);
    ok(Hook != NULL, "no event hook: %lu\n", GetLastError());
    EventCount = 0;
    TestScript(Object);
    Result = IAccessible_accSelect(Object, SELFLAG_TAKESELECTION, ChildId(2));
    ok(Result == S_OK && Selects == 1 && SendMessageW(Picture, ACM_GETSELECTED, 0, 0) == 1,
       "selecting the second tile returned %#lx with %ld selections\n", Result, Selects);
    TestEvents("selecting", EVENT_OBJECT_SELECTION, 2);
    VariantInit(&Value);
    Result = IAccessible_get_accSelection(Object, &Value);
    ok(Result == S_OK && V_VT(&Value) == VT_I4 && V_I4(&Value) == 2, "the selection is %ld, result %#lx\n", V_I4(&Value),
       Result);
    Key(VK_DOWN, TRUE);
    ok(Moves == 1, "%ld moves\n", Moves);
    TestEvents("moving", EVENT_OBJECT_LOCATIONCHANGE, 2);
    VariantInit(&Value);
    Result = IAccessible_accNavigate(Object, NAVDIR_PREVIOUS, ChildId(2), &Value);
    ok(Result == S_OK && V_VT(&Value) == VT_I4 && V_I4(&Value) == 1, "before the second tile is %ld, result %#lx\n",
       V_I4(&Value), Result);
    Result = IAccessible_accNavigate(Object, NAVDIR_NEXT, ChildId(2), &Value);
    ok(Result == S_FALSE && V_VT(&Value) == VT_EMPTY, "after the second tile: %#lx\n", Result);

    ShowLayout(Same, 2, 0, 0);
    TestEvents("new layout", EVENT_OBJECT_REORDER, CHILDID_SELF);
    Result = IAccessible_get_accChildCount(Object, &Count);
    ok(Result == S_OK && Count == 1, "%ld children for duplicated displays, result %#lx\n", Count, Result);
    TestTileObject(Object, 1, 0, L"Display 1, Display 2", TRUE);
    if (Hook)
        UnhookWinEvent(Hook);
    IAccessible_Release(Object);
    CoUninitialize();
}

typedef struct _FIND_CHILD
{
    LPCWSTR Class;
    HWND Found;
} FIND_CHILD;

static BOOL CALLBACK
FindChild(HWND Window, LPARAM Param)
{
    FIND_CHILD *Find = (FIND_CHILD *)Param;
    WCHAR Class[64];

    if (GetClassNameW(Window, Class, ARRAYSIZE(Class)) && !lstrcmpiW(Class, Find->Class))
    {
        Find->Found = Window;
        return FALSE;
    }
    return TRUE;
}

static ULONG
DesktopNumbers(UINT *Numbers, BOOL *Duplicated)
{
    DISPLAY_DEVICEW Device;
    DEVMODEW Mode;
    POINTL First = { 0, 0 };
    ULONG Count = 0, Connected = 0;
    DWORD Index;

    *Duplicated = TRUE;
    for (Index = 0; Count < ARRANGE_MAX_DISPLAYS; Index++)
    {
        ZeroMemory(&Device, sizeof(Device));
        Device.cb = sizeof(Device);
        if (!EnumDisplayDevicesW(NULL, Index, &Device, 0))
            break;
        ZeroMemory(&Mode, sizeof(Mode));
        Mode.dmSize = sizeof(Mode);
        if ((Device.StateFlags & DISPLAY_DEVICE_MIRRORING_DRIVER) || !EnumDisplaySettingsExW(Device.DeviceName, 0, &Mode, 0))
            continue;
        Connected++;
        if (!(Device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP))
            continue;
        ZeroMemory(&Mode, sizeof(Mode));
        Mode.dmSize = sizeof(Mode);
        EnumDisplaySettingsExW(Device.DeviceName, ENUM_CURRENT_SETTINGS, &Mode, 0);
        if (Count == 0)
            First = Mode.dmPosition;
        *Duplicated = *Duplicated && Mode.dmPosition.x == First.x && Mode.dmPosition.y == First.y;
        Numbers[Count++] = Connected;
    }
    return Connected < 2 ? 0 : Count;
}

static DWORD
SelfTest(LPCWSTR Path, LPCWSTR Arguments)
{
    WCHAR Command[MAX_PATH + 64];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    DWORD Code = MAXDWORD;

    wsprintfW(Command, L"\"%s\" /selftest display-layout %s", Path, Arguments);
    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info))
        return GetLastError();
    WaitForSingleObject(Info.hProcess, INFINITE);
    GetExitCodeProcess(Info.hProcess, &Code);
    CloseHandle(Info.hProcess);
    CloseHandle(Info.hThread);
    return Code;
}

/* The Display page keeps the picture while a display is dragged, and numbers its tiles as Identify does */
static void
TestSettingsPage(void)
{
    WCHAR Path[MAX_PATH], Command[MAX_PATH + 32];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    FIND_CHILD Find = { ARRANGE_CONTROL_CLASS, NULL };
    UINT Numbers[ARRANGE_MAX_DISPLAYS];
    ULONG Count, Index;
    BOOL Duplicated, Extended;
    HWND Window;
    LRESULT Center;
    LONG x, y;

    GetWindowsDirectoryW(Path, ARRAYSIZE(Path));
    lstrcatW(Path, L"\\ImmersiveControlPanel\\systemsettings.exe");
    Count = DesktopNumbers(Numbers, &Duplicated);
    if (Count < 2)
    {
        skip("%lu displays on the desktop\n", Count);
        return;
    }
    if (Duplicated)
    {
        ok(SelfTest(Path, L"extend") == ERROR_SUCCESS, "extending the duplicated displays failed\n");
        Count = DesktopNumbers(Numbers, &Extended);
        ok(!Extended, "the displays are still duplicated\n");
    }
    wsprintfW(Command, L"\"%s\" ms-settings:display", Path);
    if (!CreateProcessW(Path, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Info))
    {
        skip("systemsettings.exe did not start: %lu\n", GetLastError());
        return;
    }
    ok(WaitForInputIdle(Info.hProcess, INFINITE) == 0, "Settings never waited for input\n");
    Window = FindWindowW(L"LiberNTSettingsWindow", NULL);
    ok(Window != NULL, "no Settings window\n");
    if (Window != NULL)
        EnumChildWindows(Window, FindChild, (LPARAM)&Find);
    ok(Find.Found != NULL, "the Display page has no arrangement picture\n");
    if (Find.Found == NULL)
        goto Done;

    ok(SendMessageW(Find.Found, ACM_GETCOUNT, 0, 0) == (LRESULT)Count, "the picture shows %ld of %lu displays\n",
       (long)SendMessageW(Find.Found, ACM_GETCOUNT, 0, 0), Count);
    for (Index = 0; Index < Count; Index++)
    {
        ok(SendMessageW(Find.Found, ACM_GETNUMBER, Index, 0) == (LRESULT)Numbers[Index],
           "tile %lu is numbered %ld, Identify shows %u\n", Index, (long)SendMessageW(Find.Found, ACM_GETNUMBER, Index, 0),
           Numbers[Index]);
    }

    Center = SendMessageW(Find.Found, ACM_GETTILECENTER, 1, 0);
    x = (SHORT)LOWORD(Center);
    y = (SHORT)HIWORD(Center);
    SendMessageW(Find.Found, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y));
    SendMessageW(Find.Found, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(x + 40, y + 40));
    ok(SendMessageW(Find.Found, ACM_ISDRAGGING, 0, 0), "pressing a tile of the page did not start a drag\n");
    SendMessageW(Window, WM_TIMER, SETTINGS_TIMER_SETTING, 0);
    ok(IsWindow(Find.Found) && SendMessageW(Find.Found, ACM_ISDRAGGING, 0, 0),
       "a display change during the drag rebuilt the page and dropped the dragged display\n");
    if (IsWindow(Find.Found))
        SendMessageW(Find.Found, WM_KEYDOWN, VK_ESCAPE, 1);

Done:
    TerminateProcess(Info.hProcess, 0);
    WaitForSingleObject(Info.hProcess, INFINITE);
    CloseHandle(Info.hProcess);
    CloseHandle(Info.hThread);
    if (Duplicated)
        ok(SelfTest(Path, L"duplicate") == ERROR_SUCCESS, "duplicating the displays again failed\n");
}

static DWORD
DisplayFlags(PCWSTR Name)
{
    DISPLAY_DEVICEW Device;
    DWORD Index;

    for (Index = 0;; Index++)
    {
        ZeroMemory(&Device, sizeof(Device));
        Device.cb = sizeof(Device);
        if (!EnumDisplayDevicesW(NULL, Index, &Device, 0))
            return 0;
        if (!lstrcmpiW(Device.DeviceName, Name))
            return Device.StateFlags;
    }
}

static void
TestMainOfDuplicated(void)
{
    WCHAR Path[MAX_PATH], Arguments[16], Main[CCHDEVICENAME] = L"", Other[CCHDEVICENAME] = L"";
    UINT Numbers[ARRANGE_MAX_DISPLAYS], MainNumber = 0, OtherNumber = 0;
    DISPLAY_DEVICEW Device;
    ULONG Count, Attached = 0;
    BOOL Duplicated;
    DWORD Index;

    GetWindowsDirectoryW(Path, ARRAYSIZE(Path));
    lstrcatW(Path, L"\\ImmersiveControlPanel\\systemsettings.exe");
    Count = DesktopNumbers(Numbers, &Duplicated);
    if (Count < 2 || !Duplicated)
    {
        skip("no duplicated displays\n");
        return;
    }
    for (Index = 0; Attached < Count; Index++)
    {
        ZeroMemory(&Device, sizeof(Device));
        Device.cb = sizeof(Device);
        if (!EnumDisplayDevicesW(NULL, Index, &Device, 0))
            break;
        if (!(Device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) || (Device.StateFlags & DISPLAY_DEVICE_MIRRORING_DRIVER))
            continue;
        if ((Device.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) && MainNumber == 0)
        {
            lstrcpynW(Main, Device.DeviceName, ARRAYSIZE(Main));
            MainNumber = Numbers[Attached];
        }
        else if (OtherNumber == 0)
        {
            lstrcpynW(Other, Device.DeviceName, ARRAYSIZE(Other));
            OtherNumber = Numbers[Attached];
        }
        Attached++;
    }
    ok(MainNumber != 0 && OtherNumber != 0, "no main display beside another one among the duplicated displays\n");
    if (MainNumber == 0 || OtherNumber == 0)
        return;

    wsprintfW(Arguments, L"main %u", OtherNumber);
    ok(SelfTest(Path, Arguments) == ERROR_SUCCESS, "making display %u main failed\n", OtherNumber);
    ok(DisplayFlags(Other) & DISPLAY_DEVICE_PRIMARY_DEVICE, "%ls, display %u, did not become the main display\n", Other,
       OtherNumber);
    DesktopNumbers(Numbers, &Duplicated);
    ok(Duplicated, "the displays are no longer duplicated\n");

    wsprintfW(Arguments, L"main %u", MainNumber);
    ok(SelfTest(Path, Arguments) == ERROR_SUCCESS, "making display %u main again failed\n", MainNumber);
    ok(DisplayFlags(Main) & DISPLAY_DEVICE_PRIMARY_DEVICE, "%ls, display %u, did not become the main display again\n", Main,
       MainNumber);
}

START_TEST(ArrangeControl)
{
    WNDCLASSW Class;

    ok(ArrangeControlRegister(GetModuleHandleW(NULL)), "the picture class was not registered\n");
    ZeroMemory(&Class, sizeof(Class));
    Class.lpfnWndProc = ParentProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"ArrangeControlParent";
    RegisterClassW(&Class);
    Parent = CreateWindowExW(0, Class.lpszClassName, NULL, WS_POPUP, 0, 0, PICTURE_WIDTH, PICTURE_HEIGHT, NULL, NULL,
                             GetModuleHandleW(NULL), NULL);
    Picture = CreateWindowExW(0, ARRANGE_CONTROL_CLASS, NULL, WS_CHILD | WS_VISIBLE, 0, 0, PICTURE_WIDTH,
                              PICTURE_HEIGHT, Parent, (HMENU)1, GetModuleHandleW(NULL), NULL);
    ok(Parent != NULL && Picture != NULL, "no picture window\n");
    if (Picture == NULL)
        return;

    TestTiles();
    TestClick();
    TestDrag("above", 400, -1024);
    TestDrag("left, bottoms lined up", -1280, 1080 - 1024 - 10);
    TestDrag("below, right edges lined up", 1920 - 1280 + 10, 1080);
    TestCancel(FALSE);
    TestCancel(TRUE);
    TestKeys();
    TestDuplicated();
    TestAccessible();
    DestroyWindow(Parent);

    TestSettingsPage();
    TestMainOfDuplicated();
}
