/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A browser page is told about the errors that its scripts do not catch
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winuser.h>
#include <stdlib.h>
#include <string.h>
#include <libernt/lntweb.h>

static HANDLE Done, LeftThread;
static volatile BOOL Leaving;
static ULONG Errors;
static char Lines[8192];
static PFN_LNTWEB_LOAD Load;
static WNDPROC ViewProc;

static VOID CALLBACK
Free(PVOID Context, PSTR Data)
{
    free(Data);
}

static VOID CALLBACK
Console(PVOID Context, ULONG Level, PCSTR Text)
{
    if (Level == LNTWEB_CONSOLE_ERROR)
        Errors++;
    else if (strlen(Lines) + strlen(Text) + 2 <= sizeof(Lines))
    {
        strcat(Lines, Text);
        strcat(Lines, "|");
    }
    if (!strcmp(Text, "end"))
        SetEvent(Done);
    if (!strcmp(Text, "leaving"))
        Leaving = DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &LeftThread, SYNCHRONIZE, FALSE, 0);
}

static BOOL
Wait(HANDLE Object)
{
    ULONGLONG End = GetTickCount64() + 30000, Now;
    DWORD Result = WAIT_TIMEOUT;
    MSG Message;

    while ((Now = GetTickCount64()) < End &&
           (Result = MsgWaitForMultipleObjects(1, &Object, FALSE, (DWORD)(End - Now), QS_ALLINPUT)) == WAIT_OBJECT_0 + 1)
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
    return Result == WAIT_OBJECT_0;
}

/* Loads another page while the script of the first one waits for an answer of the window */
static LRESULT CALLBACK
LeaveProc(HWND View, UINT Message, WPARAM WParam, LPARAM LParam)
{
    static const char Next[] = "<html><body><script>console.log('end');</script></body></html>";

    if (Leaving && InSendMessage())
    {
        Leaving = FALSE;
        ok(Load(View, Next, sizeof(Next) - 1, "http://test/next"), "the next page did not load: %lu\n", GetLastError());
    }
    return CallWindowProcW(ViewProc, View, Message, WParam, LParam);
}

static void
TestLeftPage(HWND View)
{
    static const char Page[] = "<html><body><script>console.log('leaving'); scrollTo(0, 5); for (let i = 0; i < 1000000; i++);"
                               "console.log('still here');</script></body></html>";

    Errors = 0;
    Lines[0] = 0;
    ResetEvent(Done);
    ViewProc = (WNDPROC)SetWindowLongPtrW(View, GWLP_WNDPROC, (LONG_PTR)LeaveProc);
    ok(Load(View, Page, sizeof(Page) - 1, "http://test/left"), "the page did not load: %lu\n", GetLastError());
    ok(Wait(Done), "the next page did not run\n");
    ok(LeftThread != NULL && Wait(LeftThread), "the script of the page that was left did not end\n");
    ok(!strcmp(Lines, "leaving|end|"), "the pages wrote %s\n", Lines);
    ok(Errors == 0, "leaving a page wrote %lu errors to the console\n", Errors);
    CloseHandle(LeftThread);
}

START_TEST(ViewErrors)
{
    /* The expected values are those of Chromium 159 */
    static const char Page[] =
        "<!DOCTYPE html><html><body onerror=\"log.push(['body', typeof event, typeof source, lineno > 0, String(error)].join()); return true\"><p id=p></p><b id=b onclick=\"throw new Error('inline')\"></b><script>\n"
        "var log = [], from = (f, l, c, e) => e instanceof Error ? [f === location.href, l > 0, c > 0].join() : 'value';\n"
        "var text = m => m.replace(/(SyntaxError: ).*/, '$1');\n"
        "</script><script>dispatchEvent(new Event('error')); throw new Error('body');</script><script>\n"
        "onerror = function (m, f, l, c, e) { log.push(['on', arguments.length, this === window, text(m), from(f, l, c, e)].join()); return m.indexOf('quiet') >= 0; };\n"
        "addEventListener('error', e => log.push(['event', e instanceof ErrorEvent, e.bubbles, e.cancelable, e.defaultPrevented, e.target === window, text(String(e.message)), from(e.filename, e.lineno, e.colno, e.error), typeof e.error].join()));\n"
        "</script><script>throw new Error('top');</script><script>var = 1;</script><script type=module>throw new Error('module');</script><script>\n"
        "var steps = [\n"
        "() => { throw new TypeError('timer'); },\n"
        "() => { setTimeout(\"throw new Error('text')\", 0); },\n"
        "() => {},\n"
        "() => { throw 'string'; },\n"
        "() => { throw null; },\n"
        "() => { throw new Error('quiet'); },\n"
        "() => { queueMicrotask(() => { throw new Error('micro'); }); },\n"
        "() => { p.addEventListener('x', () => { throw new Error('listener'); }); p.addEventListener('x', () => log.push('next')); p.dispatchEvent(new Event('x')); log.push('after'); },\n"
        "() => { b.click(); p.onclick = () => { throw new Error('handler'); }; p.click(); log.push('clicked'); },\n"
        "() => { reportError(new Error('told')); reportError('plain'); },\n"
        "() => { const x = new XMLHttpRequest(); x.addEventListener('x', () => { throw new Error('xhr'); }); x.dispatchEvent(new Event('x')); log.push('sent'); },\n"
        "() => { onerror = () => { log.push('bad'); throw new Error('again'); }; reportError(new Error('one')); },\n"
        "() => { onerror = 5; log.push(String(onerror)); reportError(new Error('two')); },\n"
        "() => { onerror = function (a) { log.push(arguments.length + ',' + a.type); return true; }; const e = new Event('error', { cancelable: true }); dispatchEvent(e); log.push(e.defaultPrevented); onerror = null; },\n"
        "() => { onerror = () => { log.push('stop'); event.stopImmediatePropagation(); }; const see = () => log.push('not stopped'); addEventListener('error', see); reportError(new Error('three')); removeEventListener('error', see); onerror = null; },\n"
        "() => { console.log(log.join('|')); console.log('end'); }];\n"
        "var step = () => { const now = steps.shift(); if (steps.length) setTimeout(step, 0); now(); };\n"
        "addEventListener('load', () => setTimeout(step, 0));\n"
        "</script></body></html>";
    static const char Expected[] =
        "body,object,undefined,false,undefined"
        "|body,string,string,true,Error: body"
        "|on,5,true,Uncaught Error: top,true,true,true"
        "|event,true,false,true,false,true,Uncaught Error: top,true,true,true,object"
        "|on,5,true,Uncaught SyntaxError: ,true,true,true"
        "|event,true,false,true,false,true,Uncaught SyntaxError: ,true,true,true,object"
        "|on,5,true,Uncaught Error: module,true,true,true"
        "|event,true,false,true,false,true,Uncaught Error: module,true,true,true,object"
        "|on,5,true,Uncaught TypeError: timer,true,true,true"
        "|event,true,false,true,false,true,Uncaught TypeError: timer,true,true,true,object"
        "|on,5,true,Uncaught Error: text,true,true,true"
        "|event,true,false,true,false,true,Uncaught Error: text,true,true,true,object"
        "|on,5,true,Uncaught string,value"
        "|event,true,false,true,false,true,Uncaught string,value,string"
        "|on,5,true,Uncaught null,value"
        "|event,true,false,true,false,true,Uncaught null,value,object"
        "|on,5,true,Uncaught Error: quiet,true,true,true"
        "|event,true,false,true,true,true,Uncaught Error: quiet,true,true,true,object"
        "|on,5,true,Uncaught Error: micro,true,true,true"
        "|event,true,false,true,false,true,Uncaught Error: micro,true,true,true,object"
        "|on,5,true,Uncaught Error: listener,true,true,true"
        "|event,true,false,true,false,true,Uncaught Error: listener,true,true,true,object"
        "|next"
        "|after"
        "|on,5,true,Uncaught Error: inline,true,true,true"
        "|event,true,false,true,false,true,Uncaught Error: inline,true,true,true,object"
        "|on,5,true,Uncaught Error: handler,true,true,true"
        "|event,true,false,true,false,true,Uncaught Error: handler,true,true,true,object"
        "|clicked"
        "|on,5,true,Uncaught Error: told,true,true,true"
        "|event,true,false,true,false,true,Uncaught Error: told,true,true,true,object"
        "|on,5,true,Uncaught plain,value"
        "|event,true,false,true,false,true,Uncaught plain,value,string"
        "|on,5,true,Uncaught Error: xhr,true,true,true"
        "|event,true,false,true,false,true,Uncaught Error: xhr,true,true,true,object"
        "|sent"
        "|bad"
        "|event,true,false,true,false,true,Uncaught Error: one,true,true,true,object"
        "|null"
        "|event,true,false,true,false,true,Uncaught Error: two,true,true,true,object"
        "|event,false,false,true,false,true,undefined,value,undefined"
        "|1,error"
        "|false"
        "|event,true,false,true,false,true,Uncaught Error: three,true,true,true,object"
        "|stop"
        "|end|";
    LNTWEB_HOST Host = { sizeof(Host) };
    PFN_LNTWEB_CREATE Create;
    HMODULE Module = LoadLibraryW(L"lntweb.dll");
    HWND Parent, View;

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
    Parent = CreateWindowW(L"static", L"errors", WS_OVERLAPPEDWINDOW, 0, 0, 900, 700, NULL, NULL, NULL, NULL);
    View = Create(Parent, 1, &Host);
    ok(View != NULL, "no view: %lu\n", GetLastError());
    MoveWindow(View, 0, 0, 800, 600, FALSE);
    ok(Load(View, Page, sizeof(Page) - 1, "http://test/"), "the page did not load: %lu\n", GetLastError());
    ok(Wait(Done), "the page did not finish\n");
    ok(!strcmp(Lines, Expected), "the page wrote %s\n", Lines);
    ok(Errors == 18, "%lu errors in the console\n", Errors);
    TestLeftPage(View);
    DestroyWindow(Parent);
    CloseHandle(Done);
}
