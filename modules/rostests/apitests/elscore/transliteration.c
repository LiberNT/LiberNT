/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for the transliteration services
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define MAX_TEXT 4096

static const struct
{
    int Service;
    LPCWSTR Text;
    LPCWSTR Expected;
} Samples[] =
{
    { SIMPLIFIED_TO_TRADITIONAL, L"hello \x4e07 \x56fd 123", L"hello \x842c \x570b 123" },
    { SIMPLIFIED_TO_TRADITIONAL, L"\x4f60\x597d", L"\x4f60\x597d" },
    { SIMPLIFIED_TO_TRADITIONAL, L"a\xd835\xdc00z", L"a\xd835\xdc00z" },
    { TRADITIONAL_TO_SIMPLIFIED, L"\x842c\x570b", L"\x4e07\x56fd" },
    { CYRILLIC_TO_LATIN, L"hello \x043f\x0440\x0438\x0432\x0435\x0442 world", L"hello privet world" },
    { CYRILLIC_TO_LATIN, L"\x0449\x044f\x042a", L"\x015d\x00e2\x2033" },
    { HANGUL_DECOMPOSITION, L"\xd55c\xad6d\xc5b4", L"\x314e\x314f\x3134\x3131\x315c\x3131\x3147\x3153" },
    { HANGUL_DECOMPOSITION, L"\xd7a3", L"\x314e\x3163\x314e" },
    { HANGUL_DECOMPOSITION, L"\xac03", L"\x3131\x314f\x3131\x3145" },
    { DEVANAGARI_TO_LATIN, L"\x0915\x0916", L"kkh" },
    { DEVANAGARI_TO_LATIN, L"\x0915\x093c\x0916", L"qkh" },
    { DEVANAGARI_TO_LATIN, L"\x0960", L"r\x0325\x0304" },
    { MALAYALAM_TO_LATIN, L"\x0d72", L"1000" },
    { BENGALI_TO_LATIN, L"\x0995\x09bc", L"q" },
    { BENGALI_TO_LATIN, L"\x0996\x09bc", L"\x1e35\x1e96" }
};

static const struct
{
    int Service;
    ULONG Checksum;
    ULONG Changed;
} Sweeps[] =
{
    { SIMPLIFIED_TO_TRADITIONAL, 0x8ee3ecea, 2550 },
    { CYRILLIC_TO_LATIN, 0x27ac2db1, 155 },
    { HANGUL_DECOMPOSITION, 0x8b895e7b, 11190 },
    { TRADITIONAL_TO_SIMPLIFIED, 0x1523fa70, 3029 },
    { DEVANAGARI_TO_LATIN, 0x9d82c02c, 105 },
    { MALAYALAM_TO_LATIN, 0xbc43e09b, 95 },
    { BENGALI_TO_LATIN, 0x2a8e9197, 87 }
};

static BOOL Transliterate(PMAPPING_SERVICE_INFO Service, LPCWSTR Text, DWORD Length, WCHAR *Output, DWORD *OutputLength)
{
    MAPPING_PROPERTY_BAG Bag;
    HRESULT Result = Recognize(Service, Text, Length, &Bag);
    BOOL Good;

    *OutputLength = 0;
    ok(Result == S_OK, "0x%08lx for %lu characters\n", Result, Length);
    if (Result != S_OK)
        return FALSE;

    Good = Bag.dwRangesCount == 1 && Bag.prgResultRanges->dwStartIndex == 0 && Bag.prgResultRanges->dwEndIndex == Length - 1 &&
           Bag.prgResultRanges->dwDataSize < MAX_TEXT * sizeof(WCHAR);
    ok(Good, "%lu ranges, %lu-%lu, %lu bytes\n", Bag.dwRangesCount, Bag.prgResultRanges->dwStartIndex,
       Bag.prgResultRanges->dwEndIndex, Bag.prgResultRanges->dwDataSize);
    ok(Bag.prgResultRanges->pszDescription && !*Bag.prgResultRanges->pszDescription, "the description is %s\n",
       wine_dbgstr_w(Bag.prgResultRanges->pszDescription));
    if (Good)
    {
        *OutputLength = Bag.prgResultRanges->dwDataSize / sizeof(WCHAR);
        CopyMemory(Output, Bag.prgResultRanges->pData, Bag.prgResultRanges->dwDataSize);
        Output[*OutputLength] = 0;
    }
    ok_hex(pMappingFreePropertyBag(&Bag), S_OK);
    return Good;
}

static void TestSweep(PMAPPING_SERVICE_INFO Service, ULONG Checksum, ULONG Changed)
{
    static WCHAR Single[MAX_TEXT], Block[MAX_TEXT], Joined[MAX_TEXT], Text[256];
    ULONG Character, Got = ~0u, Different = 0, BlockLength = 0, Unequal = 0;
    MAPPING_PROPERTY_BAG Bag;
    DWORD Length, JoinedLength, i;

    /* Every character alone, and every block of 256 characters at once: no mapping depends on its neighbors there */
    for (Character = 1; Character < 0x10000; Character++)
    {
        const WCHAR One = (WCHAR)Character;

        Length = 1;
        Single[0] = One;
        if ((Character < 0xd800 || Character > 0xdfff) && Recognize(Service, &One, 1, &Bag) == S_OK)
        {
            Length = Bag.prgResultRanges->dwDataSize / sizeof(WCHAR);
            CopyMemory(Single, Bag.prgResultRanges->pData, min(Bag.prgResultRanges->dwDataSize, 64));
            pMappingFreePropertyBag(&Bag);
            Different += Length != 1 || Single[0] != One;
            Got = AddToChecksum(Got, &Length, sizeof(Length));
            Got = AddToChecksum(Got, Single, Length * sizeof(WCHAR));
        }
        for (i = 0; i < Length; i++)
            Joined[BlockLength++] = Single[i];

        Text[Character & 0xff] = One;
        if ((Character & 0xff) == 0xff)
        {
            const DWORD First = Character == 0xff ? 1 : 0;

            if (!Transliterate(Service, Text + First, 256 - First, Block, &JoinedLength) || JoinedLength != BlockLength ||
                memcmp(Block, Joined, BlockLength * sizeof(WCHAR)))
            {
                Unequal++;
            }
            BlockLength = 0;
        }
    }
    ok(Different == Changed, "%S changes %lu characters\n", Service->pszDescription, Different);
    ok(Got == Checksum, "%S has the checksum 0x%08lx\n", Service->pszDescription, Got);
    ok(!Unequal, "%S maps %lu blocks differently\n", Service->pszDescription, Unequal);
}

START_TEST(transliteration)
{
    PMAPPING_SERVICE_INFO Services = LoadServices();
    static WCHAR Output[MAX_TEXT];
    MAPPING_PROPERTY_BAG Bag = { sizeof(Bag) };
    DWORD Length;
    int i;

    if (!Services)
        return;

    for (i = 0; i < _countof(Samples); i++)
    {
        if (Transliterate(&Services[Samples[i].Service], Samples[i].Text, lstrlenW(Samples[i].Text), Output, &Length))
        {
            ok(!lstrcmpW(Output, Samples[i].Expected), "sample %d is %s, not %s\n", i, wine_dbgstr_w(Output),
               wine_dbgstr_w(Samples[i].Expected));
        }
    }

    ok_hex(pMappingRecognizeText(&Services[CYRILLIC_TO_LATIN], L"\x043f\x0440" L"ab", 4, 1, NULL, &Bag), S_OK);
    ok(Bag.dwRangesCount == 1 && Bag.prgResultRanges->dwStartIndex == 1 && Bag.prgResultRanges->dwEndIndex == 3 &&
       Bag.prgResultRanges->dwDataSize == 6 && !memcmp(Bag.prgResultRanges->pData, L"rab", 6), "wrong text from index 1\n");
    ok_hex(pMappingFreePropertyBag(&Bag), S_OK);

    for (i = 0; i < _countof(Sweeps); i++)
        TestSweep(&Services[Sweeps[i].Service], Sweeps[i].Checksum, Sweeps[i].Changed);
    ok_hex(pMappingFreeServices(Services), S_OK);
}
