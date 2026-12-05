/*
 * PROJECT:     ReactOS runtime library (RTL)
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Implementation of processor related routines
 * COPYRIGHT:   Copyright 2026 Timo Kreuzer <timo.kreuzer@reactos.org>
 */

/* INCLUDES *****************************************************************/

#include <rtl.h>

#define NDEBUG
#include <debug.h>

/* FUNCTIONS *****************************************************************/

#ifdef WOW64_I386_RUNTIME
NTSTATUS NTAPI NtWow64IsProcessorFeaturePresent(ULONG ProcessorFeature);
#endif

BOOLEAN
NTAPI
RtlIsProcessorFeaturePresent(
    _In_ ULONG ProcessorFeature)
{
    BOOLEAN Present;

    if (RtlpIsProcessorFeaturePresentArch(ProcessorFeature, &Present))
        return Present;

    if (ProcessorFeature >= RTL_NUMBER_OF(SharedUserData->ProcessorFeatures))
    {
        return FALSE;
    }

#ifdef WOW64_I386_RUNTIME
    if (NtCurrentTeb()->WOW32Reserved)
        return NtWow64IsProcessorFeaturePresent(ProcessorFeature) != 0;
#endif

    return SharedUserData->ProcessorFeatures[ProcessorFeature] != 0;
}

ULONG
NTAPI
RtlGetCurrentProcessorNumber(
    VOID)
{
    PROCESSOR_NUMBER ProcessorNumber;

    if (RtlpGetCurrentProcessorNumberFast(&ProcessorNumber))
        return ProcessorNumber.Number;

    return NtGetCurrentProcessorNumber();
}

VOID
NTAPI
RtlGetCurrentProcessorNumberEx(
    _Out_ PPROCESSOR_NUMBER ProcessorNumber)
{
    if (RtlpGetCurrentProcessorNumberFast(ProcessorNumber))
        return;

    NtGetCurrentProcessorNumberEx(ProcessorNumber);
}
