/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that a thread ended inside a hook callback releases its window manager state
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include <apitest.h>
#include <winuser.h>
#include <ndk/exfuncs.h>
#include <ndk/obfuncs.h>
#include "callback_exit.h"

START_TEST(HookExit)
{
    static const PCWSTR Ended[] = { L"hook", L"global", L"global-thread" };
    CALLBACK_CHILD_RESULT Plain, Run;
    LONG Arrays, After;
    ULONG Index, Round;

    if (!RunCallbackChild(L"plain", TRUE, &Plain))
        return;
    ok(Plain.ThreadReferences > 0, "the thread ended outside a hook has %ld references\n", Plain.ThreadReferences);

    Arrays = SettledPoolTag("Usho", PoolTagLive("Usho"));
    ok(Arrays >= 0, "the hook arrays could not be counted\n");
    for (Index = 0; Index < ARRAYSIZE(Ended); Index++)
    {
        for (Round = 0; Round < 3; Round++)
        {
            if (!RunCallbackChild(Ended[Index], TRUE, &Run))
                continue;
            ok(Run.ThreadReferences == Plain.ThreadReferences,
               "the thread ended inside a %ls hook keeps %ld references, one ended outside a hook %ld\n", Ended[Index],
               Run.ThreadReferences, Plain.ThreadReferences);
        }
        After = SettledPoolTag("Usho", Arrays);
        ok(After == Arrays, "%ld hook arrays were in use before three %ls hook threads ended inside their callbacks, %ld after\n",
           Arrays, Ended[Index], After);
        Arrays = After;
    }

    if (RunCallbackChild(L"global-return", FALSE, &Run))
    {
        ok(Run.ExitCode == 0, "the global hook child returned %lu\n", Run.ExitCode);
        ok(Run.ThreadReferences == Plain.ThreadReferences, "the global hook child that returned keeps %ld references, expected %ld\n",
           Run.ThreadReferences, Plain.ThreadReferences);
    }
    After = SettledPoolTag("Usho", Arrays);
    ok(After == Arrays, "%ld hook arrays were in use before a global hook returned normally, %ld after\n", Arrays, After);
    Arrays = After;

    if (RunCallbackChild(L"ll", TRUE, &Run))
        ok(Run.ThreadReferences == Plain.ThreadReferences, "the low-level hook thread keeps %ld references, expected %ld\n",
           Run.ThreadReferences, Plain.ThreadReferences);
    After = SettledPoolTag("Usho", Arrays);
    ok(After == Arrays, "%ld hook arrays were in use before the low-level hook ran, %ld after\n", Arrays, After);
}
