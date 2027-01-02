/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A script measures a page at the width at which the window shows it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winuser.h>
#include <stdlib.h>
#include <string.h>
#include <libernt/lntweb.h>

static HANDLE Done;
static int Width;

static VOID CALLBACK
Console(PVOID Context, ULONG Level, PCSTR Text)
{
    Width = atoi(Text);
    SetEvent(Done);
}

static BOOL
Wait(HWND View, BOOL Bar)
{
    ULONGLONG End = GetTickCount64() + 30000, Now;
    BOOL Told = FALSE;
    MSG Message;

    while (!Told || !(GetWindowLongW(View, GWL_STYLE) & WS_VSCROLL) != !Bar)
    {
        Now = GetTickCount64();
        if (Now >= End)
            return FALSE;
        if (MsgWaitForMultipleObjects(Told ? 0 : 1, &Done, FALSE, (DWORD)(End - Now), QS_ALLINPUT) == WAIT_OBJECT_0 && !Told)
            Told = TRUE;
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
    return TRUE;
}

#define PAGE(Height, Script) \
    "<!DOCTYPE html><html><head><style>body { margin: 0 }</style></head><body><div id=a style='height: " Height "'>a</div><script>" \
    "const a = document.getElementById('a'), say = () => console.log(a.getBoundingClientRect().width);" Script \
    "</script></body></html>"

START_TEST(ViewWidth)
{
    static const char Tall[] = PAGE("2000px", "say();"), Short[] = PAGE("20px", "say(); onresize = () => { a.style.height = '21px'; say(); };");
    LNTWEB_HOST Host = { sizeof(Host) };
    PFN_LNTWEB_CREATE Create;
    PFN_LNTWEB_LOAD Load;
    HMODULE Module = LoadLibraryW(L"lntweb.dll");
    int Expected = 400 - GetSystemMetrics(SM_CXVSCROLL);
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
    Done = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(Done != NULL, "CreateEvent failed: %lu\n", GetLastError());
    Host.Console = Console;
    Parent = CreateWindowW(L"static", L"width", WS_OVERLAPPEDWINDOW, 0, 0, 500, 400, NULL, NULL, NULL, NULL);
    View = Create(Parent, 1, &Host);
    ok(View != NULL, "no view: %lu\n", GetLastError());
    MoveWindow(View, 0, 0, 400, 300, FALSE);

    ok(Load(View, Tall, sizeof(Tall) - 1, "http://test/1"), "the page did not load: %lu\n", GetLastError());
    ok(Wait(View, TRUE), "the first page was not shown\n");
    ok(Width == Expected, "the first page is %d wide, not %d\n", Width, Expected);

    ok(Load(View, Tall, sizeof(Tall) - 1, "http://test/2"), "the page did not load: %lu\n", GetLastError());
    ok(Wait(View, TRUE), "a page after one with a scroll bar was not shown\n");
    ok(Width == Expected, "a page after one with a scroll bar is %d wide, not %d\n", Width, Expected);

    ok(Load(View, Short, sizeof(Short) - 1, "http://test/3"), "the page did not load: %lu\n", GetLastError());
    ok(Wait(View, FALSE), "the short page was not shown\n");
    ok(Width == Expected, "the short page is %d wide, not %d\n", Width, Expected);
    ResetEvent(Done);
    MoveWindow(View, 0, 0, 400, 200, FALSE);
    ok(Wait(View, FALSE), "the short page was not told its new size\n");
    ok(Width == Expected, "the short page is %d wide after a new height, not %d\n", Width, Expected);
    DestroyWindow(Parent);
    CloseHandle(Done);
}
