/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The object decoders never read past the encoded data and report items that are cut
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/crypt32/decode.c"
#ifndef MAXULONG64
#define MAXULONG64 ((ULONG64)~0ULL)
#endif
#include "dll/win32/crypt32/oidtext.c"
#include <hostcheck.h>

typedef struct _ENCODED_ITEM
{
    const char *Name;
    LPCSTR Type;
    DWORD Size;
    DWORD Error;
    BYTE Data[80];
} ENCODED_ITEM;

static const ENCODED_ITEM Valid[] =
{
    { "integer", X509_INTEGER, 3, 0, { 0x02, 0x01, 0x05 } },
    { "large integer", X509_MULTI_BYTE_INTEGER, 7, 0, { 0x02, 0x05, 1, 2, 3, 4, 5 } },
    { "enumerated", X509_ENUMERATED, 3, 0, { 0x0a, 0x01, 0x02 } },
    { "octets", X509_OCTET_STRING, 6, 0, { 0x04, 0x04, 1, 2, 3, 4 } },
    { "octets with one length byte", X509_OCTET_STRING, 5, 0, { 0x04, 0x81, 0x02, 1, 2 } },
    { "octets with four length bytes", X509_OCTET_STRING, 8, 0, { 0x04, 0x84, 0x00, 0x00, 0x00, 0x02, 1, 2 } },
    { "bits", X509_BITS, 5, 0, { 0x03, 0x03, 0x00, 0xaa, 0x55 } },
    { "key usage", X509_KEY_USAGE, 4, 0, { 0x03, 0x02, 0x05, 0xa0 } },
    { "time", X509_CHOICE_OF_TIME, 15, 0,
      { 0x17, 0x0d, '2', '6', '0', '1', '0', '2', '0', '3', '0', '4', '0', '5', 'Z' } },
    { "name", X509_NAME, 15, 0,
      { 0x30, 0x0d, 0x31, 0x0b, 0x30, 0x09, 0x06, 0x03, 0x55, 0x04, 0x03, 0x13, 0x02, 'a', 'b' } },
    { "sequence of any", X509_SEQUENCE_OF_ANY, 8, 0, { 0x30, 0x06, 0x02, 0x01, 0x01, 0x04, 0x01, 0x02 } },
    { "algorithm", X509_ALGORITHM_IDENTIFIER, 11, 0, { 0x30, 0x09, 0x06, 0x05, 0x2b, 0x0e, 0x03, 0x02, 0x1a, 0x05, 0x00 } },
    { "public key", X509_PUBLIC_KEY_INFO, 16, 0,
      { 0x30, 0x0e, 0x30, 0x07, 0x06, 0x05, 0x2b, 0x0e, 0x03, 0x02, 0x1a, 0x03, 0x03, 0x00, 0x01, 0x02 } },
    { "constraints", X509_BASIC_CONSTRAINTS2, 8, 0, { 0x30, 0x06, 0x01, 0x01, 0xff, 0x02, 0x01, 0x01 } },
    { "extended key usage", X509_ENHANCED_KEY_USAGE, 12, 0,
      { 0x30, 0x0a, 0x06, 0x08, 0x2b, 0x06, 0x01, 0x05, 0x05, 0x07, 0x03, 0x01 } },
    { "alternate name", X509_ALTERNATE_NAME, 6, 0, { 0x30, 0x04, 0x82, 0x02, 'a', 'b' } },
    { "attribute", PKCS_ATTRIBUTE, 11, 0, { 0x30, 0x09, 0x06, 0x02, 0x2a, 0x03, 0x31, 0x03, 0x02, 0x01, 0x01 } },
    { "content", PKCS_CONTENT_INFO, 11, 0, { 0x30, 0x09, 0x06, 0x02, 0x2a, 0x03, 0xa0, 0x03, 0x02, 0x01, 0x01 } },
    { "extensions", X509_EXTENSIONS, 15, 0,
      { 0x30, 0x0d, 0x30, 0x0b, 0x06, 0x02, 0x2a, 0x03, 0x01, 0x01, 0xff, 0x04, 0x02, 1, 2 } },
    { "extensions without lengths", X509_EXTENSIONS, 16, 0,
      { 0x30, 0x80, 0x30, 0x80, 0x06, 0x02, 0x2a, 0x03, 0x04, 0x02, 1, 2, 0x00, 0x00, 0x00, 0x00 } },
    { "octets without a length", X509_OCTET_STRING, 8, 0, { 0x24, 0x80, 0x04, 0x02, 1, 2, 0x00, 0x00 } },
    { "octets in two levels without a length", X509_OCTET_STRING, 12, 0,
      { 0x24, 0x80, 0x24, 0x80, 0x04, 0x02, 1, 2, 0x00, 0x00, 0x00, 0x00 } },
    { "octets with a length in octets without one", X509_OCTET_STRING, 10, 0,
      { 0x24, 0x80, 0x24, 0x04, 0x04, 0x02, 1, 2, 0x00, 0x00 } },
    { "empty array", X509_SEQUENCE_OF_ANY, 2, 0, { 0x30, 0x00 } },
    { "empty octets", X509_OCTET_STRING, 2, 0, { 0x04, 0x00 } },
    { "octets without a part", X509_OCTET_STRING, 2, 0, { 0x24, 0x00 } },
    { "empty bits", X509_BITS, 2, 0, { 0x03, 0x00 } },
    { "empty key usage", X509_KEY_USAGE, 2, 0, { 0x03, 0x00 } },
    { "full time", X509_CHOICE_OF_TIME, 17, 0,
      { 0x18, 0x0f, '2', '0', '2', '6', '0', '1', '0', '2', '0', '3', '0', '4', '0', '5', 'Z' } },
    { "key identifier", X509_AUTHORITY_KEY_ID2, 6, 0, { 0x30, 0x04, 0x80, 0x02, 1, 2 } },
};

static const ENCODED_ITEM Invalid[] =
{
    { "length that wraps", X509_OCTET_STRING, 7, CRYPT_E_ASN1_EOD, { 0x04, 0x84, 0xff, 0xff, 0xff, 0xff, 0x00 } },
    { "length that wraps in a sequence", X509_SEQUENCE_OF_ANY, 7, CRYPT_E_ASN1_EOD,
      { 0x30, 0x84, 0xff, 0xff, 0xff, 0xff, 0x00 } },
    { "long length past the data", X509_OCTET_STRING, 5, CRYPT_E_ASN1_EOD, { 0x04, 0x82, 0x00, 0x02, 1 } },
    { "missing length bytes", X509_OCTET_STRING, 3, CRYPT_E_ASN1_EOD, { 0x04, 0x82, 0x00 } },
    { "five length bytes", X509_OCTET_STRING, 7, CRYPT_E_ASN1_CORRUPT, { 0x04, 0x85, 0x00, 0x00, 0x00, 0x00, 0x00 } },
    { "item longer than its array", X509_SEQUENCE_OF_ANY, 7, CRYPT_E_ASN1_EOD,
      { 0x30, 0x04, 0x04, 0x03, 1, 2, 3 } },
    { "item longer than its sequence", PKCS_CONTENT_INFO, 11, CRYPT_E_ASN1_EOD,
      { 0x30, 0x07, 0x06, 0x02, 0x2a, 0x03, 0xa0, 0x03, 0x02, 0x01, 0x01 } },
    { "array without an end", X509_ENHANCED_KEY_USAGE, 2, CRYPT_E_ASN1_EOD, { 0x30, 0x80 } },
    { "array without an end after an item", X509_ENHANCED_KEY_USAGE, 6, CRYPT_E_ASN1_EOD,
      { 0x30, 0x80, 0x06, 0x02, 0x2a, 0x03 } },
    { "array with half an end", X509_ENHANCED_KEY_USAGE, 7, CRYPT_E_ASN1_EOD,
      { 0x30, 0x80, 0x06, 0x02, 0x2a, 0x03, 0x00 } },
    { "empty enumerated", X509_ENUMERATED, 2, CRYPT_E_ASN1_CORRUPT, { 0x0a, 0x00 } },
    { "empty integer", X509_INTEGER, 2, CRYPT_E_ASN1_CORRUPT, { 0x02, 0x00 } },
    { "empty boolean", X509_BASIC_CONSTRAINTS2, 4, CRYPT_E_ASN1_CORRUPT, { 0x30, 0x02, 0x01, 0x00 } },
    { "content without an end", PKCS_CONTENT_INFO, 8, CRYPT_E_ASN1_CORRUPT,
      { 0x30, 0x06, 0x06, 0x02, 0x2a, 0x03, 0xa0, 0x80 } },
    { "unknown item in a sequence without a length", X509_BASIC_CONSTRAINTS2, 8, CRYPT_E_ASN1_CORRUPT,
      { 0x30, 0x80, 0x06, 0x02, 0x2a, 0x03, 0x00, 0x00 } },
    { "sequence without an end", PKCS_CONTENT_INFO, 6, CRYPT_E_ASN1_EOD, { 0x30, 0x80, 0x06, 0x02, 0x2a, 0x03 } },
};

static DWORD LastError;

VOID WINAPI SetLastError(DWORD Error)
{
    LastError = Error;
}

DWORD WINAPI GetLastError(VOID)
{
    return LastError;
}

void *CryptMemAlloc(ULONG Size)
{
    return malloc(Size);
}

void *CryptMemRealloc(void *Memory, ULONG Size)
{
    return realloc(Memory, Size);
}

void CryptMemFree(void *Memory)
{
    free(Memory);
}

BOOL WINAPI SystemTimeToFileTime(const SYSTEMTIME *Time, FILETIME *File)
{
    File->dwLowDateTime = Time->wSecond;
    File->dwHighDateTime = Time->wYear;
    return TRUE;
}

static DWORD
Decode(const ENCODED_ITEM *Item, DWORD Size)
{
    BYTE *Data = malloc(Size ? Size : 1);
    DWORD Needed = 0;
    BYTE *Buffer;
    BOOL Result;

    memcpy(Data, Item->Data, Size);
    LastError = 0;
    Result = CryptDecodeObjectEx(X509_ASN_ENCODING | PKCS_7_ASN_ENCODING, Item->Type, Size ? Data : Data + 1, Size, 0,
                                 NULL, NULL, &Needed);
    if (Result)
    {
        Buffer = calloc(1, Needed);
        Result = CryptDecodeObjectEx(X509_ASN_ENCODING | PKCS_7_ASN_ENCODING, Item->Type, Data, Size, 0, NULL, Buffer,
                                     &Needed);
        free(Buffer);
    }
    free(Data);
    return Result ? ERROR_SUCCESS : LastError;
}

int main(void)
{
    const ENCODED_ITEM *Item;
    DWORD Size, Error;
    ULONG i;

    for (i = 0; i < ARRAY_SIZE(Invalid); i++)
    {
        Item = &Invalid[i];
        Error = Decode(Item, Item->Size);
        HOST_CHECK_MSG(Error == Item->Error, "%s: error %08x, expected %08x", Item->Name, (unsigned)Error,
                       (unsigned)Item->Error);
    }

    for (i = 0; i < ARRAY_SIZE(Valid); i++)
    {
        Item = &Valid[i];
        Error = Decode(Item, Item->Size);
        HOST_CHECK_MSG(Error == ERROR_SUCCESS, "%s: error %08x", Item->Name, (unsigned)Error);

        for (Size = 0; Size < Item->Size; Size++)
        {
            Error = Decode(Item, Size);
            HOST_CHECK_MSG(Error == CRYPT_E_ASN1_EOD, "%s cut to %u bytes: error %08x", Item->Name, (unsigned)Size,
                           (unsigned)Error);
        }
    }
    return HOST_CHECK_DONE();
}
