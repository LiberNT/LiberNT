/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the x86 processor features an ARM64 system publishes for emulated code
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define SHARED_PROCESSOR_FEATURES ((const UCHAR *)0x7FFE0274)

static const struct
{
    DWORD Feature;
    PCSTR Name;
} X86Features[] =
{
    { PF_MMX_INSTRUCTIONS_AVAILABLE, "PF_MMX_INSTRUCTIONS_AVAILABLE" },
    { PF_XMMI_INSTRUCTIONS_AVAILABLE, "PF_XMMI_INSTRUCTIONS_AVAILABLE" },
    { PF_RDTSC_INSTRUCTION_AVAILABLE, "PF_RDTSC_INSTRUCTION_AVAILABLE" },
    { PF_XMMI64_INSTRUCTIONS_AVAILABLE, "PF_XMMI64_INSTRUCTIONS_AVAILABLE" },
    { PF_SSE3_INSTRUCTIONS_AVAILABLE, "PF_SSE3_INSTRUCTIONS_AVAILABLE" },
    { 32, "PF_RDTSCP_INSTRUCTION_AVAILABLE" },
    { 36, "PF_SSSE3_INSTRUCTIONS_AVAILABLE" },
    { 37, "PF_SSE4_1_INSTRUCTIONS_AVAILABLE" },
    { 38, "PF_SSE4_2_INSTRUCTIONS_AVAILABLE" },
};

START_TEST(Arm64X86ProcessorFeatures)
{
    SYSTEM_INFO SystemInfo;
    UINT i;

    GetNativeSystemInfo(&SystemInfo);
    if (SystemInfo.wProcessorArchitecture != PROCESSOR_ARCHITECTURE_ARM64)
    {
        skip("Not an ARM64 system\n");
        return;
    }

    for (i = 0; i < ARRAY_SIZE(X86Features); i++)
    {
        ok(SHARED_PROCESSOR_FEATURES[X86Features[i].Feature] == 1, "%s is %u in the shared data, expected 1\n",
           X86Features[i].Name, SHARED_PROCESSOR_FEATURES[X86Features[i].Feature]);
#if defined(_M_ARM64)
        ok(!IsProcessorFeaturePresent(X86Features[i].Feature), "%s is reported to ARM64 code\n", X86Features[i].Name);
#endif
    }
}
