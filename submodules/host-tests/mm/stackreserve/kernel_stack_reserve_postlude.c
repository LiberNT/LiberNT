/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Deterministic kernel-stack reservation scenarios
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

static void ResetThread(ULONG64 Top, ULONG64 ActualReserve, ULONG64 Commit,
                        ULONG Large, ULONG Callout)
{
    CurrentThread.StackBase = (PVOID)(uintptr_t)Top;
    CurrentThread.StackLimit = (ULONG_PTR)(Top - Commit * PAGE_SIZE);
    CurrentThread.LargeStack = Large;
    CurrentThread.CalloutActive = Callout;
    ActualReservePages = ActualReserve;
    InitialCommitPages = Commit;
    CommitCalls = 0;
    OutsideCommits = 0;
    LastReservePages = 0;
}

static int CheckOne(const char *Name, ULONG64 Top, ULONG64 ActualReserve,
                    ULONG64 Commit, ULONG Large, ULONG Callout,
                    ULONG64 ExpectedReserve, int ExpectSuccess)
{
    const ULONG64 NormalPages = KERNEL_STACK_SIZE >> PAGE_SHIFT;
    ULONG64 Sp;
    ULONG GrowSize;
    NTSTATUS Status;
    int Failed = 0;

    ResetThread(Top, ActualReserve, Commit, Large, Callout);
    Sp = Top - (NormalPages - 1) * PAGE_SIZE;
    GrowSize = (ULONG)((NormalPages + 1) * PAGE_SIZE);
    Status = MmGrowKernelStackEx((PVOID)(uintptr_t)Sp, GrowSize);
    printf("%s status=0x%08lx reserve=%llu commits=%llu outside=%llu\n",
           Name,
           (unsigned long)Status,
           (unsigned long long)LastReservePages,
           (unsigned long long)CommitCalls,
           (unsigned long long)OutsideCommits);

    if (ExpectSuccess)
    {
        if (!NT_SUCCESS(Status) || CommitCalls == 0 || OutsideCommits != 0 ||
            LastReservePages != ExpectedReserve)
        {
            printf("FAIL: %s did not use its large reservation\n", Name);
            Failed = 1;
        }
    }
    else
    {
        if (Status != STATUS_STACK_OVERFLOW || CommitCalls != 0 || OutsideCommits != 0 ||
            LastReservePages != ExpectedReserve)
        {
            printf("FAIL: a normal stack was grown with the wrong reservation\n");
            Failed = 1;
        }
    }
    return Failed;
}

int main(void)
{
    const ULONG64 Top = 0x20000000ULL;
    const ULONG64 NormalPages = KERNEL_STACK_SIZE >> PAGE_SHIFT;
    const ULONG64 LargePages = KERNEL_LARGE_STACK_SIZE >> PAGE_SHIFT;
    int Failures = 0;

    printf("model normal=0x%llx large=0x%llx\n",
           (unsigned long long)KERNEL_STACK_SIZE,
           (unsigned long long)KERNEL_LARGE_STACK_SIZE);

    Failures += CheckOne("normal", Top, NormalPages, NormalPages, FALSE, FALSE,
                         NormalPages, FALSE);
    Failures += CheckOne("large", Top, LargePages, NormalPages, TRUE, FALSE,
                         LargePages, TRUE);
    Failures += CheckOne("callout", Top, LargePages, NormalPages, FALSE, TRUE,
                         LargePages, TRUE);

    if (Failures)
    {
        printf("mm.kernel_stack_reserve: FAIL (%d)\n", Failures);
        return 1;
    }
    printf("PASS: kernel-stack growth uses the active segment reservation\n");
    return 0;
}
