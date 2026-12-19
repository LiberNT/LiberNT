/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for MappingGetServices and MappingFreeServices
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

static const struct
{
    LPCWSTR Guid;
    LPCWSTR Category;
    LPCWSTR Description;
    LPCWSTR Input[2];
    LPCWSTR Output;
    DWORD Type;
} Expected[SERVICE_COUNT] =
{
    { L"{2D64B439-6CAF-4F6B-B688-E5D0F4FAA7D7}", L"Script Detection", L"Microsoft Script Detection", { NULL }, NULL, 2 },
    { L"{3CACCDC8-5590-42DC-9A7B-B5A6B5B3B63B}", L"Transliteration",
      L"Microsoft Simplified Chinese to Traditional Chinese Transliteration", { L"Hani", L"Hans" }, L"Hant", 0 },
    { L"{3DD12A98-5AFD-4903-A13F-E17E6C0BFE01}", L"Transliteration", L"Microsoft Cyrillic to Latin Transliteration",
      { L"Cyrl" }, L"Latn", 0 },
    { L"{4BA2A721-E43D-41B7-B330-536AE1E48863}", L"Transliteration", L"Microsoft Hangul Decomposition Transliteration",
      { L"Hang" }, L"Hang", 0 },
    { L"{A3A8333B-F4FC-42F6-A0C4-0462FE7317CB}", L"Transliteration",
      L"Microsoft Traditional Chinese to Simplified Chinese Transliteration", { L"Hani", L"Hant" }, L"Hans", 0 },
    { L"{C4A4DCFE-2661-4D02-9835-F48187109803}", L"Transliteration", L"Microsoft Devanagari to Latin Transliteration",
      { L"Deva" }, L"Latn", 0 },
    { L"{D8B983B1-F8BF-4A2B-BCD5-5B5EA20613E1}", L"Transliteration", L"Microsoft Malayalam to Latin Transliteration",
      { L"Mlym" }, L"Latn", 0 },
    { L"{F4DFD825-91A4-489F-855E-9AD9BEE55727}", L"Transliteration", L"Microsoft Bengali to Latin Transliteration",
      { L"Beng" }, L"Latn", 0 },
    { L"{CF7E00B1-909B-4D95-A8F4-611F7C377702}", L"Language Detection", L"Microsoft Language Detection", { NULL }, NULL, 2 }
};

static void FormatGuid(const GUID *Guid, WCHAR *Text)
{
    _snwprintf(Text, 39, L"{%08lX-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X}", Guid->Data1, Guid->Data2, Guid->Data3,
               Guid->Data4[0], Guid->Data4[1], Guid->Data4[2], Guid->Data4[3], Guid->Data4[4], Guid->Data4[5],
               Guid->Data4[6], Guid->Data4[7]);
}

static void CheckList(LPWSTR *List, DWORD Count, LPCWSTR const *Wanted, DWORD Available, int Service, const char *What)
{
    DWORD i, WantedCount = 0;

    while (WantedCount < Available && Wanted[WantedCount])
        WantedCount++;
    ok(Count == WantedCount, "service %d has %lu %s\n", Service, Count, What);
    for (i = 0; i < min(Count, WantedCount); i++)
        ok(!lstrcmpW(List[i], Wanted[i]), "service %d, %s %lu is %S\n", Service, What, i, List[i]);
}

static void TestList(PMAPPING_SERVICE_INFO Services)
{
    static const LPCWSTR PlainText[] = { L"text/plain" };
    WCHAR Guid[40] = { 0 };
    int i;

    for (i = 0; i < SERVICE_COUNT; i++)
    {
        const MAPPING_SERVICE_INFO *Service = &Services[i];

        FormatGuid(&Service->guid, Guid);
        ok(!lstrcmpW(Guid, Expected[i].Guid), "service %d is %S\n", i, Guid);
        ok(Service->Size == sizeof(*Service), "service %d has the size %lu\n", i, (ULONG)Service->Size);
        ok(!lstrcmpW(Service->pszCategory, Expected[i].Category), "service %d is a %S\n", i, Service->pszCategory);
        ok(!lstrcmpW(Service->pszDescription, Expected[i].Description), "service %d: %S\n", i, Service->pszDescription);
        ok(Service->pszCopyright && *Service->pszCopyright, "service %d has no copyright\n", i);
        ok(Service->wMajorVersion == 1 && !Service->wMinorVersion && !Service->wBuildVersion && !Service->wStepVersion,
           "service %d is version %u.%u.%u.%u\n", i, Service->wMajorVersion, Service->wMinorVersion,
           Service->wBuildVersion, Service->wStepVersion);
        ok(Service->ServiceType == Expected[i].Type && !Service->IsOneToOneLanguageMapping && !Service->HasSubservices &&
           !Service->OnlineOnly, "service %d has the type %u\n", i, Service->ServiceType);
        ok(!Service->dwPrivateDataSize && !Service->pPrivateData, "service %d has private data\n", i);
        ok(Service->pContext != NULL, "service %d has no context\n", i);
        CheckList(Service->prgInputContentTypes, Service->dwInputContentTypesCount, PlainText, 1, i, "input types");
        CheckList(Service->prgOutputContentTypes, Service->dwOutputContentTypesCount, PlainText, 1, i, "output types");
        CheckList(Service->prgInputLanguages, Service->dwInputLanguagesCount, NULL, 0, i, "input languages");
        CheckList(Service->prgOutputLanguages, Service->dwOutputLanguagesCount, NULL, 0, i, "output languages");
        CheckList(Service->prgInputScripts, Service->dwInputScriptsCount, Expected[i].Input, 2, i, "input scripts");
        CheckList(Service->prgOutputScripts, Service->dwOutputScriptsCount, &Expected[i].Output, 1, i, "output scripts");
    }
}

static void CheckFilter(const char *Name, MAPPING_ENUM_OPTIONS *Options, ULONG Wanted)
{
    PMAPPING_SERVICE_INFO Found = (PMAPPING_SERVICE_INFO)1;
    DWORD Count = 77, i, Service = 0, WantedCount = 0;
    WCHAR Guid[40] = { 0 };
    HRESULT Result;

    Options->Size = sizeof(*Options);
    Result = pMappingGetServices(Options, &Found, &Count);
    for (i = 0; i < SERVICE_COUNT; i++)
        WantedCount += (Wanted >> i) & 1;
    if (!Wanted)
    {
        ok(Result == HRESULT_FROM_WIN32(ERROR_NO_DATA), "%s: 0x%08lx\n", Name, Result);
        ok(Found == (PMAPPING_SERVICE_INFO)1 && Count == 77, "%s wrote %p %lu\n", Name, Found, Count);
        return;
    }
    ok(Result == S_OK && Count == WantedCount, "%s: 0x%08lx, %lu services\n", Name, Result, Count);
    if (Result != S_OK)
        return;
    for (i = 0; i < Count; i++)
    {
        while (Service < SERVICE_COUNT && !((Wanted >> Service) & 1))
            Service++;
        if (Service == SERVICE_COUNT)
            break;
        FormatGuid(&Found[i].guid, Guid);
        ok(!lstrcmpW(Guid, Expected[Service].Guid), "%s: entry %lu is %S\n", Name, i, Guid);
        Service++;
    }
    ok_hex(pMappingFreeServices(Found), S_OK);
}

static void TestFilters(PMAPPING_SERVICE_INFO Services)
{
    static const struct
    {
        const char *Name;
        LPCWSTR Category, InputScript, OutputScript, InputType, OutputType;
        DWORD Online, Type;
        ULONG Wanted;
    } Tests[] =
    {
        { "no filter", NULL, NULL, NULL, NULL, NULL, 0, 0, 0x1ff },
        { "script detection", L"Script Detection", NULL, NULL, NULL, NULL, 0, 0, 0x001 },
        { "transliteration", L"Transliteration", NULL, NULL, NULL, NULL, 0, 0, 0x0fe },
        { "lower case", L"language detection", NULL, NULL, NULL, NULL, 0, 0, 0x100 },
        { "unknown category", L"Translation", NULL, NULL, NULL, NULL, 0, 0, 0 },
        { "from Latn", NULL, L"Latn", NULL, NULL, NULL, 0, 0, 0x101 },
        { "from Cyrl", NULL, L"Cyrl", NULL, NULL, NULL, 0, 0, 0x105 },
        { "from Hani", NULL, L"Hani", NULL, NULL, NULL, 0, 0, 0x113 },
        { "from Hant", NULL, L"Hant", NULL, NULL, NULL, 0, 0, 0x111 },
        { "to Latn", NULL, NULL, L"Latn", NULL, NULL, 0, 0, 0x1e5 },
        { "Deva to Latn", NULL, L"Deva", L"Latn", NULL, NULL, 0, 0, 0x121 },
        { "plain text", NULL, NULL, NULL, L"text/plain", L"text/plain", 0, 0, 0x1ff },
        { "html", NULL, NULL, NULL, L"text/html", NULL, 0, 0, 0 },
        { "online", NULL, NULL, NULL, NULL, NULL, ONLINE_SERVICES, 0, 0 },
        { "offline", NULL, NULL, NULL, NULL, NULL, OFFLINE_SERVICES, 0, 0x1ff },
        { "high level", NULL, NULL, NULL, NULL, NULL, 0, HIGHLEVEL_SERVICE_TYPES, 0x0fe },
        { "low level", NULL, NULL, NULL, NULL, NULL, 0, LOWLEVEL_SERVICE_TYPES, 0x1ff }
    };
    MAPPING_ENUM_OPTIONS Options;
    GUID Unknown = { 0x12345678, 1, 2, { 3, 4, 5, 6, 7, 8, 9, 10 } };
    int i;

    for (i = 0; i < _countof(Tests); i++)
    {
        ZeroMemory(&Options, sizeof(Options));
        Options.pszCategory = (LPWSTR)Tests[i].Category;
        Options.pszInputScript = (LPWSTR)Tests[i].InputScript;
        Options.pszOutputScript = (LPWSTR)Tests[i].OutputScript;
        Options.pszInputContentType = (LPWSTR)Tests[i].InputType;
        Options.pszOutputContentType = (LPWSTR)Tests[i].OutputType;
        Options.OnlineService = Tests[i].Online;
        Options.ServiceType = Tests[i].Type;
        CheckFilter(Tests[i].Name, &Options, Tests[i].Wanted);
    }

    for (i = 0; i < SERVICE_COUNT; i++)
    {
        ZeroMemory(&Options, sizeof(Options));
        Options.pGuid = &Services[i].guid;
        CheckFilter("guid", &Options, 1u << i);
    }
    ZeroMemory(&Options, sizeof(Options));
    Options.pGuid = &Unknown;
    CheckFilter("unknown guid", &Options, 0);
}

static void TestErrors(void)
{
    PMAPPING_SERVICE_INFO Found = (PMAPPING_SERVICE_INFO)1;
    MAPPING_ENUM_OPTIONS Options = { 0 };
    DWORD Count = 77;

    ok_hex(pMappingGetServices(NULL, NULL, &Count), E_INVALIDARG);
    ok_hex(pMappingGetServices(NULL, &Found, NULL), E_INVALIDARG);
    for (Options.Size = 0; Options.Size <= 2 * sizeof(Options); Options.Size += 4)
    {
        if (Options.Size == sizeof(Options))
            continue;
        ok(pMappingGetServices(&Options, &Found, &Count) == E_INVALIDARG, "size %lu\n", (ULONG)Options.Size);
    }
    ok(Found == (PMAPPING_SERVICE_INFO)1 && Count == 77, "a refused call wrote %p %lu\n", Found, Count);
    ok_hex(pMappingFreeServices(NULL), E_INVALIDARG);
}

START_TEST(services)
{
    PMAPPING_SERVICE_INFO Services = LoadServices();

    if (!Services)
        return;
    TestList(Services);
    TestFilters(Services);
    TestErrors();
    ok_hex(pMappingFreeServices(Services), S_OK);
}
