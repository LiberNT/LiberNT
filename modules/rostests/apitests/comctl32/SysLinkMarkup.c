/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests which texts and links a SysLink control reads from its markup
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include "wine/test.h"

#include <windows.h>
#include <commctrl.h>
#include <initguid.h>
#include <oleacc.h>

typedef struct
{
    PCWSTR Text;
    PCWSTR Name;
    LONG Links;
    struct
    {
        PCWSTR Name;
        PCWSTR Id;
        PCWSTR Url;
    } Link[2];
} MARKUP;

static const MARKUP Markups[] =
{
    { L"<a>one</a>", L"one", 1, { { L"one", L"", L"" } } },
    { L"x<a>one</a>y", L"xoney", 1, { { L"one", L"", L"" } } },
    { L"<a  href=\"x\">t</a>", L"t", 1, { { L"t", L"", L"x" } } },
    { L"<a\thref=\"x\">t</a>", L"t", 1, { { L"t", L"", L"x" } } },
    { L"<a\r\nhref=\"x\">t</a>", L"t", 1, { { L"t", L"", L"x" } } },
    { L"<a href=\"x\" >t</a>", L"t", 1, { { L"t", L"", L"x" } } },
    { L"<a href=\"x\"  id=\"y\">t</a>", L"t", 1, { { L"t", L"y", L"x" } } },
    { L"<a href=\"x\"id=\"y\">t</a>", L"t", 1, { { L"t", L"y", L"x" } } },
    { L"<a href =\"x\">t</a>", L"<a href =\"x\">t</a>", 0, { { NULL } } },
    { L"<a href= \"x\">t</a>", L"<a href= \"x\">t</a>", 0, { { NULL } } },
    { L"<a href='x'>t</a>", L"<a href='x'>t</a>", 0, { { NULL } } },
    { L"<a href=x>t</a>", L"<a href=x>t</a>", 0, { { NULL } } },
    { L"<a href=x id=y>t</a>", L"<a href=x id=y>t</a>", 0, { { NULL } } },
    { L"<a href>t</a>", L"<a href>t</a>", 0, { { NULL } } },
    { L"<a href=>t</a>", L"<a href=>t</a>", 0, { { NULL } } },
    { L"<a foo>t</a>", L"<a foo>t</a>", 0, { { NULL } } },
    { L"<a foo=\"b\">t</a>", L"t", 1, { { L"t", L"", L"" } } },
    { L"<a foo=b>t</a>", L"<a foo=b>t</a>", 0, { { NULL } } },
    { L"<a class=\"c\" href=\"x\">t</a>", L"t", 1, { { L"t", L"", L"x" } } },
    { L"<a href=\"x\" href=\"z\">t</a>", L"t", 1, { { L"t", L"", L"z" } } },
    { L"<a href=\"x>y\">t</a>", L"t", 1, { { L"t", L"", L"x>y" } } },
    { L"<a href=\"x>t</a>", L"<a href=\"x>t</a>", 0, { { NULL } } },
    { L"<a href=\"x\"/>t</a>", L"<a href=\"x\"/>t</a>", 0, { { NULL } } },
    { L"<a/>t</a>", L"<a/>t</a>", 0, { { NULL } } },
    { L"<a >t</a>", L"t", 1, { { L"t", L"", L"" } } },
    { L"< a>t</a>", L"< a>t</a>", 0, { { NULL } } },
    { L"<a>t</ a>", L"t</ a>", 0, { { NULL } } },
    { L"<a>t</a >", L"t</a >", 0, { { NULL } } },
    { L"<a>t</A>", L"t", 1, { { L"t", L"", L"" } } },
    { L"<A>t</a>", L"t", 1, { { L"t", L"", L"" } } },
    { L"<abc>t</abc>", L"<abc>t</abc>", 0, { { NULL } } },
    { L"<ab>t</a>", L"<ab>t</a>", 0, { { NULL } } },
    { L"<a>t</ab>", L"t</ab>", 0, { { NULL } } },
    { L"<a>un", L"un", 0, { { NULL } } },
    { L"<a href=\"x\">un", L"un", 0, { { NULL } } },
    { L"<a>un <b", L"un <b", 0, { { NULL } } },
    { L"p <a>q", L"p q", 0, { { NULL } } },
    { L"<a>p<a>q</a>r</a>", L"p<a>qr</a>", 1, { { L"p<a>q", L"", L"" } } },
    { L"<a></a>", L"", 1, { { L"", L"", L"" } } },
    { L"<a></a>z", L"z", 1, { { L"", L"", L"" } } },
    { L"z<a></a>", L"z", 1, { { L"", L"", L"" } } },
    { L"<a></a><a>z</a>", L"z", 2, { { L"", L"", L"" }, { L"z", L"", L"" } } },
    { L"</a>t", L"</a>t", 0, { { NULL } } },
    { L"t</a>", L"t</a>", 0, { { NULL } } },
    { L"<", L"<", 0, { { NULL } } },
    { L">", L">", 0, { { NULL } } },
    { L"a<b", L"a<b", 0, { { NULL } } },
    { L"a<b>c", L"a<b>c", 0, { { NULL } } },
    { L"a</b>c", L"a</b>c", 0, { { NULL } } },
    { L"<b>x</b>", L"<b>x</b>", 0, { { NULL } } },
    { L"<b><a>x</a></b>", L"<b>x</b>", 1, { { L"x", L"", L"" } } },
    { L"<a><b>x</b></a>", L"<b>x</b>", 1, { { L"<b>x</b>", L"", L"" } } },
    { L"<a>x<y</a>", L"x<y", 1, { { L"x<y", L"", L"" } } },
    { L"<a>x>y</a>", L"x>y", 1, { { L"x>y", L"", L"" } } },
    { L"<a", L"<a", 0, { { NULL } } },
    { L"<a ", L"<a ", 0, { { NULL } } },
    { L"<a href=\"", L"<a href=\"", 0, { { NULL } } },
    { L"<a href=\"x\"", L"<a href=\"x\"", 0, { { NULL } } },
    { L"<!-- c --><a>x</a>", L"<!-- c -->x", 1, { { L"x", L"", L"" } } },
    { L"&amp;", L"&amp;", 0, { { NULL } } },
    { L"&lt;a&gt;", L"&lt;a&gt;", 0, { { NULL } } },
    { L"&quot;", L"&quot;", 0, { { NULL } } },
    { L"&apos;", L"&apos;", 0, { { NULL } } },
    { L"&nbsp;x", L"&nbsp;x", 0, { { NULL } } },
    { L"&copy;", L"&copy;", 0, { { NULL } } },
    { L"&#65;", L"&#65;", 0, { { NULL } } },
    { L"&#x41;", L"&#x41;", 0, { { NULL } } },
    { L"&amp", L"&amp", 0, { { NULL } } },
    { L"&AMP;", L"&AMP;", 0, { { NULL } } },
    { L"&amp;amp;", L"&amp;amp;", 0, { { NULL } } },
    { L"a & b", L"a & b", 0, { { NULL } } },
    { L"a && b", L"a && b", 0, { { NULL } } },
    { L"&Next", L"&Next", 0, { { NULL } } },
    { L"a&", L"a&", 0, { { NULL } } },
    { L"&;", L"&;", 0, { { NULL } } },
    { L"&foo;", L"&foo;", 0, { { NULL } } },
    { L"<a>t&amp;c</a>", L"t&amp;c", 1, { { L"t&amp;c", L"", L"" } } },
    { L"<a>t&c</a>", L"t&c", 1, { { L"t&c", L"", L"" } } },
    { L"<a href=\"x&amp;y\">t</a>", L"t", 1, { { L"t", L"", L"x&amp;y" } } },
    { L"<a href=\"x&y\" id=\"p&lt;q\">t</a>", L"t", 1, { { L"t", L"p&lt;q", L"x&y" } } },
    { L"a\nb", L"a\nb", 0, { { NULL } } },
    { L"a\r\nb", L"a\r\nb", 0, { { NULL } } },
    { L"a\rb", L"a\rb", 0, { { NULL } } },
    { L"a\tb", L"a\tb", 0, { { NULL } } },
    { L"a  b", L"a  b", 0, { { NULL } } },
    { L" a ", L" a ", 0, { { NULL } } },
    { L"<a> t </a>", L" t ", 1, { { L" t ", L"", L"" } } },
    { L"<a>t</a> <a>u</a>", L"t u", 2, { { L"t", L"", L"" }, { L"u", L"", L"" } } },
    { L"<a>t</a>\n<a>u</a>", L"t\nu", 2, { { L"t", L"", L"" }, { L"u", L"", L"" } } },
    { L"<a>t\nu</a>", L"t\nu", 1, { { L"t\nu", L"", L"" } } },
    { L"\n<a>t</a>", L"\nt", 1, { { L"t", L"", L"" } } },
    { L"<a>t</a>\n", L"t\n", 1, { { L"t", L"", L"" } } },
    { L"<a id=\"i\">t</a><a id=\"j\" href=\"u\">v</a>w", L"tvw", 2, { { L"t", L"i", L"" }, { L"v", L"j", L"u" } } },
    { L"<a id=\"\" href=\"\">t</a>", L"t", 1, { { L"t", L"", L"" } } },
    { L"<A HREF=\"X\" ID=\"Y\">t</A>", L"t", 1, { { L"t", L"Y", L"X" } } },
    { L"<a hreflang=\"q\">t</a>", L"t", 1, { { L"t", L"", L"" } } },
    { L"<a idx=\"q\">t</a>", L"t", 1, { { L"t", L"", L"" } } },
    { L"<a xhref=\"q\">t</a>", L"t", 1, { { L"t", L"", L"" } } },
};

static const struct
{
    PCWSTR Text;
    PCWSTR Shown;
} Prefixes[] =
{
    { L"a & b", L"a  b" },
    { L"a && b", L"a & b" },
    { L"a&", L"a" },
    { L"&amp;", L"amp;" },
    { L"&Next", L"Next" },
    { L"<a>&t</a>x", L"tx" },
    { L"a &&& b", L"a & b" },
};

static IAccessible *GetAccessible(HWND hWnd)
{
    IAccessible *Accessible = NULL;
    LRESULT Result = SendMessageW(hWnd, WM_GETOBJECT, 0, OBJID_CLIENT);

    if (Result)
        ObjectFromLresult(Result, &IID_IAccessible, 0, (void **)&Accessible);
    return Accessible;
}

static void CheckName(IAccessible *Accessible, LONG Child, PCWSTR Expected, PCWSTR Text)
{
    BSTR Name = NULL;
    VARIANT Id;
    HRESULT Hr;

    V_VT(&Id) = VT_I4;
    V_I4(&Id) = Child;
    Hr = IAccessible_get_accName(Accessible, Id, &Name);
    ok(Hr == S_OK, "%s: name of %ld: %#lx\n", wine_dbgstr_w(Text), Child, Hr);
    ok(!lstrcmpW(Name ? Name : L"", Expected), "%s: name of %ld is %s\n", wine_dbgstr_w(Text), Child, wine_dbgstr_w(Name));
    SysFreeString(Name);
}

static BOOL GetLink(HWND hWnd, int Index, LITEM *Item)
{
    memset(Item, 0, sizeof(*Item));
    Item->mask = LIF_ITEMINDEX | LIF_STATE | LIF_ITEMID | LIF_URL;
    Item->iLink = Index;
    Item->stateMask = ~0u;
    return SendMessageW(hWnd, LM_GETITEM, 0, (LPARAM)Item);
}

static void TestMarkup(HWND hParent, const MARKUP *Markup)
{
    IAccessible *Accessible;
    LONG Count = -1, i;
    LITEM Item;
    HWND hWnd;

    hWnd = CreateWindowExW(0, WC_LINK, Markup->Text, WS_CHILD | WS_VISIBLE, 0, 0, 400, 200, hParent, NULL, NULL, NULL);
    ok(hWnd != NULL, "%s: no control, error %lu\n", wine_dbgstr_w(Markup->Text), GetLastError());
    if (!hWnd)
        return;

    Accessible = GetAccessible(hWnd);
    ok(Accessible != NULL, "%s: no accessible object\n", wine_dbgstr_w(Markup->Text));
    if (Accessible)
    {
        IAccessible_get_accChildCount(Accessible, &Count);
        ok(Count == Markup->Links, "%s: %ld links\n", wine_dbgstr_w(Markup->Text), Count);
        CheckName(Accessible, 0, Markup->Name, Markup->Text);
        for (i = 0; i < min(Count, Markup->Links); i++)
            CheckName(Accessible, i + 1, Markup->Link[i].Name, Markup->Text);
        IAccessible_Release(Accessible);
    }
    for (i = 0; i < Markup->Links; i++)
    {
        ok(GetLink(hWnd, i, &Item), "%s: no link %ld\n", wine_dbgstr_w(Markup->Text), i);
        ok(!lstrcmpW(Item.szID, Markup->Link[i].Id), "%s: link %ld has the id %s\n", wine_dbgstr_w(Markup->Text), i, wine_dbgstr_w(Item.szID));
        ok(!lstrcmpW(Item.szUrl, Markup->Link[i].Url), "%s: link %ld has the url %s\n", wine_dbgstr_w(Markup->Text), i, wine_dbgstr_w(Item.szUrl));
    }
    ok(!GetLink(hWnd, Markup->Links, &Item), "%s: a link after the last\n", wine_dbgstr_w(Markup->Text));
    ok(!GetLink(hWnd, -1, &Item), "%s: a link before the first\n", wine_dbgstr_w(Markup->Text));
    DestroyWindow(hWnd);
}

static void TestPrefix(HWND hParent, PCWSTR Text, PCWSTR Shown, DWORD Style)
{
    HFONT Font = GetStockObject(DEFAULT_GUI_FONT);
    SIZE Size = { 0 }, Expected = { 0 };
    WCHAR Plain[64];
    HWND hWnd;
    HDC hDc;
    int i, j;

    if (Style & LWS_NOPREFIX)
    {
        for (i = j = 0; Text[i]; i++)
        {
            if (!wcsncmp(Text + i, L"<a>", 3))
                i += 2;
            else if (!wcsncmp(Text + i, L"</a>", 4))
                i += 3;
            else
                Plain[j++] = Text[i];
        }
        Plain[j] = 0;
        Shown = Plain;
    }
    hWnd = CreateWindowExW(0, WC_LINK, Text, WS_CHILD | WS_VISIBLE | Style, 0, 0, 400, 200, hParent, NULL, NULL, NULL);
    ok(hWnd != NULL, "%s: no control, error %lu\n", wine_dbgstr_w(Text), GetLastError());
    if (!hWnd)
        return;
    SendMessageW(hWnd, WM_SETFONT, (WPARAM)Font, FALSE);
    SendMessageW(hWnd, LM_GETIDEALSIZE, 4096, (LPARAM)&Size);
    hDc = GetDC(hWnd);
    Font = SelectObject(hDc, Font);
    GetTextExtentPoint32W(hDc, Shown, lstrlenW(Shown), &Expected);
    SelectObject(hDc, Font);
    ReleaseDC(hWnd, hDc);
    ok(Size.cx == Expected.cx, "%s, style %#lx: width %ld, expected %ld\n", wine_dbgstr_w(Text), Style, Size.cx, Expected.cx);
    DestroyWindow(hWnd);
}

static void TestTextChange(HWND hParent)
{
    static const PCWSTR Texts[] = { L"new <a>text</a>", L"", L"<a></a>" };
    HWND hWnd;
    RECT Rect;
    int i;

    for (i = 0; i < ARRAYSIZE(Texts); i++)
    {
        hWnd = CreateWindowExW(0, WC_LINK, L"old <a>text</a>", WS_CHILD | WS_VISIBLE, 0, 0, 400, 200, hParent, NULL, NULL, NULL);
        ok(hWnd != NULL, "no control, error %lu\n", GetLastError());
        if (!hWnd)
            return;
        ValidateRect(hWnd, NULL);
        ok(!GetUpdateRect(hWnd, NULL, FALSE), "an update region before the change\n");
        SetWindowTextW(hWnd, Texts[i]);
        SetRectEmpty(&Rect);
        ok(GetUpdateRect(hWnd, &Rect, FALSE), "%s: nothing to redraw\n", wine_dbgstr_w(Texts[i]));
        ok(Rect.right == 400 && Rect.bottom == 200, "%s: %s to redraw\n", wine_dbgstr_w(Texts[i]), wine_dbgstr_rect(&Rect));
        DestroyWindow(hWnd);
    }
}

START_TEST(SysLinkMarkup)
{
    INITCOMMONCONTROLSEX Icc = { sizeof(Icc), ICC_LINK_CLASS };
    HWND hParent;
    int i;

    CoInitialize(NULL);
    InitCommonControlsEx(&Icc);
    hParent = CreateWindowExW(0, L"static", NULL, WS_POPUP | WS_VISIBLE, 0, 0, 500, 300, NULL, NULL, NULL, NULL);
    ok(hParent != NULL, "no parent, error %lu\n", GetLastError());
    if (hParent)
    {
        for (i = 0; i < ARRAYSIZE(Markups); i++)
            TestMarkup(hParent, &Markups[i]);
        for (i = 0; i < ARRAYSIZE(Prefixes); i++)
        {
            TestPrefix(hParent, Prefixes[i].Text, Prefixes[i].Shown, 0);
            TestPrefix(hParent, Prefixes[i].Text, Prefixes[i].Shown, LWS_NOPREFIX);
        }
        TestTextChange(hParent);
        DestroyWindow(hParent);
    }
    CoUninitialize();
}
