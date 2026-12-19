/*
 * PROJECT:     LiberNT Extended Linguistic Services
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Private definitions of the text services
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#include <windows.h>
#include <elscore.h>

typedef enum _ELS_SERVICE
{
    ElsScriptDetection,
    ElsSimplifiedToTraditional,
    ElsCyrillicToLatin,
    ElsHangulDecomposition,
    ElsTraditionalToSimplified,
    ElsDevanagariToLatin,
    ElsMalayalamToLatin,
    ElsBengaliToLatin,
    ElsLanguageDetection,
    ElsServiceCount
} ELS_SERVICE;

/* scripts.c */
LPCWSTR ElsGetScript(LPCWSTR Text, DWORD Length, DWORD *Used);
HRESULT ElsDetectScripts(LPCWSTR Text, DWORD Length, DWORD Index, PMAPPING_PROPERTY_BAG Bag);

/* transliteration.c */
HRESULT ElsTransliterate(ELS_SERVICE Service, LPCWSTR Text, DWORD Length, DWORD Index, PMAPPING_PROPERTY_BAG Bag);

/* language.c */
HRESULT ElsDetectLanguage(LPCWSTR Text, DWORD Length, DWORD Index, PMAPPING_PROPERTY_BAG Bag);

/* main.c */
PVOID ElsAllocate(SIZE_T Size);
void ElsFree(PVOID Memory);
HRESULT ElsSetSingleRange(PMAPPING_PROPERTY_BAG Bag, DWORD Start, DWORD End, PVOID Data, DWORD Size);
