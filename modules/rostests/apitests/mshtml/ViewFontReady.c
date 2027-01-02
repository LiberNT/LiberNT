/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A browser page is told when its fonts are there and can measure with them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winuser.h>
#include <stdlib.h>
#include <string.h>
#include <libernt/lntweb.h>

static HANDLE Done;
static char Lines[512];

static BOOL
ReadFont(PSTR *Data, SIZE_T *Length)
{
    WCHAR Path[MAX_PATH];
    HANDLE File;
    DWORD Size, Read = 0;

    if (!GetWindowsDirectoryW(Path, ARRAYSIZE(Path) - 20))
        return FALSE;
    wcscat(Path, L"\\Fonts\\cour.ttf");
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Size = GetFileSize(File, NULL);
    *Data = malloc(Size);
    if (*Data)
        ReadFile(File, *Data, Size, &Read, NULL);
    CloseHandle(File);
    *Length = Read;
    return Read == Size;
}

static BOOL CALLBACK
Fetch(PVOID Context, PCSTR Url, PSTR *Data, SIZE_T *Length)
{
    if (!strstr(Url, "font.ttf"))
        return FALSE;
    Sleep(200);
    return ReadFont(Data, Length);
}

static BOOL CALLBACK
Request(PVOID Context, PCSTR Method, PCSTR Url, PCSTR Headers, PCSTR Body, SIZE_T BodyLength, ULONG *Status,
        PSTR *ResponseHeaders, PSTR *Data, SIZE_T *Length)
{
    *Status = 200;
    *ResponseHeaders = _strdup("HTTP/1.1 200 OK\r\nContent-Type: font/ttf\r\n");
    return *ResponseHeaders && ReadFont(Data, Length);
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

START_TEST(ViewFontReady)
{
    static const char Page[] =
        "<html><head><style>@font-face { font-family: T; src: url(font.ttf) } #a { font-family: T } #b { font-family: U } #c { font-family: V }</style></head>"
        "<body><p><span id=a>iiiiiiiiii</span></p><p><span id=b>iiiiiiiiii</span></p><p><span id=c>iiiiiiiiii</span></p><script>"
        "const width = id => document.getElementById(id).getBoundingClientRect().width, plain = width('a'), wide = id => width(id) > plain * 1.5;"
        "addEventListener('unhandledrejection', e => { e.preventDefault(); console.log('lost ' + e.reason.message); console.log('end'); });"
        "(async () => {"
        " const set = await document.fonts.ready;"
        " console.log([set.status, set.size, [...set][0].status, wide('a')].join(' '));"
        " const own = new FontFace('U', 'url(own-font.ttf)'); set.add(own); await own.load();"
        " console.log([own.status, wide('b')].join(' '));"
        " const made = new FontFace('V', await (await fetch('bytes')).arrayBuffer()); set.add(made);"
        " console.log([made.status, wide('c')].join(' '));"
        " await new FontFace('W', new ArrayBuffer(8)).loaded.catch(e => console.log(e.name));"
        " await new FontFace('X', 'url(gone.ttf)').load().catch(e => console.log(e.name));"
        " throw new Error('promise');"
        "})();"
        "</script></body></html>";
    static const char Expected[] = "loaded 1 loaded true|loaded true|loaded true|SyntaxError|NetworkError|lost promise|end|";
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
    Host.Fetch = Fetch;
    Host.Request = Request;
    Host.Free = Free;
    Host.Console = Console;
    Parent = CreateWindowW(L"static", L"fonts", WS_OVERLAPPEDWINDOW, 0, 0, 400, 300, NULL, NULL, NULL, NULL);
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
    ok(!strcmp(Lines, Expected), "the page wrote %s\n", Lines);
    DestroyWindow(Parent);
    CloseHandle(Done);
}
