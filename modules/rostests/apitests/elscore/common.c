/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Helpers of the Extended Linguistic Services tests
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

HRESULT (WINAPI *pMappingGetServices)(PMAPPING_ENUM_OPTIONS, PMAPPING_SERVICE_INFO *, DWORD *);
HRESULT (WINAPI *pMappingFreeServices)(PMAPPING_SERVICE_INFO);
HRESULT (WINAPI *pMappingRecognizeText)(PMAPPING_SERVICE_INFO, LPCWSTR, DWORD, DWORD, PMAPPING_OPTIONS, PMAPPING_PROPERTY_BAG);
HRESULT (WINAPI *pMappingDoAction)(PMAPPING_PROPERTY_BAG, DWORD, LPCWSTR);
HRESULT (WINAPI *pMappingFreePropertyBag)(PMAPPING_PROPERTY_BAG);

PMAPPING_SERVICE_INFO LoadServices(void)
{
    HMODULE Module = LoadLibraryW(L"elscore.dll");
    PMAPPING_SERVICE_INFO Services = NULL;
    DWORD Count = 0;
    HRESULT Result;

    ok(Module != NULL, "elscore.dll does not load, error %lu\n", GetLastError());
    if (!Module)
        return NULL;

    pMappingGetServices = (void *)GetProcAddress(Module, "MappingGetServices");
    pMappingFreeServices = (void *)GetProcAddress(Module, "MappingFreeServices");
    pMappingRecognizeText = (void *)GetProcAddress(Module, "MappingRecognizeText");
    pMappingDoAction = (void *)GetProcAddress(Module, "MappingDoAction");
    pMappingFreePropertyBag = (void *)GetProcAddress(Module, "MappingFreePropertyBag");
    ok(pMappingGetServices && pMappingFreeServices && pMappingRecognizeText && pMappingDoAction && pMappingFreePropertyBag,
       "an export is missing\n");
    if (!pMappingGetServices || !pMappingFreeServices || !pMappingRecognizeText || !pMappingDoAction ||
        !pMappingFreePropertyBag)
    {
        return NULL;
    }

    Result = pMappingGetServices(NULL, &Services, &Count);
    ok_hex(Result, S_OK);
    ok_int(Count, SERVICE_COUNT);
    return Count == SERVICE_COUNT ? Services : NULL;
}

HRESULT Recognize(PMAPPING_SERVICE_INFO Service, LPCWSTR Text, DWORD Length, PMAPPING_PROPERTY_BAG Bag)
{
    ZeroMemory(Bag, sizeof(*Bag));
    Bag->Size = sizeof(*Bag);
    return pMappingRecognizeText(Service, Text, Length, 0, NULL, Bag);
}

ULONG AddToChecksum(ULONG Checksum, const void *Data, SIZE_T Size)
{
    static ULONG Table[256];
    const BYTE *Bytes = Data;
    ULONG Value, i, j;

    if (!Table[1])
    {
        for (i = 0; i < _countof(Table); i++)
        {
            for (Value = i, j = 0; j < 8; j++)
                Value = (Value >> 1) ^ (0xEDB88320 & (0 - (Value & 1)));
            Table[i] = Value;
        }
    }
    while (Size--)
        Checksum = (Checksum >> 8) ^ Table[(Checksum ^ *Bytes++) & 0xff];
    return Checksum;
}
