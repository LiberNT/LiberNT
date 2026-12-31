/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A browser page sends and receives bytes that are not text
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winuser.h>
#include <stdlib.h>
#include <string.h>
#include <libernt/lntweb.h>

static const BYTE Sent[] = { 0x00, 0xff, 0xc8, 0x0d, 0x00 }, Answer[] = { 0x89, 'P', 0x00, 0xff, 0xfe, 'A', 0x00 };
static volatile LONG Requests, Damaged;
static HANDLE Done;
static char Lines[512];

static BOOL CALLBACK
Request(PVOID Context, PCSTR Method, PCSTR Url, PCSTR Headers, PCSTR Body, SIZE_T BodyLength, ULONG *Status,
        PSTR *ResponseHeaders, PSTR *Data, SIZE_T *Length)
{
    InterlockedIncrement(&Requests);
    if (BodyLength != sizeof(Sent) || !Body || memcmp(Body, Sent, sizeof(Sent)))
        InterlockedIncrement(&Damaged);
    *Status = 200;
    *ResponseHeaders = _strdup("HTTP/1.1 200 OK\r\nContent-Type: image/png\r\n");
    *Data = malloc(sizeof(Answer));
    if (!*ResponseHeaders || !*Data)
        return FALSE;
    memcpy(*Data, Answer, sizeof(Answer));
    *Length = sizeof(Answer);
    return TRUE;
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
    if (!strcmp(Text, "end"))
        SetEvent(Done);
}

START_TEST(ViewBinary)
{
    static const char Page[] =
        "<html><head><script>"
        "const sent = new Uint8Array([0, 255, 200, 13, 0]), show = data => [...new Uint8Array(data)].join(' ');"
        "const ask = (type, async) => new Promise(ok => { const x = new XMLHttpRequest(); x.open('POST', 'data', async); x.responseType = type;"
        " x.onload = () => ok(x.response); x.send(sent.buffer); });"
        "(async () => {"
        " console.log(show(await (await fetch('data', { method: 'POST', body: sent })).arrayBuffer()));"
        " console.log(show(await ask('arraybuffer', true)));"
        " console.log(show(await (await ask('blob', false)).arrayBuffer()));"
        " console.log(show(new TextEncoder().encode('a\\u20ac')) + ' ' + new TextDecoder().decode(new Uint8Array([65, 255, 66])).charCodeAt(1));"
        " try { new TextDecoder('utf-8', { fatal: true }).decode(sent); } catch (e) { console.log(e.name); }"
        "})().catch(e => console.log(String(e))).then(() => console.log('end'));"
        "</script></head><body></body></html>";
    static const char Expected[] = "137 80 0 255 254 65 0|137 80 0 255 254 65 0|137 80 0 255 254 65 0|97 226 130 172 65533|TypeError|end|";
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
    Host.Request = Request;
    Host.Free = Free;
    Host.Console = Console;
    Parent = CreateWindowW(L"static", L"binary", WS_OVERLAPPEDWINDOW, 0, 0, 400, 300, NULL, NULL, NULL, NULL);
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
    ok(Requests == 3, "%ld requests arrived\n", Requests);
    ok(Damaged == 0, "%ld requests arrived with other bytes\n", Damaged);
    ok(!strcmp(Lines, Expected), "the page received %s\n", Lines);
    DestroyWindow(Parent);
}
