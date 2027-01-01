/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Current processor number and processor features
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>

#ifdef WOW64_I386_RUNTIME
NTSTATUS NTAPI NtWow64IsProcessorFeaturePresent(ULONG Feature);
#endif

ULONG
NTAPI
RtlGetCurrentProcessorNumber(VOID)
{
    PROCESSOR_NUMBER Number;

    if (RtlpGetCurrentProcessorNumberFast(&Number))
        return Number.Number;

    return NtGetCurrentProcessorNumber();
}

VOID
NTAPI
RtlGetCurrentProcessorNumberEx(PPROCESSOR_NUMBER Number)
{
    if (!RtlpGetCurrentProcessorNumberFast(Number))
        NtGetCurrentProcessorNumberEx(Number);
}

BOOLEAN
NTAPI
RtlIsProcessorFeaturePresent(ULONG Feature)
{
    BOOLEAN Present;

    if (RtlpIsProcessorFeaturePresentArch(Feature, &Present))
        return Present;

    if (Feature >= RTL_NUMBER_OF(SharedUserData->ProcessorFeatures))
        return FALSE;

#ifdef WOW64_I386_RUNTIME
    if (NtCurrentTeb()->WOW32Reserved)
        return NtWow64IsProcessorFeaturePresent(Feature) != 0;
#endif

    return SharedUserData->ProcessorFeatures[Feature] != 0;
}
