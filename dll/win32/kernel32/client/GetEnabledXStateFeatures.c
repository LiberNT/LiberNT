/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     GetEnabledXStateFeatures
 * COPYRIGHT:   Adapted from Wine 11.14 dlls/kernelbase/memory.c
 *              Copyright 1997 Alexandre Julliard
 */

#include "k32_api.h"

NTSYSAPI
ULONG64
NTAPI
RtlGetEnabledExtendedFeatures(
    _In_ ULONG64 FeatureMask);

/***********************************************************************
 *             GetEnabledXStateFeatures   (kernelbase.@)
 */
DWORD64 WINAPI GetEnabledXStateFeatures(void)
{
    return RtlGetEnabledExtendedFeatures(~(ULONG64)0);
}
