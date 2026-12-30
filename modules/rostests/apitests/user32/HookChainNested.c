/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for a hook chain that runs inside itself
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef enum
{
    ActNone,
    ActRunAgain,
    ActRemoveFirst,
    ActRemoveSecond,
    ActRemoveThird,
    ActInstall,
    ActInstallAndRunAgain,
} ACTION;

/* Actions[Hook][Call]: what a hook does when it is called for the first and for the second time */
static const struct
{
    const char *Name;
    ACTION Actions[3][2];
    UINT Calls[4];
    UINT CallsAgain[4];
} Cases[] =
{
    { "one run",                                           { { ActNone } },                                         { 1, 1, 1, 0 }, { 1, 1, 1, 0 } },
    { "the first runs the chain again",                    { { ActRunAgain } },                                     { 2, 2, 2, 0 }, { 1, 1, 1, 0 } },
    { "the second runs the chain again",                   { { ActNone }, { ActRunAgain } },                        { 2, 2, 2, 0 }, { 1, 1, 1, 0 } },
    { "the third runs the chain again",                    { { ActNone }, { ActNone }, { ActRunAgain } },           { 2, 2, 2, 0 }, { 1, 1, 1, 0 } },
    { "all run the chain again",                           { { ActRunAgain }, { ActRunAgain }, { ActRunAgain } },   { 4, 4, 4, 0 }, { 1, 1, 1, 0 } },
    { "the first runs again, the first is removed inside", { { ActRunAgain, ActRemoveFirst } },                     { 2, 2, 2, 0 }, { 0, 1, 1, 0 } },
    { "the first runs again, the second is removed inside", { { ActRunAgain, ActRemoveSecond } },                   { 2, 0, 2, 0 }, { 1, 0, 1, 0 } },
    { "the first runs again, the second removes itself",   { { ActRunAgain }, { ActRemoveSecond } },                { 2, 1, 2, 0 }, { 1, 0, 1, 0 } },
    { "the first runs again, the second removes the third", { { ActRunAgain }, { ActRemoveThird } },                { 2, 2, 0, 0 }, { 1, 1, 0, 0 } },
    { "the second runs again, the first is removed inside", { { ActNone, ActRemoveFirst }, { ActRunAgain } },       { 2, 2, 2, 0 }, { 0, 1, 1, 0 } },
    { "the second runs again, the second is removed inside", { { ActNone, ActRemoveSecond }, { ActRunAgain } },     { 2, 1, 2, 0 }, { 1, 0, 1, 0 } },
    { "the second runs again, the third is removed inside", { { ActNone, ActRemoveThird }, { ActRunAgain } },       { 2, 2, 0, 0 }, { 1, 1, 0, 0 } },
    { "the first installs a hook",                         { { ActInstall } },                                      { 1, 1, 1, 0 }, { 1, 1, 1, 1 } },
    { "the second installs a hook",                        { { ActNone }, { ActInstall } },                         { 1, 1, 1, 0 }, { 1, 1, 1, 1 } },
    { "the first installs a hook and runs again",          { { ActInstallAndRunAgain } },                           { 2, 2, 2, 1 }, { 1, 1, 1, 1 } },
    { "the first runs again, a hook is installed inside",  { { ActRunAgain, ActInstall } },                         { 2, 2, 2, 0 }, { 1, 1, 1, 1 } },
};

static HHOOK Hooks[4];
static UINT Calls[4];
static ACTION Actions[4][2];

static LRESULT CALLBACK Installed(int Code, WPARAM wParam, LPARAM lParam);

static LRESULT
CallHook(UINT Hook, int Code, WPARAM wParam, LPARAM lParam)
{
    MSG Message = { 0 };
    ACTION Action = Calls[Hook] < 2 ? Actions[Hook][Calls[Hook]] : ActNone;

    Calls[Hook]++;
    if (Action >= ActRemoveFirst && Action <= ActRemoveThird)
        ok(UnhookWindowsHookEx(Hooks[Action - ActRemoveFirst]), "UnhookWindowsHookEx failed with %lu\n", GetLastError());
    if (Action == ActInstall || Action == ActInstallAndRunAgain)
    {
        Hooks[3] = SetWindowsHookExW(WH_MSGFILTER, Installed, NULL, GetCurrentThreadId());
        ok(Hooks[3] != NULL, "SetWindowsHookEx failed with %lu\n", GetLastError());
    }
    if (Action == ActRunAgain || Action == ActInstallAndRunAgain)
        CallMsgFilterW(&Message, MSGF_USER);
    return CallNextHookEx(Hooks[Hook], Code, wParam, lParam);
}

static LRESULT CALLBACK First(int Code, WPARAM wParam, LPARAM lParam) { return CallHook(0, Code, wParam, lParam); }
static LRESULT CALLBACK Second(int Code, WPARAM wParam, LPARAM lParam) { return CallHook(1, Code, wParam, lParam); }
static LRESULT CALLBACK Third(int Code, WPARAM wParam, LPARAM lParam) { return CallHook(2, Code, wParam, lParam); }
static LRESULT CALLBACK Installed(int Code, WPARAM wParam, LPARAM lParam) { return CallHook(3, Code, wParam, lParam); }

static void
CheckCalls(const UINT *Expected, const char *When)
{
    MSG Message = { 0 };

    ZeroMemory(Calls, sizeof(Calls));
    CallMsgFilterW(&Message, MSGF_USER);
    ok(!memcmp(Calls, Expected, sizeof(Calls)), "%s: calls %u %u %u %u, expected %u %u %u %u\n", When,
       Calls[0], Calls[1], Calls[2], Calls[3], Expected[0], Expected[1], Expected[2], Expected[3]);
}

START_TEST(HookChainNested)
{
    DWORD Thread = GetCurrentThreadId();
    UINT i, j;

    ok(IsGUIThread(TRUE), "IsGUIThread failed with %lu\n", GetLastError());
    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        winetest_push_context("%s", Cases[i].Name);
        Hooks[3] = NULL;
        Hooks[2] = SetWindowsHookExW(WH_MSGFILTER, Third, NULL, Thread);
        Hooks[1] = SetWindowsHookExW(WH_MSGFILTER, Second, NULL, Thread);
        Hooks[0] = SetWindowsHookExW(WH_MSGFILTER, First, NULL, Thread);
        ok(Hooks[0] && Hooks[1] && Hooks[2], "a hook is missing\n");

        CopyMemory(Actions, Cases[i].Actions, sizeof(Cases[i].Actions));
        CheckCalls(Cases[i].Calls, "first run");
        ZeroMemory(Actions, sizeof(Actions));
        CheckCalls(Cases[i].CallsAgain, "second run");

        for (j = 0; j < ARRAYSIZE(Hooks); j++)
            UnhookWindowsHookEx(Hooks[j]);
        winetest_pop_context();
    }
}
