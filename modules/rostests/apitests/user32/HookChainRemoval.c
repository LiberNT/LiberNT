/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for hooks that go away while their chain runs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef enum
{
    ActNone,
    ActRemoveSelf,
    ActRemoveNext,
    ActEndInstaller,
    ActRemoveSelfAndEndInstaller,
    ActCallNextTwice,
} ACTION;

static const struct
{
    const char *Name;
    ACTION First, Second;
    UINT Calls[3];
    UINT CallsAgain[3];
} Cases[] =
{
    { "all stay",                                                 ActNone,          ActNone,         { 1, 1, 1 }, { 1, 1, 1 } },
    { "the first removes the second",                             ActRemoveNext,    ActNone,         { 1, 0, 1 }, { 1, 0, 1 } },
    { "the installer of the second ends in the first",            ActEndInstaller,  ActNone,         { 1, 0, 1 }, { 1, 0, 1 } },
    { "the first removes itself",                                 ActRemoveSelf,    ActNone,         { 1, 1, 1 }, { 0, 1, 1 } },
    { "the first removes itself and the installer of the second ends", ActRemoveSelfAndEndInstaller, ActNone, { 1, 0, 1 }, { 0, 0, 1 } },
    { "the second removes itself",                                ActNone,          ActRemoveSelf,   { 1, 1, 1 }, { 1, 0, 1 } },
    { "the installer of the second ends in the second",           ActNone,          ActEndInstaller, { 1, 1, 1 }, { 1, 0, 1 } },
    { "the first calls the next one twice",                       ActCallNextTwice, ActNone,         { 1, 2, 2 }, { 1, 1, 1 } },
};

static HHOOK Hooks[3];
static UINT Calls[3];
static ACTION Actions[3];
static HANDLE Installed, Leave, Installer;
static DWORD HookedThread;

static LRESULT
CallHook(UINT Hook, int Code, WPARAM wParam, LPARAM lParam)
{
    ACTION Action = Actions[Hook];

    Calls[Hook]++;
    Actions[Hook] = ActNone;
    if (Action == ActRemoveSelf || Action == ActRemoveSelfAndEndInstaller)
        ok(UnhookWindowsHookEx(Hooks[Hook]), "UnhookWindowsHookEx failed with %lu\n", GetLastError());
    if (Action == ActRemoveNext)
        ok(UnhookWindowsHookEx(Hooks[Hook + 1]), "UnhookWindowsHookEx failed with %lu\n", GetLastError());
    if (Action == ActEndInstaller || Action == ActRemoveSelfAndEndInstaller)
    {
        SetEvent(Leave);
        WaitForSingleObject(Installer, INFINITE);
    }
    if (Action == ActCallNextTwice)
        CallNextHookEx(Hooks[Hook], Code, wParam, lParam);
    return CallNextHookEx(Hooks[Hook], Code, wParam, lParam);
}

static LRESULT CALLBACK First(int Code, WPARAM wParam, LPARAM lParam) { return CallHook(0, Code, wParam, lParam); }
static LRESULT CALLBACK Second(int Code, WPARAM wParam, LPARAM lParam) { return CallHook(1, Code, wParam, lParam); }
static LRESULT CALLBACK Third(int Code, WPARAM wParam, LPARAM lParam) { return CallHook(2, Code, wParam, lParam); }

static DWORD WINAPI
InstallSecond(PVOID Parameter)
{
    ok(IsGUIThread(TRUE), "IsGUIThread failed with %lu\n", GetLastError());
    Hooks[1] = SetWindowsHookExW(WH_MSGFILTER, Second, NULL, HookedThread);
    SetEvent(Installed);
    WaitForSingleObject(Leave, INFINITE);
    return 0;
}

static void
CheckCalls(const UINT *Expected, const char *When)
{
    MSG Message = { 0 };

    ZeroMemory(Calls, sizeof(Calls));
    CallMsgFilterW(&Message, MSGF_USER);
    ok(!memcmp(Calls, Expected, sizeof(Calls)), "%s: calls %u %u %u, expected %u %u %u\n", When,
       Calls[0], Calls[1], Calls[2], Expected[0], Expected[1], Expected[2]);
}

START_TEST(HookChainRemoval)
{
    UINT i, j;

    ok(IsGUIThread(TRUE), "IsGUIThread failed with %lu\n", GetLastError());
    HookedThread = GetCurrentThreadId();
    Installed = CreateEventW(NULL, FALSE, FALSE, NULL);
    Leave = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Installed && Leave, "CreateEvent failed with %lu\n", GetLastError());

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        winetest_push_context("%s", Cases[i].Name);
        Hooks[2] = SetWindowsHookExW(WH_MSGFILTER, Third, NULL, HookedThread);
        Installer = CreateThread(NULL, 0, InstallSecond, NULL, 0, NULL);
        ok(Installer != NULL, "CreateThread failed with %lu\n", GetLastError());
        if (Installer)
            WaitForSingleObject(Installed, INFINITE);
        Hooks[0] = SetWindowsHookExW(WH_MSGFILTER, First, NULL, HookedThread);
        ok(Hooks[0] && Hooks[1] && Hooks[2], "a hook is missing\n");

        Actions[0] = Cases[i].First;
        Actions[1] = Cases[i].Second;
        CheckCalls(Cases[i].Calls, "first run");
        CheckCalls(Cases[i].CallsAgain, "second run");

        for (j = 0; j < ARRAYSIZE(Hooks); j++)
        {
            UnhookWindowsHookEx(Hooks[j]);
            Hooks[j] = NULL;
        }
        SetEvent(Leave);
        if (Installer)
        {
            WaitForSingleObject(Installer, INFINITE);
            CloseHandle(Installer);
        }
        ResetEvent(Leave);
        winetest_pop_context();
    }
    CloseHandle(Installed);
    CloseHandle(Leave);
}
