/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The decoders never read past the encoded data and report items that are cut
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wincrypt.h>
#include <wintrust.h>

typedef BOOL (WINAPI *PFN_DECODE)(DWORD, LPCSTR, const BYTE *, DWORD, DWORD, void *, DWORD *);

typedef struct _ENCODED_ITEM
{
    const char *Name;
    const char *Decoder;
    DWORD Size;
    DWORD Error;
    BYTE Data[56];
} ENCODED_ITEM;

typedef struct _ENCODED_STRING
{
    const char *Name;
    const char *Decoder;
    DWORD StructureSize;
    DWORD Offset;
    const WCHAR *Text;
    DWORD Size;
    BYTE Data[12];
} ENCODED_STRING;

static const ENCODED_ITEM Valid[] =
{
    { "address link", "WVTAsn1SpcLinkDecode", 6, 0, { 0x80, 0x04, 'h', 't', 't', 'p' } },
    { "empty address link", "WVTAsn1SpcLinkDecode", 2, 0, { 0x80, 0x00 } },
    { "file link", "WVTAsn1SpcLinkDecode", 8, 0, { 0xa2, 0x06, 0x80, 0x04, 0x00, 'a', 0x00, 'b' } },
    { "ASCII file link", "WVTAsn1SpcLinkDecode", 6, 0, { 0xa2, 0x04, 0x81, 0x02, 'a', 'b' } },
    { "empty ASCII file link", "WVTAsn1SpcLinkDecode", 4, 0, { 0xa2, 0x02, 0x81, 0x00 } },
    { "moniker link", "WVTAsn1SpcLinkDecode", 26, 0,
      { 0xa1, 0x18, 0x04, 0x10, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 0x04, 0x04, 1, 2, 3, 4 } },
    { "image data", "WVTAsn1SpcPeImageDataDecode", 18, 0,
      { 0x30, 0x10, 0x03, 0x02, 0x00, 0x01, 0xa0, 0x0a, 0xa2, 0x08, 0x80, 0x06, 0x00, 'a', 0x00, 'b', 0x00, 'c' } },
    { "indirect data", "WVTAsn1SpcIndirectDataContentDecode", 25, 0,
      { 0x30, 0x17, 0x30, 0x02, 0x06, 0x00, 0x30, 0x11, 0x30, 0x09, 0x06, 0x05, 0x2b, 0x0e, 0x03, 0x02, 0x1a, 0x05, 0x00,
        0x04, 0x04, 1, 2, 3, 4 } },
    { "program name", "WVTAsn1SpcSpOpusInfoDecode", 10, 0,
      { 0x30, 0x08, 0xa0, 0x06, 0x80, 0x04, 0x00, 'a', 0x00, 'b' } },
    { "ASCII program name", "WVTAsn1SpcSpOpusInfoDecode", 8, 0, { 0x30, 0x06, 0xa0, 0x04, 0x81, 0x02, 'a', 'b' } },
    { "publisher", "WVTAsn1SpcSpOpusInfoDecode", 10, 0,
      { 0x30, 0x08, 0xa2, 0x06, 0x80, 0x04, 'h', 't', 't', 'p' } },
    { "member", "WVTAsn1CatMemberInfoDecode", 13, 0,
      { 0x30, 0x0b, 0x1e, 0x06, 0x00, 'f', 0x00, 'o', 0x00, 'o', 0x02, 0x01, 0x00 } },
    { "name value", "WVTAsn1CatNameValueDecode", 13, 0,
      { 0x30, 0x0b, 0x1e, 0x00, 0x02, 0x01, 0x00, 0x04, 0x04, 1, 2, 3, 4 } },
    { "financial criteria", "WVTAsn1SpcFinancialCriteriaInfoDecode", 8, 0,
      { 0x30, 0x06, 0x01, 0x01, 0xff, 0x01, 0x01, 0xff } },
    { "minimal criteria", "WVTAsn1SpcMinimalCriteriaInfoDecode", 3, 0, { 0x01, 0x01, 0xff } },
    { "statement", "WVTAsn1SpcStatementTypeDecode", 11, 0,
      { 0x30, 0x09, 0x06, 0x03, 0x2a, 0x03, 0x04, 0x06, 0x02, 0x2a, 0x05 } },
    { "agency", "WVTAsn1SpcSpAgencyInfoDecode", 10, 0,
      { 0x30, 0x08, 0xa1, 0x06, 0x80, 0x04, 0x00, 'a', 0x00, 'b' } },
    { "ASCII display text", "WVTAsn1SpcSpAgencyInfoDecode", 8, 0, { 0x30, 0x06, 0xa1, 0x04, 0x81, 0x02, 'a', 'b' } },
    { "signature information", "WVTAsn1SpcSigInfoDecode", 38, 0,
      { 0x30, 0x24, 0x02, 0x01, 0x01, 0x04, 0x10, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16,
        0x02, 0x01, 0x00, 0x02, 0x01, 0x00, 0x02, 0x01, 0x00, 0x02, 0x01, 0x00, 0x02, 0x01, 0x00 } },
    { "sequence with one length byte", "WVTAsn1SpcSpOpusInfoDecode", 3, 0, { 0x30, 0x81, 0x00 } },
    { "sequence with four length bytes", "WVTAsn1SpcSpOpusInfoDecode", 14, 0,
      { 0x30, 0x84, 0x00, 0x00, 0x00, 0x08, 0xa0, 0x06, 0x80, 0x04, 0x00, 'a', 0x00, 'b' } },
    { "empty bit string", "WVTAsn1SpcPeImageDataDecode", 4, 0, { 0x30, 0x02, 0x03, 0x00 } },
};

static const ENCODED_ITEM Invalid[] =
{
    { "length that wraps", "WVTAsn1SpcSpOpusInfoDecode", 7, CRYPT_E_ASN1_EOD,
      { 0x30, 0x84, 0xff, 0xff, 0xff, 0xff, 0x00 } },
    { "length that wraps in a link", "WVTAsn1SpcLinkDecode", 7, CRYPT_E_ASN1_EOD,
      { 0x80, 0x84, 0xff, 0xff, 0xff, 0xff, 'a' } },
    { "long length past the data", "WVTAsn1SpcLinkDecode", 5, CRYPT_E_ASN1_EOD, { 0x80, 0x82, 0x00, 0x02, 'a' } },
    { "missing length bytes", "WVTAsn1SpcLinkDecode", 3, CRYPT_E_ASN1_EOD, { 0x80, 0x82, 0x00 } },
    { "five length bytes", "WVTAsn1SpcLinkDecode", 7, CRYPT_E_ASN1_CORRUPT, { 0x80, 0x85, 0x00, 0x00, 0x00, 0x00, 0x00 } },
    { "item longer than its sequence", "WVTAsn1CatNameValueDecode", 13, CRYPT_E_ASN1_EOD,
      { 0x30, 0x09, 0x1e, 0x00, 0x02, 0x01, 0x00, 0x04, 0x04, 1, 2, 3, 4 } },
    { "statement longer than its sequence", "WVTAsn1SpcStatementTypeDecode", 7, CRYPT_E_ASN1_EOD,
      { 0x30, 0x04, 0x06, 0x03, 0x2a, 0x03, 0x04 } },
    { "statement with another item", "WVTAsn1SpcStatementTypeDecode", 4, CRYPT_E_ASN1_BADTAG, { 0x30, 0x02, 0x05, 0x00 } },
    { "name value without items", "WVTAsn1CatNameValueDecode", 2, CRYPT_E_ASN1_EOD, { 0x30, 0x00 } },
    { "empty boolean", "WVTAsn1SpcMinimalCriteriaInfoDecode", 3, CRYPT_E_ASN1_CORRUPT, { 0x01, 0x00, 0xff } },
    { "cut file name in a link", "WVTAsn1SpcLinkDecode", 4, CRYPT_E_ASN1_EOD, { 0xa2, 0x02, 0x80, 0x05 } },
    { "unknown link", "WVTAsn1SpcLinkDecode", 2, CRYPT_E_ASN1_CORRUPT, { 0x83, 0x00 } },
    { "unknown file name in a link", "WVTAsn1SpcLinkDecode", 4, CRYPT_E_ASN1_CORRUPT, { 0xa2, 0x02, 0x82, 0x00 } },
    { "unknown program name", "WVTAsn1SpcSpOpusInfoDecode", 6, CRYPT_E_ASN1_CORRUPT, { 0x30, 0x04, 0xa0, 0x02, 0x82, 0x00 } },
    { "unknown display text", "WVTAsn1SpcSpAgencyInfoDecode", 6, CRYPT_E_ASN1_CORRUPT, { 0x30, 0x04, 0xa1, 0x02, 0x82, 0x00 } },
    { "file link with a zero inside", "WVTAsn1SpcLinkDecode", 10, CRYPT_E_ASN1_RULE,
      { 0xa2, 0x08, 0x80, 0x06, 0x00, 'a', 0x00, 0x00, 0x00, 'b' } },
    { "ASCII file link with a zero inside", "WVTAsn1SpcLinkDecode", 7, CRYPT_E_ASN1_RULE, { 0xa2, 0x05, 0x81, 0x03, 'a', 0x00, 'b' } },
    { "address link with a zero inside", "WVTAsn1SpcLinkDecode", 5, CRYPT_E_ASN1_RULE, { 0x80, 0x03, 'a', 0x00, 'b' } },
    { "file link without a file name", "WVTAsn1SpcLinkDecode", 2, CRYPT_E_ASN1_CORRUPT, { 0xa2, 0x00 } },
};

static const ENCODED_STRING Strings[] =
{
    { "file link", "WVTAsn1SpcLinkDecode", sizeof(SPC_LINK), FIELD_OFFSET(SPC_LINK, pwszFile), L"ab", 8,
      { 0xa2, 0x06, 0x80, 0x04, 0x00, 'a', 0x00, 'b' } },
    { "ASCII file link", "WVTAsn1SpcLinkDecode", sizeof(SPC_LINK), FIELD_OFFSET(SPC_LINK, pwszFile), L"ab", 6,
      { 0xa2, 0x04, 0x81, 0x02, 'a', 'b' } },
    { "empty ASCII file link", "WVTAsn1SpcLinkDecode", sizeof(SPC_LINK), FIELD_OFFSET(SPC_LINK, pwszFile), L"", 4,
      { 0xa2, 0x02, 0x81, 0x00 } },
    { "file link with zeros at the end", "WVTAsn1SpcLinkDecode", sizeof(SPC_LINK), FIELD_OFFSET(SPC_LINK, pwszFile), L"a", 10,
      { 0xa2, 0x08, 0x80, 0x06, 0x00, 'a', 0x00, 0x00, 0x00, 0x00 } },
    { "ASCII file link with zeros at the end", "WVTAsn1SpcLinkDecode", sizeof(SPC_LINK), FIELD_OFFSET(SPC_LINK, pwszFile), L"a", 7,
      { 0xa2, 0x05, 0x81, 0x03, 'a', 0x00, 0x00 } },
    { "file link in UTF-8", "WVTAsn1SpcLinkDecode", sizeof(SPC_LINK), FIELD_OFFSET(SPC_LINK, pwszFile), L"\x00e9", 6,
      { 0xa2, 0x04, 0x81, 0x02, 0xc3, 0xa9 } },
    { "file link in no known encoding", "WVTAsn1SpcLinkDecode", sizeof(SPC_LINK), FIELD_OFFSET(SPC_LINK, pwszFile), L"", 6,
      { 0xa2, 0x04, 0x81, 0x02, 'a', 0xff } },
    { "address link", "WVTAsn1SpcLinkDecode", sizeof(SPC_LINK), FIELD_OFFSET(SPC_LINK, pwszUrl), L"http", 6,
      { 0x80, 0x04, 'h', 't', 't', 'p' } },
    { "address link in UTF-8", "WVTAsn1SpcLinkDecode", sizeof(SPC_LINK), FIELD_OFFSET(SPC_LINK, pwszUrl), L"\x00e9", 4,
      { 0x80, 0x02, 0xc3, 0xa9 } },
    { "program name", "WVTAsn1SpcSpOpusInfoDecode", sizeof(SPC_SP_OPUS_INFO), FIELD_OFFSET(SPC_SP_OPUS_INFO, pwszProgramName), L"ab", 10,
      { 0x30, 0x08, 0xa0, 0x06, 0x80, 0x04, 0x00, 'a', 0x00, 'b' } },
    { "ASCII program name", "WVTAsn1SpcSpOpusInfoDecode", sizeof(SPC_SP_OPUS_INFO), FIELD_OFFSET(SPC_SP_OPUS_INFO, pwszProgramName), L"abc", 9,
      { 0x30, 0x07, 0xa0, 0x05, 0x81, 0x03, 'a', 'b', 'c' } },
    { "ASCII display text", "WVTAsn1SpcSpAgencyInfoDecode", sizeof(SPC_SP_AGENCY_INFO),
      FIELD_OFFSET(SPC_SP_AGENCY_INFO, pwszPolicyDisplayText), L"abc", 9,
      { 0x30, 0x07, 0xa1, 0x05, 0x81, 0x03, 'a', 'b', 'c' } },
};

static
DWORD
Decode(const ENCODED_ITEM *Item, const BYTE *Data, DWORD Size, BYTE *PageEnd)
{
    PFN_DECODE pDecode = (PFN_DECODE)GetProcAddress(GetModuleHandleW(L"wintrust.dll"), Item->Decoder);
    DWORD Needed = 0;

    if (!pDecode)
        return ERROR_PROC_NOT_FOUND;
    CopyMemory(PageEnd - Size, Data, Size);
    SetLastError(0xdeadbeef);
    if (pDecode(X509_ASN_ENCODING, NULL, PageEnd - Size, Size, 0, NULL, &Needed))
        return ERROR_SUCCESS;
    return GetLastError();
}

static
void
CheckString(const ENCODED_STRING *Item)
{
    PFN_DECODE pDecode = (PFN_DECODE)GetProcAddress(GetModuleHandleW(L"wintrust.dll"), Item->Decoder);
    DWORD Expected = Item->StructureSize + (((lstrlenW(Item->Text) + 1) * sizeof(WCHAR) + 7) & ~7);
    ULONG64 Buffer[16];
    const WCHAR *Text;
    DWORD Size = 0;
    BOOL Ret;

    if (!pDecode)
    {
        skip("%s is missing\n", Item->Decoder);
        return;
    }
    Ret = pDecode(X509_ASN_ENCODING, NULL, Item->Data, Item->Size, 0, NULL, &Size);
    ok(Ret, "%s: error 0x%lx\n", Item->Name, GetLastError());
    ok(Size == Expected, "%s: size %lu, expected %lu\n", Item->Name, Size, Expected);

    FillMemory(Buffer, sizeof(Buffer), 0x55);
    Size = Expected - 1;
    SetLastError(0xdeadbeef);
    Ret = pDecode(X509_ASN_ENCODING, NULL, Item->Data, Item->Size, 0, Buffer, &Size);
    ok(!Ret && GetLastError() == ERROR_MORE_DATA, "%s: returned %d with error 0x%lx\n", Item->Name, Ret, GetLastError());
    ok(Size == Expected, "%s: size %lu, expected %lu\n", Item->Name, Size, Expected);

    FillMemory(Buffer, sizeof(Buffer), 0x55);
    Size = sizeof(Buffer);
    Ret = pDecode(X509_ASN_ENCODING, NULL, Item->Data, Item->Size, 0, Buffer, &Size);
    ok(Ret, "%s: error 0x%lx\n", Item->Name, GetLastError());
    ok(Size == Expected, "%s: used %lu, expected %lu\n", Item->Name, Size, Expected);
    if (Ret)
    {
        Text = *(const WCHAR **)((BYTE *)Buffer + Item->Offset);
        ok(!lstrcmpW(Text, Item->Text), "%s: text %s, expected %s\n", Item->Name, wine_dbgstr_w(Text), wine_dbgstr_w(Item->Text));
    }
}

START_TEST(CutItems)
{
    const ENCODED_ITEM *Item;
    BYTE Shorter[sizeof(Valid[0].Data)];
    DWORD Size, Error;
    SYSTEM_INFO Info;
    BYTE *Pages;
    ULONG i;

    GetSystemInfo(&Info);
    Pages = VirtualAlloc(NULL, 2 * Info.dwPageSize, MEM_RESERVE, PAGE_NOACCESS);
    if (!Pages || !VirtualAlloc(Pages, Info.dwPageSize, MEM_COMMIT, PAGE_READWRITE))
    {
        skip("No memory\n");
        return;
    }

    for (i = 0; i < RTL_NUMBER_OF(Invalid); i++)
    {
        Item = &Invalid[i];
        Error = Decode(Item, Item->Data, Item->Size, Pages + Info.dwPageSize);
        ok(Error == Item->Error, "%s: error 0x%lx, expected 0x%lx\n", Item->Name, Error, Item->Error);
    }

    for (i = 0; i < RTL_NUMBER_OF(Valid); i++)
    {
        Item = &Valid[i];
        Error = Decode(Item, Item->Data, Item->Size, Pages + Info.dwPageSize);
        ok(Error == ERROR_SUCCESS, "%s: error 0x%lx\n", Item->Name, Error);

        for (Size = 0; Size < Item->Size; Size++)
        {
            Error = Decode(Item, Item->Data, Size, Pages + Info.dwPageSize);
            ok(Error == CRYPT_E_ASN1_EOD, "%s cut to %lu bytes: error 0x%lx\n", Item->Name, Size, Error);
        }

        for (Size = 3; Item->Data[1] < 0x80 && Size < Item->Size; Size++)
        {
            CopyMemory(Shorter, Item->Data, Size);
            Shorter[1] = (BYTE)(Size - 2);
            Error = Decode(Item, Shorter, Size, Pages + Info.dwPageSize);
            ok(Error == ERROR_SUCCESS || Error == CRYPT_E_ASN1_EOD, "%s with %lu bytes of content: error 0x%lx\n",
               Item->Name, Size - 2, Error);
        }
    }
    VirtualFree(Pages, 0, MEM_RELEASE);

    for (i = 0; i < RTL_NUMBER_OF(Strings); i++)
        CheckString(&Strings[i]);
}
