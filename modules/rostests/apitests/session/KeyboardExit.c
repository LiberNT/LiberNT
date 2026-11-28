/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that a thread ended inside a keyboard layout activation releases its window manager state
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include <apitest.h>
#include <winuser.h>
#include <ndk/exfuncs.h>
#include <ndk/obfuncs.h>
#include <ndk/pofuncs.h>
#include "callback_exit.h"
#include "window_counts.h"

typedef struct _KEYBOARD_CASE
{
    PCWSTR Mode;
    BOOL End;
    BOOL Ime;
    PCSTR Where;
} KEYBOARD_CASE;

static VOID
RunKeyboardCases(const KEYBOARD_CASE *Cases, ULONG Count)
{
    CALLBACK_CHILD_RESULT Plain, Run;
    EXECUTION_STATE Previous, Ignored;
    BOOL Counting = TRUE, Ime = FALSE;
    WM_COUNTS Counts;
    NTSTATUS Status;
    ULONG Index;

    Status = NtSetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED, &Previous);
    ok(Status == STATUS_SUCCESS, "the display could not be kept on: 0x%lx\n", Status);
    if (!NT_SUCCESS(Status))
        return;
    if (!WarmPowerNotifications() || !RunCallbackChild(L"plain", TRUE, &Plain) || !StableCounts(&Counts))
        goto Done;

    for (Index = 0; Index < Count; Index++)
    {
        if (Cases[Index].Ime && !Ime)
        {
            skip("the input method path did not run, so %s is not covered\n", Cases[Index].Where);
            continue;
        }
        if (!RunCallbackChild(Cases[Index].Mode, Cases[Index].End, &Run))
            continue;
        if (Cases[Index].End)
            ok(Run.ThreadReferences == Plain.ThreadReferences,
               "the thread ended %s keeps %ld references, one ended outside a callback %ld\n", Cases[Index].Where,
               Run.ThreadReferences, Plain.ThreadReferences);
        else if (!wcscmp(Cases[Index].Mode, L"kbd-normal"))
        {
            ok(Run.ExitCode == 0 || Run.ExitCode == 100, "the child of %s returned %lu\n", Cases[Index].Where,
               Run.ExitCode);
            Ime = Run.ExitCode == 0;
            trace("the input method path %s\n", Ime ? "ran" : "did not run");
        }
        else
            ok(Run.ExitCode == 0, "the child of %s returned %lu\n", Cases[Index].Where, Run.ExitCode);
        if (Counting)
            Counting = CheckCounts(&Counts, "", Cases[Index].Mode);
    }

Done:
    Status = NtSetThreadExecutionState(Previous, &Ignored);
    ok(Status == STATUS_SUCCESS, "the display request could not be restored: 0x%lx\n", Status);
}

START_TEST(KeyboardExit)
{
    static const KEYBOARD_CASE Cases[] = {
        { L"kbd-normal", FALSE, FALSE, "a process-wide activation that returned" },
        { L"kbd-caller-exit", TRUE, FALSE, "inside the language change message of its own window" },
    };

    RunKeyboardCases(Cases, ARRAYSIZE(Cases));
}

START_TEST(KeyboardImeExit)
{
    static const KEYBOARD_CASE Cases[] = {
        { L"kbd-normal", FALSE, FALSE, "a process-wide activation through the input method that returned" },
        { L"kbd-process-caller-exit", TRUE, TRUE, "while another of its threads took the layout in its input method" },
        { L"kbd-target-exit", FALSE, TRUE, "a target thread ended while its input method took the layout" },
        { L"kbd-nested", FALSE, TRUE, "a later activation from the input method of the target" },
    };

    RunKeyboardCases(Cases, ARRAYSIZE(Cases));
}
