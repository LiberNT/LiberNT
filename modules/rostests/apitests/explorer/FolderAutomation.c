/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the IWebBrowser2 object that ShellWindows returns for a folder window
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <exdisp.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <strsafe.h>

#define WAIT_LIMIT 30000

typedef HRESULT (STDMETHODCALLTYPE *GET_BOOL)(IWebBrowser2 *, VARIANT_BOOL *);
typedef HRESULT (STDMETHODCALLTYPE *PUT_BOOL)(IWebBrowser2 *, VARIANT_BOOL);

static WCHAR Root[MAX_PATH], First[MAX_PATH], Second[MAX_PATH];

static BOOL
CreateFolder(PCWSTR Path)
{
    BOOL Created = CreateDirectoryW(Path, NULL);

    ok(Created, "%ls was not created: %lu\n", Path, GetLastError());
    return Created;
}

static void
RemoveFolder(PCWSTR Path)
{
    ULONGLONG End = GetTickCount64() + WAIT_LIMIT;
    BOOL Removed;

    while (!(Removed = RemoveDirectoryW(Path)) && GetLastError() == ERROR_SHARING_VIOLATION && GetTickCount64() < End)
        MsgWaitForMultipleObjects(0, NULL, FALSE, 20, QS_ALLINPUT);
    ok(Removed, "%ls was not removed: %lu\n", Path, GetLastError());
}

static BOOL
BuildPaths(void)
{
    WCHAR Temp[MAX_PATH];
    DWORD Length;
    BOOL Built;

    Length = GetTempPathW(ARRAYSIZE(Temp), Temp);
    ok(Length != 0 && Length < ARRAYSIZE(Temp), "GetTempPathW returned %lu\n", Length);
    if (Length == 0 || Length >= ARRAYSIZE(Temp))
        return FALSE;
    Length = GetLongPathNameW(Temp, Temp, ARRAYSIZE(Temp));
    ok(Length != 0 && Length < ARRAYSIZE(Temp), "GetLongPathNameW returned %lu\n", Length);
    if (Length == 0 || Length >= ARRAYSIZE(Temp))
        return FALSE;
    Built = StringCchPrintfW(Root, ARRAYSIZE(Root), L"%slntautomation-%lu-%I64u", Temp, GetCurrentProcessId(),
                             GetTickCount64()) == S_OK &&
            StringCchPrintfW(First, ARRAYSIZE(First), L"%s\\first", Root) == S_OK &&
            StringCchPrintfW(Second, ARRAYSIZE(Second), L"%s\\second", Root) == S_OK;
    ok(Built, "The paths are too long\n");
    return Built;
}

static BOOL
IsAt(IWebBrowser2 *Browser, PCWSTR Path)
{
    WCHAR Found[MAX_PATH];
    DWORD Length = ARRAYSIZE(Found);
    BSTR Url = NULL;
    BOOL Result = FALSE;

    if (IWebBrowser2_get_LocationURL(Browser, &Url) == S_OK && Url)
        Result = PathCreateFromUrlW(Url, Found, &Length, 0) == S_OK && !_wcsicmp(Found, Path);
    SysFreeString(Url);
    return Result;
}

static BOOL
WaitAt(IWebBrowser2 *Browser, PCWSTR Path)
{
    ULONGLONG End = GetTickCount64() + WAIT_LIMIT;

    while (!IsAt(Browser, Path))
    {
        if (GetTickCount64() >= End)
            return FALSE;
        MsgWaitForMultipleObjects(0, NULL, FALSE, 20, QS_ALLINPUT);
    }
    return TRUE;
}

static IWebBrowser2 *
FindBrowser(IShellWindows *Windows, PCWSTR Path)
{
    LONG Count = 0;
    VARIANT Index;

    if (IShellWindows_get_Count(Windows, &Count) != S_OK)
        return NULL;
    V_VT(&Index) = VT_I4;
    for (V_I4(&Index) = 0; V_I4(&Index) < Count; V_I4(&Index)++)
    {
        IWebBrowser2 *Browser = NULL;
        IDispatch *Dispatch = NULL;

        if (IShellWindows_Item(Windows, Index, &Dispatch) != S_OK || !Dispatch)
            continue;
        IDispatch_QueryInterface(Dispatch, &IID_IWebBrowser2, (void **)&Browser);
        IDispatch_Release(Dispatch);
        if (Browser && IsAt(Browser, Path))
            return Browser;
        if (Browser)
            IWebBrowser2_Release(Browser);
    }
    return NULL;
}

static HRESULT
GoTo(IWebBrowser2 *Browser, PCWSTR Path)
{
    VARIANT Empty;
    BSTR Url = SysAllocString(Path);
    HRESULT Result;

    VariantInit(&Empty);
    Result = IWebBrowser2_Navigate(Browser, Url, &Empty, &Empty, &Empty, &Empty);
    SysFreeString(Url);
    return Result;
}

static void
CheckSelf(IWebBrowser2 *Browser, HRESULT Result, IDispatch *Object, PCSTR Name)
{
    IUnknown *Expected = NULL, *Found = NULL;

    ok(Result == S_OK && Object != NULL, "%s returned 0x%08lx, object %p\n", Name, Result, Object);
    if (!Object)
        return;
    IWebBrowser2_QueryInterface(Browser, &IID_IUnknown, (void **)&Expected);
    IDispatch_QueryInterface(Object, &IID_IUnknown, (void **)&Found);
    ok(Expected && Expected == Found, "%s is another object\n", Name);
    if (Expected)
        IUnknown_Release(Expected);
    if (Found)
        IUnknown_Release(Found);
    IDispatch_Release(Object);
}

static void
TestObjects(IWebBrowser2 *Browser)
{
    IDispatch *Object = NULL;
    BSTR Text = NULL;
    HRESULT Result;

    Result = IWebBrowser2_get_Application(Browser, &Object);
    CheckSelf(Browser, Result, Object, "Application");
    Object = NULL;
    Result = IWebBrowser2_get_Parent(Browser, &Object);
    CheckSelf(Browser, Result, Object, "Parent");
    Object = NULL;
    Result = IWebBrowser2_get_Container(Browser, &Object);
    ok(Result == S_OK && Object == NULL, "Container returned 0x%08lx, object %p\n", Result, Object);

    Result = IWebBrowser2_get_Name(Browser, &Text);
    ok(Result == S_OK && SysStringLen(Text) != 0, "Name returned 0x%08lx, length %u\n", Result, SysStringLen(Text));
    SysFreeString(Text);
    Text = NULL;
    Result = IWebBrowser2_get_Type(Browser, &Text);
    ok(Result == E_NOINTERFACE && Text == NULL, "Type returned 0x%08lx, text %p\n", Result, Text);
    SysFreeString(Text);
}

static void
TestStatusText(IWebBrowser2 *Browser)
{
    BSTR Text = SysAllocString(L"automation text"), Found = NULL;
    HRESULT Result;

    Result = IWebBrowser2_put_StatusText(Browser, Text);
    ok(Result == S_OK, "put_StatusText returned 0x%08lx\n", Result);
    Result = IWebBrowser2_get_StatusText(Browser, &Found);
    ok(Result == S_OK && Found && !wcscmp(Found, Text), "get_StatusText returned 0x%08lx \"%S\"\n", Result,
       Found ? Found : L"(null)");
    SysFreeString(Found);
    SysFreeString(Text);
}

static void
TestSwitches(IWebBrowser2 *Browser)
{
#define SWITCH(Name) #Name, Browser->lpVtbl->get_##Name, Browser->lpVtbl->put_##Name
    const struct
    {
        PCSTR Name;
        GET_BOOL Get;
        PUT_BOOL Put;
        VARIANT_BOOL Initial;
        HRESULT Off;
        VARIANT_BOOL AfterOn;
        BOOL FullScreen;
        LONG OffStyle;
    } Switches[] =
    {
        { SWITCH(StatusBar), VARIANT_FALSE, S_OK, VARIANT_FALSE },
        { SWITCH(MenuBar), VARIANT_TRUE, S_OK, VARIANT_FALSE },
        { SWITCH(AddressBar), VARIANT_TRUE, S_OK, VARIANT_FALSE },
        { SWITCH(Resizable), VARIANT_TRUE, S_OK, VARIANT_TRUE, FALSE, WS_THICKFRAME | WS_MAXIMIZEBOX },
        { SWITCH(Offline), VARIANT_FALSE, S_OK, VARIANT_TRUE },
        { SWITCH(Silent), VARIANT_FALSE, S_OK, VARIANT_TRUE },
        { SWITCH(RegisterAsBrowser), VARIANT_FALSE, E_FAIL, VARIANT_TRUE },
        { SWITCH(RegisterAsDropTarget), VARIANT_TRUE, S_OK, VARIANT_TRUE },
        { SWITCH(TheaterMode), VARIANT_FALSE, S_OK, VARIANT_TRUE, TRUE },
        { SWITCH(FullScreen), VARIANT_FALSE, S_OK, VARIANT_TRUE, TRUE },
    };
#undef SWITCH
    const LONG FrameStyle = WS_CAPTION | WS_THICKFRAME | WS_MAXIMIZEBOX;
    MONITORINFO Monitor = { sizeof(Monitor) };
    SHANDLE_PTR Handle = 0;
    HWND Window;
    int i;

    IWebBrowser2_get_HWND(Browser, &Handle);
    Window = (HWND)Handle;
    GetMonitorInfoW(MonitorFromWindow(Window, MONITOR_DEFAULTTONEAREST), &Monitor);
    for (i = 0; i < (int)ARRAYSIZE(Switches); i++)
    {
        VARIANT_BOOL Value = 0x55;
        RECT Before = { 0 }, After = { 0 };
        LONG StyleBefore, StyleAfter, Expected;
        HRESULT Result;

        GetWindowRect(Window, &Before);
        StyleBefore = GetWindowLongW(Window, GWL_STYLE);
        Result = Switches[i].Get(Browser, &Value);
        ok(Result == S_OK && Value == Switches[i].Initial, "%s starts with 0x%08lx, %d\n", Switches[i].Name, Result,
           Value);
        Result = Switches[i].Put(Browser, VARIANT_FALSE);
        ok(Result == Switches[i].Off, "%s off returned 0x%08lx\n", Switches[i].Name, Result);
        Value = 0x55;
        Result = Switches[i].Get(Browser, &Value);
        ok(Result == S_OK && Value == VARIANT_FALSE, "%s after off: 0x%08lx, %d\n", Switches[i].Name, Result, Value);
        StyleAfter = GetWindowLongW(Window, GWL_STYLE);
        ok(StyleAfter == (StyleBefore & ~Switches[i].OffStyle), "%s off changed the style from 0x%08lx to 0x%08lx\n",
           Switches[i].Name, StyleBefore, StyleAfter);
        Result = Switches[i].Put(Browser, VARIANT_TRUE);
        ok(Result == S_OK, "%s on returned 0x%08lx\n", Switches[i].Name, Result);
        Value = 0x55;
        Result = Switches[i].Get(Browser, &Value);
        ok(Result == S_OK && Value == Switches[i].AfterOn, "%s after on: 0x%08lx, %d\n", Switches[i].Name, Result,
           Value);
        GetWindowRect(Window, &After);
        StyleAfter = GetWindowLongW(Window, GWL_STYLE);
        Expected = Switches[i].FullScreen ? StyleBefore & ~FrameStyle : StyleBefore;
        ok(EqualRect(&After, Switches[i].FullScreen ? &Monitor.rcMonitor : &Before) && StyleAfter == Expected,
           "%s on: the window went from %s to %s, style 0x%08lx to 0x%08lx\n", Switches[i].Name,
           wine_dbgstr_rect(&Before), wine_dbgstr_rect(&After), StyleBefore, StyleAfter);
        Switches[i].Put(Browser, Switches[i].Initial);
        GetWindowRect(Window, &After);
        StyleAfter = GetWindowLongW(Window, GWL_STYLE);
        ok(EqualRect(&Before, &After) && StyleBefore == StyleAfter,
           "%s: %s and style 0x%08lx did not come back, now %s, 0x%08lx\n", Switches[i].Name,
           wine_dbgstr_rect(&Before), StyleBefore, wine_dbgstr_rect(&After), StyleAfter);
    }
}

static void
TestToolBar(IWebBrowser2 *Browser)
{
    int Set, Value;
    HRESULT Result;

    for (Set = 0; Set < 2; Set++)
    {
        Value = 0x55;
        Result = IWebBrowser2_put_ToolBar(Browser, Set);
        ok(Result == S_OK, "put_ToolBar %d returned 0x%08lx\n", Set, Result);
        Result = IWebBrowser2_get_ToolBar(Browser, &Value);
        ok(Result == S_OK && Value == Set, "ToolBar after %d: 0x%08lx, %d\n", Set, Result, Value);
    }
}

static void
TestProperties(IWebBrowser2 *Browser)
{
    BSTR Name = SysAllocString(L"LntProperty"), Upper = SysAllocString(L"LNTPROPERTY");
    VARIANT Value;
    HRESULT Result;

    VariantInit(&Value);
    Result = IWebBrowser2_GetProperty(Browser, Name, &Value);
    ok(Result == S_OK && V_VT(&Value) == VT_EMPTY, "A missing property returned 0x%08lx, type %u\n", Result,
       V_VT(&Value));
    V_VT(&Value) = VT_I4;
    V_I4(&Value) = 7;
    Result = IWebBrowser2_PutProperty(Browser, Name, Value);
    ok(Result == S_OK, "PutProperty returned 0x%08lx\n", Result);
    V_I4(&Value) = 8;
    Result = IWebBrowser2_PutProperty(Browser, Name, Value);
    ok(Result == S_OK, "The second PutProperty returned 0x%08lx\n", Result);
    VariantInit(&Value);
    Result = IWebBrowser2_GetProperty(Browser, Name, &Value);
    ok(Result == S_OK && V_VT(&Value) == VT_I4 && V_I4(&Value) == 8, "GetProperty returned 0x%08lx, type %u, %ld\n",
       Result, V_VT(&Value), V_I4(&Value));
    VariantClear(&Value);
    Result = IWebBrowser2_GetProperty(Browser, Upper, &Value);
    ok(Result == S_OK && V_VT(&Value) == VT_EMPTY, "The name in upper case returned 0x%08lx, type %u\n", Result,
       V_VT(&Value));
    VariantClear(&Value);
    Result = IWebBrowser2_PutProperty(Browser, Name, Value);
    ok(Result == S_OK, "PutProperty with an empty value returned 0x%08lx\n", Result);
    Result = IWebBrowser2_GetProperty(Browser, Name, &Value);
    ok(Result == S_OK && V_VT(&Value) == VT_EMPTY, "A removed property returned 0x%08lx, type %u\n", Result,
       V_VT(&Value));
    VariantClear(&Value);
    SysFreeString(Upper);
    SysFreeString(Name);
}

static void
TestCommands(IWebBrowser2 *Browser)
{
    static const struct
    {
        OLECMDID Id;
        OLECMDF Flags;
    } Commands[] =
    {
        { OLECMDID_OPEN, 0 }, { OLECMDID_SAVE, 0 }, { OLECMDID_PRINT, 0 }, { OLECMDID_COPY, 0 },
        { OLECMDID_SELECTALL, 0 }, { OLECMDID_ZOOM, 0 }, { OLECMDID_REFRESH, OLECMDF_ENABLED }, { OLECMDID_STOP, 0 },
    };
    static const struct
    {
        OLECMDID Id;
        HRESULT Result;
    } Executed[] =
    {
        { OLECMDID_REFRESH, S_OK }, { OLECMDID_STOP, S_OK }, { OLECMDID_ZOOM, OLECMDERR_E_UNKNOWNGROUP },
    };
    VARIANT In, Out;
    HRESULT Result;
    int i, x = 100, y = 100;

    for (i = 0; i < (int)ARRAYSIZE(Commands); i++)
    {
        OLECMDF Flags = 0x5555;

        Result = IWebBrowser2_QueryStatusWB(Browser, Commands[i].Id, &Flags);
        ok(Result == OLECMDERR_E_NOTSUPPORTED && Flags == Commands[i].Flags, "Command %d: 0x%08lx, flags 0x%x\n",
           Commands[i].Id, Result, Flags);
    }
    for (i = 0; i < (int)ARRAYSIZE(Executed); i++)
    {
        VariantInit(&In);
        VariantInit(&Out);
        Result = IWebBrowser2_ExecWB(Browser, Executed[i].Id, OLECMDEXECOPT_DONTPROMPTUSER, &In, &Out);
        ok(Result == Executed[i].Result, "ExecWB %d returned 0x%08lx\n", Executed[i].Id, Result);
        VariantClear(&Out);
    }
    Result = IWebBrowser2_ClientToWindow(Browser, &x, &y);
    ok(Result == S_OK && x >= 100 && y > 100, "ClientToWindow returned 0x%08lx, %d, %d\n", Result, x, y);
}

static void
TestHistory(IWebBrowser2 *Browser)
{
    HRESULT Result;

    Result = IWebBrowser2_GoBack(Browser);
    ok(Result == E_FAIL, "GoBack without history returned 0x%08lx\n", Result);
    Result = IWebBrowser2_GoForward(Browser);
    ok(Result == E_FAIL, "GoForward without history returned 0x%08lx\n", Result);

    Result = GoTo(Browser, First);
    ok(Result == S_OK && WaitAt(Browser, First), "The window did not go to the first folder: 0x%08lx\n", Result);
    Result = GoTo(Browser, Second);
    ok(Result == S_OK && WaitAt(Browser, Second), "The window did not go to the second folder: 0x%08lx\n", Result);
    Result = IWebBrowser2_GoForward(Browser);
    ok(Result == E_FAIL, "GoForward at the end returned 0x%08lx\n", Result);
    Result = IWebBrowser2_GoBack(Browser);
    ok(Result == S_OK && WaitAt(Browser, First), "GoBack to the first folder: 0x%08lx\n", Result);
    Result = IWebBrowser2_GoBack(Browser);
    ok(Result == S_OK && WaitAt(Browser, Root), "GoBack to the start: 0x%08lx\n", Result);
    Result = IWebBrowser2_GoBack(Browser);
    ok(Result == E_FAIL, "GoBack at the start returned 0x%08lx\n", Result);
    Result = IWebBrowser2_GoForward(Browser);
    ok(Result == S_OK && WaitAt(Browser, First), "GoForward to the first folder: 0x%08lx\n", Result);
    Result = GoTo(Browser, Root);
    ok(Result == S_OK && WaitAt(Browser, Root), "The window did not go to the parent: 0x%08lx\n", Result);
    Result = IWebBrowser2_GoForward(Browser);
    ok(Result == E_FAIL, "GoForward after a new folder returned 0x%08lx\n", Result);

    Result = IWebBrowser2_GoSearch(Browser);
    ok(Result == S_FALSE, "GoSearch returned 0x%08lx\n", Result);
    Result = IWebBrowser2_GoHome(Browser);
    ok(Result == S_FALSE, "GoHome returned 0x%08lx\n", Result);
    ok(IsAt(Browser, Root), "GoSearch or GoHome left the folder\n");
}

static void
TestBrowserBar(IWebBrowser2 *Browser)
{
    VARIANT Class, Visible, Size;
    HRESULT Result;

    VariantInit(&Size);
    V_VT(&Class) = VT_BSTR;
    V_BSTR(&Class) = SysAllocString(L"{EFA24E64-B078-11D0-89E4-00C04FC9E26E}");
    V_VT(&Visible) = VT_BOOL;
    V_BOOL(&Visible) = VARIANT_TRUE;
    Result = IWebBrowser2_ShowBrowserBar(Browser, &Class, &Visible, &Size);
    ok(Result == S_OK, "ShowBrowserBar returned 0x%08lx\n", Result);
    VariantClear(&Class);
}

static void
TestFolderWindow(void)
{
    IShellWindows *Windows = NULL;
    IWebBrowser2 *Browser = NULL;
    SHANDLE_PTR Window = 0;
    ULONGLONG End;
    DWORD Process = 0;
    HRESULT Result;

    Result = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(Result == S_OK, "CoInitializeEx returned 0x%08lx\n", Result);
    if (FAILED(Result))
        return;
    Result = CoCreateInstance(&CLSID_ShellWindows, NULL, CLSCTX_LOCAL_SERVER, &IID_IShellWindows, (void **)&Windows);
    ok(Result == S_OK, "The shell windows were not created: 0x%08lx\n", Result);
    if (Windows)
    {
        ok((INT_PTR)ShellExecuteW(NULL, L"open", Root, NULL, NULL, SW_SHOWNORMAL) > 32, "The folder was not opened\n");
        End = GetTickCount64() + WAIT_LIMIT;
        while (!(Browser = FindBrowser(Windows, Root)) && GetTickCount64() < End)
            MsgWaitForMultipleObjects(0, NULL, FALSE, 20, QS_ALLINPUT);
        ok(Browser != NULL, "The folder window is not in the shell windows\n");
    }
    if (Browser)
    {
        IWebBrowser2_get_HWND(Browser, &Window);
        GetWindowThreadProcessId((HWND)Window, &Process);
        ok(Process != 0, "The folder window has no process\n");
        TestObjects(Browser);
        TestStatusText(Browser);
        TestSwitches(Browser);
        TestToolBar(Browser);
        TestProperties(Browser);
        TestCommands(Browser);
        TestBrowserBar(Browser);
        TestHistory(Browser);
        Result = IWebBrowser2_Quit(Browser);
        ok(Result == S_OK, "Quit returned 0x%08lx\n", Result);
        IWebBrowser2_Release(Browser);
        End = GetTickCount64() + WAIT_LIMIT;
        while (IsWindow((HWND)Window) && GetTickCount64() < End)
            MsgWaitForMultipleObjects(0, NULL, FALSE, 20, QS_ALLINPUT);
        ok(!IsWindow((HWND)Window), "The folder window did not close\n");
    }
    if (Windows)
        IShellWindows_Release(Windows);
    CoUninitialize();
}

START_TEST(FolderAutomation)
{
    if (!FindWindowW(L"Shell_TrayWnd", NULL))
    {
        skip("No shell is running\n");
        return;
    }
    if (!BuildPaths() || !CreateFolder(Root))
        return;
    if (CreateFolder(First))
    {
        if (CreateFolder(Second))
        {
            TestFolderWindow();
            RemoveFolder(Second);
        }
        RemoveFolder(First);
    }
    RemoveFolder(Root);
}
