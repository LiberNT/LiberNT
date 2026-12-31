/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Document mode that a document type and an X-UA-Compatible line give
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <mshtml.h>
#include <strsafe.h>

/* The mode without an X-UA-Compatible line, and with IE=EmulateIE9 (0: not tested) */
static const struct
{
    const char *Start;
    INT Mode;
    INT Emulated;
} DocumentTypes[] =
{
    { "", 5, 5 },
    { "<!DOCTYPE html>", 7, 9 },
    { "<!DOCTYPE html SYSTEM \"about:legacy-compat\">", 7, 9 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 4.01//EN\">", 7, 9 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 4.01//EN\" \"http://www.w3.org/TR/html4/strict.dtd\">", 7, 9 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 4.01 Transitional//EN\">", 5, 5 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 4.01 Transitional//EN\" \"http://www.w3.org/TR/html4/loose.dtd\">", 7, 9 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 4.01 Frameset//EN\">", 5, 5 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 4.01 Frameset//EN\" \"http://www.w3.org/TR/html4/frameset.dtd\">", 7, 9 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 4.0//EN\">", 7, 9 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 4.0//EN\" \"http://www.w3.org/TR/REC-html40/strict.dtd\">", 7, 9 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 4.0 Transitional//EN\">", 5, 5 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 4.0 Transitional//EN\" \"http://www.w3.org/TR/REC-html40/loose.dtd\">", 7, 9 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 4.0 Frameset//EN\">", 5, 5 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 4.0 Frameset//EN\" \"http://www.w3.org/TR/REC-html40/frameset.dtd\">", 7, 9 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 3.2//EN\">", 5, 5 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 3.2 Final//EN\">", 5, 5 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 3.2//EN\" \"http://x/y.dtd\">", 5, 5 },
    { "<!DOCTYPE HTML PUBLIC \"-//IETF//DTD HTML//EN\">", 5, 5 },
    { "<!DOCTYPE html PUBLIC \"-//W3C//DTD XHTML 1.0 Strict//EN\" \"http://www.w3.org/TR/xhtml1/DTD/xhtml1-strict.dtd\">", 7, 9 },
    { "<!DOCTYPE html PUBLIC \"-//W3C//DTD XHTML 1.0 Transitional//EN\" \"http://www.w3.org/TR/xhtml1/DTD/xhtml1-transitional.dtd\">", 7, 9 },
    { "<!DOCTYPE html PUBLIC \"-//W3C//DTD XHTML 1.0 Transitional//EN\">", 7, 9 },
    { "<!DOCTYPE html PUBLIC \"-//W3C//DTD XHTML 1.0 Frameset//EN\" \"http://www.w3.org/TR/xhtml1/DTD/xhtml1-frameset.dtd\">", 7, 9 },
    { "<!DOCTYPE html PUBLIC \"-//W3C//DTD XHTML 1.0 Frameset//EN\">", 7, 9 },
    { "<!DOCTYPE html PUBLIC \"-//W3C//DTD XHTML 1.1//EN\" \"http://www.w3.org/TR/xhtml11/DTD/xhtml11.dtd\">", 7, 9 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML//EN\">", 5, 5 },
    { "<!DOCTYPE HTML PUBLIC \"foo\">", 7, 9 },
    { "<!DOCTYPE HTML PUBLIC \"foo\" \"http://x/\">", 7, 9 },
    { "<!DOCTYPE HTML SYSTEM \"http://x/\">", 7, 9 },
    { "<!DOCTYPE foo>", 7, 9 },
    { "<!DOCTYPE HTML PUBLIC \"-//IETF//DTD HTML Strict//EN\">", 7, 9 },
    { "<!doctype html public \"-//w3c//dtd html 4.01 transitional//en\">", 5, 5 },
    { "<!-- c --><!DOCTYPE html>", 5, 5 },
    { "<?xml version=\"1.0\"?><!-- c --><!DOCTYPE html>", 5, 5 },
    { "x<!DOCTYPE html>", 5, 5 },
    { "<!DOCTYPE HTML PUBLIC \"-//Netscape Comm. Corp.//DTD HTML//EN\">", 5, 5 },
    { "<!DOCTYPE HTML PUBLIC \"-//Microsoft//DTD Internet Explorer 3.0 HTML//EN\">", 7, 9 },
    { "<!DOCTYPE HTML PUBLIC \"ISO/IEC 15445:2000//DTD HTML//EN\">", 5, 5 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 2.0//EN\">", 5, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 2.0//EN\" \"http://x/\">", 5, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 3.0//EN\">", 5, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 3.0//EN\" \"http://x/\">", 5, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 3.2 Draft//EN\">", 5, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 3.2 Draft//EN\" \"http://x/\">", 5, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 3.2 Strict//EN\">", 5, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 3.2 Strict//EN\" \"http://x/\">", 5, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//IETF//DTD HTML 2.0//EN\">", 5, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//IETF//DTD HTML 2.0//EN\" \"http://x/\">", 5, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//IETF//DTD HTML 2.0 Strict//EN\">", 5, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//IETF//DTD HTML 2.0 Strict//EN\" \"http://x/\">", 5, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//IETF//DTD HTML 3//EN\">", 5, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//IETF//DTD HTML 3//EN\" \"http://x/\">", 5, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//IETF//DTD HTML Level 1//EN\">", 7, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//IETF//DTD HTML Level 1//EN\" \"http://x/\">", 7, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//IETF//DTD HTML 2.0 Level 1//EN\">", 5, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//IETF//DTD HTML 2.0 Level 1//EN\" \"http://x/\">", 5, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 4.01 Foo//EN\">", 7, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 4.01 Foo//EN\" \"http://x/\">", 7, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 4.1 Transitional//EN\">", 5, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 4.1 Transitional//EN\" \"http://x/\">", 7, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 5.0 Transitional//EN\">", 7, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 5.0 Transitional//EN\" \"http://x/\">", 7, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 5.0//EN\">", 7, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 5.0//EN\" \"http://x/\">", 7, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 4 Transitional//EN\">", 5, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 4 Transitional//EN\" \"http://x/\">", 7, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 4//EN\">", 5, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 4//EN\" \"http://x/\">", 7, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//Foo//DTD HTML 4.0 Transitional//EN\">", 5, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//Foo//DTD HTML 4.0 Transitional//EN\" \"http://x/\">", 7, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//Foo//DTD HTML 3.2//EN\">", 5, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//Foo//DTD HTML 3.2//EN\" \"http://x/\">", 5, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//Foo//DTD HTML//EN\">", 5, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//Foo//DTD HTML//EN\" \"http://x/\">", 5, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML Foo//EN\">", 7, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML Foo//EN\" \"http://x/\">", 7, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML4 Transitional//EN\">", 7, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML4 Transitional//EN\" \"http://x/\">", 7, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD W3 HTML//EN\">", 5, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD W3 HTML//EN\" \"http://x/\">", 5, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD W3 HTML 3.0//EN\">", 5, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD W3 HTML 3.0//EN\" \"http://x/\">", 5, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//AS//DTD HTML 3.0 asWedit + extensions//EN\">", 5, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//AS//DTD HTML 3.0 asWedit + extensions//EN\" \"http://x/\">", 5, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//Netscape Comm. Corp.//DTD Strict HTML//EN\">", 7, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//Netscape Comm. Corp.//DTD Strict HTML//EN\" \"http://x/\">", 7, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3O//DTD W3 HTML 3.0//EN//\">", 5, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3O//DTD W3 HTML 3.0//EN//\" \"http://x/\">", 5, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//SoftQuad//DTD HoTMetaL PRO 4.0::19971010::extensions to HTML 4.0//EN\">", 5, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//SoftQuad//DTD HoTMetaL PRO 4.0::19971010::extensions to HTML 4.0//EN\" \"http://x/\">", 5, 0 },
    { "<!DOCTYPE HTML PUBLIC \"HTML\">", 7, 0 },
    { "<!DOCTYPE HTML PUBLIC \"HTML\" \"http://x/\">", 7, 0 },
    { "<!DOCTYPE HTML PUBLIC \"html 3.2\">", 7, 0 },
    { "<!DOCTYPE HTML PUBLIC \"html 3.2\" \"http://x/\">", 7, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD  HTML 4.0  Transitional//EN\">", 5, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 4.0 Transitional\">", 7, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 4.0 Transitional\" \"http://x/\">", 7, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 4.0 Transitional//FR\">", 5, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 4.0 Transitional//FR\" \"http://x/\">", 7, 0 },
    { "<!DOCTYPE HTML PUBLIC \"DTD HTML 4.0 Transitional\">", 7, 0 },
    { "<!DOCTYPE HTML PUBLIC \"DTD HTML 4.0 Transitional\" \"http://x/\">", 7, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 4.01 Transitional Foo//EN\">", 7, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 4.01 Transitional Foo//EN\" \"http://x/\">", 7, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 4.01 Foo Transitional//EN\">", 5, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 4.01 Foo Transitional//EN\" \"http://x/\">", 7, 0 },
    { "<!DOCTYPE HTML PUBLIC \"\">", 7, 0 },
    { "<!DOCTYPE HTML PUBLIC \"\" \"http://x/\">", 7, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD XHTML 1.0 Transitional//EN\">", 7, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD XHTML 1.0 Transitional//EN\" \"http://x/\">", 7, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 4.0 Final//EN\">", 7, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 4.0 Final//EN\" \"http://x/\">", 7, 0 },
    { "<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 4.0 Transitional//EN\" \"\">", 5, 0 },
    { "<!DOCTYPE HTML PUBLIC '-//W3C//DTD HTML 4.0 Transitional//EN'>", 5, 0 },
};

static const struct
{
    const char *Head;
    const char *Body;
    INT Mode;
} CompatibleLines[] =
{
    { "<meta http-equiv=\"X-UA-Compatible\" content=\"IE=8\">",
      "", 8 },
    { "<title>a</title><meta http-equiv=\"X-UA-Compatible\" content=\"IE=8\">",
      "", 8 },
    { "<script></script><meta http-equiv=\"X-UA-Compatible\" content=\"IE=8\">",
      "", 7 },
    { "<script src=\"none.js\"></script><meta http-equiv=\"X-UA-Compatible\" content=\"IE=8\">",
      "", 7 },
    { "<script type=\"text/plain\">a</script><meta http-equiv=\"X-UA-Compatible\" content=\"IE=8\">",
      "", 7 },
    { "<style>a{}</style><meta http-equiv=\"X-UA-Compatible\" content=\"IE=8\">",
      "", 8 },
    { "<link rel=\"stylesheet\" href=\"n.css\"><meta http-equiv=\"X-UA-Compatible\" content=\"IE=8\">",
      "", 8 },
    { "<base href=\"http://x/\"><meta http-equiv=\"X-UA-Compatible\" content=\"IE=8\">",
      "", 8 },
    { "<meta name=\"a\" content=\"b\"><meta http-equiv=\"X-UA-Compatible\" content=\"IE=8\">",
      "", 8 },
    { "<!-- a --><meta http-equiv=\"X-UA-Compatible\" content=\"IE=8\">",
      "", 8 },
    { "<!--[if IE]><meta name=\"q\"><![endif]--><meta http-equiv=\"X-UA-Compatible\" content=\"IE=8\">",
      "", 8 },
    { "<!--[if IE]><script>1</script><![endif]--><meta http-equiv=\"X-UA-Compatible\" content=\"IE=8\">",
      "", 8 },
    { "<object></object><meta http-equiv=\"X-UA-Compatible\" content=\"IE=8\">",
      "", 8 },
    { "<noscript></noscript><meta http-equiv=\"X-UA-Compatible\" content=\"IE=8\">",
      "", 8 },
    { "text<meta http-equiv=\"X-UA-Compatible\" content=\"IE=8\">",
      "", 8 },
    { "<div></div><meta http-equiv=\"X-UA-Compatible\" content=\"IE=8\">",
      "", 8 },
    { "",
      "<meta http-equiv=\"X-UA-Compatible\" content=\"IE=8\"></head><body>", 7 },
    { "<meta http-equiv=\"X-UA-Compatible\" content=\"IE=9\"><meta http-equiv=\"X-UA-Compatible\" content=\"IE=8\">",
      "", 9 },
    { "<meta http-equiv=\"X-UA-Compatible\" content=\"IE=bad\"><meta http-equiv=\"X-UA-Compatible\" content=\"IE=8\">",
      "", 7 },
    { "<meta http-equiv=\"X-UA-Compatible\" content=\"\"><meta http-equiv=\"X-UA-Compatible\" content=\"IE=8\">",
      "", 8 },
    { "",
      "<div>a</div><meta http-equiv=\"X-UA-Compatible\" content=\"IE=8\"></head><body>", 7 },
    { "<foo></foo><meta http-equiv=\"X-UA-Compatible\" content=\"IE=8\">",
      "", 8 },
    { "<bgsound><meta http-equiv=\"X-UA-Compatible\" content=\"IE=8\">",
      "", 8 },
    { "<basefont><meta http-equiv=\"X-UA-Compatible\" content=\"IE=8\">",
      "", 8 },
    { "<script>document.write('<meta http-equiv=\"X-UA-Compatible\" content=\"IE=8\">')</script>",
      "", 7 },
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

static void TestMode(const char *Start, const char *Head, const char *Body, INT Mode)
{
    static CHAR Page[4096];
    WCHAR Expected[32];
    BSTR Title;

    StringCchPrintfA(Page, _countof(Page),
                     "%s\n<html><head>%s</head><body>%s<script>window.onload=function(){setTimeout(function(){"
                     "document.title='done '+document.documentMode+' '+document.compatMode;},20);};</script></body></html>",
                     Start, Head, Body);
    ok(WriteFileText("p.html", Page), "The page was not written\n");
    Title = LoadPage();
    StringCchPrintfW(Expected, _countof(Expected), L"done %d %s", Mode, Mode == 5 ? L"BackCompat" : L"CSS1Compat");
    ok(Title && !wcscmp(Title, Expected), "'%s', head '%s', body '%s': got '%ls', expected '%ls'\n", Start, Head, Body,
       Title ? Title : L"(null)", Expected);
    SysFreeString(Title);
}

START_TEST(DocumentModeRules)
{
    UINT i;

    CoInitialize(NULL);
    GetTempPathA(_countof(Folder), Folder);
    StringCchCatA(Folder, _countof(Folder), "documentmoderules");
    CreateDirectoryA(Folder, NULL);
    for (i = 0; i < _countof(DocumentTypes); i++)
    {
        if (DocumentTypes[i].Mode)
            TestMode(DocumentTypes[i].Start, "", "", DocumentTypes[i].Mode);
        if (DocumentTypes[i].Emulated)
            TestMode(DocumentTypes[i].Start, "<meta http-equiv=\"X-UA-Compatible\" content=\"IE=EmulateIE9\">", "", DocumentTypes[i].Emulated);
    }
    for (i = 0; i < _countof(CompatibleLines); i++)
        TestMode("<!DOCTYPE html>", CompatibleLines[i].Head, CompatibleLines[i].Body, CompatibleLines[i].Mode);
    DeleteFileNamed("p.html");
    RemoveDirectoryA(Folder);
    CoUninitialize();
}
