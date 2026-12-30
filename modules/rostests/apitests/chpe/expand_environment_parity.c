/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Checks that RtlExpandEnvironmentStrings reads the environment block it is given
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <stdio.h>

typedef LONG (WINAPI *PRTL_EXPAND_ENVIRONMENT_STRINGS)(PVOID Environment, PCWSTR Source, SIZE_T SourceLength,
                                                       PWSTR Destination, SIZE_T DestinationLength, PSIZE_T ReturnLength);

static LONG Checks, Failures;

#define ok(Condition, ...) \
    do { Checks++; if (!(Condition)) { Failures++; printf("line %d: Test failed: ", __LINE__); printf(__VA_ARGS__); fflush(stdout); } } while (0)

static PWSTR Reserve(ULONG_PTR Address)
{
    return VirtualAlloc((PVOID)Address, 0x10000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
}

int main(void)
{
    static const WCHAR Low[] = L"LNTX=low\0", High[] = L"LNTX=high\0", Source[] = L"<%LNTX%>";
    PRTL_EXPAND_ENVIRONMENT_STRINGS Expand;
    PWSTR LowBlock = NULL, HighBlock = NULL;
    WCHAR Target[32];
    ULONG_PTR Base;
    SIZE_T Length;
    LONG Status;

    Expand = (PRTL_EXPAND_ENVIRONMENT_STRINGS)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlExpandEnvironmentStrings");
    ok(Expand != NULL, "no RtlExpandEnvironmentStrings\n");

    /* two blocks whose addresses have the same low 32 bits */
    for (Base = 0x10000000; Base < 0x70000000 && !HighBlock; Base += 0x1000000)
    {
        LowBlock = Reserve(Base);
        if (!LowBlock)
            continue;
        HighBlock = Reserve(Base + ((ULONG_PTR)3 << 32));
        if (!HighBlock)
            VirtualFree(LowBlock, 0, MEM_RELEASE);
    }
    ok(HighBlock != NULL, "no pair of blocks\n");
    if (Expand && HighBlock)
    {
        CopyMemory(LowBlock, Low, sizeof(Low));
        CopyMemory(HighBlock, High, sizeof(High));

        Length = 0;
        ZeroMemory(Target, sizeof(Target));
        Status = Expand(LowBlock, Source, lstrlenW(Source), Target, ARRAYSIZE(Target), &Length);
        ok(Status == 0, "the low block gave %#lx\n", Status);
        ok(!lstrcmpW(Target, L"<low>"), "the low block gave %ls\n", Target);

        Length = 0;
        ZeroMemory(Target, sizeof(Target));
        Status = Expand(HighBlock, Source, lstrlenW(Source), Target, ARRAYSIZE(Target), &Length);
        ok(Status == 0, "the high block gave %#lx\n", Status);
        ok(!lstrcmpW(Target, L"<high>"), "the high block gave %ls\n", Target);

        VirtualFree(LowBlock, 0, MEM_RELEASE);
        VirtualFree(HighBlock, 0, MEM_RELEASE);
    }

    printf("expand_environment_parity: %ld tests executed (0 marked as todo, %ld failures), 0 skipped.\n", Checks, Failures);
    return Failures != 0;
}
