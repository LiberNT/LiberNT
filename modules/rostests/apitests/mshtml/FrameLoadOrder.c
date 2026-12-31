/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Load order of a page with a local frame, and access between the two
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <mshtml.h>
#include <strsafe.h>

static const INT Modes[] = { 5, 8, 9, 11 };

static CHAR Folder[MAX_PATH];

static BOOL WriteFileText(const char *Name, const char *Text)
{
    CHAR Path[MAX_PATH];
    HANDLE File;
    DWORD Written = 0;
    BOOL Result;

    StringCchPrintfA(Path, _countof(Path), "%s\\%s", Folder, Name);
    File = CreateFileA(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Result = WriteFile(File, Text, (DWORD)strlen(Text), &Written, NULL) && Written == strlen(Text);
    CloseHandle(File);
    return Result;
}

static void DeleteFileNamed(const char *Name)
{
    CHAR Path[MAX_PATH];

    StringCchPrintfA(Path, _countof(Path), "%s\\%s", Folder, Name);
    DeleteFileA(Path);
}

static BSTR LoadPage(void)
{
    IHTMLDocument2 *Document = NULL;
    IPersistMoniker *Persist = NULL;
    IMoniker *Moniker = NULL;
    IBindCtx *Context = NULL;
    WCHAR Url[MAX_PATH + 32];
    BSTR Result = NULL;
    MSG Message;
    DWORD Start = GetTickCount();

    StringCchPrintfW(Url, _countof(Url), L"file:///%S\\p.html", Folder);
    if (SUCCEEDED(CoCreateInstance(&CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, &IID_IHTMLDocument2, (VOID **)&Document)) &&
        SUCCEEDED(IHTMLDocument2_QueryInterface(Document, &IID_IPersistMoniker, (VOID **)&Persist)) &&
        SUCCEEDED(CreateURLMoniker(NULL, Url, &Moniker)) && SUCCEEDED(CreateBindCtx(0, &Context)) &&
        SUCCEEDED(IPersistMoniker_Load(Persist, FALSE, Moniker, Context, 0)))
    {
        while (GetTickCount() - Start < 20000)
        {
            while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
                DispatchMessageW(&Message);
            SysFreeString(Result);
            Result = NULL;
            if (SUCCEEDED(IHTMLDocument2_get_title(Document, &Result)) && Result && !wcsncmp(Result, L"done", 4))
                break;
            Sleep(5);
        }
    }
    if (Context)
        IBindCtx_Release(Context);
    if (Moniker)
        IMoniker_Release(Moniker);
    if (Persist)
        IPersistMoniker_Release(Persist);
    if (Document)
        IHTMLDocument2_Release(Document);
    return Result;
}

static INT Position(const WCHAR *List, const WCHAR *Event)
{
    const WCHAR *Found = List ? wcsstr(List, Event) : NULL;

    return Found ? (INT)(Found - List) : -1;
}

START_TEST(FrameLoadOrder)
{
    static const WCHAR *const Order[] =
    {
        L"|inner interactive|", L"|inner complete|", L"|inner load|", L"|frame load|", L"|page complete|", L"|page load|"
    };
    static const char Inner[] =
        "<!DOCTYPE html><html><head><script>function tell(s){try{parent.add('inner '+s);}catch(e){}}"
        "document.onreadystatechange=function(){tell(document.readyState);};</script></head>"
        "<body onload=\"tell('load')\"><p id=\"p\">text</p></body></html>";
    static CHAR Page[2048];
    BSTR Title;
    INT Last, Now;
    UINT i, k;

    CoInitialize(NULL);
    GetTempPathA(_countof(Folder), Folder);
    StringCchCatA(Folder, _countof(Folder), "frameloadorder");
    CreateDirectoryA(Folder, NULL);
    ok(WriteFileText("inner.html", Inner), "The inner page was not written\n");
    for (i = 0; i < _countof(Modes); i++)
    {
        StringCchPrintfA(Page, _countof(Page),
                         "<!DOCTYPE html><html><head><meta http-equiv=\"X-UA-Compatible\" content=\"IE=%d\">"
                         "<script>var list=[];function add(s){list.push(s);}"
                         "document.onreadystatechange=function(){add('page '+document.readyState);};"
                         "function end(){setTimeout(function(){try{add(window.frames[0].document.getElementById('p').innerText);}"
                         "catch(e){add('refused');}document.title='done|'+list.join('|')+'|';},300);}</script></head>"
                         "<body onload=\"add('page load');end()\"><iframe src=\"inner.html\" onload=\"add('frame load')\"></iframe></body></html>",
                         Modes[i]);
        ok(WriteFileText("p.html", Page), "The page was not written\n");
        Title = LoadPage();
        Last = 0;
        for (k = 0; k < _countof(Order); k++)
        {
            Now = Position(Title, Order[k]);
            ok(Now > Last, "Mode %d: '%ls' is missing or too early: %ls\n", Modes[i], Order[k], Title ? Title : L"(null)");
            Last = Now;
        }
        ok(Position(Title, L"|text|") > 0, "Mode %d: the page does not read its frame: %ls\n", Modes[i], Title ? Title : L"(null)");
        SysFreeString(Title);
    }
    DeleteFileNamed("inner.html");
    DeleteFileNamed("p.html");
    RemoveDirectoryA(Folder);
    CoUninitialize();
}
