/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A browser page reads the answers of another site only when that site allows it
 * COPYRIGHT:   Copyright 2026 Sabaoon Ullah <165472223+sabaoongfx@users.noreply.github.com>
 */

#include <apitest.h>
#include <winuser.h>
#include <stdio.h>
#include <string.h>
#include <libernt/lntweb.h>

#define ALLOW "HTTP/1.1 200 OK\r\nAccess-Control-Allow-Origin: *\r\n"

static HANDLE Done;
static CRITICAL_SECTION Lock;
static LONG Blocked;
static char Lines[2048], Sent[2048];

static void
Add(char *Text, SIZE_T Size, PCSTR Line)
{
    EnterCriticalSection(&Lock);
    if (strlen(Text) + strlen(Line) + 2 <= Size)
    {
        strcat(Text, Line);
        strcat(Text, "|");
    }
    LeaveCriticalSection(&Lock);
}

static BOOL CALLBACK
Stream(PVOID Context, PCSTR Method, PCSTR Url, PCSTR Headers, PCSTR Body, SIZE_T BodyLength, ULONG Flags,
       LNTWEB_RECEIVE_ROUTINE Receive, PVOID Receiver)
{
    static const struct { PCSTR Url; ULONG Status; PCSTR Headers; } Answers[] =
    {
        { "http://a.test/own", 200, "HTTP/1.1 200 OK\r\nX-Own: 1\r\nSet-Cookie: session=secret; HttpOnly\r\n" },
        { "http://a.test/away", 302, "HTTP/1.1 302 Found\r\nLocation: http://b.test/silent\r\n" },
        { "http://a.test/open", 302, "HTTP/1.1 302 Found\r\nLocation: http://b.test/open\r\n" },
        { "http://b.test/silent", 200, "HTTP/1.1 200 OK\r\n" },
        { "http://b.test/open", 200, ALLOW "X-Hidden: 1\r\n" },
        { "http://b.test/change", 200, ALLOW },
    };
    char Line[256];
    UINT Index;

    _snprintf(Line, sizeof(Line) - 1, "%s %s%s%s%s", Method, Url + 7, Flags & LNTWEB_REQUEST_NO_COOKIES ? "" : " cookies",
              strstr(Headers, "Origin: http://a.test\r\n") ? " origin" : "", strstr(Headers, "forged") ? " forged" : "");
    Line[sizeof(Line) - 1] = 0;
    Add(Sent, sizeof(Sent), Line);
    for (Index = 0; Index < ARRAYSIZE(Answers); Index++)
    {
        if (!strcmp(Url, Answers[Index].Url))
            return Receive(Receiver, Answers[Index].Status, Answers[Index].Headers, NULL, 0) &&
                   Receive(Receiver, Answers[Index].Status, NULL, "text", 4);
    }
    return FALSE;
}

static VOID CALLBACK
Console(PVOID Context, ULONG Level, PCSTR Text)
{
    if (strstr(Text, " was blocked: "))
        InterlockedIncrement(&Blocked);
    else
        Add(Lines, sizeof(Lines), Text);
    if (!strcmp(Text, "end"))
        SetEvent(Done);
}

START_TEST(ViewOrigins)
{
    static const char Page[] =
        "<html><head><script>(async () => {"
        " const tell = async (name, options) => { let text; try { const r = await fetch(name, options);"
        "  text = [r.type, r.status, r.url, await r.text(), r.headers.get('x-own'), r.headers.get('set-cookie'), r.headers.get('x-hidden')].join(); }"
        "  catch (e) { text = e.name; } console.log(text); };"
        " const ask = (name, wait, cookies) => new Promise(ok => { const x = new XMLHttpRequest(); x.open('GET', name, wait); x.withCredentials = cookies;"
        "  x.setRequestHeader('Cookie', 'forged'); x.onload = () => ok('load ' + x.responseText + ' ' + x.getResponseHeader('Set-Cookie')); x.onerror = () => ok('error');"
        "  x.send(); }).then(t => console.log(t));"
        " await tell('own', { headers: { Cookie: 'forged', Host: 'forged' } });"
        " await tell('http://b.test/silent');"
        " await tell('http://b.test/open');"
        " await tell('http://b.test/silent', { mode: 'no-cors' });"
        " await tell('http://b.test/change', { method: 'DELETE' });"
        " await tell('http://b.test/open', { credentials: 'include' });"
        " await tell('away');"
        " await tell('open');"
        " for (const wait of [true, false]) { await ask('own', wait, false); await ask('http://b.test/silent', wait, false); await ask('http://b.test/open', wait, false); }"
        " await ask('http://b.test/open', true, true);"
        "})().catch(e => console.log(String(e))).then(() => console.log('end'));</script></head><body></body></html>";
    static const char Expected[] =
        "basic,200,http://a.test/own,text,1,,|TypeError|cors,200,http://b.test/open,text,,,|opaque,0,,,,,|TypeError|TypeError|TypeError|"
        "cors,200,http://b.test/open,text,,,|load text null|error|load text null|load text null|error|load text null|error|end|";
    static const char ExpectedSent[] =
        "GET a.test/own cookies|GET b.test/silent origin|GET b.test/open origin|GET b.test/silent|OPTIONS b.test/change origin|"
        "GET b.test/open cookies origin|GET a.test/away cookies|GET b.test/silent origin|GET a.test/open cookies|GET b.test/open origin|"
        "GET a.test/own cookies|GET b.test/silent origin|GET b.test/open origin|GET a.test/own cookies|GET b.test/silent origin|"
        "GET b.test/open origin|GET b.test/open cookies origin|";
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
    InitializeCriticalSection(&Lock);
    Done = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Done != NULL, "CreateEvent failed: %lu\n", GetLastError());
    Host.Stream = Stream;
    Host.Console = Console;
    Parent = CreateWindowW(L"static", L"origins", WS_OVERLAPPEDWINDOW, 0, 0, 400, 300, NULL, NULL, NULL, NULL);
    View = Create(Parent, 1, &Host);
    ok(View != NULL, "no view: %lu\n", GetLastError());
    ok(Load(View, Page, sizeof(Page) - 1, "http://a.test/"), "the page did not load: %lu\n", GetLastError());
    End = GetTickCount64() + 30000;
    while ((Now = GetTickCount64()) < End &&
           (Wait = MsgWaitForMultipleObjects(1, &Done, FALSE, (DWORD)(End - Now), QS_ALLINPUT)) == WAIT_OBJECT_0 + 1)
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
    ok(Wait == WAIT_OBJECT_0, "the page did not finish: %lu\n", Wait);
    ok(!strcmp(Lines, Expected), "the page read %s\n", Lines);
    ok(!strcmp(Sent, ExpectedSent), "the page sent %s\n", Sent);
    ok(Blocked == 7, "%ld requests were reported as blocked\n", Blocked);
    DestroyWindow(Parent);
}
