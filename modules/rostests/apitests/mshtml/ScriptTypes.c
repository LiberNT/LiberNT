/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Script types that run in each document mode
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <mshtml.h>
#include <strsafe.h>

#define NEVER 0
#define OLD 1
#define NEW 2
#define ALWAYS (OLD | NEW)

typedef enum
{
    SourceInline,
    SourceFile,
    SourceInserted,
    SourceCount
} SOURCE;

static const struct
{
    const char *Type;
    const char *Language;
    UINT Runs;
} Scripts[] =
{
    { NULL, NULL, ALWAYS },
    { "", NULL, ALWAYS },
    { " ", NULL, NEVER },
    { "text/javascript", NULL, ALWAYS },
    { "text/jscript", NULL, ALWAYS },
    { "text/JScript", NULL, ALWAYS },
    { " text/jscript ", NULL, NEVER },
    { "text/ecmascript", NULL, ALWAYS },
    { "text/livescript", NULL, ALWAYS },
    { "text/javascript1.0", NULL, NEVER },
    { "text/javascript1.1", NULL, ALWAYS },
    { "text/javascript1.2", NULL, ALWAYS },
    { "text/javascript1.3", NULL, ALWAYS },
    { "text/javascript1.5", NULL, NEVER },
    { "text/javascript1.7", NULL, NEVER },
    { "text/jscript1.2", NULL, NEVER },
    { "text/jscript.encode", NULL, OLD },
    { "text/jscript.compact", NULL, OLD },
    { "text/x-javascript", NULL, NEW },
    { "text/x-jscript", NULL, NEVER },
    { "text/x-ecmascript", NULL, NEVER },
    { "application/javascript", NULL, NEW },
    { "application/x-javascript", NULL, NEW },
    { "application/ecmascript", NULL, NEW },
    { "application/x-ecmascript", NULL, NEVER },
    { "application/jscript", NULL, NEVER },
    { "application/json", NULL, NEVER },
    { "text/javascript; charset=utf-8", NULL, NEVER },
    { "text/plain", NULL, NEVER },
    { "javascript", NULL, NEVER },
    { "jscript", NULL, NEVER },
    { NULL, "", ALWAYS },
    { NULL, "javascript", ALWAYS },
    { NULL, "JScript", ALWAYS },
    { NULL, "ecmascript", ALWAYS },
    { NULL, "livescript", ALWAYS },
    { NULL, "javascript1.2", ALWAYS },
    { NULL, "javascript1.7", NEVER },
    { NULL, "jscript1.2", NEVER },
    { NULL, "jscript.encode", OLD },
    { NULL, "text/javascript", NEVER },
    { NULL, "unknown", NEVER },
    { "", "jscript", ALWAYS },
    { "text/jscript", "jscript", ALWAYS },
    { "text/jscript", "unknown", ALWAYS },
    { "text/plain", "jscript", NEVER },
};

static const INT Modes[] = { 5, 7, 8, 9, 10, 11 };

static CHAR Folder[MAX_PATH];
static CHAR Page[32768];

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

static void AddText(const char *Format, ...)
{
    size_t Length = strlen(Page);
    va_list Args;

    va_start(Args, Format);
    StringCchVPrintfA(Page + Length, _countof(Page) - Length, Format, Args);
    va_end(Args);
}

static void AddScript(SOURCE Source, UINT Index)
{
    const char *Type = Scripts[Index].Type, *Language = Scripts[Index].Language;

    if (Source == SourceInserted)
    {
        AddText("<script>inserts.push(function(){var s=document.createElement('script');");
        if (Type)
            AddText("s.type='%s';", Type);
        if (Language)
            AddText("s.setAttribute('language','%s');", Language);
        AddText("s.text='ran(%u)';document.body.appendChild(s);});</script>", Index);
        return;
    }
    AddText("<script");
    if (Language)
        AddText(" language=\"%s\"", Language);
    if (Type)
        AddText(" type=\"%s\"", Type);
    if (Source == SourceFile)
        AddText(" src=\"s%u.js\"></script>", Index);
    else
        AddText(">ran(%u)</script>", Index);
}

static BSTR LoadPage(void)
{
    IHTMLDocument2 *Document = NULL;
    IPersistMoniker *Persist = NULL;
    IMoniker *Moniker = NULL;
    IBindCtx *Context = NULL;
    WCHAR Url[MAX_PATH + 32];
    BSTR Title = NULL;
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
            SysFreeString(Title);
            Title = NULL;
            if (SUCCEEDED(IHTMLDocument2_get_title(Document, &Title)) && Title && !wcsncmp(Title, L"done", 4))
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
    return Title;
}

static void TestMode(INT Mode, SOURCE Source)
{
    static const char *Names[] = { "inline", "file", "inserted" };
    WCHAR Expected[32];
    BSTR Title;
    BOOL Ran, Runs;
    UINT i;

    Page[0] = ANSI_NULL;
    AddText("<!DOCTYPE html><html><head><meta http-equiv=\"X-UA-Compatible\" content=\"IE=%d\">"
            "<script>var r=',',inserts=[];function ran(i){r+=i+',';}</script></head><body>", Mode);
    for (i = 0; i < _countof(Scripts); i++)
        AddScript(Source, i);
    AddText("<script>window.onload=function(){for(var i=0;i<inserts.length;i++)inserts[i]();setTimeout(function(){document.title='done'+document.documentMode+r;},200);};"
            "</script></body></html>");
    ok(WriteFileText("p.html", Page), "The page was not written\n");
    Title = LoadPage();
    StringCchPrintfW(Expected, _countof(Expected), L"done%d,", Mode);
    ok(Title && !wcsncmp(Title, Expected, wcslen(Expected)), "Mode %d, %s: got %ls\n", Mode, Names[Source], Title ? Title : L"(null)");
    for (i = 0; i < _countof(Scripts); i++)
    {
        StringCchPrintfW(Expected, _countof(Expected), L",%u,", i);
        Ran = Title && wcsstr(Title, Expected);
        Runs = (Scripts[i].Runs & (Mode < 9 ? OLD : NEW)) != 0;
        ok(Ran == Runs, "Mode %d, %s, type '%s', language '%s': ran %d\n", Mode, Names[Source],
           Scripts[i].Type ? Scripts[i].Type : "(none)", Scripts[i].Language ? Scripts[i].Language : "(none)", Ran);
    }
    SysFreeString(Title);
}

START_TEST(ScriptTypes)
{
    CHAR Name[16], Text[16];
    SOURCE Source;
    UINT i;

    CoInitialize(NULL);
    GetTempPathA(_countof(Folder), Folder);
    StringCchCatA(Folder, _countof(Folder), "scripttypes");
    CreateDirectoryA(Folder, NULL);
    for (i = 0; i < _countof(Scripts); i++)
    {
        StringCchPrintfA(Name, _countof(Name), "s%u.js", i);
        StringCchPrintfA(Text, _countof(Text), "ran(%u)", i);
        ok(WriteFileText(Name, Text), "%s was not written\n", Name);
    }
    for (Source = SourceInline; Source < SourceCount; Source++)
    {
        for (i = 0; i < _countof(Modes); i++)
            TestMode(Modes[i], Source);
    }
    for (i = 0; i < _countof(Scripts); i++)
    {
        StringCchPrintfA(Name, _countof(Name), "s%u.js", i);
        DeleteFileNamed(Name);
    }
    DeleteFileNamed("p.html");
    RemoveDirectoryA(Folder);
    CoUninitialize();
}
