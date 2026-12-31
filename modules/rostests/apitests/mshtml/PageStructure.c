/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tree that a page gives whose html, head or body tags are missing or misplaced
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <mshtml.h>
#include <strsafe.h>

static const INT Modes[] = { 5, 9, 11 };

static const struct
{
    const char *Page;
    const WCHAR *Trees[_countof(Modes)];
} Pages[] =
{
    { "<p>x</p>",
      { L"html[head[]body[p['x']]]",
        L"html[head[meta[]]body[p['x']]]",
        L"html[head[meta[]]body[p['x']]]" } },
    { "only text",
      { L"html[head[]body['only text']]",
        L"html[head[meta[]]body['only text']]",
        L"html[head[meta[]]body['only text']]" } },
    { "<script>var a=1</script><p>x</p>",
      { L"html[head[script[]]body[p['x']]]",
        L"html[head[meta[]script[]]body[p['x']]]",
        L"html[head[meta[]script[]]body[p['x']]]" } },
    { "<input id=i><html id=h><head><title>t</title></head><body class=a><p>x</p></body></html>",
      { NULL,
        L"html[head[meta[]]body[input#i[]title[]p['x']]]",
        L"html#h[head[meta[]]body[input#i[]title[]p['x']]]" } },
    { "<title>a</title><html id=h><head><meta name=m></head><body>x</body></html>",
      { L"html#h[head[title[]meta[]]body['x']]",
        L"html#h[head[meta[]title[]meta[]]body['x']]",
        L"html#h[head[meta[]title[]meta[]]body['x']]" } },
    { "<html><p>x</p></html>",
      { L"html[head[]body[p['x']]]",
        L"html[head[meta[]]body[p['x']]]",
        L"html[head[meta[]]body[p['x']]]" } },
    { "<html><head><title>t</title><p>y</p></head><body id=b>z</body></html>",
      { L"html[head[title[]]body#b[p['y']'z']]",
        L"html[head[meta[]title[]]body#b[p['y']'z']]",
        L"html[head[meta[]title[]]body#b[p['y']'z']]" } },
    { "<html><head></head><body>a</body></html><p>after</p>",
      { L"html[head[]body['a'p['after']]]",
        L"html[head[meta[]]body['a'p['after']]]",
        L"html[head[meta[]]body['a'p['after']]]" } },
    { "<html id=h1><head><title>1</title></head><body class=c1><p>1</p></body></html><html id=h2 lang=x><head><title>2</title><style>p{}</style></head><body class=c2 id=b2><p>2</p></body></html>",
      { L"html#h1[head[title[]]body#b2[p['1']style[]p['2']]]",
        L"html#h1[head[meta[]title[]]body#b2[p['1']title[]style[]p['2']]]",
        L"html#h1[head[meta[]title[]]body#b2[p['1']title[]style[]p['2']]]" } },
    { "<html><body title=q><p>1</p><body id=w title=r><p>2</p></body></html>",
      { L"html[head[]body#w[p['1']p['2']]]",
        L"html[head[meta[]]body#w[p['1']p['2']]]",
        L"html[head[meta[]]body#w[p['1']p['2']]]" } },
    { "<foo:bar x=1 /><html><head><style>p{}</style></head><body id=b><p>x</p></body></html>",
      { NULL,
        L"html[head[meta[]]body#b[foo:bar[style[]p['x']]]]",
        L"html[head[meta[]]body#b[foo:bar[style[]p['x']]]]" } },
    { "<html><head></head><div>d</div><body id=b><p>x</p></body></html>",
      { L"html[head[]body#b[div['d']p['x']]]",
        L"html[head[meta[]]body#b[div['d']p['x']]]",
        L"html[head[meta[]]body#b[div['d']p['x']]]" } },
    { "<div id=d><html id=h><head><title>t</title></head><body id=b><p>x</p></body></html></div>",
      { L"html#h[head[title[]]body#b[div#d[p['x']]]]",
        L"html[head[meta[]]body#b[div#d[title[]p['x']]]]",
        L"html#h[head[meta[]]body#b[div#d[title[]p['x']]]]" } },
    { "<input id=i type=hidden><script>var a=1</script><r:l a=1 /><r:l a=2 /><html><head><meta name=m><script>var b=1</script></head><body id=b tabindex=-1><div>1</div><style>p{}</style></body></html>",
      { L"html[head[input#i[]script[]r:l[]r:l[]meta[]script[]]body#b[div['1']style[]]]",
        L"html[head[meta[]input#i[]script[]]body#b[r:l[r:l[meta[]script[]div['1']style[]]]]]",
        L"html[head[meta[]]body#b[input#i[]script[]r:l[r:l[meta[]script[]div['1']style[]]]]]" } },
    { "<meta name=m><link rel=x href=y><base href=z><style>p{}</style>t<b>b</b>",
      { L"html[head[meta[]link[]base[]style[]]body['t'b['b']]]",
        L"html[head[meta[]meta[]link[]base[]style[]]body['t'b['b']]]",
        L"html[head[meta[]meta[]link[]base[]style[]]body['t'b['b']]]" } },
    { "<!-- c --><html><!-- d --><head></head><!-- e --><body>x</body><!-- f --></html><!-- g -->",
      { L"html[head[!d !e ]body['x'!f !g ]]",
        L"html[head[meta[]!c !d !e ]body['x'!f !g ]]",
        L"html[head[meta[]!c !d ]!e body['x']!f ]" } },
    { "<html id=h><body>x</body></html>",
      { L"html#h[head[]body['x']]",
        L"html#h[head[meta[]]body['x']]",
        L"html#h[head[meta[]]body['x']]" } },
    { "<html><head></head><frameset cols=*><frame src=about:blank></frameset></html>",
      { L"html[head[]frameset[frame[]]]",
        L"html[head[meta[]]frameset[frame[]]]",
        L"html[head[meta[]]frameset[frame[]]]" } },
    { "<html><head><title>t</title></head></html>",
      { L"html[head[title[]]body[]]",
        L"html[head[meta[]title[]]body[]]",
        L"html[head[meta[]title[]]body[]]" } },
    { "<body id=b>x</body>",
      { L"html[head[]body#b['x']]",
        L"html[head[meta[]]body#b['x']]",
        L"html[head[meta[]]body#b['x']]" } },
    { "<noscript><p>n</p></noscript><html><body>x</body></html>",
      { L"html[head[noscript[]]body['x']]",
        L"html[head[meta[]noscript[]]body['x']]",
        L"html[head[meta[]noscript[]]body['x']]" } },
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

static IHTMLDocument2 *LoadPage(void)
{
    IHTMLDocument2 *Document = NULL;
    IPersistMoniker *Persist = NULL;
    IMoniker *Moniker = NULL;
    IBindCtx *Context = NULL;
    WCHAR Url[MAX_PATH + 32];
    BSTR State = NULL;
    BOOL Complete = FALSE;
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
            if (SUCCEEDED(IHTMLDocument2_get_readyState(Document, &State)) && State)
                Complete = !wcscmp(State, L"complete");
            SysFreeString(State);
            State = NULL;
            if (Complete)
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
    return Document;
}

/* name#id[children], 'text' and !comment; without the content of script, style and noscript and without the title that old modes add */
static void DescribeNode(IHTMLDOMNode *Node, WCHAR *Tree, size_t Size)
{
    IHTMLDOMNode *Child = NULL, *Next;
    IHTMLElement *Element = NULL;
    BSTR Name = NULL, Id = NULL;
    VARIANT Value;
    WCHAR *Text;
    size_t Length;
    LONG Type = 0;

    VariantInit(&Value);
    IHTMLDOMNode_get_nodeType(Node, &Type);
    if (Type != 1)
    {
        if (SUCCEEDED(IHTMLDOMNode_get_nodeValue(Node, &Value)) && V_VT(&Value) == VT_BSTR && V_BSTR(&Value))
        {
            for (Text = V_BSTR(&Value); *Text && iswspace(*Text); Text++)
                ;
            for (Length = wcslen(Text); Length && iswspace(Text[Length - 1]); Length--)
                Text[Length - 1] = UNICODE_NULL;
            if (*Text)
            {
                StringCchCatW(Tree, Size, Type == 8 ? L"!" : L"'");
                StringCchCatW(Tree, Size, Text);
                StringCchCatW(Tree, Size, Type == 8 ? L" " : L"'");
            }
        }
        VariantClear(&Value);
        return;
    }
    IHTMLDOMNode_get_nodeName(Node, &Name);
    if (Name)
    {
        CharLowerW(Name);
        StringCchCatW(Tree, Size, Name);
    }
    if (SUCCEEDED(IHTMLDOMNode_QueryInterface(Node, &IID_IHTMLElement, (VOID **)&Element)))
    {
        if (Name && !wcscmp(Name, L"title") && SUCCEEDED(IHTMLElement_get_innerText(Element, &Id)) && (!Id || !*Id))
        {
            Tree[wcslen(Tree) - wcslen(Name)] = UNICODE_NULL;
            SysFreeString(Name);
            IHTMLElement_Release(Element);
            return;
        }
        SysFreeString(Id);
        Id = NULL;
        if (SUCCEEDED(IHTMLElement_get_id(Element, &Id)) && Id && *Id)
        {
            StringCchCatW(Tree, Size, L"#");
            StringCchCatW(Tree, Size, Id);
        }
        SysFreeString(Id);
        IHTMLElement_Release(Element);
    }
    StringCchCatW(Tree, Size, L"[");
    if (Name && wcscmp(Name, L"script") && wcscmp(Name, L"style") && wcscmp(Name, L"title") &&
        wcscmp(Name, L"noscript"))
        IHTMLDOMNode_get_firstChild(Node, &Child);
    while (Child)
    {
        DescribeNode(Child, Tree, Size);
        Next = NULL;
        IHTMLDOMNode_get_nextSibling(Child, &Next);
        IHTMLDOMNode_Release(Child);
        Child = Next;
    }
    StringCchCatW(Tree, Size, L"]");
    SysFreeString(Name);
}

static void TestPage(UINT Index, UINT Mode)
{
    static CHAR Page[4096];
    WCHAR Tree[1024] = L"";
    IHTMLDocument2 *Document;
    IHTMLDocument3 *Document3 = NULL;
    IHTMLElement *Root = NULL;
    IHTMLDOMNode *Node = NULL;

    Page[0] = ANSI_NULL;
    if (Modes[Mode] != 5)
        StringCchPrintfA(Page, _countof(Page), "<!DOCTYPE html><meta http-equiv=\"X-UA-Compatible\" content=\"IE=%d\">", Modes[Mode]);
    StringCchCatA(Page, _countof(Page), Pages[Index].Page);
    ok(WriteFileText("p.html", Page), "The page was not written\n");
    Document = LoadPage();
    if (Document && SUCCEEDED(IHTMLDocument2_QueryInterface(Document, &IID_IHTMLDocument3, (VOID **)&Document3)))
    {
        IHTMLDocument3_get_documentElement(Document3, &Root);
        IHTMLDocument3_Release(Document3);
    }
    if (Root)
    {
        if (SUCCEEDED(IHTMLElement_QueryInterface(Root, &IID_IHTMLDOMNode, (VOID **)&Node)))
        {
            DescribeNode(Node, Tree, _countof(Tree));
            IHTMLDOMNode_Release(Node);
        }
        IHTMLElement_Release(Root);
    }
    ok(!wcscmp(Tree, Pages[Index].Trees[Mode]), "Mode %d, %s: got \"%ls\", expected \"%ls\"\n", Modes[Mode], Pages[Index].Page,
       Tree, Pages[Index].Trees[Mode]);
    if (Document)
        IHTMLDocument2_Release(Document);
}

START_TEST(PageStructure)
{
    UINT i, Mode;

    CoInitialize(NULL);
    GetTempPathA(_countof(Folder), Folder);
    StringCchCatA(Folder, _countof(Folder), "pagestructure");
    CreateDirectoryA(Folder, NULL);
    for (Mode = 0; Mode < _countof(Modes); Mode++)
    {
        for (i = 0; i < _countof(Pages); i++)
        {
            if (Pages[i].Trees[Mode])
                TestPage(i, Mode);
        }
    }
    DeleteFileNamed("p.html");
    RemoveDirectoryA(Folder);
    CoUninitialize();
}
