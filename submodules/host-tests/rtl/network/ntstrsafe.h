/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Minimal ntstrsafe shim for compiling sdk/lib/rtl/network.c on the host
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "rtl.h"

static inline NTSTATUS
RtlStringCchCopyA(
    PSTR pszDest,
    size_t cchDest,
    PCSTR pszSrc)
{
    size_t Len;

    if (!pszDest || !pszSrc || cchDest == 0)
        return STATUS_INVALID_PARAMETER;

    Len = strlen(pszSrc);
    if (Len >= cchDest)
    {
        memcpy(pszDest, pszSrc, cchDest - 1);
        pszDest[cchDest - 1] = ANSI_NULL;
        return STATUS_BUFFER_OVERFLOW;
    }

    memcpy(pszDest, pszSrc, Len + 1);
    return STATUS_SUCCESS;
}

static inline NTSTATUS
RtlStringCchCopyW(
    PWSTR pszDest,
    size_t cchDest,
    PCWSTR pszSrc)
{
    size_t Len;

    if (!pszDest || !pszSrc || cchDest == 0)
        return STATUS_INVALID_PARAMETER;

    Len = wcslen(pszSrc);
    if (Len >= cchDest)
    {
        memcpy(pszDest, pszSrc, (cchDest - 1) * sizeof(WCHAR));
        pszDest[cchDest - 1] = UNICODE_NULL;
        return STATUS_BUFFER_OVERFLOW;
    }

    memcpy(pszDest, pszSrc, (Len + 1) * sizeof(WCHAR));
    return STATUS_SUCCESS;
}

static inline NTSTATUS
RtlStringCchPrintfExA(
    PSTR pszDest,
    size_t cchDest,
    PSTR *ppszDestEnd,
    size_t *pcchRemaining,
    ULONG dwFlags,
    PCSTR pszFormat,
    ...)
{
    va_list Args;
    int Written;

    (void)dwFlags;
    if (!pszDest || !pszFormat || cchDest == 0)
        return STATUS_INVALID_PARAMETER;

    va_start(Args, pszFormat);
    Written = vsnprintf(pszDest, cchDest, pszFormat, Args);
    va_end(Args);

    if (Written < 0)
        return STATUS_INVALID_PARAMETER;

    if ((size_t)Written >= cchDest)
    {
        if (ppszDestEnd)
            *ppszDestEnd = pszDest + cchDest - 1;
        if (pcchRemaining)
            *pcchRemaining = 1;
        return STATUS_BUFFER_OVERFLOW;
    }

    if (ppszDestEnd)
        *ppszDestEnd = pszDest + Written;
    if (pcchRemaining)
        *pcchRemaining = cchDest - (size_t)Written;
    return STATUS_SUCCESS;
}

static inline NTSTATUS
RtlStringCchPrintfExW(
    PWSTR pszDest,
    size_t cchDest,
    PWSTR *ppszDestEnd,
    size_t *pcchRemaining,
    ULONG dwFlags,
    PCWSTR pszFormat,
    ...)
{
    va_list Args;
    int Written;

    (void)dwFlags;
    if (!pszDest || !pszFormat || cchDest == 0)
        return STATUS_INVALID_PARAMETER;

    va_start(Args, pszFormat);
    Written = vswprintf(pszDest, cchDest, pszFormat, Args);
    va_end(Args);

    if (Written < 0 || (size_t)Written >= cchDest)
    {
        pszDest[cchDest - 1] = UNICODE_NULL;
        if (ppszDestEnd)
            *ppszDestEnd = pszDest + cchDest - 1;
        if (pcchRemaining)
            *pcchRemaining = 1;
        return STATUS_BUFFER_OVERFLOW;
    }

    if (ppszDestEnd)
        *ppszDestEnd = pszDest + Written;
    if (pcchRemaining)
        *pcchRemaining = cchDest - (size_t)Written;
    return STATUS_SUCCESS;
}
