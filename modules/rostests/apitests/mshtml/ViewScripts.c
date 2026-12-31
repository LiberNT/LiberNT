/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The script files of a browser page load side by side and run in order
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winuser.h>
#include <stdlib.h>
#include <string.h>
#include <libernt/lntweb.h>

static DWORD ScriptThread;
static HANDLE SecondAsked, Done;
static volatile LONG OnScript, Asked, Unwanted;
static char Order[64];

static BOOL CALLBACK
Fetch(PVOID Context, PCSTR Url, PSTR *Data, SIZE_T *Length)
{
    const char *Code = NULL;

    if (strstr(Url, "first.js"))
        Code = "console.log('1')";
    else if (strstr(Url, "second.js"))
        Code = "console.log('2')";
    else if (strstr(Url, "old.js"))
        InterlockedIncrement(&Unwanted);
    if (!Code)
        return FALSE;
    InterlockedIncrement(&Asked);
    if (strstr(Url, "second.js"))
        SetEvent(SecondAsked);
    if (GetCurrentThreadId() == ScriptThread)
        InterlockedIncrement(&OnScript);
    else if (strstr(Url, "first.js"))
        WaitForSingleObject(SecondAsked, INFINITE);
    *Data = _strdup(Code);
    *Length = strlen(Code);
    return *Data != NULL;
}

static VOID CALLBACK
Free(PVOID Context, PSTR Data)
{
    free(Data);
}

static VOID CALLBACK
Console(PVOID Context, ULONG Level, PCSTR Text)
{
    if (!strcmp(Text, "begin"))
        ScriptThread = GetCurrentThreadId();
    if (strlen(Order) + strlen(Text) + 2 <= sizeof(Order))
    {
        strcat(Order, Text);
        strcat(Order, " ");
    }
    if (!strcmp(Text, "end"))
        SetEvent(Done);
}

START_TEST(ViewScripts)
{
    static const char Page[] =
        "<html><head><script>console.log('begin')</script><script src=first.js></script><script>console.log('between')</script>"
        "<script src=old.js nomodule></script><script src=old.js type='text/template'></script><script src=second.js></script>"
        "<script src=first.js></script></head><body><script>console.log('end')</script></body></html>";
    LNTWEB_HOST Host = { sizeof(Host) };
    PFN_LNTWEB_CREATE Create;
    PFN_LNTWEB_LOAD Load;
    HMODULE Module = LoadLibraryW(L"lntweb.dll");
    HWND Parent, View;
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
    SecondAsked = CreateEventW(NULL, TRUE, FALSE, NULL);
    Done = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(SecondAsked != NULL && Done != NULL, "CreateEvent failed: %lu\n", GetLastError());
    Host.Fetch = Fetch;
    Host.Free = Free;
    Host.Console = Console;
    Parent = CreateWindowW(L"static", L"scripts", WS_OVERLAPPEDWINDOW, 0, 0, 400, 300, NULL, NULL, NULL, NULL);
    View = Create(Parent, 1, &Host);
    ok(View != NULL, "no view: %lu\n", GetLastError());
    ok(Load(View, Page, sizeof(Page) - 1, "http://test/"), "the page did not load: %lu\n", GetLastError());
    while (MsgWaitForMultipleObjects(1, &Done, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0 + 1)
    {
        while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&Message);
    }
    ok(OnScript == 0, "the script thread loaded %ld files itself\n", OnScript);
    ok(Asked == 2, "%ld files were asked for\n", Asked);
    ok(Unwanted == 0, "%ld files that do not run were asked for\n", Unwanted);
    ok(!strcmp(Order, "begin 1 between 2 1 end "), "the scripts ran as %s\n", Order);
    DestroyWindow(Parent);
}
