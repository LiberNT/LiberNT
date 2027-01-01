/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for the smart card database of card types
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <winscard.h>

#define CARD_MODULE_PROVIDER 0x80000001
#define CARD L"LiberNT Test Card"
#define CARDS_KEY L"SOFTWARE\\Microsoft\\Cryptography\\Calais\\SmartCards\\"

static const GUID Provider = { 0x1a2b3c4d, 0x5e6f, 0x7a8b, { 0x9c, 0xad, 0xbe, 0xcf, 0xd0, 0xe1, 0xf2, 0x03 } };
static const GUID Interface1 = { 0xaaaaaaaa, 0xbbbb, 0xcccc, { 1, 1, 1, 1, 1, 1, 1, 1 } };
static const GUID Interface2 = { 0xaaaaaaaa, 0xbbbb, 0xcccc, { 2, 2, 2, 2, 2, 2, 2, 2 } };
static const GUID Interface3 = { 0xaaaaaaaa, 0xbbbb, 0xcccc, { 3, 3, 3, 3, 3, 3, 3, 3 } };
static const BYTE Atr[] = { 0x3b, 0x02, 0x14, 0x50 };
static const BYTE Mask[] = { 0xff, 0xff, 0xff, 0xff };
static const BYTE Atr33[33] = {
    0x3b, 0xff,
    0x11, 0x00, 0x00, 0xf1,
    0x00, 0x00, 0x00, 0xf1,
    0x00, 0x00, 0x00, 0x71,
    0x00, 0x00, 0x00,
    0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f,
    0x9f
};
static const BYTE Atr34[34] = {
    0x3b, 0xff,
    0x11, 0x00, 0x00, 0xf1,
    0x00, 0x00, 0x00, 0xf1,
    0x00, 0x00, 0x00, 0xf1,
    0x00, 0x00, 0x00, 0x01,
    0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f,
    0x1e
};

static BOOL ListHas(const WCHAR *List, const WCHAR *Name)
{
    for (; *List; List += wcslen(List) + 1)
    {
        if (!wcscmp(List, Name))
            return TRUE;
    }
    return FALSE;
}

static VOID CheckList(PCSTR What, const BYTE *Query, const GUID *Interfaces, DWORD Count, const WCHAR *Expected)
{
    WCHAR Buffer[1024];
    DWORD Length = ARRAYSIZE(Buffer);
    LONG Error;

    Error = SCardListCardsW(0, Query, Interfaces, Count, Buffer, &Length);
    if (!Expected)
    {
        ok(Error == SCARD_E_NO_SERVICE, "%s: %lx\n", What, Error);
        return;
    }
    ok(Error == SCARD_S_SUCCESS, "%s: %lx\n", What, Error);
    if (Error)
        return;
    if (*Expected)
        ok(ListHas(Buffer, Expected), "%s: %ls missing\n", What, Expected);
    else
        ok(!ListHas(Buffer, CARD), "%s: listed\n", What);
}

static VOID CheckValue(PCWSTR Card, PCWSTR Value, DWORD Type, const void *Data, DWORD Size)
{
    BYTE Buffer[128];
    DWORD Read = sizeof(Buffer), ReadType = 0;
    WCHAR Path[256];
    HKEY Key;
    LONG Error;

    wcscpy(Path, CARDS_KEY);
    wcscat(Path, Card);
    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_READ, &Key);
    ok(Error == ERROR_SUCCESS, "%ls: open %ld\n", Card, Error);
    if (Error)
        return;
    Error = RegQueryValueExW(Key, Value, NULL, &ReadType, Buffer, &Read);
    if (!Data)
        ok(Error == ERROR_FILE_NOT_FOUND, "%ls\\%ls: %ld\n", Card, Value, Error);
    else
        ok(!Error && ReadType == Type && Read == Size && !memcmp(Buffer, Data, Size), "%ls\\%ls: %ld %lu %lu\n", Card,
           Value, Error, ReadType, Read);
    RegCloseKey(Key);
}

static VOID TestIntroduce(VOID)
{
    static const GUID Both[] = { { 0xaaaaaaaa, 0xbbbb, 0xcccc, { 1, 1, 1, 1, 1, 1, 1, 1 } },
                                 { 0xaaaaaaaa, 0xbbbb, 0xcccc, { 2, 2, 2, 2, 2, 2, 2, 2 } } };
    static const BYTE MaskedT0Atr[10] = { 0x3b, 0x00, 0x00, 0x00, 0x54, 0x45, 0x53, 0x54, 0x01, 0x00 };
    static const BYTE MaskedT0Mask[10] = { 0xff, 0x00, 0x00, 0x00, 0xff, 0xff, 0xff, 0xff, 0xff, 0x00 };
    static const struct
    {
        PCWSTR Name;
        BYTE Atr[36];
        BYTE Mask[36];
        DWORD Length;
        BOOL HasMask;
        LONG Expected;
    } Atrs[] =
    {
        { CARD L" T1", { 0x3b, 0x80, 0x01, 0x81 }, { 0 }, 4, FALSE, SCARD_S_SUCCESS },
        { CARD L" T0", { 0x3b, 0x80, 0x00 }, { 0 }, 3, FALSE, SCARD_S_SUCCESS },
        { CARD L" Short", { 0x3b, 0x00 }, { 0 }, 2, FALSE, SCARD_S_SUCCESS },
        { CARD L" Inverse", { 0x3f, 0x00 }, { 0 }, 2, FALSE, SCARD_S_SUCCESS },
        { CARD L" Partial", { 0x3b, 0x02, 0x14, 0x00 }, { 0xff, 0xff, 0xff, 0x00 }, 4, TRUE, SCARD_S_SUCCESS },
        { CARD L" MaskedT0",
          { 0x3b, 0x00, 0x00, 0x00, 0x54, 0x45, 0x53, 0x54, 0x01, 0x00 },
          { 0xff, 0x00, 0x00, 0x00, 0xff, 0xff, 0xff, 0xff, 0xff, 0x00 },
          10, TRUE, SCARD_S_SUCCESS },
        { CARD L" MaskedZeroTs",
          { 0x00, 0x00, 0x11, 0x22, 0x33, 0x44 },
          { 0x00, 0x00, 0xff, 0xff, 0xff, 0xff },
          6, TRUE, SCARD_S_SUCCESS },
        { CARD L" MaskedAllZero", { 0x00, 0x00 }, { 0x00, 0x00 }, 2, TRUE, SCARD_S_SUCCESS },
        { CARD L" MaskedTrunc",
          { 0x3b, 0x68, 0x00, 0x00, 0x01 },
          { 0xff, 0xff, 0xff, 0xff, 0xff },
          5, TRUE, SCARD_S_SUCCESS },
        { CARD L" MaskedBadTs", { 0x3a, 0x00 }, { 0xff, 0xff }, 2, TRUE, SCARD_S_SUCCESS },
        { CARD L" MaskedMax33",
          { 0x3b, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x0f },
          { 0xff, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff },
          33, TRUE, SCARD_S_SUCCESS },
        { CARD L" MaskedOne", { 0x3b }, { 0xff }, 1, TRUE, SCARD_E_INVALID_PARAMETER },
        { CARD L" MaskedLen34", { 0x3b }, { 0xff }, 34, TRUE, SCARD_E_INVALID_PARAMETER },
        { CARD L" MaskedLen36", { 0x3b }, { 0xff }, 36, TRUE, SCARD_E_INVALID_PARAMETER },
        { CARD L" OutsideMaskTs", { 0x3b, 0x00 }, { 0x00, 0x00 }, 2, TRUE, SCARD_E_INVALID_PARAMETER },
        { CARD L" OutsideMaskT0",
          { 0x3b, 0x8f, 0x00, 0x00 },
          { 0xff, 0x00, 0xff, 0xff },
          4, TRUE, SCARD_E_INVALID_PARAMETER },
        { CARD L" Truncated", { 0x3b, 0x02, 0x14, 0x50 }, { 0 }, 3, FALSE, SCARD_E_INVALID_PARAMETER },
        { CARD L" Extra", { 0x3b, 0x02, 0x14, 0x50, 0x00 }, { 0 }, 5, FALSE, SCARD_E_INVALID_PARAMETER },
        { CARD L" One", { 0x3b }, { 0 }, 1, FALSE, SCARD_E_INVALID_PARAMETER },
        { CARD L" BadTs", { 0x12, 0x00 }, { 0 }, 2, FALSE, SCARD_E_INVALID_PARAMETER },
        { CARD L" OutsideMask", { 0x3b, 0x02, 0x14, 0x5f }, { 0xff, 0xff, 0xff, 0xf0 }, 4, TRUE, SCARD_E_INVALID_PARAMETER },
        { CARD L" TooLong", { 0x3b, 0x02, 0x14, 0x50 }, { 0 }, 40, FALSE, SCARD_E_INVALID_PARAMETER },
        { CARD L" Parsed", { 0x3b, 0x01, 0x77, 0x55 }, { 0 }, 0, FALSE, SCARD_S_SUCCESS },
        { CARD L" MaskNoLength", { 0x3b, 0x02, 0x14, 0x50 }, { 0xff, 0xff, 0xff, 0xff }, 0, TRUE, SCARD_E_INVALID_PARAMETER },
    };
    ULONG i;
    LONG Error;

    Error = SCardIntroduceCardTypeW(0, CARD, &Provider, Both, 2, Atr, Mask, sizeof(Atr));
    ok(Error == SCARD_S_SUCCESS, "introduce: %lx\n", Error);
    ok(SCardIntroduceCardTypeW(0, CARD, &Provider, NULL, 0, Atr, Mask, sizeof(Atr)) == ERROR_ALREADY_EXISTS,
       "introduce twice\n");
    CheckValue(CARD, L"ATR", REG_BINARY, Atr, sizeof(Atr));
    CheckValue(CARD, L"ATRMask", REG_BINARY, Mask, sizeof(Mask));
    CheckValue(CARD, L"Primary Provider", REG_BINARY, &Provider, sizeof(Provider));
    CheckValue(CARD, L"Supported Interfaces", REG_BINARY, Both, sizeof(Both));

    ok(SCardIntroduceCardTypeW(0, CARD L" Bare", NULL, NULL, 2, Atr, NULL, sizeof(Atr)) == SCARD_S_SUCCESS,
       "introduce without provider\n");
    CheckValue(CARD L" Bare", L"ATR", REG_BINARY, Atr, sizeof(Atr));
    CheckValue(CARD L" Bare", L"ATRMask", 0, NULL, 0);
    CheckValue(CARD L" Bare", L"Primary Provider", 0, NULL, 0);
    CheckValue(CARD L" Bare", L"Supported Interfaces", 0, NULL, 0);

    for (i = 0; i < ARRAYSIZE(Atrs); i++)
    {
        Error = SCardIntroduceCardTypeW(0, Atrs[i].Name, &Provider, NULL, 0, Atrs[i].Atr,
                                        Atrs[i].HasMask ? Atrs[i].Mask : NULL, Atrs[i].Length);
        ok(Error == Atrs[i].Expected, "%ls: %lx\n", Atrs[i].Name, Error);
    }
    CheckValue(CARD L" Parsed", L"ATR", REG_BINARY, (const BYTE[]){ 0x3b, 0x01, 0x77 }, 3);
    CheckValue(CARD L" MaskedT0", L"ATR", REG_BINARY, MaskedT0Atr, sizeof(MaskedT0Atr));
    CheckValue(CARD L" MaskedT0", L"ATRMask", REG_BINARY, MaskedT0Mask, sizeof(MaskedT0Mask));
    ok(SCardIntroduceCardTypeW(0, CARD L" UnmaskedMax33", &Provider, NULL, 0, Atr33, NULL, sizeof(Atr33)) ==
       SCARD_S_SUCCESS, "unmasked 33\n");
    ok(SCardIntroduceCardTypeW(0, CARD L" UnmaskedLen34", &Provider, NULL, 0, Atr34, NULL, sizeof(Atr34)) ==
       SCARD_E_INVALID_PARAMETER, "unmasked 34\n");
    ok(SCardIntroduceCardTypeA(0, "LiberNT Test Card MaskedAnsi", &Provider, NULL, 0, MaskedT0Atr, MaskedT0Mask,
                               sizeof(MaskedT0Atr)) == SCARD_S_SUCCESS, "masked ANSI\n");
    ok(SCardIntroduceCardTypeW(0, NULL, &Provider, NULL, 0, Atr, Mask, sizeof(Atr)) == SCARD_E_INVALID_VALUE,
       "no name\n");
    ok(SCardIntroduceCardTypeW(0, L"", &Provider, NULL, 0, Atr, Mask, sizeof(Atr)) == SCARD_E_INVALID_VALUE,
       "empty name\n");
    ok(SCardIntroduceCardTypeW(0, L"a\\b", &Provider, NULL, 0, Atr, Mask, sizeof(Atr)) == SCARD_E_INVALID_VALUE,
       "backslash\n");
    ok(SCardIntroduceCardTypeW(0, CARD L" NoAtr", &Provider, NULL, 0, NULL, NULL, 0) == SCARD_E_INVALID_PARAMETER,
       "no ATR\n");
    ok(SCardIntroduceCardTypeW(0, CARD L" MaskNoAtr", &Provider, NULL, 0, NULL, Mask, sizeof(Atr)) ==
       SCARD_E_INVALID_PARAMETER, "masked no ATR\n");
}

static VOID TestList(VOID)
{
    static const BYTE Trailing[] = { 0x3b, 0x02, 0x14, 0x50, 0x00 };
    static const BYTE Other[] = { 0x3b, 0x02, 0x15, 0x50 };
    static const BYTE T0[] = { 0x3b, 0x80, 0x00 };
    WCHAR Buffer[1024], *Allocated = NULL;
    DWORD Length, Needed;
    char Ansi[1024];
    LONG Error;

    CheckList("by ATR", Atr, NULL, 0, CARD);
    CheckList("ATR with a trailing byte", Trailing, NULL, 0, CARD);
    CheckList("other ATR", Other, NULL, 0, NULL);
    CheckList("T=1 with its checksum", (const BYTE[]){ 0x3b, 0x80, 0x01, 0x81, 0xff }, NULL, 0, CARD L" T1");
    CheckList("T=1 with another checksum", (const BYTE[]){ 0x3b, 0x80, 0x01, 0x82 }, NULL, 0, NULL);
    CheckList("T=0", (const BYTE[]){ 0x3b, 0x80, 0x00, 0x77 }, NULL, 0, CARD L" T0");
    CheckList("masked byte", (const BYTE[]){ 0x3b, 0x02, 0x14, 0x99 }, NULL, 0, CARD L" Partial");
    CheckList("masked T0/TDi T=1",
              (const BYTE[]){ 0x3b, 0x95, 0x18, 0x01, 0x54, 0x45, 0x53, 0x54, 0x01, 0x9b },
              NULL, 0, CARD L" MaskedT0");
    CheckList("masked T0/TDi T=0",
              (const BYTE[]){ 0x3b, 0x36, 0x11, 0x00, 0x54, 0x45, 0x53, 0x54, 0x01, 0x42 },
              NULL, 0, CARD L" MaskedT0");
    CheckList("masked ANSI",
              (const BYTE[]){ 0x3b, 0x36, 0x11, 0x00, 0x54, 0x45, 0x53, 0x54, 0x01, 0x42 },
              NULL, 0, CARD L" MaskedAnsi");
    CheckList("masked T0/TDi mismatch",
              (const BYTE[]){ 0x3b, 0x36, 0x11, 0x00, 0x54, 0x45, 0x53, 0x54, 0x02, 0x42 },
              NULL, 0, NULL);
    CheckList("masked T0/TDi wrong length",
              (const BYTE[]){ 0x3b, 0x35, 0x11, 0x00, 0x54, 0x45, 0x53, 0x54, 0x01 },
              NULL, 0, NULL);
    CheckList("masked zero TS direct",
              (const BYTE[]){ 0x3b, 0x04, 0x11, 0x22, 0x33, 0x44 },
              NULL, 0, CARD L" MaskedZeroTs");
    CheckList("masked zero TS inverse",
              (const BYTE[]){ 0x3f, 0x04, 0x11, 0x22, 0x33, 0x44 },
              NULL, 0, CARD L" MaskedZeroTs");
    CheckList("masked zero TS invalid TS",
              (const BYTE[]){ 0x3a, 0x04, 0x11, 0x22, 0x33, 0x44 },
              NULL, 0, NULL);
    CheckList("invalid TS ATR", (const BYTE[]){ 0x3a, 0x00 }, NULL, 0, NULL);
    CheckList("masked max 33", Atr33, NULL, 0, CARD L" MaskedMax33");
    CheckList("unmasked max 33", Atr33, NULL, 0, CARD L" UnmaskedMax33");
    CheckList("overlong 34 ATR", Atr34, NULL, 0, NULL);
    CheckList("unmasked byte", (const BYTE[]){ 0x3b, 0x02, 0x15, 0x99 }, NULL, 0, NULL);
    CheckList("interface", NULL, &Interface2, 1, CARD);
    CheckList("both interfaces", NULL, (const GUID[]){ Interface2, Interface1 }, 2, CARD);
    CheckList("one missing interface", NULL, (const GUID[]){ Interface1, Interface3 }, 2, L"");
    CheckList("missing interface", NULL, &Interface3, 1, L"");
    CheckList("everything", NULL, NULL, 0, CARD L" Bare");

    CheckList("same ATR", Atr, NULL, 0, CARD L" Bare");
    CheckList("parsed length", (const BYTE[]){ 0x3b, 0x01, 0x77 }, NULL, 0, CARD L" Parsed");
    Length = ARRAYSIZE(Buffer);
    Error = SCardListCardsW(0, T0, NULL, 0, Buffer, &Length);
    ok(Error == SCARD_S_SUCCESS && Length == wcslen(CARD L" T0") + 2 && !wcscmp(Buffer, CARD L" T0") &&
       !Buffer[wcslen(CARD L" T0") + 1], "exact list: %lx %lu\n", Error, Length);
    Needed = Length;
    Length = 3;
    ok(SCardListCardsW(0, T0, NULL, 0, Buffer, &Length) == SCARD_E_INSUFFICIENT_BUFFER && Length == Needed,
       "short buffer: %lu\n", Length);
    Length = 0;
    ok(SCardListCardsW(0, T0, NULL, 0, NULL, &Length) == SCARD_S_SUCCESS && Length == Needed, "size: %lu\n", Length);
    Length = SCARD_AUTOALLOCATE;
    Error = SCardListCardsW(0, T0, NULL, 0, (WCHAR *)&Allocated, &Length);
    ok(Error == SCARD_S_SUCCESS && Allocated && Length == Needed && !wcscmp(Allocated, CARD L" T0"), "allocated: %lx\n",
       Error);
    if (!Error)
        ok(SCardFreeMemory(0, Allocated) == SCARD_S_SUCCESS, "free\n");
    Length = ARRAYSIZE(Buffer);
    Error = SCardListCardsW(0, NULL, &Interface3, 1, Buffer, &Length);
    ok(Error == SCARD_S_SUCCESS && Length == 1 && !Buffer[0], "empty list: %lx %lu\n", Error, Length);
    ok(SCardListCardsW(0, NULL, NULL, 0, Buffer, NULL) == SCARD_E_INVALID_PARAMETER, "no length\n");
    Length = sizeof(Ansi);
    Error = SCardListCardsA(0, T0, NULL, 0, Ansi, &Length);
    ok(Error == SCARD_S_SUCCESS && Length == strlen("LiberNT Test Card T0") + 2 && !strcmp(Ansi, "LiberNT Test Card T0"),
       "ANSI list: %lx %lu\n", Error, Length);
}

static VOID TestInterfacesAndProviders(VOID)
{
    WCHAR Buffer[64], *Allocated = NULL;
    GUID Interfaces[4], Id;
    DWORD Count, Length;
    LONG Error;

    Count = ARRAYSIZE(Interfaces);
    Error = SCardListInterfacesW(0, CARD, Interfaces, &Count);
    ok(Error == SCARD_S_SUCCESS && Count == 2 && IsEqualGUID(&Interfaces[0], &Interface1) &&
       IsEqualGUID(&Interfaces[1], &Interface2), "interfaces: %lx %lu\n", Error, Count);
    Count = 1;
    ok(SCardListInterfacesW(0, CARD, Interfaces, &Count) == SCARD_E_INSUFFICIENT_BUFFER && Count == 1,
       "short interfaces: %lu\n", Count);
    Count = 0;
    ok(SCardListInterfacesW(0, CARD, NULL, &Count) == SCARD_S_SUCCESS && Count == 2, "interface count: %lu\n", Count);
    Count = 4;
    ok(SCardListInterfacesW(0, CARD L" Bare", Interfaces, &Count) == SCARD_S_SUCCESS && Count == 0,
       "no interfaces: %lu\n", Count);
    Count = 4;
    ok(SCardListInterfacesW(0, L"LiberNT No Such Card", Interfaces, &Count) == SCARD_E_UNKNOWN_CARD && Count == 4,
       "unknown card interfaces: %lu\n", Count);
    ok(SCardListInterfacesW(0, CARD, Interfaces, NULL) == SCARD_E_INVALID_PARAMETER, "no interface count\n");

    memset(&Id, 0x77, sizeof(Id));
    ok(SCardGetProviderIdW(0, CARD, &Id) == SCARD_S_SUCCESS && IsEqualGUID(&Id, &Provider), "provider id\n");
    ok(SCardGetProviderIdW(0, CARD L" Bare", &Id) == SCARD_E_INVALID_TARGET, "no provider id\n");
    ok(SCardGetProviderIdW(0, L"LiberNT No Such Card", &Id) == SCARD_E_UNKNOWN_CARD, "unknown card id\n");
    ok(SCardGetProviderIdW(0, CARD, NULL) == SCARD_E_INVALID_PARAMETER, "no id\n");

    Length = ARRAYSIZE(Buffer);
    Error = SCardGetCardTypeProviderNameW(0, CARD, SCARD_PROVIDER_PRIMARY, Buffer, &Length);
    ok(Error == SCARD_S_SUCCESS && Length == 39, "primary name: %lx %lu\n", Error, Length);
    if (!Error)
        ok(!wcscmp(Buffer, L"{1A2B3C4D-5E6F-7A8B-9CAD-BECFD0E1F203}"), "primary name %ls\n", Buffer);
    Length = 77;
    ok(SCardGetCardTypeProviderNameW(0, CARD, SCARD_PROVIDER_CSP, Buffer, &Length) == ERROR_FILE_NOT_FOUND &&
       Length == 77, "unset CSP: %lu\n", Length);
    Length = 77;
    ok(SCardGetCardTypeProviderNameW(0, CARD L" Bare", SCARD_PROVIDER_PRIMARY, Buffer, &Length) == ERROR_FILE_NOT_FOUND &&
       Length == 77, "no primary: %lu\n", Length);
    ok(SCardGetCardTypeProviderNameW(0, CARD, 7, Buffer, &Length) == SCARD_E_INVALID_PARAMETER, "provider 7\n");
    ok(SCardGetCardTypeProviderNameW(0, L"LiberNT No Such Card", SCARD_PROVIDER_CSP, Buffer, &Length) ==
       ERROR_FILE_NOT_FOUND, "unknown card name\n");

    ok(SCardSetCardTypeProviderNameW(0, CARD, SCARD_PROVIDER_CSP, L"My CSP") == SCARD_S_SUCCESS, "set CSP\n");
    ok(SCardSetCardTypeProviderNameW(0, CARD, SCARD_PROVIDER_KSP, L"My KSP") == SCARD_S_SUCCESS, "set KSP\n");
    ok(SCardSetCardTypeProviderNameW(0, CARD, CARD_MODULE_PROVIDER, L"module.dll") == SCARD_S_SUCCESS,
       "set card module\n");
    ok(SCardSetCardTypeProviderNameW(0, CARD L" Bare", SCARD_PROVIDER_PRIMARY,
                                     L"1a2b3c4d-5e6f-7a8b-9cad-becfd0e1f203") == SCARD_S_SUCCESS, "set primary\n");
    ok(SCardSetCardTypeProviderNameW(0, CARD L" Bare", SCARD_PROVIDER_PRIMARY, L"not a guid") == SCARD_E_INVALID_VALUE,
       "set bad primary\n");
    ok(SCardSetCardTypeProviderNameW(0, CARD, 7, L"x") == SCARD_E_INVALID_PARAMETER, "set provider 7\n");
    ok(SCardSetCardTypeProviderNameW(0, CARD, SCARD_PROVIDER_CSP, NULL) == SCARD_E_INVALID_VALUE, "set no name\n");
    ok(SCardSetCardTypeProviderNameW(0, CARD, SCARD_PROVIDER_CSP, L"") == SCARD_E_INVALID_VALUE, "set empty name\n");
    ok(SCardSetCardTypeProviderNameW(0, NULL, SCARD_PROVIDER_CSP, L"x") == SCARD_E_INVALID_VALUE, "set no card\n");
    ok(SCardSetCardTypeProviderNameW(0, L"LiberNT No Such Card", SCARD_PROVIDER_CSP, L"x") == ERROR_FILE_NOT_FOUND,
       "set unknown card\n");
    CheckValue(CARD, L"Crypto Provider", REG_SZ, L"My CSP", sizeof(L"My CSP"));
    CheckValue(CARD, L"Smart Card Key Storage Provider", REG_SZ, L"My KSP", sizeof(L"My KSP"));
    CheckValue(CARD, L"80000001", REG_SZ, L"module.dll", sizeof(L"module.dll"));
    CheckValue(CARD L" Bare", L"Primary Provider", REG_BINARY, &Provider, sizeof(Provider));

    Length = ARRAYSIZE(Buffer);
    Error = SCardGetCardTypeProviderNameW(0, CARD, SCARD_PROVIDER_KSP, Buffer, &Length);
    ok(Error == SCARD_S_SUCCESS && Length == 7 && !wcscmp(Buffer, L"My KSP"), "KSP: %lx %lu\n", Error, Length);
    Length = ARRAYSIZE(Buffer);
    Error = SCardGetCardTypeProviderNameW(0, CARD, CARD_MODULE_PROVIDER, Buffer, &Length);
    ok(Error == SCARD_S_SUCCESS && Length == 11 && !wcscmp(Buffer, L"module.dll"), "card module: %lx %lu\n", Error,
       Length);
    Length = 2;
    ok(SCardGetCardTypeProviderNameW(0, CARD, SCARD_PROVIDER_CSP, Buffer, &Length) == SCARD_E_INSUFFICIENT_BUFFER &&
       Length == 7, "short name: %lu\n", Length);
    Length = 0;
    ok(SCardGetCardTypeProviderNameW(0, CARD, SCARD_PROVIDER_CSP, NULL, &Length) == SCARD_S_SUCCESS && Length == 7,
       "name size: %lu\n", Length);
    Length = SCARD_AUTOALLOCATE;
    Error = SCardGetCardTypeProviderNameW(0, CARD, SCARD_PROVIDER_CSP, (WCHAR *)&Allocated, &Length);
    ok(Error == SCARD_S_SUCCESS && Allocated && Length == 7 && !wcscmp(Allocated, L"My CSP"), "allocated name\n");
    if (!Error)
        SCardFreeMemory(0, Allocated);
}

static LONG CreateRegistryCard(PCWSTR Card, const BYTE *AtrData, DWORD AtrSize)
{
    WCHAR Path[256];
    HKEY Key = NULL;
    DWORD Disposition = 0;
    LONG Error;

    if (wcslen(CARDS_KEY) + wcslen(Card) >= ARRAYSIZE(Path))
        return ERROR_BUFFER_OVERFLOW;
    wcscpy(Path, CARDS_KEY);
    wcscat(Path, Card);
    Error = RegCreateKeyExW(HKEY_LOCAL_MACHINE, Path, 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, &Disposition);
    if (Error)
        return Error;
    Error = RegSetValueExW(Key, L"ATR", 0, REG_BINARY, AtrData, AtrSize);
    RegCloseKey(Key);
    if (Error && Disposition == REG_CREATED_NEW_KEY)
        RegDeleteKeyW(HKEY_LOCAL_MACHINE, Path);
    return Error;
}

static LONG DeleteRegistryCard(PCWSTR Card)
{
    WCHAR Path[256];

    if (wcslen(CARDS_KEY) + wcslen(Card) >= ARRAYSIZE(Path))
        return ERROR_BUFFER_OVERFLOW;
    wcscpy(Path, CARDS_KEY);
    wcscat(Path, Card);
    return RegDeleteKeyW(HKEY_LOCAL_MACHINE, Path);
}

static VOID TestLegacyLookup(VOID)
{
    static const BYTE Empty = 0;
    static const BYTE BadTs[SCARD_ATR_LENGTH] = { 0x3a, 0x00 };
    BOOL Created33 = FALSE, Created34 = FALSE, CreatedZero = FALSE;
    LONG Error;

    Error = CreateRegistryCard(CARD L" Legacy33", Atr33, sizeof(Atr33));
    ok(Error == ERROR_SUCCESS, "create legacy 33: %ld\n", Error);
    if (!Error)
        Created33 = TRUE;

    Error = CreateRegistryCard(CARD L" Legacy34", Atr34, sizeof(Atr34));
    ok(Error == ERROR_SUCCESS, "create legacy 34: %ld\n", Error);
    if (!Error)
        Created34 = TRUE;

    if (Created33 && Created34)
    {
        CheckList("legacy 33 enumerated", NULL, NULL, 0, CARD L" Legacy33");
        CheckList("legacy 34 enumerated", NULL, NULL, 0, CARD L" Legacy34");
        CheckList("legacy 33 ATR lookup", Atr33, NULL, 0, CARD L" Legacy33");
        CheckList("legacy 34 ATR lookup", Atr34, NULL, 0, NULL);
    }

    if (Created34)
        ok(DeleteRegistryCard(CARD L" Legacy34") == ERROR_SUCCESS, "delete legacy 34\n");
    if (Created33)
        ok(DeleteRegistryCard(CARD L" Legacy33") == ERROR_SUCCESS, "delete legacy 33\n");

    Error = CreateRegistryCard(CARD L" LegacyZero", &Empty, 0);
    ok(Error == ERROR_SUCCESS, "create legacy zero: %ld\n", Error);
    if (!Error)
        CreatedZero = TRUE;

    if (CreatedZero)
    {
        CheckList("legacy zero enumerated", NULL, NULL, 0, CARD L" LegacyZero");
        CheckList("legacy zero invalid TS lookup", BadTs, NULL, 0, NULL);
        ok(DeleteRegistryCard(CARD L" LegacyZero") == ERROR_SUCCESS, "delete legacy zero\n");
    }
}

static VOID TestForget(VOID)
{
    static PCWSTR Names[] = { CARD L" Bare", CARD L" T1", CARD L" T0", CARD L" Short", CARD L" Inverse",
                              CARD L" Partial", CARD L" MaskedT0", CARD L" MaskedZeroTs", CARD L" MaskedAllZero",
                              CARD L" MaskedTrunc", CARD L" MaskedBadTs", CARD L" MaskedMax33",
                              CARD L" MaskedAnsi", CARD L" UnmaskedMax33", CARD L" Parsed" };
    ULONG i;

    ok(SCardForgetCardTypeW(0, CARD) == SCARD_S_SUCCESS, "forget\n");
    ok(SCardForgetCardTypeW(0, CARD) == ERROR_FILE_NOT_FOUND, "forget twice\n");
    ok(SCardForgetCardTypeW(0, NULL) == SCARD_E_INVALID_VALUE, "forget no name\n");
    ok(SCardForgetCardTypeW(0, L"") == SCARD_E_INVALID_VALUE, "forget empty name\n");
    for (i = 0; i < ARRAYSIZE(Names); i++)
        ok(SCardForgetCardTypeW(0, Names[i]) == SCARD_S_SUCCESS, "forget %ls\n", Names[i]);
    SCardForgetCardTypeW(0, CARD L" UnmaskedLen34");
    CheckList("forgotten", Atr, NULL, 0, NULL);
}

START_TEST(CardDatabase)
{
    static PCWSTR Leftovers[] = { CARD, CARD L" Bare", CARD L" T1", CARD L" T0", CARD L" Short", CARD L" Inverse",
                                  CARD L" Partial", CARD L" MaskedT0", CARD L" MaskedZeroTs", CARD L" MaskedAllZero",
                                  CARD L" MaskedTrunc", CARD L" MaskedBadTs", CARD L" MaskedMax33",
                                  CARD L" MaskedAnsi", CARD L" UnmaskedMax33", CARD L" UnmaskedLen34",
                                  CARD L" Parsed", CARD L" Legacy33", CARD L" Legacy34", CARD L" LegacyZero" };
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Leftovers); i++)
        SCardForgetCardTypeW(0, Leftovers[i]);
    TestIntroduce();
    TestList();
    TestInterfacesAndProviders();
    TestForget();
    TestLegacyLookup();
}
