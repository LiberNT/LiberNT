/*
 * PROJECT:     LiberNT Extended Linguistic Services
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Service enumeration and text recognition
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "elscore_private.h"

typedef struct _ELS_SERVICE_ENTRY
{
    GUID Guid;
    LPCWSTR Category;
    LPCWSTR Description;
    LPCWSTR InputScripts[2];
    LPCWSTR OutputScript;
    DWORD Type;
} ELS_SERVICE_ENTRY;

typedef struct _ELS_REQUEST
{
    ELS_SERVICE Service;
    DWORD Length;
    DWORD Index;
    MAPPING_OPTIONS Options;
    PMAPPING_PROPERTY_BAG Bag;
    WCHAR Text[ANYSIZE_ARRAY];
} ELS_REQUEST;

static const WCHAR DetectionScript[] = L"Script Detection";
static const WCHAR DetectionLanguage[] = L"Language Detection";
static const WCHAR Transliteration[] = L"Transliteration";
static const WCHAR ContentType[] = L"text/plain";

static const ELS_SERVICE_ENTRY Services[ElsServiceCount] =
{
    {
        { 0x2d64b439, 0x6caf, 0x4f6b, { 0xb6, 0x88, 0xe5, 0xd0, 0xf4, 0xfa, 0xa7, 0xd7 } },
        DetectionScript, L"Microsoft Script Detection", { NULL }, NULL, LOWLEVEL_SERVICE_TYPES
    },
    {
        { 0x3caccdc8, 0x5590, 0x42dc, { 0x9a, 0x7b, 0xb5, 0xa6, 0xb5, 0xb3, 0xb6, 0x3b } },
        Transliteration, L"Microsoft Simplified Chinese to Traditional Chinese Transliteration",
        { L"Hani", L"Hans" }, L"Hant"
    },
    {
        { 0x3dd12a98, 0x5afd, 0x4903, { 0xa1, 0x3f, 0xe1, 0x7e, 0x6c, 0x0b, 0xfe, 0x01 } },
        Transliteration, L"Microsoft Cyrillic to Latin Transliteration", { L"Cyrl" }, L"Latn"
    },
    {
        { 0x4ba2a721, 0xe43d, 0x41b7, { 0xb3, 0x30, 0x53, 0x6a, 0xe1, 0xe4, 0x88, 0x63 } },
        Transliteration, L"Microsoft Hangul Decomposition Transliteration", { L"Hang" }, L"Hang"
    },
    {
        { 0xa3a8333b, 0xf4fc, 0x42f6, { 0xa0, 0xc4, 0x04, 0x62, 0xfe, 0x73, 0x17, 0xcb } },
        Transliteration, L"Microsoft Traditional Chinese to Simplified Chinese Transliteration",
        { L"Hani", L"Hant" }, L"Hans"
    },
    {
        { 0xc4a4dcfe, 0x2661, 0x4d02, { 0x98, 0x35, 0xf4, 0x81, 0x87, 0x10, 0x98, 0x03 } },
        Transliteration, L"Microsoft Devanagari to Latin Transliteration", { L"Deva" }, L"Latn"
    },
    {
        { 0xd8b983b1, 0xf8bf, 0x4a2b, { 0xbc, 0xd5, 0x5b, 0x5e, 0xa2, 0x06, 0x13, 0xe1 } },
        Transliteration, L"Microsoft Malayalam to Latin Transliteration", { L"Mlym" }, L"Latn"
    },
    {
        { 0xf4dfd825, 0x91a4, 0x489f, { 0x85, 0x5e, 0x9a, 0xd9, 0xbe, 0xe5, 0x57, 0x27 } },
        Transliteration, L"Microsoft Bengali to Latin Transliteration", { L"Beng" }, L"Latn"
    },
    {
        { 0xcf7e00b1, 0x909b, 0x4d95, { 0xa8, 0xf4, 0x61, 0x1f, 0x7c, 0x37, 0x77, 0x02 } },
        DetectionLanguage, L"Microsoft Language Detection", { NULL }, NULL, LOWLEVEL_SERVICE_TYPES
    }
};

PVOID ElsAllocate(SIZE_T Size)
{
    return HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, max(Size, 1));
}

void ElsFree(PVOID Memory)
{
    HeapFree(GetProcessHeap(), 0, Memory);
}

HRESULT ElsSetSingleRange(PMAPPING_PROPERTY_BAG Bag, DWORD Start, DWORD End, PVOID Data, DWORD Size)
{
    PMAPPING_DATA_RANGE Range = ElsAllocate(sizeof(*Range));

    if (!Range)
    {
        ElsFree(Data);
        return E_OUTOFMEMORY;
    }

    Range->dwStartIndex = Start;
    Range->dwEndIndex = End;
    Range->pData = Data;
    Range->dwDataSize = Size;
    Range->pszContentType = (LPWSTR)ContentType;
    Range->pszDescription = (LPWSTR)L"";
    Bag->prgResultRanges = Range;
    Bag->dwRangesCount = 1;
    return S_OK;
}

static BOOL SameText(LPCWSTR Left, LPCWSTR Right)
{
    return CompareStringOrdinal(Left, -1, Right, -1, TRUE) == CSTR_EQUAL;
}

static BOOL MatchesScript(LPCWSTR Wanted, LPCWSTR const *Scripts, DWORD Count)
{
    DWORD i;

    if (!Wanted || !Scripts[0])
        return TRUE;
    for (i = 0; i < Count; i++)
    {
        if (Scripts[i] && SameText(Wanted, Scripts[i]))
            return TRUE;
    }
    return FALSE;
}

static BOOL Matches(const ELS_SERVICE_ENTRY *Entry, const MAPPING_ENUM_OPTIONS *Options)
{
    if (!Options)
        return TRUE;

    return (!Options->pszCategory || SameText(Options->pszCategory, Entry->Category)) &&
           MatchesScript(Options->pszInputScript, Entry->InputScripts, ARRAYSIZE(Entry->InputScripts)) &&
           MatchesScript(Options->pszOutputScript, &Entry->OutputScript, 1) &&
           (!Options->pszInputContentType || SameText(Options->pszInputContentType, ContentType)) &&
           (!Options->pszOutputContentType || SameText(Options->pszOutputContentType, ContentType)) &&
           (!Options->pGuid || IsEqualGUID(Options->pGuid, &Entry->Guid)) &&
           Options->OnlineService != ONLINE_SERVICES &&
           (Options->ServiceType != HIGHLEVEL_SERVICE_TYPES || Entry->Type != LOWLEVEL_SERVICE_TYPES);
}

static LPWSTR *SetList(LPWSTR **List, DWORD *Count, LPWSTR *Slot, LPCWSTR const *Items, DWORD Available)
{
    DWORD i;

    *List = Slot;
    for (i = 0; i < Available && Items[i]; i++)
        *Slot++ = (LPWSTR)Items[i];
    *Count = i;
    if (!i)
        *List = NULL;
    return Slot;
}

HRESULT WINAPI MappingGetServices(
    PMAPPING_ENUM_OPTIONS Options,
    PMAPPING_SERVICE_INFO *ServiceList,
    DWORD *ServiceCount)
{
    static const LPCWSTR ContentTypes[] = { ContentType };
    PMAPPING_SERVICE_INFO Info;
    LPWSTR *Slot;
    DWORD Count = 0, i;

    if (!ServiceList || !ServiceCount || (Options && Options->Size != sizeof(*Options)))
        return E_INVALIDARG;

    for (i = 0; i < ElsServiceCount; i++)
        Count += Matches(&Services[i], Options);
    if (!Count)
        return HRESULT_FROM_WIN32(ERROR_NO_DATA);

    Info = ElsAllocate(Count * (sizeof(*Info) + 5 * sizeof(LPWSTR)));
    if (!Info)
        return E_OUTOFMEMORY;

    *ServiceList = Info;
    *ServiceCount = Count;
    Slot = (LPWSTR *)(Info + Count);
    for (i = 0; i < ElsServiceCount; i++)
    {
        const ELS_SERVICE_ENTRY *Entry = &Services[i];

        if (!Matches(Entry, Options))
            continue;

        Info->Size = sizeof(*Info);
        Info->pszCopyright = (LPWSTR)L"Copyright (c) Microsoft Corporation. All rights reserved.";
        Info->wMajorVersion = 1;
        Slot = SetList(&Info->prgInputContentTypes, &Info->dwInputContentTypesCount, Slot, ContentTypes, 1);
        Slot = SetList(&Info->prgOutputContentTypes, &Info->dwOutputContentTypesCount, Slot, ContentTypes, 1);
        Slot = SetList(&Info->prgInputScripts, &Info->dwInputScriptsCount, Slot,
                       Entry->InputScripts, ARRAYSIZE(Entry->InputScripts));
        Slot = SetList(&Info->prgOutputScripts, &Info->dwOutputScriptsCount, Slot, &Entry->OutputScript, 1);
        Info->guid = Entry->Guid;
        Info->pszCategory = (LPWSTR)Entry->Category;
        Info->pszDescription = (LPWSTR)Entry->Description;
        Info->pContext = (LPVOID)Entry;
        Info->ServiceType = Entry->Type;
        Info++;
    }
    return S_OK;
}

HRESULT WINAPI MappingFreeServices(PMAPPING_SERVICE_INFO ServiceInfo)
{
    if (!ServiceInfo)
        return E_INVALIDARG;

    ElsFree(ServiceInfo);
    return S_OK;
}

static HRESULT Recognize(ELS_SERVICE Service, LPCWSTR Text, DWORD Length, DWORD Index, PMAPPING_PROPERTY_BAG Bag)
{
    HRESULT Result;

    switch (Service)
    {
        case ElsScriptDetection:
            Result = ElsDetectScripts(Text, Length, Index, Bag);
            break;
        case ElsLanguageDetection:
            Result = ElsDetectLanguage(Text, Length, Index, Bag);
            break;
        default:
            Result = ElsTransliterate(Service, Text, Length, Index, Bag);
            break;
    }
    if (SUCCEEDED(Result))
        Bag->pContext = (LPVOID)&Services[Service];
    return Result;
}

static void CALLBACK RecognizeLater(PTP_CALLBACK_INSTANCE Instance, PVOID Parameter)
{
    ELS_REQUEST *Request = Parameter;
    HRESULT Result;

    Result = Recognize(Request->Service, Request->Text, Request->Length, Request->Index, Request->Bag);
    Request->Options.pfnRecognizeCallback(Request->Bag, Request->Options.pRecognizeCallerData,
                                          Request->Options.dwRecognizeCallerDataSize, Result);
    ElsFree(Request);
}

static HRESULT QueueRecognition(
    ELS_SERVICE Service,
    LPCWSTR Text,
    DWORD Length,
    DWORD Index,
    const MAPPING_OPTIONS *Options,
    PMAPPING_PROPERTY_BAG Bag)
{
    ELS_REQUEST *Request = ElsAllocate(sizeof(*Request) + (SIZE_T)Length * sizeof(WCHAR));
    HRESULT Result;

    if (!Request)
        return E_OUTOFMEMORY;

    Request->Service = Service;
    Request->Length = Length;
    Request->Index = Index;
    Request->Options = *Options;
    Request->Bag = Bag;
    CopyMemory(Request->Text, Text, (SIZE_T)Length * sizeof(WCHAR));
    if (TrySubmitThreadpoolCallback(RecognizeLater, Request, NULL))
        return S_OK;

    Result = HRESULT_FROM_WIN32(GetLastError());
    ElsFree(Request);
    return Result;
}

static BOOL IsService(LPCVOID Context)
{
    const ULONG_PTR Offset = (ULONG_PTR)Context - (ULONG_PTR)Services;

    return Offset < sizeof(Services) && Offset % sizeof(Services[0]) == 0;
}

HRESULT WINAPI MappingRecognizeText(
    PMAPPING_SERVICE_INFO ServiceInfo,
    LPCWSTR Text,
    DWORD Length,
    DWORD Index,
    PMAPPING_OPTIONS Options,
    PMAPPING_PROPERTY_BAG Bag)
{
    ELS_SERVICE Service;

    if (!ServiceInfo || ServiceInfo->Size != sizeof(*ServiceInfo) || !IsService(ServiceInfo->pContext) ||
        !Text || !Length || Index >= Length ||
        !Bag || Bag->Size != sizeof(*Bag) || Bag->prgResultRanges || Bag->pContext)
    {
        return E_INVALIDARG;
    }
    if (Options)
    {
        if (Options->Size != sizeof(*Options) || Options->dwServiceFlag ||
            (Options->pszInputContentType && !SameText(Options->pszInputContentType, ContentType)))
        {
            return E_INVALIDARG;
        }
    }

    Service = (ELS_SERVICE)((const ELS_SERVICE_ENTRY *)ServiceInfo->pContext - Services);
    if (Options && Options->pfnRecognizeCallback)
        return QueueRecognition(Service, Text, Length, Index, Options, Bag);
    return Recognize(Service, Text, Length, Index, Bag);
}

HRESULT WINAPI MappingDoAction(PMAPPING_PROPERTY_BAG Bag, DWORD RangeIndex, LPCWSTR ActionId)
{
    if (!Bag || Bag->Size != sizeof(*Bag) || !IsService(Bag->pContext) ||
        RangeIndex >= Bag->dwRangesCount || !ActionId)
    {
        return E_INVALIDARG;
    }
    return HRESULT_FROM_WIN32(ERROR_CALL_NOT_IMPLEMENTED);
}

HRESULT WINAPI MappingFreePropertyBag(PMAPPING_PROPERTY_BAG Bag)
{
    if (!Bag || Bag->Size != sizeof(*Bag) || !IsService(Bag->pContext))
        return E_INVALIDARG;

    if (Bag->pContext != &Services[ElsScriptDetection] && Bag->prgResultRanges)
        ElsFree(Bag->prgResultRanges->pData);
    ElsFree(Bag->prgResultRanges);
    ZeroMemory(Bag, sizeof(*Bag));
    Bag->Size = sizeof(*Bag);
    return S_OK;
}

BOOL WINAPI DllMain(HINSTANCE Instance, DWORD Reason, LPVOID Reserved)
{
    if (Reason == DLL_PROCESS_ATTACH)
        DisableThreadLibraryCalls(Instance);
    return TRUE;
}
