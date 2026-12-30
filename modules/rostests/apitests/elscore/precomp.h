/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Common definitions of the Extended Linguistic Services tests
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#include <apitest.h>
#include <stdio.h>
#include <elscore.h>

enum
{
    SCRIPT_DETECTION,
    SIMPLIFIED_TO_TRADITIONAL,
    CYRILLIC_TO_LATIN,
    HANGUL_DECOMPOSITION,
    TRADITIONAL_TO_SIMPLIFIED,
    DEVANAGARI_TO_LATIN,
    MALAYALAM_TO_LATIN,
    BENGALI_TO_LATIN,
    LANGUAGE_DETECTION,
    SERVICE_COUNT
};

extern HRESULT (WINAPI *pMappingGetServices)(PMAPPING_ENUM_OPTIONS, PMAPPING_SERVICE_INFO *, DWORD *);
extern HRESULT (WINAPI *pMappingFreeServices)(PMAPPING_SERVICE_INFO);
extern HRESULT (WINAPI *pMappingRecognizeText)(PMAPPING_SERVICE_INFO, LPCWSTR, DWORD, DWORD, PMAPPING_OPTIONS, PMAPPING_PROPERTY_BAG);
extern HRESULT (WINAPI *pMappingDoAction)(PMAPPING_PROPERTY_BAG, DWORD, LPCWSTR);
extern HRESULT (WINAPI *pMappingFreePropertyBag)(PMAPPING_PROPERTY_BAG);

PMAPPING_SERVICE_INFO LoadServices(void);
HRESULT Recognize(PMAPPING_SERVICE_INFO Service, LPCWSTR Text, DWORD Length, PMAPPING_PROPERTY_BAG Bag);
ULONG AddToChecksum(ULONG Checksum, const void *Data, SIZE_T Size);
