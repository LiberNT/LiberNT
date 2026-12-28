/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     IoIsActivityTracingEnabled without a trace session
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

typedef BOOLEAN (NTAPI *PIS_ENABLED)(VOID);

START_TEST(IoActivityTracing)
{
    UNICODE_STRING Name;
    PIS_ENABLED pIsEnabled;
    KIRQL OldIrql;

    RtlInitUnicodeString(&Name, L"IoIsActivityTracingEnabled");
    pIsEnabled = MmGetSystemRoutineAddress(&Name);
    if (!pIsEnabled)
    {
        skip(FALSE, "IoIsActivityTracingEnabled missing\n");
        return;
    }

    ok_eq_uint(pIsEnabled(), FALSE);
    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    ok_eq_uint(pIsEnabled(), FALSE);
    KeLowerIrql(OldIrql);
}
