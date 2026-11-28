/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that a thread ended inside an activation message releases its window manager state
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include <apitest.h>
#include <winuser.h>
#include <ndk/exfuncs.h>
#include <ndk/obfuncs.h>
#include <ndk/pofuncs.h>
#include "callback_exit.h"
#include "window_counts.h"

typedef struct _FOCUS_CASE
{
    PCWSTR Mode;
    BOOL End;
    PCSTR Where;
} FOCUS_CASE;

typedef struct _INTERLEAVED_CASE
{
    PCWSTR Mode;
    DWORD Failure;
    PCSTR Where;
} INTERLEAVED_CASE;

START_TEST(FocusExit)
{
    static const FOCUS_CASE Cases[] = {
        { L"activate-app", TRUE, "inside the activation of its application" },
        { L"deactivate", TRUE, "inside the deactivation of its window" },
        { L"deactivate-app", TRUE, "inside the deactivation of its application" },
        { L"deactivate-return", FALSE, "after a deactivation that returned" },
    };
    static const INTERLEAVED_CASE Interleaved[] = {
        { L"nested", 11, "a nested activation cleared the activation guard its thread still owned" },
        { L"attach-change", 15, "the deactivation went on with the queue its thread attached to" },
        { L"target-exit", 17, "the activation did not return after the deactivated thread ended" },
    };
    CALLBACK_CHILD_RESULT Plain, Run;
    EXECUTION_STATE Previous, Ignored;
    NTSTATUS Status;
    WM_COUNTS Counts;
    ULONG Index, Round;
    BOOL Counting = TRUE;

    Status = NtSetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED, &Previous);
    ok(Status == STATUS_SUCCESS, "the display could not be kept on: 0x%lx\n", Status);
    if (!NT_SUCCESS(Status))
        return;
    if (!WarmPowerNotifications() || !RunCallbackChild(L"plain", TRUE, &Plain) || !StableCounts(&Counts))
        goto Done;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        for (Round = 0; Round < 3; Round++)
        {
            if (!RunCallbackChild(Cases[Index].Mode, Cases[Index].End, &Run))
                continue;
            ok(Run.ThreadReferences == Plain.ThreadReferences,
               "the thread ended %s keeps %ld references, one ended outside a callback %ld\n", Cases[Index].Where,
               Run.ThreadReferences, Plain.ThreadReferences);
            if (!Cases[Index].End)
                ok(Run.ExitCode == 0, "the child that saw a deactivation returned %lu\n", Run.ExitCode);
        }
        if (Counting)
            Counting = CheckCounts(&Counts, "three threads ended ", Cases[Index].Mode);
    }

    for (Index = 0; Index < ARRAYSIZE(Interleaved); Index++)
    {
        if (RunCallbackChild(Interleaved[Index].Mode, FALSE, &Run))
            ok(Run.ExitCode == 0, "the %ls child returned %lu: %s\n", Interleaved[Index].Mode, Run.ExitCode,
               Run.ExitCode == Interleaved[Index].Failure ? Interleaved[Index].Where : "another of its checks failed");
        if (Counting)
            Counting = CheckCounts(&Counts, "the child ", Interleaved[Index].Mode);
    }

Done:
    Status = NtSetThreadExecutionState(Previous, &Ignored);
    ok(Status == STATUS_SUCCESS, "the display request could not be restored: 0x%lx\n", Status);
}
