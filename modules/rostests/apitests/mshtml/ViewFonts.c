/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The fonts of a browser page load without its window and its scripts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winuser.h>
#include <string.h>
#include <libernt/lntweb.h>

static DWORD WindowThread, ScriptThread;
static HANDLE ScriptDone, FontAsked;
static volatile LONG OnWindow, OnScript, Elsewhere;

static BOOL CALLBACK
Fetch(PVOID Context, PCSTR Url, PSTR *Data, SIZE_T *Length)
{
    DWORD Thread = GetCurrentThreadId();

    if (!strstr(Url, ".ttf"))
        return FALSE;
    if (Thread == WindowThread)
        InterlockedIncrement(&OnWindow);
    else if (Thread == ScriptThread)
        InterlockedIncrement(&OnScript);
    else
    {
        WaitForSingleObject(ScriptDone, INFINITE);
        InterlockedIncrement(&Elsewhere);
    }
    SetEvent(FontAsked);
    return FALSE;
}

static VOID CALLBACK
Console(PVOID Context, ULONG Level, PCSTR Text)
{
    if (!strcmp(Text, "begin"))
        ScriptThread = GetCurrentThreadId();
    else if (!strcmp(Text, "end"))
        SetEvent(ScriptDone);
}

static void
PumpUntil(HANDLE Event)
{
    MSG Message;

    while (MsgWaitForMultipleObjects(1, &Event, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0 + 1)
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
}

START_TEST(ViewFonts)
{
    static const char Page[] =
        "<html><head><style>@font-face { font-family: T; src: url(t.ttf) } p { font-family: T }</style></head>"
        "<body><p id=p>text</p><script>console.log('begin'); window.scrollTo(0, 1);"
        "document.getElementById('p').getBoundingClientRect(); console.log('end');</script></body></html>";
    LNTWEB_HOST Host = { sizeof(Host) };
    PFN_LNTWEB_CREATE Create;
    PFN_LNTWEB_LOAD Load;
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
    WindowThread = GetCurrentThreadId();
    ScriptDone = CreateEventW(NULL, TRUE, FALSE, NULL);
    FontAsked = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(ScriptDone != NULL && FontAsked != NULL, "CreateEvent failed: %lu\n", GetLastError());
    Host.Fetch = Fetch;
    Host.Console = Console;
    Parent = CreateWindowW(L"static", L"fonts", WS_OVERLAPPEDWINDOW, 0, 0, 400, 300, NULL, NULL, NULL, NULL);
    View = Create(Parent, 1, &Host);
    ok(View != NULL, "no view: %lu\n", GetLastError());
    ok(Load(View, Page, sizeof(Page) - 1, "http://test/"), "the page did not load: %lu\n", GetLastError());

    PumpUntil(ScriptDone);
    PumpUntil(FontAsked);
    ok(OnWindow == 0, "the window loaded a font %ld times\n", OnWindow);
    ok(OnScript == 0, "the scripts loaded a font %ld times\n", OnScript);
    ok(Elsewhere == 1, "a font loaded %ld times in the background\n", Elsewhere);
    DestroyWindow(Parent);
    CloseHandle(ScriptDone);
    CloseHandle(FontAsked);
}
