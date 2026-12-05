/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test IsProcessorFeaturePresent against the ID registers the system publishes
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#if defined(_M_ARM64)

static
ULONG64
ReadCpuRegister(
    _In_ HKEY Key,
    _In_ PCWSTR Name)
{
    ULONG64 Value = 0;
    DWORD Size = sizeof(Value);
    DWORD Type = 0;

    if (RegQueryValueExW(Key, Name, NULL, &Type, (PBYTE)&Value, &Size) != ERROR_SUCCESS || Type != REG_QWORD)
        return 0;
    return Value;
}

static
ULONG
Field(
    _In_ ULONG64 Register,
    _In_ ULONG Shift)
{
    return (ULONG)((Register >> Shift) & 0xF);
}

static
VOID
CheckFeature(
    _In_ ULONG Feature,
    _In_ BOOL Expected)
{
    BOOL Present = IsProcessorFeaturePresent(Feature);

    ok(!Present == !Expected, "IsProcessorFeaturePresent(%lu) is %d, expected %d\n", Feature, Present, Expected);
}

static
VOID
CheckRegisterValues(
    _In_ HKEY Key)
{
    static const PCWSTR Names[] =
    {
        L"CP 4000", L"CP 4020", L"CP 4021", L"CP 4028", L"CP 4029", L"CP 402C", L"CP 402D", L"CP 4030",
        L"CP 4031", L"CP 4032", L"CP 4038", L"CP 4039", L"CP 403A", L"CP 4080", L"CP 4081", L"CP 4100",
        L"CP 4510", L"CP 5801",
    };
    ULONG64 Value;
    DWORD Size, Type;
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Names); Index++)
    {
        Size = sizeof(Value);
        Type = 0;
        ok(RegQueryValueExW(Key, Names[Index], NULL, &Type, (PBYTE)&Value, &Size) == ERROR_SUCCESS &&
           Type == REG_QWORD && Size == sizeof(Value),
           "%ls is missing or not a REG_QWORD (type %lu, size %lu)\n", Names[Index], Type, Size);
    }

    ok(ReadCpuRegister(Key, L"CP 4080") & 1, "CP 4080 (SCTLR_EL1) does not have M set\n");
    ok(ReadCpuRegister(Key, L"CP 4510") != 0, "CP 4510 (MAIR_EL1) is zero\n");
    ok(Field(ReadCpuRegister(Key, L"CP 4028"), 0) >= 6, "CP 4028 (ID_AA64DFR0_EL1) DebugVer is below Armv8\n");
    trace("SCTLR_EL1 0x%llx MAIR_EL1 0x%llx ID_AA64DFR0 0x%llx\n", ReadCpuRegister(Key, L"CP 4080"),
          ReadCpuRegister(Key, L"CP 4510"), ReadCpuRegister(Key, L"CP 4028"));
}

START_TEST(ProcessorFeatures)
{
    static const ULONG X86Features[] =
    {
        PF_MMX_INSTRUCTIONS_AVAILABLE, PF_XMMI_INSTRUCTIONS_AVAILABLE, PF_3DNOW_INSTRUCTIONS_AVAILABLE,
        PF_RDTSC_INSTRUCTION_AVAILABLE, PF_PAE_ENABLED, PF_XMMI64_INSTRUCTIONS_AVAILABLE, PF_SSE_DAZ_MODE_AVAILABLE,
        PF_SSE3_INSTRUCTIONS_AVAILABLE, PF_COMPARE_EXCHANGE128, PF_COMPARE64_EXCHANGE128, PF_CHANNELS_ENABLED,
        PF_XSAVE_ENABLED, PF_RDWRFSGSBASE_AVAILABLE, PF_RDRAND_INSTRUCTION_AVAILABLE, PF_RDTSCP_INSTRUCTION_AVAILABLE,
        PF_RDPID_INSTRUCTION_AVAILABLE, PF_MONITORX_INSTRUCTION_AVAILABLE, PF_SSSE3_INSTRUCTIONS_AVAILABLE,
        PF_SSE4_1_INSTRUCTIONS_AVAILABLE, PF_SSE4_2_INSTRUCTIONS_AVAILABLE, PF_AVX_INSTRUCTIONS_AVAILABLE,
        PF_AVX2_INSTRUCTIONS_AVAILABLE, PF_AVX512F_INSTRUCTIONS_AVAILABLE, PF_ERMS_AVAILABLE,
        PF_BMI2_INSTRUCTIONS_AVAILABLE, PF_MOVDIR64B_INSTRUCTION_AVAILABLE,
    };
    ULONG64 Pfr0, Isar0, Isar1, Mmfr2;
    HKEY Key;
    ULONG Index;
    ULONG Bf16;
    ULONG Fp;

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", 0, KEY_READ, &Key) != ERROR_SUCCESS)
    {
        skip("CentralProcessor\\0 is not available\n");
        return;
    }
    Pfr0 = ReadCpuRegister(Key, L"CP 4020");
    Isar0 = ReadCpuRegister(Key, L"CP 4030");
    Isar1 = ReadCpuRegister(Key, L"CP 4031");
    Mmfr2 = ReadCpuRegister(Key, L"CP 403A");
    CheckRegisterValues(Key);
    RegCloseKey(Key);
    ok(Isar0 != 0, "CP 4030 (ID_AA64ISAR0_EL1) is missing\n");
    trace("ID_AA64PFR0 0x%llx ID_AA64ISAR0 0x%llx ID_AA64ISAR1 0x%llx ID_AA64MMFR2 0x%llx\n", Pfr0, Isar0, Isar1, Mmfr2);

    Fp = Field(Pfr0, 16);
    Bf16 = Field(Isar1, 44);

    CheckFeature(PF_COMPARE_EXCHANGE_DOUBLE, TRUE);
    CheckFeature(PF_NX_ENABLED, TRUE);
    CheckFeature(PF_FASTFAIL_AVAILABLE, TRUE);
    CheckFeature(PF_ARM_64BIT_LOADSTORE_ATOMIC, TRUE);
    CheckFeature(PF_ARM_V8_INSTRUCTIONS_AVAILABLE, TRUE);
    CheckFeature(PF_ARM_V8_CRC32_INSTRUCTIONS_AVAILABLE, Field(Isar0, 16) >= 1);
    CheckFeature(PF_ARM_V81_ATOMIC_INSTRUCTIONS_AVAILABLE, Field(Isar0, 20) >= 2);
    CheckFeature(PF_ARM_V82_DP_INSTRUCTIONS_AVAILABLE, Field(Isar0, 44) >= 1);
    CheckFeature(PF_ARM_V83_JSCVT_INSTRUCTIONS_AVAILABLE, Field(Isar1, 12) >= 1);
    CheckFeature(PF_ARM_V83_LRCPC_INSTRUCTIONS_AVAILABLE, Field(Isar1, 20) >= 1);
    CheckFeature(PF_ARM_LSE2_AVAILABLE, Field(Mmfr2, 32) >= 1);
    CheckFeature(PF_ARM_SHA3_INSTRUCTIONS_AVAILABLE, Field(Isar0, 32) >= 1);
    CheckFeature(PF_ARM_SHA512_INSTRUCTIONS_AVAILABLE, Field(Isar0, 12) >= 2);
    CheckFeature(PF_ARM_V82_I8MM_INSTRUCTIONS_AVAILABLE, Field(Isar1, 52) >= 1);
    CheckFeature(PF_ARM_V82_FP16_INSTRUCTIONS_AVAILABLE, Fp >= 1 && Fp != 0xF);
    CheckFeature(PF_ARM_V86_BF16_INSTRUCTIONS_AVAILABLE, Bf16 >= 1);
    CheckFeature(PF_ARM_V86_EBF16_INSTRUCTIONS_AVAILABLE, Bf16 >= 2);
    if (Field(Pfr0, 32) == 0)
        CheckFeature(PF_ARM_SVE_INSTRUCTIONS_AVAILABLE, FALSE);

    for (Index = 0; Index < ARRAYSIZE(X86Features); Index++)
        CheckFeature(X86Features[Index], FALSE);

    CheckFeature(127, FALSE);
    CheckFeature(128, FALSE);
    CheckFeature(0xFFFFFFFF, FALSE);
}

#else

START_TEST(ProcessorFeatures)
{
    skip("The processor features are only pinned against Windows 11 on ARM64\n");
}

#endif
