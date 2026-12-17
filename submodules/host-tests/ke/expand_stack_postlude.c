/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Deterministic kernel-stack expansion boundary scenarios
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

static VOID NTAPI TestCallout(PVOID Parameter)
{
    (*(PULONG)Parameter)++;
}

static int CheckTooLarge(SIZE_T Size, const char *Name)
{
    ULONG Calls = 0;
    NTSTATUS Status;
    int Bad = 0;

    CurrentThread.StackLimit = (ULONG_PTR)&Calls - 0x1000;
    NewStackCalls = 0;
    LastRequestedSize = 0;
    CalloutCalls = 0;
    Status = KeExpandKernelStackAndCalloutEx(TestCallout, &Calls, Size, TRUE, NULL);
    printf("%s size=0x%zx status=0x%08lx newstack=%lu callout=%lu\n",
           Name, Size, (unsigned long)Status,
           (unsigned long)NewStackCalls, (unsigned long)CalloutCalls + Calls);
    if (Status != STATUS_INVALID_PARAMETER_3 || NewStackCalls != 0 || Calls != 0)
    {
        printf("FAIL: %s was accepted instead of STATUS_INVALID_PARAMETER_3\n", Name);
        Bad = 1;
    }
    return Bad;
}

int main(void)
{
    int Failures = 0;
    ULONG Calls = 0;
    NTSTATUS Status;

    CurrentThread.StackLimit = (ULONG_PTR)&Calls - 0x1000;
    NewStackCalls = 0;
    LastRequestedSize = 0;
    Calls = 0;
    Status = KeExpandKernelStackAndCalloutEx(TestCallout, &Calls, MAXIMUM_EXPANSION_SIZE, TRUE, NULL);
    printf("maximum size=0x%zx status=0x%08lx newstack=%lu callout=%lu\n",
           (size_t)MAXIMUM_EXPANSION_SIZE, (unsigned long)Status,
           (unsigned long)NewStackCalls, (unsigned long)Calls);
    if (!NT_SUCCESS(Status) || NewStackCalls != 1 || Calls != 1 ||
        LastRequestedSize != MAXIMUM_EXPANSION_SIZE)
    {
        printf("FAIL: MAXIMUM_EXPANSION_SIZE was rejected\n");
        Failures++;
    }

    Failures += CheckTooLarge(MAXIMUM_EXPANSION_SIZE + 1, "maximum+1");
    Failures += CheckTooLarge(KERNEL_LARGE_STACK_SIZE, "large-stack-size");

    CurrentThread.StackLimit = (ULONG_PTR)&Calls - 0x1000;
    NewStackCalls = 0;
    LastRequestedSize = 0;
    Calls = 0;
    Status = KeExpandKernelStackAndCalloutEx(TestCallout, &Calls, KERNEL_LARGE_STACK_SIZE + PAGE_SIZE, TRUE, NULL);
    printf("above-large status=0x%08lx newstack=%lu callout=%lu\n",
           (unsigned long)Status, (unsigned long)NewStackCalls, (unsigned long)Calls);
    if (NT_SUCCESS(Status) || NewStackCalls != 0 || Calls != 0)
    {
        printf("FAIL: size above KERNEL_LARGE_STACK_SIZE was accepted\n");
        Failures++;
    }

    if (Failures)
    {
        printf("ke.expand_stack_validation: FAIL (%d)\n", Failures);
        return 1;
    }
    printf("PASS: kernel-stack expansion rejects sizes above the documented maximum\n");
    return 0;
}
