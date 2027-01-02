/*
 * PROJECT:     LiberNT Run-Time Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Alpha64 architecture-specific RTL processor helpers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>

BOOLEAN
NTAPI
RtlpGetCurrentProcessorNumberFast(
    _Out_ PPROCESSOR_NUMBER ProcessorNumber)
{
    UNREFERENCED_PARAMETER(ProcessorNumber);
    return FALSE;
}

BOOLEAN
NTAPI
RtlpIsProcessorFeaturePresentArch(
    _In_ ULONG ProcessorFeature,
    _Out_ PBOOLEAN Present)
{
    UNREFERENCED_PARAMETER(ProcessorFeature);
    UNREFERENCED_PARAMETER(Present);
    return FALSE;
}
