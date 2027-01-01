/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Attribute names of a page that are not written in lower case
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

typedef struct
{
    const char *Expression;
    const WCHAR *Results[_countof(Modes)];
} QUESTION;

static const QUESTION Questions[] =
{
    { "(function(){var s=[],i,l=document.getElementById(\"a\").attributes;for(i=0;i<l.length;i++)if(l[i].specified)s.push(l[i].name);return s.sort().join(\",\");})()",
      { L"CUSTOM,class,id,mixedCase,onclick,style,title", L"CUSTOM,class,id,mixedCase,onclick,style,title", L"CUSTOM,class,id,mixedCase,onclick,style,title", L"CUSTOM,class,id,mixedCase,onclick,style,title", L"class,custom,id,mixedcase,onclick,style,title", L"class,custom,id,mixedcase,onclick,style,title" } },
    { "document.getElementById(\"a\").id",
      { L"a", L"a", L"a", L"a", L"a", L"a" } },
    { "document.getElementById(\"a\").title",
      { L"t", L"t", L"t", L"t", L"t", L"t" } },
    { "document.getElementById(\"a\").className",
      { L"k", L"k", L"k", L"k", L"k", L"k" } },
    { "document.getElementById(\"a\").style.color",
      { L"red", L"red", L"red", L"red", L"red", L"red" } },
    { "document.getElementById(\"a\").getAttribute(\"title\")",
      { L"t", L"t", L"t", L"t", L"t", L"t" } },
    { "document.getElementById(\"a\").getAttribute(\"TITLE\")",
      { L"t", L"t", L"t", L"t", L"t", L"t" } },
    { "document.getElementById(\"a\").getAttribute(\"custom\")",
      { L"c", L"c", L"c", L"c", L"c", L"c" } },
    { "document.getElementById(\"a\").getAttribute(\"CUSTOM\")",
      { L"c", L"c", L"c", L"c", L"c", L"c" } },
    { "document.getElementById(\"a\").getAttribute(\"mixedcase\")",
      { L"m", L"m", L"m", L"m", L"m", L"m" } },
    { "document.getElementById(\"a\").getAttribute(\"mixedCase\")",
      { L"m", L"m", L"m", L"m", L"m", L"m" } },
    { "!!document.getElementById(\"a\").getAttributeNode(\"custom\")",
      { L"true", L"true", L"true", L"true", L"true", L"true" } },
    { "!!document.getElementById(\"a\").getAttributeNode(\"CUSTOM\")",
      { L"true", L"true", L"true", L"true", L"true", L"true" } },
    { "document.documentMode<8||!!document.querySelector(\"[custom]\")",
      { L"true", L"true", L"true", L"true", L"true", L"true" } },
    { "document.documentMode<8||!!document.querySelector(\"[CUSTOM]\")",
      { L"true", L"true", L"true", L"true", L"true", L"true" } },
    { "document.documentMode<8||!!document.querySelector(\"[mixedCase]\")",
      { L"true", L"true", L"true", L"true", L"true", L"true" } },
    { "(function(){window.hit=0;document.getElementById(\"a\").click();return window.hit;})()",
      { L"1", L"1", L"1", L"1", L"1", L"1" } },
    { "(function(){var i=document.getElementById(\"i\");return i.type+i.checked+i.value;})()",
      { L"checkboxtruev", L"checkboxtruev", L"checkboxtruev", L"checkboxtruev", L"checkboxtruev", L"checkboxtruev" } },
    { "(function(){var p=document.getElementById(\"p\");return document.documentMode<7?\"\":(p.currentStyle||getComputedStyle(p,null)).fontSize;})()",
      { L"", L"33px", L"33px", L"33px", L"33px", L"33px" } },
    { "(function(){var t=document.getElementById(\"a\").outerHTML;return /CUSTOM=/.test(t)+\",\"+/mixedCase=/.test(t)+\",\"+/custom=/.test(t);})()",
      { L"true,true,false", L"true,true,false", L"true,true,false", L"true,true,false", L"false,false,true", L"false,false,true" } },
    { "(function(){var e=document.getElementById(\"a\");e.setAttribute(\"NewName\",\"1\");var r=e.getAttribute(\"newname\");e.removeAttribute(\"newNAME\");return r+\",\"+e.getAttribute(\"NewName\");})()",
      { L"1,1", L"1,1", L"1,null", L"1,null", L"1,null", L"1,null" } },
    { "(function(){var d=document.createElement(\"div\");d.innerHTML=\"<b TITLE=q OWN=w>z</b>\";var b=d.firstChild;return b.title+\",\"+b.getAttribute(\"own\")+\",\"+b.getAttribute(\"OWN\");})()",
      { L"q,w,w", L"q,w,w", L"q,w,w", L"q,w,w", L"q,w,w", L"q,w,w" } },
};

/* A page without upper case tags: a quoted > before the name, and names that are asked for before they are listed */
static const QUESTION OrderQuestions[] =
{
    { "names(\"a\")",
      { L"CUSTOM,id,title", L"CUSTOM,id,title", L"CUSTOM,id,title", L"CUSTOM,id,title", L"custom,id,title", L"custom,id,title" } },
    { "document.getElementById(\"a\").getAttributeNode(\"custom\").name",
      { L"CUSTOM", L"CUSTOM", L"CUSTOM", L"CUSTOM", L"custom", L"custom" } },
    { "names(\"a\")",
      { L"CUSTOM,id,title", L"CUSTOM,id,title", L"CUSTOM,id,title", L"CUSTOM,id,title", L"custom,id,title", L"custom,id,title" } },
    { "document.getElementById(\"b\").getAttributeNode(\"custom\").name",
      { L"custom", L"custom", L"custom", L"custom", L"custom", L"custom" } },
    { "names(\"b\")",
      { L"custom,id,title", L"custom,id,title", L"custom,id,title", L"custom,id,title", L"custom,id,title", L"custom,id,title" } },
    { "document.getElementById(\"c\").getAttribute(\"custom\")",
      { L"c", L"c", L"c", L"c", L"c", L"c" } },
    { "document.getElementById(\"c\").getAttribute(\"CUSTOM\")",
      { L"c", L"c", L"c", L"c", L"c", L"c" } },
    { "document.getElementById(\"c\").getAttributeNode(\"custom\").name",
      { L"custom", L"custom", L"custom", L"custom", L"custom", L"custom" } },
    { "names(\"c\")",
      { L"custom,id,title", L"custom,id,title", L"custom,id,title", L"custom,id,title", L"custom,id,title", L"custom,id,title" } },
    { "document.getElementById(\"c\").getAttributeNode(\"CUSTOM\").name",
      { L"custom", L"custom", L"custom", L"custom", L"custom", L"custom" } },
    { "/custom=/i.exec(document.getElementById(\"c\").outerHTML)[0]",
      { L"CUSTOM=", L"CUSTOM=", L"CUSTOM=", L"CUSTOM=", L"custom=", L"custom=" } },
    { "document.getElementById(\"d\").getAttributeNode(\"CUSTOM\").name",
      { L"CUSTOM", L"CUSTOM", L"CUSTOM", L"CUSTOM", L"CUSTOM", L"CUSTOM" } },
    { "names(\"d\")",
      { L"CUSTOM,id,title", L"CUSTOM,id,title", L"CUSTOM,id,title", L"CUSTOM,id,title", L"CUSTOM,id,title", L"CUSTOM,id,title" } },
    { "document.getElementById(\"d\").getAttributeNode(\"custom\").name",
      { L"CUSTOM", L"CUSTOM", L"CUSTOM", L"CUSTOM", L"CUSTOM", L"CUSTOM" } },
    { "/custom=/i.exec(document.getElementById(\"d\").outerHTML)[0]",
      { L"CUSTOM=", L"CUSTOM=", L"CUSTOM=", L"CUSTOM=", L"custom=", L"custom=" } },
    { "document.getElementById(\"e\").getAttributeNode(\"mixedcase\").name",
      { L"mixedcase", L"mixedcase", L"mixedcase", L"mixedcase", L"mixedcase", L"mixedcase" } },
    { "names(\"e\")",
      { L"CUSTOM,id,mixedcase", L"CUSTOM,id,mixedcase", L"CUSTOM,id,mixedcase", L"CUSTOM,id,mixedcase", L"custom,id,mixedcase", L"custom,id,mixedcase" } },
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

static void TestMode(UINT Mode, const char *Body, const QUESTION *Questions, UINT Count)
{
    static CHAR Page[16384];
    CHAR Text[512];
    WCHAR *Next, *Result;
    BSTR Title;
    UINT i;

    StringCchPrintfA(Page, _countof(Page),
                     "<!DOCTYPE html><html><head><meta http-equiv=\"X-UA-Compatible\" content=\"IE=%d\">"
                     "<style>[title=\"t2\"]{font-size:33px}</style>"
                     "</head><body>"
                     "%s"
                     "<script>var r=[];function ask(f){var v;try{v=f();}catch(e){v='failed';}r.push(String(v));}"
                     "window.onload=function(){", Modes[Mode], Body);
    for (i = 0; i < Count; i++)
    {
        StringCchPrintfA(Text, _countof(Text), "ask(function(){return %s;});", Questions[i].Expression);
        StringCchCatA(Page, _countof(Page), Text);
    }
    StringCchCatA(Page, _countof(Page), "document.title='done|'+r.join('|');};</script></body></html>");
    ok(WriteFileText("p.html", Page), "The page was not written\n");
    Title = LoadPage();
    Next = Title ? wcschr(Title, L'|') : NULL;
    ok(Next != NULL, "Mode %d: the page did not answer\n", Modes[Mode]);
    for (i = 0; i < Count; i++)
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

START_TEST(AttributeNameCase)
{
    UINT i;

    CoInitialize(NULL);
    GetTempPathA(_countof(Folder), Folder);
    StringCchCatA(Folder, _countof(Folder), "attributenamecase");
    CreateDirectoryA(Folder, NULL);
    for (i = 0; i < _countof(Modes); i++)
    {
        TestMode(i, "<DIV ID=\"a\" TITLE=\"t\" CUSTOM=\"c\" mixedCase=\"m\" ONCLICK=\"window.hit=1\" STYLE=\"color:red\" CLASS=\"k\">x</DIV><P TITLE=\"t2\" ID=\"p\">y</P><INPUT TYPE=\"checkbox\" CHECKED VALUE=\"v\" ID=\"i\">", Questions, _countof(Questions));
        TestMode(i, "<div id=\"a\" title=\"x>y\" CUSTOM=\"c\">x</div><div id=\"b\" title=\"x>y\" CUSTOM=\"c\">x</div><div id=\"c\" title=\"x-y\" CUSTOM=\"c\">x</div><div id=\"d\" title=\"x>y\" CUSTOM=\"c\">x</div><div id=\"e\" CUSTOM=\"c\" mixedCase=\"m\">x</div><script>function names(id){var s=[],i,l=document.getElementById(id).attributes;for(i=0;i<l.length;i++)if(l[i].specified)s.push(l[i].name);return s.sort().join(\",\");}</script>", OrderQuestions, _countof(OrderQuestions));
    }
    DeleteFileNamed("p.html");
    RemoveDirectoryA(Folder);
    CoUninitialize();
}
