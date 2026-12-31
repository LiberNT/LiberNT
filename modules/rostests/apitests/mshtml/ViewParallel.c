/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The scripts of a browser page go on while a request is on its way
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winuser.h>
#include <stdlib.h>
#include <string.h>
#include <libernt/lntweb.h>

static HANDLE Continued, Done;
static volatile LONG Blocked;
static char Lines[128];

static BOOL CALLBACK
Request(PVOID Context, PCSTR Method, PCSTR Url, PCSTR Headers, PCSTR Body, SIZE_T BodyLength, ULONG *Status,
        PSTR *ResponseHeaders, PSTR *Data, SIZE_T *Length)
{
    if (WaitForSingleObject(Continued, 5000) != WAIT_OBJECT_0)
        InterlockedIncrement(&Blocked);
    *Status = 200;
    *ResponseHeaders = _strdup("HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\n");
    *Data = _strdup("answer");
    *Length = 6;
    return *ResponseHeaders && *Data;
}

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
    if (!strcmp(Text, "continued"))
        SetEvent(Continued);
    if (!strcmp(Text, "end"))
        SetEvent(Done);
}

START_TEST(ViewParallel)
{
    static const char Page[] =
        "<html><head><script>"
        "const x = new XMLHttpRequest(); x.open('GET', 'data');"
        "const sent = new Promise(ok => { x.onload = () => ok(x.responseText); }); x.send();"
        "const all = Promise.all([fetch('data').then(r => r.text()), sent]);"
        "console.log('continued'); all.then(t => { console.log(t.join()); console.log('end'); });"
        "</script></head><body></body></html>";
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
    Continued = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Continued != NULL && Done != NULL, "CreateEvent failed: %lu\n", GetLastError());
    Host.Request = Request;
    Host.Free = Free;
    Host.Console = Console;
    Parent = CreateWindowW(L"static", L"parallel", WS_OVERLAPPEDWINDOW, 0, 0, 400, 300, NULL, NULL, NULL, NULL);
    View = Create(Parent, 1, &Host);
    ok(View != NULL, "no view: %lu\n", GetLastError());
    ok(Load(View, Page, sizeof(Page) - 1, "http://test/"), "the page did not load: %lu\n", GetLastError());
    End = GetTickCount64() + 30000;
    while ((Now = GetTickCount64()) < End &&
           (Wait = MsgWaitForMultipleObjects(1, &Done, FALSE, (DWORD)(End - Now), QS_ALLINPUT)) == WAIT_OBJECT_0 + 1)
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
    ok(Wait == WAIT_OBJECT_0, "the page did not finish: %lu\n", Wait);
    ok(Blocked == 0, "%ld requests stopped the scripts\n", Blocked);
    ok(!strcmp(Lines, "continued|answer,answer|end|"), "the page received %s\n", Lines);
    DestroyWindow(Parent);
}
