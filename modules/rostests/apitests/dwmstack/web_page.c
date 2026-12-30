/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that every change of a web page in a borderless window reaches the screen without input
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <ole2.h>
#include <exdisp.h>
#include <mshtml.h>

#include "redraw_check.h"

typedef BOOL (WINAPI *PFN_INIT)(VOID);
typedef HRESULT (WINAPI *PFN_CREATE)(LPCOLESTR, HWND, IStream *, IUnknown **, IUnknown **, REFIID, IUnknown *);

static const WCHAR PageClass[] = L"DwmStackWebPage";
static const char Page[] =
    "<!DOCTYPE html><html><head><meta http-equiv='X-UA-Compatible' content='IE=edge'><style>"
    "html,body{margin:0;padding:0;border:0;background:#1e1e1e;color:#fff}"
    "body{width:500px;height:340px}"
    "div{position:absolute;font:16px Arial}"
    "#track{left:40px;top:200px;width:400px;height:10px;background:#444}"
    "#bar{left:40px;top:200px;width:0;height:10px;background:#76b900}"
    "#title{left:40px;top:40px;width:300px;height:30px}"
    "#button{left:300px;top:250px;width:100px;height:40px;background:#76b900}"
    "#card{left:40px;top:90px;width:200px;height:80px;background:#5a5a5a}"
    "#shade{left:0;top:0;width:520px;height:340px;background:#404040;display:none}"
    "#list{left:420px;top:40px;width:80px;height:120px;overflow:hidden;background:#222}"
    "#first{left:0;top:0;width:80px;height:120px;background:#204060}"
    "#next{left:0;top:120px;width:80px;height:120px;background:#a04020}"
    "</style></head><body><div id='track'></div><div id='bar'></div><div id='title'>Preparing</div>"
    "<div id='card'></div><div id='button'></div><div id='list'><div id='first'></div><div id='next'></div></div>"
    "<div id='shade'></div></body></html>";

static HWND
PageWindow(HWND Frame)
{
    HWND View = FindWindowExW(Frame, NULL, L"Shell Embedding", NULL);

    View = FindWindowExW(View ? View : Frame, NULL, L"Shell DocObject View", NULL);
    return View ? FindWindowExW(View, NULL, L"Internet Explorer_Server", NULL) : NULL;
}

/* The engine lays a page out on another thread. Returns once the page's own window holds the wanted colour. */
static VOID
WaitForPage(HWND View, LONG X, LONG Y, COLORREF Wanted)
{
    COLORREF Shown;
    MSG Message;
    HDC Dc;

    for (;;)
    {
        Dc = GetDC(View);
        Shown = GetPixel(Dc, X, Y);
        ReleaseDC(View, Dc);
        if (Shown == Wanted || GetMessageW(&Message, NULL, 0, 0) <= 0)
            return;
        TranslateMessage(&Message);
        DispatchMessageW(&Message);
    }
}

static VOID
Change(IHTMLWindow2 *Window, HWND View, PCWSTR Code, LONG X, LONG Y, COLORREF Wanted, PCSTR Name)
{
    BSTR Text = SysAllocString(Code), Language = SysAllocString(L"JScript");
    VARIANT Value;

    VariantInit(&Value);
    ok_hr(IHTMLWindow2_execScript(Window, Text, Language, &Value), S_OK);
    VariantClear(&Value);
    SysFreeString(Text);
    SysFreeString(Language);
    trace("%s\n", Name);
    WaitForPage(View, X, Y, Wanted);
    RedrawCheck("web page", Name);
    ok_pixel(View, X, Y, Wanted, Name);
}

static VOID
TestPage(IHTMLWindow2 *Window, HWND Frame, HWND View)
{
    const COLORREF Page = RGB(0x1E, 0x1E, 0x1E), Green = RGB(0x76, 0xB9, 0x00), Red = RGB(0xC0, 0x30, 0x30);
    WCHAR Code[128];
    LONG Percent;

    WaitForPage(View, 350, 270, Green);
    RedrawCheck("web page", "opened");
    ok_pixel(View, 350, 270, Green, "the button");
    for (Percent = 20; Percent <= 100; Percent += 20)
    {
        wsprintfW(Code, L"document.getElementById('bar').style.width='%ldpx';", Percent * 4);
        Change(Window, View, Code, 40 + Percent * 4 - 2, 205, Green, "progress bar grew");
    }
    Change(Window, View, L"document.getElementById('button').style.backgroundColor='#c03030';", 350, 270, Red,
           "button changed its colour");
    Change(Window, View, L"document.getElementById('title').innerHTML='<b>Finished</b>';"
                         L"document.getElementById('title').style.backgroundColor='#204060';", 335, 65,
           RGB(0x20, 0x40, 0x60), "text changed");
    Change(Window, View, L"document.getElementById('card').style.left='140px';", 320, 130, RGB(0x5A, 0x5A, 0x5A),
           "card moved");
    ok_pixel(View, 60, 130, Page, "the place the card left");
    Change(Window, View, L"document.getElementById('first').style.top='-120px';"
                         L"document.getElementById('next').style.top='0';", 460, 100, RGB(0xA0, 0x40, 0x20),
           "list moved");
    Change(Window, View, L"document.getElementById('shade').style.display='block';", 10, 10, RGB(0x40, 0x40, 0x40),
           "shade shown");
    Change(Window, View, L"document.getElementById('shade').style.display='none';"
                         L"document.getElementById('button').style.backgroundColor='#76b900';", 350, 270, Green,
           "shade hidden and button changed");
    Change(Window, View, L"document.getElementById('card').style.display='none';", 320, 130, Page, "card hidden");
    SetWindowPos(Frame, NULL, 160, 110, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    Change(Window, View, L"document.getElementById('bar').style.width='100px';", 300, 205, RGB(0x44, 0x44, 0x44),
           "window moved and progress bar shrunk");
}

START_TEST(web_page)
{
    HMODULE Atl = LoadLibraryW(L"atl.dll");
    PFN_INIT Init = Atl ? (PFN_INIT)GetProcAddress(Atl, "AtlAxWinInit") : NULL;
    PFN_CREATE Create = Atl ? (PFN_CREATE)GetProcAddress(Atl, "AtlAxCreateControlEx") : NULL;
    IUnknown *Container = NULL, *Control = NULL;
    IHTMLDocument2 *Document = NULL;
    IWebBrowser2 *Browser = NULL;
    IHTMLWindow2 *Window = NULL;
    IDispatch *Dispatch = NULL;
    READYSTATE State = READYSTATE_UNINITIALIZED;
    WCHAR Folder[MAX_PATH], Path[MAX_PATH];
    WNDCLASSW Class = {0};
    BOOL Off = TRUE;
    HWND Frame, View;
    HANDLE File;
    DWORD Size;
    HRESULT hr;
    MSG Message;

    if (!Init || !Create)
    {
        skip("The control host is not available\n");
        return;
    }
    ok_hr(OleInitialize(NULL), S_OK);
    if (FAILED(CoCreateInstance(&CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, &IID_IUnknown, (void **)&Control)))
    {
        skip("No engine draws web pages\n");
        OleUninitialize();
        return;
    }
    IUnknown_Release(Control);
    Control = NULL;
    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = PageClass;
    ok(RegisterClassW(&Class) != 0, "RegisterClassW failed, error %lu\n", GetLastError());
    if (!RedrawOpen())
        return;
    GetTempPathW(ARRAYSIZE(Folder), Folder);
    wsprintfW(Path, L"%swebpage.htm", Folder);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE && WriteFile(File, Page, sizeof(Page) - 1, &Size, NULL), "The page could not be written\n");
    CloseHandle(File);

    Frame = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, PageClass, L"web page",
                            WS_POPUP | WS_CLIPCHILDREN, 80, 70, 520, 340, NULL, NULL, Class.hInstance, NULL);
    ok(Frame != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    DwmSetWindowAttribute(Frame, DWMWA_TRANSITIONS_FORCEDISABLED, &Off, sizeof(Off));
    Init();
    hr = Create(Path, Frame, NULL, &Container, &Control, &IID_NULL, NULL);
    ok(hr == S_OK && Control != NULL, "The browser could not be created, hr %#lx\n", hr);
    if (FAILED(hr) || !Control || FAILED(IUnknown_QueryInterface(Control, &IID_IWebBrowser2, (void **)&Browser)))
        goto Done;
    ShowWindow(Frame, SW_SHOWNOACTIVATE);
    while (SUCCEEDED(IWebBrowser2_get_ReadyState(Browser, &State)) && State != READYSTATE_COMPLETE &&
           GetMessageW(&Message, NULL, 0, 0))
    {
        TranslateMessage(&Message);
        DispatchMessageW(&Message);
    }
    if (GetModuleHandleW(L"lntweb.dll") == NULL)
    {
        skip("No engine draws web pages\n");
        goto Done;
    }
    hr = IWebBrowser2_get_Document(Browser, &Dispatch);
    ok(hr == S_OK && Dispatch != NULL, "The page has no document, hr %#lx\n", hr);
    if (!Dispatch || FAILED(IDispatch_QueryInterface(Dispatch, &IID_IHTMLDocument2, (void **)&Document)) ||
        FAILED(IHTMLDocument2_get_parentWindow(Document, &Window)))
        goto Done;
    View = PageWindow(Frame);
    ok(View != NULL, "The page has no window\n");
    if (View)
        TestPage(Window, Frame, View);

Done:
    if (Window)
        IHTMLWindow2_Release(Window);
    if (Document)
        IHTMLDocument2_Release(Document);
    if (Dispatch)
        IDispatch_Release(Dispatch);
    if (Browser)
        IWebBrowser2_Release(Browser);
    if (Control)
        IUnknown_Release(Control);
    if (Container)
        IUnknown_Release(Container);
    if (Frame)
        DestroyWindow(Frame);
    RedrawCheck("web page", "closed");
    DeleteFileW(Path);
    RedrawClose();
    OleUninitialize();
}
