/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Application verifier stops
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#include <libernt/verifier.h>
#include <debug.h>

/* Returns to the caller when the process runs neither under the verifier nor with page heap. */
VOID
NTAPI
RtlApplicationVerifierStop(ULONG_PTR Code, PCSTR Message,
                           PVOID First, PCSTR FirstText, PVOID Second, PCSTR SecondText,
                           PVOID Third, PCSTR ThirdText, PVOID Fourth, PCSTR FourthText)
{
    if (!(NtCurrentPeb()->NtGlobalFlag & (FLG_APPLICATION_VERIFIER | FLG_HEAP_PAGE_ALLOCS)))
        return;

    DbgPrint("VERIFIER STOP %p: pid 0x%Ix: %s\n\n", (PVOID)Code, (ULONG_PTR)NtCurrentTeb()->ClientId.UniqueProcess, Message);
    DbgPrint("\t%p : %s\n\t%p : %s\n\t%p : %s\n\t%p : %s\n",
             First, FirstText, Second, SecondText, Third, ThirdText, Fourth, FourthText);
    DbgBreakPoint();
}
