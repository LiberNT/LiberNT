/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Spelling of the relation that makes a link a style sheet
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
    { "(function(){var p=document.getElementById(\"p0\");return (p.currentStyle||getComputedStyle(p,null)).fontSize;})()",
      { L"12pt", L"12pt", L"12pt", L"12pt", L"12pt", L"12pt" } },
    { "(function(){var p=document.getElementById(\"p1\");return (p.currentStyle||getComputedStyle(p,null)).fontSize;})()",
      { L"12pt", L"12pt", L"12pt", L"12pt", L"12pt", L"12pt" } },
    { "(function(){var p=document.getElementById(\"p2\");return (p.currentStyle||getComputedStyle(p,null)).fontSize;})()",
      { L"33px", L"33px", L"33px", L"33px", L"33px", L"33px" } },
    { "(function(){var p=document.getElementById(\"p3\");return (p.currentStyle||getComputedStyle(p,null)).fontSize;})()",
      { L"33px", L"33px", L"33px", L"33px", L"33px", L"33px" } },
    { "(function(){var p=document.getElementById(\"p4\");return (p.currentStyle||getComputedStyle(p,null)).fontSize;})()",
      { L"33px", L"33px", L"33px", L"33px", L"33px", L"33px" } },
    { "(function(){var p=document.getElementById(\"p5\");return (p.currentStyle||getComputedStyle(p,null)).fontSize;})()",
      { L"12pt", L"12pt", L"33px", L"33px", L"33px", L"33px" } },
    { "(function(){var p=document.getElementById(\"p6\");return (p.currentStyle||getComputedStyle(p,null)).fontSize;})()",
      { L"12pt", L"12pt", L"33px", L"33px", L"33px", L"33px" } },
    { "(function(){var p=document.getElementById(\"p7\");return (p.currentStyle||getComputedStyle(p,null)).fontSize;})()",
      { L"12pt", L"12pt", L"33px", L"33px", L"33px", L"33px" } },
    { "(function(){var p=document.getElementById(\"p8\");return (p.currentStyle||getComputedStyle(p,null)).fontSize;})()",
      { L"12pt", L"12pt", L"12pt", L"12pt", L"12pt", L"12pt" } },
    { "(function(){var p=document.getElementById(\"p9\");return (p.currentStyle||getComputedStyle(p,null)).fontSize;})()",
      { L"12pt", L"12pt", L"12pt", L"12pt", L"12pt", L"12pt" } },
    { "(function(){var p=document.getElementById(\"p10\");return (p.currentStyle||getComputedStyle(p,null)).fontSize;})()",
      { L"12pt", L"12pt", L"12pt", L"12pt", L"12pt", L"12pt" } },
    { "(function(){var p=document.getElementById(\"p11\");return (p.currentStyle||getComputedStyle(p,null)).fontSize;})()",
      { L"12pt", L"12pt", L"12pt", L"12pt", L"12pt", L"12pt" } },
    { "(function(){var p=document.getElementById(\"p12\");return (p.currentStyle||getComputedStyle(p,null)).fontSize;})()",
      { L"12pt", L"12pt", L"12pt", L"12pt", L"12pt", L"12pt" } },
    { "(function(){var p=document.getElementById(\"p13\");return (p.currentStyle||getComputedStyle(p,null)).fontSize;})()",
      { L"12pt", L"12pt", L"12pt", L"12pt", L"12pt", L"12pt" } },
    { "(function(){var p=document.getElementById(\"p14\");return (p.currentStyle||getComputedStyle(p,null)).fontSize;})()",
      { L"12pt", L"12pt", L"12pt", L"12pt", L"12pt", L"12pt" } },
    { "(function(){var p=document.getElementById(\"p15\");return (p.currentStyle||getComputedStyle(p,null)).fontSize;})()",
      { L"12pt", L"12pt", L"12pt", L"12pt", L"12pt", L"12pt" } },
    { "(function(){var p=document.getElementById(\"p16\");return (p.currentStyle||getComputedStyle(p,null)).fontSize;})()",
      { L"12pt", L"12pt", L"12pt", L"12pt", L"12pt", L"12pt" } },
    { "(function(){var p=document.getElementById(\"p17\");return (p.currentStyle||getComputedStyle(p,null)).fontSize;})()",
      { L"12pt", L"12pt", L"12pt", L"12pt", L"12pt", L"12pt" } },
    { "(function(){var p=document.getElementById(\"p18\");return (p.currentStyle||getComputedStyle(p,null)).fontSize;})()",
      { L"12pt", L"12pt", L"12pt", L"12pt", L"12pt", L"12pt" } },
    { "(function(){var p=document.getElementById(\"p19\");return (p.currentStyle||getComputedStyle(p,null)).fontSize;})()",
      { L"12pt", L"12pt", L"12pt", L"12pt", L"12pt", L"12pt" } },
    { "(function(){var p=document.getElementById(\"p20\");return (p.currentStyle||getComputedStyle(p,null)).fontSize;})()",
      { L"12pt", L"12pt", L"33px", L"33px", L"33px", L"33px" } },
    { "(function(){var p=document.getElementById(\"p21\");return (p.currentStyle||getComputedStyle(p,null)).fontSize;})()",
      { L"12pt", L"12pt", L"33px", L"33px", L"33px", L"33px" } },
    { "(function(){var p=document.getElementById(\"p22\");return (p.currentStyle||getComputedStyle(p,null)).fontSize;})()",
      { L"12pt", L"12pt", L"33px", L"33px", L"33px", L"33px" } },
    { "(function(){var p=document.getElementById(\"p23\");return (p.currentStyle||getComputedStyle(p,null)).fontSize;})()",
      { L"12pt", L"12pt", L"33px", L"33px", L"33px", L"33px" } },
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

    StringCchPrintfW(Url, _countof(Url), L"file:///%S\\p.html", Folder);
    if (SUCCEEDED(CoCreateInstance(&CLSID_HTMLDocument, NULL, CLSCTX_INPROC_SERVER, &IID_IHTMLDocument2, (VOID **)&Document)) &&
        SUCCEEDED(IHTMLDocument2_QueryInterface(Document, &IID_IPersistMoniker, (VOID **)&Persist)) &&
        SUCCEEDED(CreateURLMoniker(NULL, Url, &Moniker)) && SUCCEEDED(CreateBindCtx(0, &Context)) &&
        SUCCEEDED(IPersistMoniker_Load(Persist, FALSE, Moniker, Context, 0)))
    {
        for (;;)
        {
            SysFreeString(Result);
            Result = NULL;
            if (SUCCEEDED(IHTMLDocument2_get_title(Document, &Result)) && Result && !wcsncmp(Result, L"done", 4))
                break;
            if (GetMessageW(&Message, NULL, 0, 0) <= 0)
                break;
            DispatchMessageW(&Message);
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
                     "<link href=\"s0.css\" type=\"text/css\"><link rel=\"\" href=\"s1.css\" type=\"text/css\"><link rel=\"stylesheet\" href=\"s2.css\" type=\"text/css\"><link rel=\"STYLESHEET\" href=\"s3.css\" type=\"text/css\"><link rel=\"StyleSheet\" href=\"s4.css\" type=\"text/css\"><link rel=\" stylesheet \" href=\"s5.css\" type=\"text/css\"><link rel=\"stylesheet other\" href=\"s6.css\" type=\"text/css\"><link rel=\"other stylesheet\" href=\"s7.css\" type=\"text/css\"><link rel=\"other,stylesheet\" href=\"s8.css\" type=\"text/css\"><link rel=\"alternate stylesheet\" href=\"s9.css\" type=\"text/css\"><link rel=\"stylesheet alternate\" href=\"s10.css\" type=\"text/css\"><link rel=\"ALTERNATE StyleSheet\" href=\"s11.css\" type=\"text/css\"><link rel=\"alternate\" href=\"s12.css\" type=\"text/css\"><link rel=\"stylesheets\" href=\"s13.css\" type=\"text/css\"><link rel=\"text/css\" href=\"s14.css\" type=\"text/css\"><link rel=\"next\" href=\"s15.css\" type=\"text/css\">"
                     "<link rel=\"x&#160;stylesheet\" href=\"s16.css\" type=\"text/css\"><link rel=\"stylesheet&#160;other\" href=\"s17.css\" type=\"text/css\"><link rel=\"x&#8195;stylesheet\" href=\"s18.css\" type=\"text/css\"><link rel=\"stylesheet&#8195;other\" href=\"s19.css\" type=\"text/css\"><link rel=\"x&#9;stylesheet\" href=\"s20.css\" type=\"text/css\"><link rel=\"stylesheet&#12;other\" href=\"s21.css\" type=\"text/css\"><link rel=\"x&#13;stylesheet\" href=\"s22.css\" type=\"text/css\"><link rel=\"stylesheet&#10;other\" href=\"s23.css\" type=\"text/css\">"
                     "</head><body>"
                     "<p id=\"p0\">x</p><p id=\"p1\">x</p><p id=\"p2\">x</p><p id=\"p3\">x</p><p id=\"p4\">x</p><p id=\"p5\">x</p><p id=\"p6\">x</p><p id=\"p7\">x</p><p id=\"p8\">x</p><p id=\"p9\">x</p><p id=\"p10\">x</p><p id=\"p11\">x</p><p id=\"p12\">x</p><p id=\"p13\">x</p><p id=\"p14\">x</p><p id=\"p15\">x</p>"
                     "<p id=\"p16\">x</p><p id=\"p17\">x</p><p id=\"p18\">x</p><p id=\"p19\">x</p><p id=\"p20\">x</p><p id=\"p21\">x</p><p id=\"p22\">x</p><p id=\"p23\">x</p>"
                     "<script>var r=[];function ask(f){var v;try{v=f();}catch(e){v='failed';}r.push(String(v));}"
                     "window.onload=function(){", Modes[Mode]);
    for (i = 0; i < _countof(Questions); i++)
    {
        StringCchPrintfA(Text, _countof(Text), "ask(function(){return %s;});", Questions[i].Expression);
        StringCchCatA(Page, _countof(Page), Text);
    }
    StringCchCatA(Page, _countof(Page), "document.title='done|'+r.join('|');};</script></body></html>");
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

START_TEST(StylesheetRelation)
{
    CHAR Name[16], Text[64];
    UINT i;

    CoInitialize(NULL);
    GetTempPathA(_countof(Folder), Folder);
    StringCchCatA(Folder, _countof(Folder), "stylesheetrelation");
    CreateDirectoryA(Folder, NULL);
    for (i = 0; i < _countof(Questions); i++)
    {
        StringCchPrintfA(Name, _countof(Name), "s%u.css", i);
        StringCchPrintfA(Text, _countof(Text), "#p%u { font-size: 33px; }", i);
        ok(WriteFileText(Name, Text), "%s was not written\n", Name);
    }
    for (i = 0; i < _countof(Modes); i++)
        TestMode(i);
    for (i = 0; i < _countof(Questions); i++)
    {
        StringCchPrintfA(Name, _countof(Name), "s%u.css", i);
        DeleteFileNamed(Name);
    }
    DeleteFileNamed("p.html");
    RemoveDirectoryA(Folder);
    CoUninitialize();
}
