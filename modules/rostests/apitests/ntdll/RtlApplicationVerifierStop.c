/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     RtlApplicationVerifierStop without a verifier
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef VOID (NTAPI *PFN_VERIFIER_STOP)(ULONG_PTR, PCSTR, PVOID, PCSTR, PVOID, PCSTR, PVOID, PCSTR, PVOID, PCSTR);

START_TEST(RtlApplicationVerifierStop)
{
    PFN_VERIFIER_STOP Stop = (PFN_VERIFIER_STOP)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlApplicationVerifierStop");
    NTSTATUS Status = STATUS_SUCCESS;

    ok(Stop != NULL, "RtlApplicationVerifierStop is not exported\n");
    if (!Stop)
        return;

    if (NtCurrentPeb()->NtGlobalFlag || NtCurrentPeb()->BeingDebugged)
    {
        skip("The process runs under a debugger or with global flags\n");
        return;
    }

    _SEH2_TRY
    {
        Stop(0x13, "message", (PVOID)1, "one", (PVOID)2, "two", (PVOID)3, "three", (PVOID)4, "four");
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    ok_ntstatus(Status, STATUS_SUCCESS);
}
