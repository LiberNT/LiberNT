/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests where the error mode of a thread is stored
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define NATIVE_TEB_HARD_ERROR_MODE 0x16B0
#define TEB32_HARD_ERROR_MODE      0xF28

static
VOID
TestStoredMode(VOID)
{
    PUCHAR Teb = (PUCHAR)NtCurrentTeb();
    BOOL Wow64 = FALSE;
    ULONG OldMode;

    IsWow64Process(GetCurrentProcess(), &Wow64);
    if (sizeof(PVOID) == sizeof(ULONG) && !Wow64)
    {
        skip("There is no native TEB next to this one\n");
        return;
    }

    ok_ntstatus(RtlSetThreadErrorMode(RTL_SEM_FAILCRITICALERRORS, &OldMode), STATUS_SUCCESS);
    if (Wow64)
    {
        ok_hex(*(PULONG)(Teb + TEB32_HARD_ERROR_MODE), 0);
        Teb += NtCurrentTeb()->WowTebOffset;
    }
    ok_hex(*(PULONG)(Teb + NATIVE_TEB_HARD_ERROR_MODE), RTL_SEM_FAILCRITICALERRORS);
    ok_hex(RtlGetThreadErrorMode(), RTL_SEM_FAILCRITICALERRORS);

    *(PULONG)(Teb + NATIVE_TEB_HARD_ERROR_MODE) = RTL_SEM_NOGPFAULTERRORBOX;
    ok_hex(RtlGetThreadErrorMode(), RTL_SEM_NOGPFAULTERRORBOX);
    ok_ntstatus(RtlSetThreadErrorMode(OldMode, NULL), STATUS_SUCCESS);
}

START_TEST(NtRaiseHardErrorMode)
{
    TestStoredMode();
}
