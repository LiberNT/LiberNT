/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A browser page is told which elements come into view and change their size
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winuser.h>
#include <stdlib.h>
#include <string.h>
#include <libernt/lntweb.h>

static HANDLE Done;
static char Lines[2048];

static VOID CALLBACK
Free(PVOID Context, PSTR Data)
{
    free(Data);
}

static VOID CALLBACK
Console(PVOID Context, ULONG Level, PCSTR Text)
{
    if (strlen(Lines) + strlen(Text) + 2 <= sizeof(Lines))
    {
        strcat(Lines, Text);
        strcat(Lines, "|");
    }
    if (!strcmp(Text, "end"))
        SetEvent(Done);
}

START_TEST(ViewObservers)
{
    /* The expected values are those of Chromium 159 */
    static const char Page[] =
        "<!DOCTYPE html><html><head><style>body { margin: 0 } #a { width: 100px; height: 50px; padding: 5px; border: 1px solid } #box { width: 200px; height: 100px; overflow: auto } #in { width: 80px; height: 40px } #tall { height: 3000px } #b { width: 80px; height: 40px } #n { display: none; width: 60px; height: 10px }</style></head>"
        "<body><div id=a></div><div id=box><div style=\"height:150px\"></div><div id=in></div></div><div id=tall></div><div id=b></div><div id=n></div><script>"
        "const $ = id => document.getElementById(id), rect = r => [r.x, r.y, r.width, r.height].map(Math.round).join('/'), wait = ms => new Promise(ok => setTimeout(ok, ms));"
        "let log = [];"
        "const say = () => { console.log(log.sort().join(' ')); log = []; };"
        "const see = (name, options) => new IntersectionObserver((list, self) => { for (const e of list) log.push(name + ':' + e.target.id + ',' + e.isIntersecting + ',' + Math.round(e.intersectionRatio * 100) + (name === 'root' ? ',' + rect(e.boundingClientRect) + ',' + rect(e.intersectionRect) + ',' + rect(e.rootBounds).replace(/\\d+(?=.\\d+$)/, 'w') : '')); }, options);"
        "(async () => {"
        " const view = see('view'), root = see('root', { root: $('box'), threshold: [0, 0.5, 1] });"
        " const size = new ResizeObserver(list => { for (const e of list) log.push('size:' + e.target.id + ',' + rect(e.contentRect) + ',' + e.borderBoxSize[0].inlineSize + 'x' + e.borderBoxSize[0].blockSize); });"
        " for (const id of ['a', 'b', 'n', 'in']) view.observe($(id));"
        " root.observe($('in')); size.observe($('a')); size.observe($('n'));"
        " await wait(700); say();"
        " $('box').scrollTop = 70; await wait(700); say();"
        " scrollTo(0, 5000); await wait(700); say();"
        " $('a').style.width = '120px'; $('n').style.display = 'block'; await wait(700); say();"
        " $('a').style.width = '300px'; $('a').offsetWidth; $('a').style.width = '120px'; await wait(700); say();"
        " $('b').remove(); size.disconnect(); $('a').style.width = '140px'; await wait(700); say();"
        " view.disconnect(); scrollTo(0, 0); await wait(700); say();"
        " let first; requestAnimationFrame(t => { first = t; log.push(Math.abs(t - performance.now()) < 1000); }); requestAnimationFrame(t => { log.push('same ' + (t === first)); requestAnimationFrame(u => log.push('later ' + (u > t))); });"
        " cancelAnimationFrame(requestAnimationFrame(() => log.push('cancelled')));"
        " await wait(400); say(); console.log('end');"
        "})();"
        "</script></body></html>";
    static const char Expected[] =
        "root:in,false,0,0/212/80/40,0/0/0/0,0/62/w/100 size:a,5/5/100/50,112x62 size:n,0/0/0/0,0x0 view:a,true,100 view:b,false,0 view:in,false,0 view:n,false,0|"
        "root:in,true,50,0/142/80/40,0/142/80/20,0/62/w/100 view:in,true,50|"
        "view:a,false,0 view:b,true,100 view:in,false,0|"
        "size:a,5/5/120/50,132x62 size:n,0/0/60/10,60x10 view:n,true,0|"
        "|"
        "view:b,false,0|"
        "|"
        "later true same true true|"
        "end|";
    LNTWEB_HOST Host = { sizeof(Host) };
    PFN_LNTWEB_CREATE Create;
    PFN_LNTWEB_LOAD Load;
    HMODULE Module = LoadLibraryW(L"lntweb.dll");
    DWORD Wait = WAIT_TIMEOUT;
    HWND Parent, View;
    ULONGLONG End, Now;
    MSG Message;

    if (!Module)
    {
        skip("no lntweb.dll\n");
        return;
    }
    Create = (PFN_LNTWEB_CREATE)GetProcAddress(Module, "LntWebCreate");
    Load = (PFN_LNTWEB_LOAD)GetProcAddress(Module, "LntWebLoad");
    ok(Create != NULL && Load != NULL, "the view functions are missing\n");
    if (!Create || !Load)
        return;
    Done = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Done != NULL, "CreateEvent failed: %lu\n", GetLastError());
    Host.Free = Free;
    Host.Console = Console;
    Parent = CreateWindowW(L"static", L"observers", WS_OVERLAPPEDWINDOW, 0, 0, 900, 700, NULL, NULL, NULL, NULL);
    View = Create(Parent, 1, &Host);
    ok(View != NULL, "no view: %lu\n", GetLastError());
    MoveWindow(View, 0, 0, 800, 600, FALSE);
    ok(Load(View, Page, sizeof(Page) - 1, "http://test/"), "the page did not load: %lu\n", GetLastError());
    End = GetTickCount64() + 30000;
    while ((Now = GetTickCount64()) < End &&
           (Wait = MsgWaitForMultipleObjects(1, &Done, FALSE, (DWORD)(End - Now), QS_ALLINPUT)) == WAIT_OBJECT_0 + 1)
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
    ok(Wait == WAIT_OBJECT_0, "the page did not finish: %lu\n", Wait);
    ok(!strcmp(Lines, Expected), "the page wrote %s\n", Lines);
    DestroyWindow(Parent);
    CloseHandle(Done);
}
