/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Event listener methods that each document mode has
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <mshtml.h>
#include <strsafe.h>

static const INT Modes[] = { 5, 7, 8, 9, 10, 11 };

static const struct
{
    const char *Expression;
    const WCHAR *Results[_countof(Modes)];
} Questions[] =
{
    { "typeof document.addEventListener",
      { L"undefined", L"undefined", L"undefined", L"function", L"function", L"function" } },
    { "typeof document.removeEventListener",
      { L"undefined", L"undefined", L"undefined", L"function", L"function", L"function" } },
    { "typeof document.dispatchEvent",
      { L"undefined", L"undefined", L"undefined", L"function", L"function", L"function" } },
    { "typeof document.attachEvent",
      { L"object", L"object", L"object", L"function", L"function", L"undefined" } },
    { "typeof document.detachEvent",
      { L"object", L"object", L"object", L"function", L"function", L"undefined" } },
    { "typeof window.addEventListener",
      { L"undefined", L"undefined", L"undefined", L"function", L"function", L"function" } },
    { "typeof window.removeEventListener",
      { L"undefined", L"undefined", L"undefined", L"function", L"function", L"function" } },
    { "typeof window.dispatchEvent",
      { L"undefined", L"undefined", L"undefined", L"function", L"function", L"function" } },
    { "typeof window.attachEvent",
      { L"object", L"object", L"object", L"function", L"function", L"undefined" } },
    { "typeof window.detachEvent",
      { L"object", L"object", L"object", L"function", L"function", L"undefined" } },
    { "typeof document.body.addEventListener",
      { L"undefined", L"undefined", L"undefined", L"function", L"function", L"function" } },
    { "typeof document.body.removeEventListener",
      { L"undefined", L"undefined", L"undefined", L"function", L"function", L"function" } },
    { "typeof document.body.dispatchEvent",
      { L"undefined", L"undefined", L"undefined", L"function", L"function", L"function" } },
    { "typeof document.body.attachEvent",
      { L"object", L"object", L"object", L"function", L"function", L"undefined" } },
    { "typeof document.body.detachEvent",
      { L"object", L"object", L"object", L"function", L"function", L"undefined" } },
    { "typeof document.getElementById(\"a\").addEventListener",
      { L"undefined", L"undefined", L"undefined", L"function", L"function", L"function" } },
    { "typeof document.getElementById(\"a\").removeEventListener",
      { L"undefined", L"undefined", L"undefined", L"function", L"function", L"function" } },
    { "typeof document.getElementById(\"a\").dispatchEvent",
      { L"undefined", L"undefined", L"undefined", L"function", L"function", L"function" } },
    { "typeof document.getElementById(\"a\").attachEvent",
      { L"object", L"object", L"object", L"function", L"function", L"undefined" } },
    { "typeof document.getElementById(\"a\").detachEvent",
      { L"object", L"object", L"object", L"function", L"function", L"undefined" } },
    { "typeof document.createElement(\"p\").addEventListener",
      { L"undefined", L"undefined", L"undefined", L"function", L"function", L"function" } },
    { "typeof document.createElement(\"p\").removeEventListener",
      { L"undefined", L"undefined", L"undefined", L"function", L"function", L"function" } },
    { "typeof document.createElement(\"p\").dispatchEvent",
      { L"undefined", L"undefined", L"undefined", L"function", L"function", L"function" } },
    { "typeof document.createElement(\"p\").attachEvent",
      { L"object", L"object", L"object", L"function", L"function", L"undefined" } },
    { "typeof document.createElement(\"p\").detachEvent",
      { L"object", L"object", L"object", L"function", L"function", L"undefined" } },
    { "typeof document.getElementById(\"f\").addEventListener",
      { L"undefined", L"undefined", L"undefined", L"function", L"function", L"function" } },
    { "typeof document.getElementById(\"f\").removeEventListener",
      { L"undefined", L"undefined", L"undefined", L"function", L"function", L"function" } },
    { "typeof document.getElementById(\"f\").dispatchEvent",
      { L"undefined", L"undefined", L"undefined", L"function", L"function", L"function" } },
    { "typeof document.getElementById(\"f\").attachEvent",
      { L"object", L"object", L"object", L"function", L"function", L"undefined" } },
    { "typeof document.getElementById(\"f\").detachEvent",
      { L"object", L"object", L"object", L"function", L"function", L"undefined" } },
    { "\"addEventListener\" in document",
      { L"false", L"false", L"false", L"true", L"true", L"true" } },
    { "\"addEventListener\" in window",
      { L"false", L"false", L"false", L"true", L"true", L"true" } },
    { "\"addEventListener\" in document.body",
      { L"false", L"false", L"false", L"true", L"true", L"true" } },
    { "!!document.addEventListener",
      { L"false", L"false", L"false", L"true", L"true", L"true" } },
    { "!!document.attachEvent",
      { L"true", L"true", L"true", L"true", L"true", L"false" } },
    { "(function(){var n=0,b=document.getElementById(\"b\");if(b.attachEvent)b.attachEvent(\"onclick\",function(){n++;});b.click();return n;})()",
      { L"1", L"1", L"1", L"1", L"1", L"0" } },
    { "(function(){var n=0,b=document.getElementById(\"b\");if(b.addEventListener)b.addEventListener(\"click\",function(){n++;},false);b.click();return n;})()",
      { L"0", L"0", L"0", L"1", L"1", L"1" } },
};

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

static void TestMode(UINT Mode)
{
    static CHAR Page[16384];
    CHAR Text[512];
    WCHAR *Next, *Result;
    BSTR Title;
    UINT i;

    StringCchPrintfA(Page, _countof(Page),
                     "<!DOCTYPE html><html><head><meta http-equiv=\"X-UA-Compatible\" content=\"IE=%d\">"
                     "</head><body>"
                     "<div id=\"a\">x</div><form id=\"f\"></form><button id=\"b\">y</button>"
                     "<script>var r=[];function ask(f){var v;try{v=f();}catch(e){v='failed';}r.push(String(v));}"
                     "window.onload=function(){setTimeout(function(){", Modes[Mode]);
    for (i = 0; i < _countof(Questions); i++)
    {
        StringCchPrintfA(Text, _countof(Text), "ask(function(){return %s;});", Questions[i].Expression);
        StringCchCatA(Page, _countof(Page), Text);
    }
    StringCchCatA(Page, _countof(Page), "document.title='done|'+r.join('|');},20);};</script></body></html>");
    ok(WriteFileText("p.html", Page), "The page was not written\n");
    Title = LoadPage();
    Next = Title ? wcschr(Title, L'|') : NULL;
    ok(Next != NULL, "Mode %d: the page did not answer\n", Modes[Mode]);
    for (i = 0; i < _countof(Questions); i++)
    {
        Result = Next ? Next + 1 : NULL;
        Next = Result ? wcschr(Result, L'|') : NULL;
        if (Next)
            *Next = UNICODE_NULL;
        ok(Result && !wcscmp(Result, Questions[i].Results[Mode]), "Mode %d, %s: got '%ls', expected '%ls'\n", Modes[Mode],
           Questions[i].Expression, Result ? Result : L"(null)", Questions[i].Results[Mode]);
    }
    SysFreeString(Title);
}

START_TEST(ListenerMethods)
{
    UINT i;

    CoInitialize(NULL);
    GetTempPathA(_countof(Folder), Folder);
    StringCchCatA(Folder, _countof(Folder), "listenermethods");
    CreateDirectoryA(Folder, NULL);
    for (i = 0; i < _countof(Modes); i++)
        TestMode(i);
    DeleteFileNamed("p.html");
    RemoveDirectoryA(Folder);
    CoUninitialize();
}
