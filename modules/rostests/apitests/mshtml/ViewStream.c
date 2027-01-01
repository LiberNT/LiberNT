/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A browser page reads the answer of a request while it arrives
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winuser.h>
#include <stdlib.h>
#include <string.h>
#include <libernt/lntweb.h>

static HANDLE FirstRead, Done;
static volatile LONG Late, Cancelled, Endless;
static char Lines[256];

static BOOL CALLBACK
Stream(PVOID Context, PCSTR Method, PCSTR Url, PCSTR Headers, PCSTR Body, SIZE_T BodyLength,
       ULONG Flags, LNTWEB_RECEIVE_ROUTINE Receive, PVOID Receiver)
{
    ULONGLONG End;

    if (strstr(Url, "none"))
        return FALSE;
    if (!Receive(Receiver, 200, "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\n", NULL, 0))
        return FALSE;
    if (strstr(Url, "broken"))
    {
        Receive(Receiver, 200, NULL, "part", 4);
        return FALSE;
    }
    if (strstr(Url, "endless"))
    {
        End = GetTickCount64() + 10000;
        while (Receive(Receiver, 200, NULL, "x", 1))
        {
            if (GetTickCount64() > End)
            {
                InterlockedIncrement(&Endless);
                return TRUE;
            }
            Sleep(10);
        }
        InterlockedIncrement(&Cancelled);
        return FALSE;
    }
    if (!Receive(Receiver, 200, NULL, "one\xe2\x82", 5))
        return FALSE;
    if (WaitForSingleObject(FirstRead, 5000) != WAIT_OBJECT_0)
        InterlockedIncrement(&Late);
    return Receive(Receiver, 200, NULL, "\xac" "two", 4);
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
    if (!strcmp(Text, "one"))
        SetEvent(FirstRead);
    if (!strcmp(Text, "end"))
        SetEvent(Done);
}

START_TEST(ViewStream)
{
    static const char Page[] =
        "<html><head><script>(async () => {"
        " const reader = (await fetch('data')).body.getReader(), decoder = new TextDecoder();"
        " for (let part; !(part = await reader.read()).done;) console.log(escape(decoder.decode(part.value, { stream: true })));"
        " console.log(escape(await (await fetch('data')).text()));"
        " const endless = (await fetch('endless')).body.getReader(); await endless.read(); await endless.cancel(); console.log((await endless.read()).done);"
        " const stop = new AbortController(), answer = await fetch('endless', { signal: stop.signal }); stop.abort();"
        " await answer.text().catch(e => console.log(e.name));"
        " await fetch('broken').then(r => { console.log(r.status); return r.text(); }).catch(e => console.log(e.name));"
        " await fetch('none').catch(e => console.log(e.name));"
        "})().catch(e => console.log(String(e))).then(() => console.log('end'));</script></head><body></body></html>";
    static const char Expected[] = "one|%u20ACtwo|one%u20ACtwo|true|AbortError|200|TypeError|TypeError|end|";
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
    FirstRead = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(FirstRead != NULL && Done != NULL, "CreateEvent failed: %lu\n", GetLastError());
    Host.Stream = Stream;
    Host.Free = Free;
    Host.Console = Console;
    Parent = CreateWindowW(L"static", L"stream", WS_OVERLAPPEDWINDOW, 0, 0, 400, 300, NULL, NULL, NULL, NULL);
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
    for (End = GetTickCount64() + 5000; Cancelled + Endless < 2 && GetTickCount64() < End;)
        Sleep(10);
    ok(Late == 0, "the first part arrived with the last one\n");
    ok(Cancelled == 2 && Endless == 0, "%ld requests ended when the page stopped them, %ld did not\n", Cancelled, Endless);
    ok(!strcmp(Lines, Expected), "the page received %s\n", Lines);
    DestroyWindow(Parent);
}
