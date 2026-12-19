/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for MappingRecognizeText, script and language detection
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

/* Only the ranges and the context of a bag have to be empty, its service data stays as it is */
static void TestFilledBags(PMAPPING_SERVICE_INFO Services)
{
    MAPPING_PROPERTY_BAG Bag;
    HRESULT Result;
    UINT Field;

    for (Field = 0; Field < 5; Field++)
    {
        const BOOL Refused = Field == 1 || Field == 4;

        ZeroMemory(&Bag, sizeof(Bag));
        Bag.Size = sizeof(Bag);
        switch (Field)
        {
            case 0: Bag.dwRangesCount = 3; break;
            case 1: Bag.prgResultRanges = (PMAPPING_DATA_RANGE)&Bag; break;
            case 2: Bag.pServiceData = &Bag; break;
            case 3: Bag.dwServiceDataSize = 4; break;
            case 4: Bag.pContext = &Bag; break;
        }
        Result = pMappingRecognizeText(&Services[0], L"abc", 3, 0, NULL, &Bag);
        ok(Result == (Refused ? E_INVALIDARG : S_OK), "field %u: 0x%08lx\n", Field, Result);
        if (Result != S_OK)
            continue;
        ok(Bag.dwRangesCount == 1 && Bag.prgResultRanges, "field %u: %lu ranges\n", Field, Bag.dwRangesCount);
        ok(Bag.pServiceData == (Field == 2 ? &Bag : NULL) && Bag.dwServiceDataSize == (Field == 3 ? 4 : 0),
           "field %u: service data %p, %lu bytes\n", Field, Bag.pServiceData, Bag.dwServiceDataSize);
        Bag.pServiceData = NULL;
        ok_hex(pMappingFreePropertyBag(&Bag), S_OK);
        ok(!Bag.pServiceData && !Bag.dwServiceDataSize, "field %u: the freed bag keeps %p, %lu bytes\n", Field, Bag.pServiceData,
           Bag.dwServiceDataSize);
    }
}

static void TestErrors(PMAPPING_SERVICE_INFO Services)
{
    MAPPING_SERVICE_INFO Broken = Services[SCRIPT_DETECTION];
    MAPPING_PROPERTY_BAG Bag, Filled;
    MAPPING_OPTIONS Options = { sizeof(Options) };
    DWORD i;

#define CHECK_TEXT(Expected, Service, Text, Length, Index, OptionList, BagPointer) \
    do \
    { \
        ZeroMemory(&Bag, sizeof(Bag)); \
        Bag.Size = sizeof(Bag); \
        ok_hex(pMappingRecognizeText(Service, Text, Length, Index, OptionList, BagPointer), Expected); \
    } while (0)

    for (i = 0; i < SERVICE_COUNT; i++)
    {
        CHECK_TEXT(E_INVALIDARG, &Services[i], L"abc", 0, 0, NULL, &Bag);
        CHECK_TEXT(E_INVALIDARG, &Services[i], NULL, 3, 0, NULL, &Bag);
        CHECK_TEXT(E_INVALIDARG, &Services[i], NULL, 0, 0, NULL, &Bag);
        CHECK_TEXT(E_INVALIDARG, &Services[i], L"abc", 3, 3, NULL, &Bag);
        CHECK_TEXT(E_INVALIDARG, &Services[i], L"abc", 3, 4, NULL, &Bag);
        CHECK_TEXT(E_INVALIDARG, &Services[i], L"abc", 3, 0, NULL, NULL);
    }
    CHECK_TEXT(E_INVALIDARG, NULL, L"abc", 3, 0, NULL, &Bag);
    Broken.Size = 0;
    CHECK_TEXT(E_INVALIDARG, &Broken, L"abc", 3, 0, NULL, &Bag);
    Broken.Size = sizeof(Broken);
    Broken.pContext = NULL;
    CHECK_TEXT(E_INVALIDARG, &Broken, L"abc", 3, 0, NULL, &Bag);

    for (Options.Size = 0; Options.Size <= sizeof(Options) + 16; Options.Size += 4)
    {
        ZeroMemory(&Bag, sizeof(Bag));
        Bag.Size = sizeof(Bag);
        ok(pMappingRecognizeText(&Services[0], L"abc", 3, 0, &Options, &Bag) ==
           (Options.Size == sizeof(Options) ? S_OK : E_INVALIDARG), "option size %lu\n", (ULONG)Options.Size);
        if (Options.Size == sizeof(Options))
            ok_hex(pMappingFreePropertyBag(&Bag), S_OK);
    }
    Options.Size = sizeof(Options);
    for (i = 0; i < 32; i++)
    {
        Options.dwServiceFlag = 1u << i;
        CHECK_TEXT(E_INVALIDARG, &Services[0], L"abc", 3, 0, &Options, &Bag);
    }
    Options.dwServiceFlag = 0;
    Options.pszInputContentType = (LPWSTR)L"text/html";
    CHECK_TEXT(E_INVALIDARG, &Services[0], L"abc", 3, 0, &Options, &Bag);
    Options.pszInputContentType = NULL;
    Options.pszInputLanguage = Options.pszOutputLanguage = Options.pszInputScript = (LPWSTR)L"xx";
    Options.pszOutputScript = Options.pszOutputContentType = Options.pszUILanguage = (LPWSTR)L"xx";
    CHECK_TEXT(S_OK, &Services[0], L"abc", 3, 0, &Options, &Bag);
    ok_hex(pMappingFreePropertyBag(&Bag), S_OK);

    ZeroMemory(&Bag, sizeof(Bag));
    ok_hex(pMappingRecognizeText(&Services[0], L"abc", 3, 0, NULL, &Bag), E_INVALIDARG);
    ok_hex(pMappingFreePropertyBag(NULL), E_INVALIDARG);
    ok_hex(pMappingFreePropertyBag(&Bag), E_INVALIDARG);
    Bag.Size = sizeof(Bag);
    ok_hex(pMappingFreePropertyBag(&Bag), E_INVALIDARG);
    TestFilledBags(Services);

    ZeroMemory(&Bag, sizeof(Bag));
    Bag.Size = sizeof(Bag);
    Bag.pCallerData = &Bag;
    Bag.dwCallerDataSize = 7;
    ok_hex(pMappingRecognizeText(&Services[0], L"abc", 3, 0, NULL, &Bag), S_OK);
    ok(Bag.pCallerData == &Bag && Bag.dwCallerDataSize == 7, "caller data %p %lu\n", Bag.pCallerData, Bag.dwCallerDataSize);
    ok(Bag.pContext != NULL, "the bag has no context\n");
    Filled = Bag;
    ok_hex(pMappingRecognizeText(&Services[0], L"abc", 3, 0, NULL, &Bag), E_INVALIDARG);
    ok(!memcmp(&Bag, &Filled, sizeof(Bag)), "a refused call changed the bag\n");
    ok_hex(pMappingDoAction(&Bag, 0, L"x"), HRESULT_FROM_WIN32(ERROR_CALL_NOT_IMPLEMENTED));
    ok_hex(pMappingDoAction(&Bag, 5, L"x"), E_INVALIDARG);
    ok_hex(pMappingDoAction(&Bag, 0, NULL), E_INVALIDARG);
    ok_hex(pMappingDoAction(NULL, 0, L"x"), E_INVALIDARG);
    ok_hex(pMappingFreePropertyBag(&Bag), S_OK);
    ok(Bag.Size == sizeof(Bag) && !Bag.prgResultRanges && !Bag.dwRangesCount && !Bag.pServiceData && !Bag.pContext,
       "the freed bag keeps %lu %p %lu %p %p\n", (ULONG)Bag.Size, Bag.prgResultRanges, Bag.dwRangesCount, Bag.pServiceData,
       Bag.pContext);
    ok_hex(pMappingFreePropertyBag(&Bag), E_INVALIDARG);
}

static void CheckScripts(PMAPPING_SERVICE_INFO Service, LPCWSTR Text, DWORD Index, const char *Expected)
{
    MAPPING_PROPERTY_BAG Bag = { sizeof(Bag) };
    char Got[512] = "";
    HRESULT Result;
    DWORD i;

    Result = pMappingRecognizeText(Service, Text, lstrlenW(Text), Index, NULL, &Bag);
    ok(Result == S_OK, "%s: 0x%08lx\n", wine_dbgstr_w(Text), Result);
    if (Result != S_OK)
        return;
    for (i = 0; i < Bag.dwRangesCount; i++)
    {
        const MAPPING_DATA_RANGE *Range = &Bag.prgResultRanges[i];

        sprintf(Got + strlen(Got), "%s%lu-%lu %S", i ? ", " : "", Range->dwStartIndex, Range->dwEndIndex, (LPWSTR)Range->pData);
        ok(Range->dwDataSize == (lstrlenW(Range->pData) + 1) * sizeof(WCHAR), "%s: range %lu has %lu bytes\n",
           wine_dbgstr_w(Text), i, Range->dwDataSize);
        ok(!lstrcmpW(Range->pszContentType, L"text/plain"), "%s: range %lu is %S\n", wine_dbgstr_w(Text), i,
           Range->pszContentType);
        ok(Range->pszDescription && !*Range->pszDescription && !Range->dwDescriptionLength && !Range->prgActionIds && !Range->dwActionsCount &&
           !Range->prgActionDisplayNames, "%s: range %lu has %p %lu %p %lu %p\n", wine_dbgstr_w(Text), i,
           Range->pszDescription, Range->dwDescriptionLength, Range->prgActionIds, Range->dwActionsCount, Range->prgActionDisplayNames);
    }
    ok(!strcmp(Got, Expected), "%s from %lu: expected \"%s\", got \"%s\"\n", wine_dbgstr_w(Text), Index, Expected, Got);
    ok(!Bag.pServiceData && !Bag.dwServiceDataSize, "%s: service data\n", wine_dbgstr_w(Text));
    ok_hex(pMappingFreePropertyBag(&Bag), S_OK);
}

static void TestScripts(PMAPPING_SERVICE_INFO Service)
{
    static const struct
    {
        LPCWSTR Text;
        DWORD Index;
        const char *Expected;
    } Tests[] =
    {
        { L"a", 0, "0-0 Latn" },
        { L"123 !?", 0, "0-5 " },
        { L"  abc", 0, "0-4 Latn" },
        { L"  abc  ", 0, "0-6 Latn" },
        { L"123abc", 0, "0-5 Latn" },
        { L"(\x043f\x0440)", 0, "0-3 Cyrl" },
        { L"abc  \x043f", 0, "0-4 Latn, 5-5 Cyrl" },
        { L"\x0301" L"abc", 0, "0-3 Latn" },
        { L"a\x0301", 0, "0-1 Latn" },
        { L"\x0301", 0, "0-0 " },
        { L"e\x0301\x0430\x0301", 0, "0-1 Latn, 2-3 Cyrl" },
        { L"hello \x043f\x0440\x0438\x0432\x0435\x0442 world", 0, "0-5 Latn, 6-12 Cyrl, 13-17 Latn" },
        { L"\x4e00\x3001\x3042", 0, "0-1 Hani, 2-2 Hira" },
        { L"\x30fc", 0, "0-0 " },
        { L"\x3042\x30fc\x30a2", 0, "0-1 Hira, 2-2 Kana" },
        { L"\x65e5\x672c\x8a9e\x306f", 0, "0-2 Hani, 3-3 Hira" },
        { L"\xd55c\xad6d\xc5b4", 0, "0-2 Hang" },
        { L"abc\x05d0\x05d1 12", 0, "0-2 Latn, 3-7 Hebr" },
        { L"a.b \x03b1.\x03b2", 0, "0-3 Latn, 4-6 Grek" },
        { L"\x0915\x0964\x0985", 0, "0-1 Deva, 2-2 Beng" },
        { L"a\xd835\xdc00z", 0, "0-3 Latn" },
        { L"\xd83d\xde00 hi", 0, "0-2 Zzzz, 3-4 Latn" },
        { L"\xd83d", 0, "0-0 Zzzz" },
        { L"\xd800x", 0, "0-0 Zzzz, 1-1 Latn" },
        { L"a\xe000" L"b", 0, "0-0 Latn, 1-1 Zzzz, 2-2 Latn" },
        { L"a\x200d" L"b", 0, "0-2 Latn" },
        { L"\x043f\x0440\x4e07 ab", 0, "0-1 Cyrl, 2-3 Hani, 4-5 Latn" },
        { L"\x043f\x0440\x4e07 ab", 1, "1-1 Cyrl, 2-3 Hani, 4-5 Latn" },
        { L"\x043f\x0440\x4e07 ab", 2, "2-3 Hani, 4-5 Latn" },
        { L"\x043f\x0440\x4e07 ab", 5, "5-5 Latn" }
    };
    MAPPING_PROPERTY_BAG Bag;
    ULONG Character, Checksum = ~0u, Failures = 0, Length;
    WCHAR Text[2];
    int i;

    for (i = 0; i < _countof(Tests); i++)
        CheckScripts(Service, Tests[i].Text, Tests[i].Index, Tests[i].Expected);

    for (Character = 1; Character < 0x110000; Character++)
    {
        Length = 1;
        Text[0] = (WCHAR)Character;
        if (Character >= 0x10000)
        {
            Text[0] = (WCHAR)(0xd800 + ((Character - 0x10000) >> 10));
            Text[1] = (WCHAR)(0xdc00 + ((Character - 0x10000) & 0x3ff));
            Length = 2;
        }
        if (Recognize(Service, Text, Length, &Bag) != S_OK)
        {
            Failures++;
            continue;
        }
        if (Bag.dwRangesCount != 1 || Bag.prgResultRanges->dwEndIndex != Length - 1)
            Failures++;
        Checksum = AddToChecksum(Checksum, Bag.prgResultRanges->pData, Bag.prgResultRanges->dwDataSize);
        pMappingFreePropertyBag(&Bag);
    }
    ok(!Failures, "%lu characters have no single script\n", Failures);
    ok(Checksum == 0x4184e3c7, "the scripts of all characters have the checksum 0x%08lx\n", Checksum);
}

static void TestLanguages(PMAPPING_SERVICE_INFO Service)
{
    static const struct
    {
        LPCWSTR Text;
        LPCWSTR First;
    } Tests[] =
    {
        { L"The quick brown fox jumps over the lazy dog and runs into the forest.", L"en" },
        { L"Please open the window, it is very warm in here today.", L"en" },
        { L"Le chat est assis sur la table de la cuisine et il dort depuis ce matin.", L"fr" },
        { L"Der Hund liegt unter dem Tisch und schl\x00e4" L"ft seit heute Morgen in der K\x00fc" L"che.", L"de" },
        { L"El perro est\x00e1 debajo de la mesa y duerme desde esta ma\x00f1" L"ana en la cocina.", L"es" },
        { L"Il cane \x00e8 sotto il tavolo e dorme da questa mattina nella cucina.", L"it" },
        { L"De hond ligt onder de tafel en slaapt sinds vanmorgen in de keuken.", L"nl" },
        { L"\x039f \x03c3\x03ba\x03cd\x03bb\x03bf\x03c2 \x03ba\x03bf\x03b9\x03bc\x03ac\x03c4\x03b1\x03b9", L"el" },
        { L"\x05d4\x05db\x05dc\x05d1 \x05d9\x05e9\x05df", L"he" },
        { L"\x0627\x0644\x0643\x0644\x0628 \x0646\x0627\x0626\x0645 \x062a\x062d\x062a \x0627\x0644\x0637\x0627\x0648\x0644\x0629", L"ar" },
        { L"\x3053\x308c\x306f\x65e5\x672c\x8a9e\x306e\x6587\x3067\x3059\x3002", L"ja" },
        { L"\xc774\xac83\xc740 \xd55c\xad6d\xc5b4 \xbb38\xc7a5\xc785\xb2c8\xb2e4.", L"ko" },
        { L"\x8fd9\x662f\x4e00\x4e2a\x4e2d\x6587\x53e5\x5b50\x3002", L"zh-Hans" },
        { L"\x72d7\x5f9e\x65e9\x4e0a\x958b\x59cb\x5c31\x5728\x5eda\x623f\x7684\x684c\x5b50", L"zh-Hant" },
        { L"123", L"" },
        { L"a", L"" },
        { L"hello", L"" }
    };
    MAPPING_PROPERTY_BAG Bag;
    int i;

    for (i = 0; i < _countof(Tests); i++)
    {
        const MAPPING_DATA_RANGE *Range;
        const DWORD *Counts;
        LPCWSTR Name;
        DWORD Names = 0, Size = sizeof(WCHAR), j;
        HRESULT Result = Recognize(Service, Tests[i].Text, lstrlenW(Tests[i].Text), &Bag);

        ok(Result == S_OK && Bag.dwRangesCount == 1, "text %d: 0x%08lx, %lu ranges\n", i, Result, Bag.dwRangesCount);
        if (Result != S_OK)
            continue;
        Range = Bag.prgResultRanges;
        ok(Range->dwStartIndex == 0 && Range->dwEndIndex == lstrlenW(Tests[i].Text) - 1, "text %d: range %lu-%lu\n", i,
           Range->dwStartIndex, Range->dwEndIndex);
        ok(Range->pszDescription && !*Range->pszDescription, "text %d: the description is %s\n", i,
           wine_dbgstr_w(Range->pszDescription));
        ok(!lstrcmpW(Range->pData, Tests[i].First), "text %d is %S, not %S\n", i, (LPWSTR)Range->pData, Tests[i].First);
        for (Name = Range->pData; *Name; Name += lstrlenW(Name) + 1)
        {
            Names++;
            Size += (lstrlenW(Name) + 1) * sizeof(WCHAR);
        }
        ok(Range->dwDataSize == Size, "text %d: %lu bytes of names, not %lu\n", i, Range->dwDataSize, Size);
        ok(Bag.dwServiceDataSize == Names * sizeof(DWORD), "text %d: %lu bytes of counts for %lu names\n", i,
           Bag.dwServiceDataSize, Names);
        Counts = Bag.pServiceData;
        for (j = 1; Counts && j < Names && Counts[j - 1] >= Counts[j]; j++)
            ;
        ok(!Names || (Counts && j == Names), "text %d: count %lu of %lu is larger than the one before\n", i, j, Names);
        ok_hex(pMappingFreePropertyBag(&Bag), S_OK);
    }
}

typedef struct _ANSWER
{
    HANDLE Event;
    MAPPING_PROPERTY_BAG *Bag;
    DWORD Size;
    HRESULT Result;
    DWORD Thread;
    WCHAR Data[16];
} ANSWER;

static void CALLBACK TakeAnswer(PMAPPING_PROPERTY_BAG Bag, LPVOID Data, DWORD Size, HRESULT Result)
{
    ANSWER *Answer = Data;

    Answer->Bag = Bag;
    Answer->Size = Size;
    Answer->Result = Result;
    Answer->Thread = GetCurrentThreadId();
    if (SUCCEEDED(Result) && Bag->dwRangesCount)
        CopyMemory(Answer->Data, Bag->prgResultRanges->pData, min(Bag->prgResultRanges->dwDataSize, 15 * sizeof(WCHAR)));
    SetEvent(Answer->Event);
}

static void TestCallback(PMAPPING_SERVICE_INFO Services)
{
    static const struct
    {
        int Service;
        LPCWSTR Data;
    } Tests[] =
    {
        { SCRIPT_DETECTION, L"Latn" }, { SIMPLIFIED_TO_TRADITIONAL, L"abc \x842c" }, { LANGUAGE_DETECTION, L"zh-Hans" }
    };
    MAPPING_OPTIONS Options = { sizeof(Options) };
    MAPPING_PROPERTY_BAG Bag;
    ANSWER Answer;
    WCHAR Text[8];
    int i;

    for (i = 0; i < _countof(Tests); i++)
    {
        ZeroMemory(&Answer, sizeof(Answer));
        ZeroMemory(&Bag, sizeof(Bag));
        Bag.Size = sizeof(Bag);
        Answer.Event = CreateEventW(NULL, TRUE, FALSE, NULL);
        Options.pfnRecognizeCallback = TakeAnswer;
        Options.pRecognizeCallerData = &Answer;
        Options.dwRecognizeCallerDataSize = 7;
        lstrcpyW(Text, L"abc \x4e07");
        ok_hex(pMappingRecognizeText(&Services[Tests[i].Service], Text, 5, 0, &Options, &Bag), S_OK);
        WaitForSingleObject(Answer.Event, INFINITE);
        ok_hex(Answer.Result, S_OK);
        ok(Answer.Bag == &Bag && Answer.Size == 7, "callback got %p %lu\n", Answer.Bag, Answer.Size);
        ok(Answer.Thread != GetCurrentThreadId(), "the callback ran on the calling thread\n");
        ok(!lstrcmpW(Answer.Data, Tests[i].Data), "service %d gave %s\n", Tests[i].Service, wine_dbgstr_w(Answer.Data));
        ok_hex(pMappingFreePropertyBag(&Bag), S_OK);
        CloseHandle(Answer.Event);
    }
}

START_TEST(recognition)
{
    PMAPPING_SERVICE_INFO Services = LoadServices();

    if (!Services)
        return;
    TestErrors(Services);
    TestScripts(&Services[SCRIPT_DETECTION]);
    TestLanguages(&Services[LANGUAGE_DETECTION]);
    TestCallback(Services);
    ok_hex(pMappingFreeServices(Services), S_OK);
}
