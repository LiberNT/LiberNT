/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Object identifiers fit the size their coder asked for and keep every number
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/wintrust/asn.c"
#include <hostcheck.h>

#define GUARD_SIZE 64
#define GUARD_BYTE 0xa5

static DWORD LastError;

VOID WINAPI SetLastError(DWORD Error)
{
    LastError = Error;
}

DWORD WINAPI GetLastError(VOID)
{
    return LastError;
}

static const struct
{
    const char *Name;
    BYTE Data[8];
    DWORD Size;
    const char *Text;
    DWORD Error;
} Cases[] =
{
    { "seven digits", { 0x2a, 0xff, 0xff, 0x7f }, 4, "1.2.2097151" },
    { "eight digits", { 0x2a, 0x84, 0xe2, 0xad, 0x00 }, 5, "1.2.10000000" },
    { "2^31 - 1", { 0x2a, 0x87, 0xff, 0xff, 0xff, 0x7f }, 6, "1.2.2147483647" },
    { "2^31", { 0x2a, 0x88, 0x80, 0x80, 0x80, 0x00 }, 6, "1.2.-2147483648" },
    { "2^32 - 1", { 0x2a, 0x8f, 0xff, 0xff, 0xff, 0x7f }, 6, "1.2.-1" },
    { "2^32", { 0x2a, 0x90, 0x80, 0x80, 0x80, 0x00 }, 6, NULL, CRYPT_E_ASN1_LARGE },
    { "0.39", { 0x27 }, 1, "0.39" },
    { "1.0", { 0x28 }, 1, "1.0" },
    { "2.39", { 0x77 }, 1, "2.39" },
    { "2.40", { 0x78 }, 1, "2.40" },
    { "2.47", { 0x7f, 0x01 }, 2, "2.47.1" },
    { "2.48", { 0x81, 0x00, 0x01 }, 3, "2.48.1" },
    { "2.999", { 0x88, 0x37, 0x03 }, 3, "2.999.3" },
    { "largest first number", { 0x8f, 0xff, 0xff, 0xff, 0x7f }, 5, "2.-81" },
    { "too large first number", { 0x90, 0x80, 0x80, 0x80, 0x00 }, 5, NULL, CRYPT_E_ASN1_LARGE },
};

static BYTE *AllocateGuarded(DWORD Size)
{
    BYTE *Buffer = malloc(Size + GUARD_SIZE);

    memset(Buffer, GUARD_BYTE, Size + GUARD_SIZE);
    return Buffer;
}

static DWORD GuardBytesWritten(const BYTE *Buffer, DWORD Size)
{
    DWORD Index, Count = 0;

    for (Index = 0; Index < GUARD_SIZE; Index++)
        Count += Buffer[Size + Index] != GUARD_BYTE;
    return Count;
}

static VOID CheckStatementType(ULONG Case)
{
    BYTE Encoded[32];
    DWORD Length = 0, Needed = 0, Written;
    SPC_STATEMENT_TYPE *Statement;
    BYTE *Buffer;
    BOOL Result;

    Encoded[Length++] = 0x30;
    Encoded[Length++] = (BYTE)(2 + Cases[Case].Size);
    Encoded[Length++] = 0x06;
    Encoded[Length++] = (BYTE)Cases[Case].Size;
    memcpy(Encoded + Length, Cases[Case].Data, Cases[Case].Size);
    Length += Cases[Case].Size;

    LastError = 0;
    Result = WVTAsn1SpcStatementTypeDecode(X509_ASN_ENCODING, SPC_STATEMENT_TYPE_STRUCT, Encoded, Length, 0, NULL, &Needed);
    HOST_CHECK_MSG(Result == !Cases[Case].Error, "%s: size query returned %d", Cases[Case].Name, Result);
    HOST_CHECK_MSG(LastError == Cases[Case].Error, "%s: size query set error 0x%x", Cases[Case].Name, LastError);
    if (!Result || Cases[Case].Error)
        return;

    Buffer = AllocateGuarded(Needed);
    Result = WVTAsn1SpcStatementTypeDecode(X509_ASN_ENCODING, SPC_STATEMENT_TYPE_STRUCT, Encoded, Length, 0, Buffer, &Needed);
    HOST_CHECK_MSG(Result, "%s: decoding failed with 0x%x", Cases[Case].Name, LastError);
    Written = GuardBytesWritten(Buffer, Needed);
    HOST_CHECK_MSG(!Written, "%s: %u bytes written past the %u the decoder asked for", Cases[Case].Name, Written, Needed);
    Statement = (SPC_STATEMENT_TYPE *)Buffer;
    HOST_CHECK(Statement->cKeyPurposeId == 1);
    HOST_CHECK_MSG(!strcmp(Statement->rgpszKeyPurposeId[0], Cases[Case].Text), "%s: text %s", Cases[Case].Name,
                   Statement->rgpszKeyPurposeId[0]);
    free(Buffer);
}

static VOID CheckIndirectData(ULONG Case)
{
    BYTE Encoded[64], Digest[16];
    DWORD Length = 0, Needed = 0, Written, DigestLength = 0;
    SPC_INDIRECT_DATA_CONTENT *Content;
    BYTE *Buffer;
    BOOL Result;

    Digest[DigestLength++] = 0x30;
    Digest[DigestLength++] = 0x03;
    Digest[DigestLength++] = 0x06;
    Digest[DigestLength++] = 0x01;
    Digest[DigestLength++] = 0x2a;
    Digest[DigestLength++] = 0x04;
    Digest[DigestLength++] = 0x01;
    Digest[DigestLength++] = 0x77;

    Encoded[Length++] = 0x30;
    Encoded[Length++] = (BYTE)(4 + Cases[Case].Size + 2 + DigestLength);
    Encoded[Length++] = 0x30;
    Encoded[Length++] = (BYTE)(2 + Cases[Case].Size);
    Encoded[Length++] = 0x06;
    Encoded[Length++] = (BYTE)Cases[Case].Size;
    memcpy(Encoded + Length, Cases[Case].Data, Cases[Case].Size);
    Length += Cases[Case].Size;
    Encoded[Length++] = 0x30;
    Encoded[Length++] = (BYTE)DigestLength;
    memcpy(Encoded + Length, Digest, DigestLength);
    Length += DigestLength;

    LastError = 0;
    Result = WVTAsn1SpcIndirectDataContentDecode(X509_ASN_ENCODING, SPC_INDIRECT_DATA_CONTENT_STRUCT, Encoded, Length, 0, NULL,
                                                 &Needed);
    HOST_CHECK_MSG(Result == !Cases[Case].Error, "%s: content size query returned %d", Cases[Case].Name, Result);
    HOST_CHECK_MSG(LastError == Cases[Case].Error, "%s: content size query set error 0x%x", Cases[Case].Name, LastError);
    if (!Result || Cases[Case].Error)
        return;

    Buffer = AllocateGuarded(Needed);
    Result = WVTAsn1SpcIndirectDataContentDecode(X509_ASN_ENCODING, SPC_INDIRECT_DATA_CONTENT_STRUCT, Encoded, Length, 0, Buffer,
                                                 &Needed);
    HOST_CHECK_MSG(Result, "%s: decoding the content failed with 0x%x", Cases[Case].Name, LastError);
    Written = GuardBytesWritten(Buffer, Needed);
    HOST_CHECK_MSG(!Written, "%s: %u bytes written past the %u the content decoder asked for", Cases[Case].Name, Written, Needed);
    Content = (SPC_INDIRECT_DATA_CONTENT *)Buffer;
    HOST_CHECK_MSG(!strcmp(Content->Data.pszObjId, Cases[Case].Text), "%s: content text %s", Cases[Case].Name,
                   Content->Data.pszObjId);
    HOST_CHECK_MSG(!strcmp(Content->DigestAlgorithm.pszObjId, "1.2"), "%s: digest algorithm %s", Cases[Case].Name,
                   Content->DigestAlgorithm.pszObjId);
    HOST_CHECK(Content->Digest.cbData == 1 && Content->Digest.pbData[0] == 0x77);
    free(Buffer);
}

static VOID CheckEncode(const char *Name, const char *Text, const BYTE *Data, DWORD Size)
{
    SPC_STATEMENT_TYPE Statement;
    LPSTR Identifier = (LPSTR)Text;
    DWORD Needed = 0, Written;
    BYTE *Buffer;
    BOOL Result;

    Statement.cKeyPurposeId = 1;
    Statement.rgpszKeyPurposeId = &Identifier;
    Result = WVTAsn1SpcStatementTypeEncode(X509_ASN_ENCODING, SPC_STATEMENT_TYPE_STRUCT, &Statement, NULL, &Needed);
    HOST_CHECK_MSG(Result && Needed == Size + 4, "%s: encoding needs %u bytes, expected %u", Name, Needed, Size + 4);
    if (!Result)
        return;
    Buffer = AllocateGuarded(Needed);
    Result = WVTAsn1SpcStatementTypeEncode(X509_ASN_ENCODING, SPC_STATEMENT_TYPE_STRUCT, &Statement, Buffer, &Needed);
    Written = GuardBytesWritten(Buffer, Needed);
    HOST_CHECK_MSG(Result && !Written, "%s: result %d, %u bytes written past the %u of the encoding", Name, Result, Written, Needed);
    HOST_CHECK_MSG(Buffer[2] == 0x06 && Buffer[3] == Size && !memcmp(Buffer + 4, Data, Size), "%s: wrong bytes", Name);
    free(Buffer);
}

int main(void)
{
    ULONG Case;

    for (Case = 0; Case < RTL_NUMBER_OF(Cases); Case++)
    {
        CheckStatementType(Case);
        CheckIndirectData(Case);
        if (!Cases[Case].Error && !strchr(Cases[Case].Text, '-'))
            CheckEncode(Cases[Case].Name, Cases[Case].Text, Cases[Case].Data, Cases[Case].Size);
    }
    CheckEncode("empty", "", NULL, 0);
    return HOST_CHECK_DONE();
}
