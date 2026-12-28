/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Verify the x18 validity flag during ARM64 context restoration
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "precomp.h"

typedef VOID (NTAPI *PTEST_RESTORE_CONTEXT)(PCONTEXT, PEXCEPTION_RECORD);

ULONG_PTR
RtlRestoreContextProbe(
    PCONTEXT Context,
    ULONG Flags,
    ULONG_PTR Value,
    PEXCEPTION_RECORD Record,
    PTEST_RESTORE_CONTEXT Restore);

PVOID CALLBACK
RtlRestoreContextProbeCallback(
    PEXCEPTION_RECORD Record);

START_TEST(RtlRestoreContextArm64)
{
    EXCEPTION_RECORD Record = {0};
    CONTEXT Context;
    ULONG_PTR Teb = (ULONG_PTR)NtCurrentTeb();
    PTEST_RESTORE_CONTEXT Restore;
    HMODULE Module;
    unsigned Mode, Case;
    char **Arguments;
    int ArgumentCount;

    ArgumentCount = winetest_get_mainargs(&Arguments);
    Module = LoadLibraryA(ArgumentCount > 2 ? Arguments[2] : "ntdll.dll");
    ok(Module != NULL, "LoadLibrary failed: %lu\n", GetLastError());
    if (Module == NULL)
        return;
    Restore = (PTEST_RESTORE_CONTEXT)GetProcAddress(Module, "RtlRestoreContext");
    ok(Restore != NULL, "RtlRestoreContext not found: %lu\n", GetLastError());
    if (Restore != NULL)
    {
        Record.ExceptionCode = STATUS_UNWIND_CONSOLIDATE;
        Record.NumberParameters = 1;
        Record.ExceptionInformation[0] = (ULONG_PTR)RtlRestoreContextProbeCallback;
        for (Mode = 0; Mode < 2; ++Mode)
        {
            for (Case = 0; Case < 3; ++Case)
            {
                ULONG Flags = CONTEXT_FULL | (Case == 2 ? CONTEXT_X18 : 0);
                ULONG_PTR Value = Case ? 0x1234 : 0;
                ULONG_PTR Expected = Case == 2 ? Value : Teb;
                ULONG_PTR Actual = RtlRestoreContextProbe(&Context, Flags, Value,
                                                         Mode ? &Record : NULL,
                                                         Restore);

                ok(Actual == Expected,
                   "%s flags %#lx, field %p: x18 %p, expected %p\n",
                   Mode ? "consolidation" : "ordinary", Flags, (PVOID)Value,
                   (PVOID)Actual, (PVOID)Expected);
            }
        }
    }
    ok(FreeLibrary(Module), "FreeLibrary failed: %lu\n", GetLastError());
}
