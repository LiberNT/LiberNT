/*
 * PROJECT:     LiberNT api tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Measures per-process commit cost and its recovery after exit
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 *
 * Committing the CSR port view like Windows 11 moves up to 15 pages of
 * commit into every connected process.  This test quantifies the real
 * cost: it measures system commit with a batch of resident child
 * processes against the baseline, reports the per-process delta, and
 * pins that the commit is recovered once the children exit.  The numbers
 * are compared per-platform (Windows 11 reference, stock LiberNT,
 * candidate) rather than pinned absolute; the pinned behavior is the
 * recovery, which must hold on every correct memory manager.  The WOW64
 * half is best-effort: where a 32-bit system binary exists the same
 * measurement runs for WOW64 children, otherwise it is reported as
 * unavailable rather than failed.
 */

#include "precomp.h"

#define CHILD_COUNT 8
#define RECOVERY_EPSILON_PAGES 64 /* 256 KB of measurement slack */

static
ULONG
QueryCommittedPages(VOID)
{
    SYSTEM_PERFORMANCE_INFORMATION spi;
    NTSTATUS Status;

    memset(&spi, 0, sizeof(spi));
    Status = NtQuerySystemInformation(SystemPerformanceInformation,
                                      &spi, sizeof(spi), NULL);
    if (!NT_SUCCESS(Status))
    {
        ok(0, "NtQuerySystemInformation(SystemPerformanceInformation) failed: 0x%lx\n", Status);
        return 0;
    }
    return spi.CommittedPages;
}

static
ULONG
MeasureBatch(
    _In_ PCSTR CommandLine,
    _Out_ ULONG *RecoveryDelta)
{
    ULONG Baseline, WithChildren, Recovery;
    PROCESS_INFORMATION pi[CHILD_COUNT];
    STARTUPINFOA si;
    CHAR Line[260];
    ULONG Started = 0;
    ULONG n;

    *RecoveryDelta = 0;
    Baseline = QueryCommittedPages();
    if (Baseline == 0)
        return 0;

    memset(pi, 0, sizeof(pi));
    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);

    for (n = 0; n < CHILD_COUNT; n++)
    {
        strcpy(Line, CommandLine);
        if (!CreateProcessA(NULL, Line, NULL, NULL, FALSE, 0,
                            NULL, NULL, &si, &pi[n]))
        {
            break;
        }
        Started++;
    }

    if (Started == 0)
        return 0;

    /* Let all children connect fully and reach their idle steady state. */
    Sleep(1500);
    WithChildren = QueryCommittedPages();

    /* Wait for every started child to exit on its own. */
    for (n = 0; n < Started; n++)
    {
        WaitForSingleObject(pi[n].hProcess, 15000);
        CloseHandle(pi[n].hProcess);
        CloseHandle(pi[n].hThread);
    }

    /*
     * Give the memory manager time to reclaim process memory: kernel
     * teardown releases commit asynchronously and Windows 11 can hold
     * hundreds of pages a second after the last child exits.  Poll and
     * keep the best convergence the platform reaches.
     */
    Recovery = QueryCommittedPages();
    {
        ULONG Poll;
        for (Poll = 0; Poll < 12; Poll++)
        {
            ULONG Now;
            Sleep(1000);
            Now = QueryCommittedPages();
            if (Now < Recovery)
                Recovery = Now;
            if (Recovery <= Baseline + RECOVERY_EPSILON_PAGES)
                break;
        }
    }

    *RecoveryDelta = Recovery > Baseline ? Recovery - Baseline : 0;

    trace("  '%s': children=%lu baseline=%lu with-children=%lu recovery=%lu\n",
          CommandLine, Started, Baseline, WithChildren, Recovery);
    if (WithChildren > Baseline)
    {
        ULONG PerProcess = (WithChildren - Baseline) / Started;
        trace("  per-process cost: %lu pages (%lu KB)\n", PerProcess, PerProcess * 4);
        return PerProcess;
    }
    return 0;
}

START_TEST(CsrProcessCommit)
{
    ULONG NativeRecovery, Wow64Recovery = 0;
    ULONG NativeCost, Wow64Cost;
    HANDLE WowPing;

    /* ping stays resident for a few seconds on both Windows and LiberNT,
       long enough to measure the steady-state cost of a connected process. */
    NativeCost = MeasureBatch("ping -n 6 127.0.0.1", &NativeRecovery);

    /* WOW64 half: exists on Windows 11, may be absent on LiberNT images. */
    WowPing = CreateFileA("C:\\Windows\\SysWOW64\\ping.exe", GENERIC_READ, FILE_SHARE_READ,
                          NULL, OPEN_EXISTING, 0, NULL);
    if (WowPing != INVALID_HANDLE_VALUE)
    {
        CloseHandle(WowPing);
        Wow64Cost = MeasureBatch("C:\\Windows\\SysWOW64\\ping.exe -n 6 127.0.0.1", &Wow64Recovery);
        trace("wow64 per-process cost: %lu pages, recovery delta %lu pages\n",
              Wow64Cost, Wow64Recovery);
        ok(Wow64Recovery <= RECOVERY_EPSILON_PAGES,
           "wow64 commit not recovered: %lu pages outstanding\n", Wow64Recovery);
    }
    else
    {
        trace("no SysWOW64 ping.exe, wow64 measurement unavailable on this platform\n");
    }

    trace("native per-process cost: %lu pages (%lu KB), recovery delta %lu pages\n",
          NativeCost, NativeCost * 4, NativeRecovery);

    /*
     * The pinned invariant: after the children are gone the commit charge
     * returns to the baseline modulo allocator slack.  A system that leaks
     * per-process commit violates this regardless of platform.
     */
    ok(NativeRecovery <= RECOVERY_EPSILON_PAGES,
       "commit not recovered: %lu pages outstanding after native children exit\n",
       NativeRecovery);
}
