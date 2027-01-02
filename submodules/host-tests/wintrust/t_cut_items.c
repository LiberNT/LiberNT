/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The decoders never read past the encoded data and report items that are cut
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/wintrust/asn.c"
#include <winnls.h>
#include <hostcheck.h>

typedef BOOL (WINAPI *DECODER)(DWORD, LPCSTR, const BYTE *, DWORD, DWORD, void *, DWORD *);

typedef struct _ENCODED_ITEM
{
    const char *Name;
    DECODER Decode;
    DWORD Size;
    DWORD Error;
    BYTE Data[56];
} ENCODED_ITEM;

typedef struct _ENCODED_STRING
{
    const char *Name;
    DECODER Decode;
    DWORD StructureSize;
    DWORD Offset;
    const WCHAR *Text;
    DWORD Size;
    BYTE Data[12];
} ENCODED_STRING;

static DWORD LastError;

VOID WINAPI SetLastError(DWORD Error)
{
    LastError = Error;
}

DWORD WINAPI GetLastError(VOID)
{
    return LastError;
}

int WINAPI MultiByteToWideChar(UINT CodePage, DWORD Flags, const char *Source, int Size, WCHAR *Target, int TargetSize)
{
    const BYTE *Bytes = (const BYTE *)Source;
    int Count = 0, i;

    HOST_CHECK(CodePage == CP_UTF8 && Flags == MB_ERR_INVALID_CHARS && Size > 0);
    for (i = 0; i < Size; ++i, ++Count)
    {
        WCHAR Character = Bytes[i];

        if (Bytes[i] >= 0x80)
        {
            if ((Bytes[i] & 0xe0) != 0xc0 || i + 1 == Size || (Bytes[i + 1] & 0xc0) != 0x80)
            {
                SetLastError(ERROR_NO_UNICODE_TRANSLATION);
                return 0;
            }
            Character = (Bytes[i] & 0x1f) << 6 | (Bytes[i + 1] & 0x3f);
            ++i;
        }
        if (Target)
        {
            HOST_CHECK(Count < TargetSize);
            Target[Count] = Character;
        }
    }
    return Count;
}

static const ENCODED_ITEM Valid[] =
{
    { "address link", WVTAsn1SpcLinkDecode, 6, 0, { 0x80, 0x04, 'h', 't', 't', 'p' } },
    { "empty address link", WVTAsn1SpcLinkDecode, 2, 0, { 0x80, 0x00 } },
    { "file link", WVTAsn1SpcLinkDecode, 8, 0, { 0xa2, 0x06, 0x80, 0x04, 0x00, 'a', 0x00, 'b' } },
    { "ASCII file link", WVTAsn1SpcLinkDecode, 6, 0, { 0xa2, 0x04, 0x81, 0x02, 'a', 'b' } },
    { "empty ASCII file link", WVTAsn1SpcLinkDecode, 4, 0, { 0xa2, 0x02, 0x81, 0x00 } },
    { "moniker link", WVTAsn1SpcLinkDecode, 26, 0,
      { 0xa1, 0x18, 0x04, 0x10, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 0x04, 0x04, 1, 2, 3, 4 } },
    { "image data", WVTAsn1SpcPeImageDataDecode, 18, 0,
      { 0x30, 0x10, 0x03, 0x02, 0x00, 0x01, 0xa0, 0x0a, 0xa2, 0x08, 0x80, 0x06, 0x00, 'a', 0x00, 'b', 0x00, 'c' } },
    { "indirect data", WVTAsn1SpcIndirectDataContentDecode, 25, 0,
      { 0x30, 0x17, 0x30, 0x02, 0x06, 0x00, 0x30, 0x11, 0x30, 0x09, 0x06, 0x05, 0x2b, 0x0e, 0x03, 0x02, 0x1a, 0x05, 0x00,
        0x04, 0x04, 1, 2, 3, 4 } },
    { "program name", WVTAsn1SpcSpOpusInfoDecode, 10, 0,
      { 0x30, 0x08, 0xa0, 0x06, 0x80, 0x04, 0x00, 'a', 0x00, 'b' } },
    { "ASCII program name", WVTAsn1SpcSpOpusInfoDecode, 8, 0, { 0x30, 0x06, 0xa0, 0x04, 0x81, 0x02, 'a', 'b' } },
    { "publisher", WVTAsn1SpcSpOpusInfoDecode, 10, 0,
      { 0x30, 0x08, 0xa2, 0x06, 0x80, 0x04, 'h', 't', 't', 'p' } },
    { "member", WVTAsn1CatMemberInfoDecode, 13, 0,
      { 0x30, 0x0b, 0x1e, 0x06, 0x00, 'f', 0x00, 'o', 0x00, 'o', 0x02, 0x01, 0x00 } },
    { "name value", WVTAsn1CatNameValueDecode, 13, 0,
      { 0x30, 0x0b, 0x1e, 0x00, 0x02, 0x01, 0x00, 0x04, 0x04, 1, 2, 3, 4 } },
    { "financial criteria", WVTAsn1SpcFinancialCriteriaInfoDecode, 8, 0,
      { 0x30, 0x06, 0x01, 0x01, 0xff, 0x01, 0x01, 0xff } },
    { "minimal criteria", WVTAsn1SpcMinimalCriteriaInfoDecode, 3, 0, { 0x01, 0x01, 0xff } },
    { "statement", WVTAsn1SpcStatementTypeDecode, 11, 0,
      { 0x30, 0x09, 0x06, 0x03, 0x2a, 0x03, 0x04, 0x06, 0x02, 0x2a, 0x05 } },
    { "agency", WVTAsn1SpcSpAgencyInfoDecode, 10, 0,
      { 0x30, 0x08, 0xa1, 0x06, 0x80, 0x04, 0x00, 'a', 0x00, 'b' } },
    { "ASCII display text", WVTAsn1SpcSpAgencyInfoDecode, 8, 0, { 0x30, 0x06, 0xa1, 0x04, 0x81, 0x02, 'a', 'b' } },
    { "signature information", WVTAsn1SpcSigInfoDecode, 38, 0,
      { 0x30, 0x24, 0x02, 0x01, 0x01, 0x04, 0x10, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16,
        0x02, 0x01, 0x00, 0x02, 0x01, 0x00, 0x02, 0x01, 0x00, 0x02, 0x01, 0x00, 0x02, 0x01, 0x00 } },
    { "sequence with one length byte", WVTAsn1SpcSpOpusInfoDecode, 3, 0, { 0x30, 0x81, 0x00 } },
    { "sequence with four length bytes", WVTAsn1SpcSpOpusInfoDecode, 14, 0,
      { 0x30, 0x84, 0x00, 0x00, 0x00, 0x08, 0xa0, 0x06, 0x80, 0x04, 0x00, 'a', 0x00, 'b' } },
    { "empty bit string", WVTAsn1SpcPeImageDataDecode, 4, 0, { 0x30, 0x02, 0x03, 0x00 } },
};

static const ENCODED_ITEM Invalid[] =
{
    { "length that wraps", WVTAsn1SpcSpOpusInfoDecode, 7, CRYPT_E_ASN1_EOD,
      { 0x30, 0x84, 0xff, 0xff, 0xff, 0xff, 0x00 } },
    { "length that wraps in a link", WVTAsn1SpcLinkDecode, 7, CRYPT_E_ASN1_EOD,
      { 0x80, 0x84, 0xff, 0xff, 0xff, 0xff, 'a' } },
    { "long length past the data", WVTAsn1SpcLinkDecode, 5, CRYPT_E_ASN1_EOD, { 0x80, 0x82, 0x00, 0x02, 'a' } },
    { "missing length bytes", WVTAsn1SpcLinkDecode, 3, CRYPT_E_ASN1_EOD, { 0x80, 0x82, 0x00 } },
    { "five length bytes", WVTAsn1SpcLinkDecode, 7, CRYPT_E_ASN1_CORRUPT, { 0x80, 0x85, 0x00, 0x00, 0x00, 0x00, 0x00 } },
    { "item longer than its sequence", WVTAsn1CatNameValueDecode, 13, CRYPT_E_ASN1_EOD,
      { 0x30, 0x09, 0x1e, 0x00, 0x02, 0x01, 0x00, 0x04, 0x04, 1, 2, 3, 4 } },
    { "statement longer than its sequence", WVTAsn1SpcStatementTypeDecode, 7, CRYPT_E_ASN1_EOD,
      { 0x30, 0x04, 0x06, 0x03, 0x2a, 0x03, 0x04 } },
    { "statement with another item", WVTAsn1SpcStatementTypeDecode, 4, CRYPT_E_ASN1_BADTAG, { 0x30, 0x02, 0x05, 0x00 } },
    { "name value without items", WVTAsn1CatNameValueDecode, 2, CRYPT_E_ASN1_EOD, { 0x30, 0x00 } },
    { "empty boolean", WVTAsn1SpcMinimalCriteriaInfoDecode, 3, CRYPT_E_ASN1_CORRUPT, { 0x01, 0x00, 0xff } },
    { "cut file name in a link", WVTAsn1SpcLinkDecode, 4, CRYPT_E_ASN1_EOD, { 0xa2, 0x02, 0x80, 0x05 } },
    { "unknown link", WVTAsn1SpcLinkDecode, 2, CRYPT_E_ASN1_CORRUPT, { 0x83, 0x00 } },
    { "unknown file name in a link", WVTAsn1SpcLinkDecode, 4, CRYPT_E_ASN1_CORRUPT, { 0xa2, 0x02, 0x82, 0x00 } },
    { "unknown program name", WVTAsn1SpcSpOpusInfoDecode, 6, CRYPT_E_ASN1_CORRUPT, { 0x30, 0x04, 0xa0, 0x02, 0x82, 0x00 } },
    { "unknown display text", WVTAsn1SpcSpAgencyInfoDecode, 6, CRYPT_E_ASN1_CORRUPT, { 0x30, 0x04, 0xa1, 0x02, 0x82, 0x00 } },
    { "file link with a zero inside", WVTAsn1SpcLinkDecode, 10, CRYPT_E_ASN1_RULE,
      { 0xa2, 0x08, 0x80, 0x06, 0x00, 'a', 0x00, 0x00, 0x00, 'b' } },
    { "ASCII file link with a zero inside", WVTAsn1SpcLinkDecode, 7, CRYPT_E_ASN1_RULE, { 0xa2, 0x05, 0x81, 0x03, 'a', 0x00, 'b' } },
    { "address link with a zero inside", WVTAsn1SpcLinkDecode, 5, CRYPT_E_ASN1_RULE, { 0x80, 0x03, 'a', 0x00, 'b' } },
    { "file link without a file name", WVTAsn1SpcLinkDecode, 2, CRYPT_E_ASN1_CORRUPT, { 0xa2, 0x00 } },
};

static const ENCODED_STRING Strings[] =
{
    { "file link", WVTAsn1SpcLinkDecode, sizeof(SPC_LINK), FIELD_OFFSET(SPC_LINK, pwszFile), L"ab", 8,
      { 0xa2, 0x06, 0x80, 0x04, 0x00, 'a', 0x00, 'b' } },
    { "ASCII file link", WVTAsn1SpcLinkDecode, sizeof(SPC_LINK), FIELD_OFFSET(SPC_LINK, pwszFile), L"ab", 6,
      { 0xa2, 0x04, 0x81, 0x02, 'a', 'b' } },
    { "empty ASCII file link", WVTAsn1SpcLinkDecode, sizeof(SPC_LINK), FIELD_OFFSET(SPC_LINK, pwszFile), L"", 4,
      { 0xa2, 0x02, 0x81, 0x00 } },
    { "file link with zeros at the end", WVTAsn1SpcLinkDecode, sizeof(SPC_LINK), FIELD_OFFSET(SPC_LINK, pwszFile), L"a", 10,
      { 0xa2, 0x08, 0x80, 0x06, 0x00, 'a', 0x00, 0x00, 0x00, 0x00 } },
    { "ASCII file link with zeros at the end", WVTAsn1SpcLinkDecode, sizeof(SPC_LINK), FIELD_OFFSET(SPC_LINK, pwszFile), L"a", 7,
      { 0xa2, 0x05, 0x81, 0x03, 'a', 0x00, 0x00 } },
    { "file link in UTF-8", WVTAsn1SpcLinkDecode, sizeof(SPC_LINK), FIELD_OFFSET(SPC_LINK, pwszFile), L"\x00e9", 6,
      { 0xa2, 0x04, 0x81, 0x02, 0xc3, 0xa9 } },
    { "file link in no known encoding", WVTAsn1SpcLinkDecode, sizeof(SPC_LINK), FIELD_OFFSET(SPC_LINK, pwszFile), L"", 6,
      { 0xa2, 0x04, 0x81, 0x02, 'a', 0xff } },
    { "address link", WVTAsn1SpcLinkDecode, sizeof(SPC_LINK), FIELD_OFFSET(SPC_LINK, pwszUrl), L"http", 6,
      { 0x80, 0x04, 'h', 't', 't', 'p' } },
    { "address link in UTF-8", WVTAsn1SpcLinkDecode, sizeof(SPC_LINK), FIELD_OFFSET(SPC_LINK, pwszUrl), L"\x00e9", 4,
      { 0x80, 0x02, 0xc3, 0xa9 } },
    { "program name", WVTAsn1SpcSpOpusInfoDecode, sizeof(SPC_SP_OPUS_INFO), FIELD_OFFSET(SPC_SP_OPUS_INFO, pwszProgramName), L"ab", 10,
      { 0x30, 0x08, 0xa0, 0x06, 0x80, 0x04, 0x00, 'a', 0x00, 'b' } },
    { "ASCII program name", WVTAsn1SpcSpOpusInfoDecode, sizeof(SPC_SP_OPUS_INFO), FIELD_OFFSET(SPC_SP_OPUS_INFO, pwszProgramName), L"abc", 9,
      { 0x30, 0x07, 0xa0, 0x05, 0x81, 0x03, 'a', 'b', 'c' } },
    { "ASCII display text", WVTAsn1SpcSpAgencyInfoDecode, sizeof(SPC_SP_AGENCY_INFO),
      FIELD_OFFSET(SPC_SP_AGENCY_INFO, pwszPolicyDisplayText), L"abc", 9,
      { 0x30, 0x07, 0xa1, 0x05, 0x81, 0x03, 'a', 'b', 'c' } },
};

static BOOL
Decode(const ENCODED_ITEM *Item, const BYTE *Data, DWORD Size)
{
    BYTE *Copy = malloc(Size ? Size : 1);
    DWORD Needed = 0;
    BYTE *Buffer;
    BOOL Result;

    memcpy(Copy, Data, Size);
    LastError = 0;
    Result = Item->Decode(X509_ASN_ENCODING, NULL, Size ? Copy : Copy + 1, Size, 0, NULL, &Needed);
    if (Result && Needed < 0x1000)
    {
        Buffer = calloc(1, Needed ? Needed : 1);
        Result = Item->Decode(X509_ASN_ENCODING, NULL, Copy, Size, 0, Buffer, &Needed);
        free(Buffer);
    }
    free(Copy);
    return Result;
}

static VOID
CheckString(const ENCODED_STRING *Item)
{
    DWORD Expected = Item->StructureSize + (((wcslen(Item->Text) + 1) * sizeof(WCHAR) + 7) & ~7);
    DWORD Size = 0;
    BYTE *Buffer;
    BOOL Result;

    Result = Item->Decode(X509_ASN_ENCODING, NULL, Item->Data, Item->Size, 0, NULL, &Size);
    HOST_CHECK_MSG(Result, "%s: failed with %08x", Item->Name, (unsigned)LastError);
    HOST_CHECK_MSG(Size == Expected, "%s: size %u, expected %u", Item->Name, (unsigned)Size, (unsigned)Expected);

    Buffer = calloc(1, Expected);
    Size = Expected - 1;
    Result = Item->Decode(X509_ASN_ENCODING, NULL, Item->Data, Item->Size, 0, Buffer, &Size);
    HOST_CHECK_MSG(!Result && LastError == ERROR_MORE_DATA && Size == Expected, "%s: returned %d with error %08x, size %u",
                   Item->Name, Result, (unsigned)LastError, (unsigned)Size);
    free(Buffer);

    Buffer = calloc(1, Expected + 64);
    Size = Expected + 64;
    Result = Item->Decode(X509_ASN_ENCODING, NULL, Item->Data, Item->Size, 0, Buffer, &Size);
    HOST_CHECK_MSG(Result, "%s: failed with %08x", Item->Name, (unsigned)LastError);
    HOST_CHECK_MSG(Size == Expected, "%s: used %u, expected %u", Item->Name, (unsigned)Size, (unsigned)Expected);
    HOST_CHECK_MSG(Result && !wcscmp(*(WCHAR **)(Buffer + Item->Offset), Item->Text), "%s: wrong text", Item->Name);
    free(Buffer);
}

static VOID
CheckNeighbours(VOID)
{
    static const BYTE Agency[] =
    {
        0x30, 0x1c, 0xa0, 0x06, 0x80, 0x04, 'h', 't', 't', 'p', 0xa1, 0x06, 0x80, 0x04, 0x00, 'a', 0x00, 'b',
        0xa3, 0x0a, 0xa2, 0x08, 0x80, 0x06, 0x00, 'l', 0x00, 'n', 0x00, 'k'
    };
    static const BYTE Opus[] =
    {
        0x30, 0x18, 0xa0, 0x06, 0x80, 0x04, 0x00, 'a', 0x00, 'b', 0xa1, 0x06, 0x80, 0x04, 'm', 'o', 'r', 'e',
        0xa2, 0x06, 0x80, 0x04, 'h', 't', 't', 'p'
    };
    union
    {
        SPC_SP_AGENCY_INFO Agency;
        SPC_SP_OPUS_INFO Opus;
        BYTE Bytes[512];
    } Info;
    DWORD Needed = 0, Size = sizeof(Info);

    HOST_CHECK(WVTAsn1SpcSpAgencyInfoDecode(X509_ASN_ENCODING, NULL, Agency, sizeof(Agency), 0, NULL, &Needed));
    HOST_CHECK(WVTAsn1SpcSpAgencyInfoDecode(X509_ASN_ENCODING, NULL, Agency, sizeof(Agency), 0, &Info, &Size));
    HOST_CHECK_MSG(Size == Needed, "agency information: used %u, asked for %u", (unsigned)Size, (unsigned)Needed);
    HOST_CHECK(!wcscmp(Info.Agency.pPolicyInformation->pwszUrl, L"http"));
    HOST_CHECK(!wcscmp(Info.Agency.pwszPolicyDisplayText, L"ab"));
    HOST_CHECK(!Info.Agency.pLogoImage);
    HOST_CHECK(Info.Agency.pLogoLink->dwLinkChoice == SPC_FILE_LINK_CHOICE);
    HOST_CHECK(!wcscmp(Info.Agency.pLogoLink->pwszFile, L"lnk"));

    Needed = 0;
    Size = sizeof(Info);
    HOST_CHECK(WVTAsn1SpcSpOpusInfoDecode(X509_ASN_ENCODING, NULL, Opus, sizeof(Opus), 0, NULL, &Needed));
    HOST_CHECK(WVTAsn1SpcSpOpusInfoDecode(X509_ASN_ENCODING, NULL, Opus, sizeof(Opus), 0, &Info, &Size));
    HOST_CHECK_MSG(Size == Needed, "publisher information: used %u, asked for %u", (unsigned)Size, (unsigned)Needed);
    HOST_CHECK(!wcscmp(Info.Opus.pwszProgramName, L"ab"));
    HOST_CHECK(!wcscmp(Info.Opus.pMoreInfo->pwszUrl, L"more"));
    HOST_CHECK(!wcscmp(Info.Opus.pPublisherInfo->pwszUrl, L"http"));
}

int main(void)
{
    const ENCODED_ITEM *Item;
    BYTE Shorter[sizeof(Valid[0].Data)];
    ULONG Case;
    DWORD Size;
    BOOL Result;

    for (Case = 0; Case < ARRAY_SIZE(Invalid); Case++)
    {
        Item = &Invalid[Case];
        Result = Decode(Item, Item->Data, Item->Size);
        HOST_CHECK_MSG(!Result && LastError == Item->Error, "%s: returned %d with error %08x, expected %08x",
                       Item->Name, Result, (unsigned)LastError, (unsigned)Item->Error);
    }

    for (Case = 0; Case < ARRAY_SIZE(Valid); Case++)
    {
        Item = &Valid[Case];
        Result = Decode(Item, Item->Data, Item->Size);
        HOST_CHECK_MSG(Result, "%s: failed with %08x", Item->Name, (unsigned)LastError);

        for (Size = 0; Size < Item->Size; Size++)
        {
            Result = Decode(Item, Item->Data, Size);
            HOST_CHECK_MSG(!Result && LastError == CRYPT_E_ASN1_EOD, "%s cut to %u bytes: returned %d with error %08x",
                           Item->Name, (unsigned)Size, Result, (unsigned)LastError);
        }

        for (Size = 3; Item->Data[1] < 0x80 && Size < Item->Size; Size++)
        {
            memcpy(Shorter, Item->Data, Size);
            Shorter[1] = (BYTE)(Size - 2);
            Result = Decode(Item, Shorter, Size);
            HOST_CHECK_MSG(Result || LastError == CRYPT_E_ASN1_EOD, "%s with %u bytes of content: error %08x",
                           Item->Name, (unsigned)Size - 2, (unsigned)LastError);
        }
    }

    for (Case = 0; Case < ARRAY_SIZE(Strings); Case++)
        CheckString(&Strings[Case]);
    CheckNeighbours();
    return HOST_CHECK_DONE();
}
