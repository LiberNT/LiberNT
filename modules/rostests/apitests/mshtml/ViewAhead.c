/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A browser page asks for each of its files once and does not wait for one to ask for the next
 * COPYRIGHT:   Copyright 2026 Sabaoon Ullah <165472223+sabaoongfx@users.noreply.github.com>
 */

#include <apitest.h>
#include <winuser.h>
#include <stdlib.h>
#include <string.h>
#include <libernt/lntweb.h>

static CRITICAL_SECTION Lock;
static HANDLE SecondAsked, Done;
static char Asked[256];
static int Alone, Answers, LastAnswer;

/* The first file of a page is answered when the second one was asked for */
static BOOL CALLBACK
Fetch(PVOID Context, PCSTR Url, PSTR *Data, SIZE_T *Length)
{
    BOOL First = strstr(Url, "/one.") != NULL, Second = strstr(Url, "/two.") != NULL, Waited = TRUE;

    EnterCriticalSection(&Lock);
    if (strlen(Asked) + strlen(Url) + 2 <= sizeof(Asked))
    {
        strcat(Asked, Url);
        strcat(Asked, " ");
    }
    LeaveCriticalSection(&Lock);
    if (Second)
        SetEvent(SecondAsked);
    if (First)
        Waited = WaitForSingleObject(SecondAsked, 10000) == WAIT_OBJECT_0;
    *Data = _strdup(strstr(Url, ".css") ? "p{color:red}" : "export default 1;");
    *Length = *Data ? strlen(*Data) : 0;
    EnterCriticalSection(&Lock);
    Alone += !Waited;
    if (++Answers == LastAnswer)
        SetEvent(Done);
    LeaveCriticalSection(&Lock);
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
    ok(!strcmp(Text, "end"), "the page wrote %s\n", Text);
    SetEvent(Done);
}

START_TEST(ViewAhead)
{
    static const struct
    {
        const char *Name, *Page;
        const char *Files[2];
        int Answers;
    } Pages[] =
    {
        { "a sheet",
          "<html><head><link rel=stylesheet href='../dir/./three.css'></head><body><p>Text</p><script>"
          "onload = () => { getComputedStyle(document.querySelector('p')).color; console.log('end'); };</script></body></html>",
          { "http://test/dir/three.css " } },
        { "two sheets",
          "<html><head><link rel=stylesheet href=one.css><link rel=stylesheet href=../two.css></head><body><p>Text</p><script>"
          "onload = () => console.log('end');</script></body></html>",
          { "http://test/dir/one.css ", "http://test/two.css " } },
        { "imports of a module",
          "<html><head></head><body><script type=module>import one from './one.js'; import two from '../two.js';"
          "console.log(one + two === 2 ? 'end' : 'wrong');</script></body></html>",
          { "http://test/dir/one.js ", "http://test/two.js " } },
        { "calls of import()",
          "<html><head></head><body><script>Promise.all([import('./one.js'), import('../two.js')])"
          ".then(all => console.log(all.length === 2 ? 'end' : 'wrong'), e => console.log(String(e)));</script></body></html>",
          { "http://test/dir/one.js ", "http://test/two.js " } },
        { "two sheets without scripts",
          "<html><head><link rel=stylesheet href=one.css><link rel=stylesheet href=../two.css></head><body><p>Text</p></body></html>",
          { "http://test/dir/one.css ", "http://test/two.css " }, 2 },
    };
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
    InitializeCriticalSection(&Lock);
    SecondAsked = CreateEventW(NULL, TRUE, FALSE, NULL);
    Done = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(SecondAsked != NULL && Done != NULL, "CreateEvent failed: %lu\n", GetLastError());
    Host.Fetch = Fetch;
    Host.Free = Free;
    Host.Console = Console;
    Parent = CreateWindowW(L"static", L"ahead", WS_OVERLAPPEDWINDOW, 0, 0, 400, 300, NULL, NULL, NULL, NULL);
    for (int Index = 0; Index < ARRAYSIZE(Pages); Index++)
    {
        size_t Expected = 0;

        ResetEvent(SecondAsked);
        ResetEvent(Done);
        Asked[0] = 0;
        Alone = Answers = 0;
        LastAnswer = Pages[Index].Answers;
        View = Create(Parent, 1, &Host);
        ok(View != NULL, "%s: no view: %lu\n", Pages[Index].Name, GetLastError());
        ok(Load(View, Pages[Index].Page, strlen(Pages[Index].Page), "http://test/dir/page"), "%s: the page did not load: %lu\n",
           Pages[Index].Name, GetLastError());
        while (MsgWaitForMultipleObjects(1, &Done, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0 + 1)
        {
            while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
                DispatchMessageW(&Message);
        }
        EnterCriticalSection(&Lock);
        ok(Alone == 0, "%s: a file was not asked for while another one was loading\n", Pages[Index].Name);
        for (int File = 0; File < ARRAYSIZE(Pages[Index].Files) && Pages[Index].Files[File]; File++)
        {
            ok(strstr(Asked, Pages[Index].Files[File]) != NULL, "%s: %swas not asked for\n", Pages[Index].Name, Pages[Index].Files[File]);
            Expected += strlen(Pages[Index].Files[File]);
        }
        ok(strlen(Asked) == Expected, "%s: the page asked for %s\n", Pages[Index].Name, Asked);
        LeaveCriticalSection(&Lock);
        DestroyWindow(View);
    }
    DestroyWindow(Parent);
}
