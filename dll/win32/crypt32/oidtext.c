/*
 * PROJECT:     LiberNT crypt32
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Object identifiers and their text
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <assert.h>
#include <windef.h>
#include <winbase.h>
#include <wincrypt.h>
#include <snmp.h>
#include "crypt32_private.h"

#define OID_BYTES_64BIT 10
/* The text of the largest signed number inside a name, where the same number stands for every larger one */
#define OID_LARGEST_NAME_NUMBER "340282366920938463463374607431768211456"

static
BOOL
OidIsWellFormed(const BYTE *Data, DWORD Size)
{
    DWORD i, Start = 0;

    if (!Size || (Data[Size - 1] & 0x80))
        return FALSE;
    for (i = 0; i < Size; i++)
    {
        if (i == Start && Data[i] == 0x80)
            return FALSE;
        if (i - Start >= OID_BYTES_64BIT || (i - Start == OID_BYTES_64BIT - 1 && Data[Start] > 0x81))
            return FALSE;
        if (!(Data[i] & 0x80))
            Start = i + 1;
    }
    return TRUE;
}

static
DWORD
OidAppendNumber(ULONG64 Number, char *Text)
{
    char Digits[20];
    DWORD Count = 0, i;

    do
    {
        Digits[Count++] = (char)('0' + Number % 10);
        Number /= 10;
    } while (Number);
    if (Text)
    {
        for (i = 0; i < Count; i++)
            Text[i] = Digits[Count - 1 - i];
    }
    return Count;
}

static
DWORD
OidFormat(const BYTE *Data, DWORD Size, char *Text, BOOL InName)
{
    DWORD Length = 0, i = 0;

    if (Text)
        *Text = 0;
    if (!OidIsWellFormed(Data, Size))
        return 0;
    while (i < Size)
    {
        ULONG64 Number = 0;

        do
            Number = Number << 7 | (Data[i] & 0x7f);
        while (Data[i++] & 0x80);
        if (!Length)
        {
            DWORD First = Number < 80 ? (DWORD)Number / 40 : 2;

            Length += OidAppendNumber(First, Text);
            Number -= First * 40;
        }
        if (Text)
            Text[Length] = '.';
        Length++;
        if (InName && Number == MAXLONGLONG)
        {
            if (Text)
                strcpy(Text + Length, OID_LARGEST_NAME_NUMBER);
            Length += sizeof(OID_LARGEST_NAME_NUMBER) - 1;
            continue;
        }
        Length += OidAppendNumber(Number, Text ? Text + Length : NULL);
    }
    assert(i == Size);
    if (Text)
        Text[Length] = 0;
    return Length;
}

DWORD
CRYPT_FormatOid(const BYTE *Data, DWORD Size, char *Text)
{
    return OidFormat(Data, Size, Text, FALSE);
}

DWORD
CRYPT_FormatNameOid(const BYTE *Data, DWORD Size, char *Text)
{
    return OidFormat(Data, Size, Text, TRUE);
}

static
DWORD
OidPutNumber(ULONG64 Number, BYTE *Data)
{
    DWORD Count = 1, i;

    while (Count < OID_BYTES_64BIT && Number >> (7 * Count))
        Count++;
    if (Data)
    {
        for (i = 0; i < Count; i++)
            Data[i] = (BYTE)(Number >> (7 * (Count - 1 - i)) & 0x7f) | (i + 1 < Count ? 0x80 : 0);
    }
    return Count;
}

static
BOOL
OidIsDigit(char Character)
{
    return Character >= '0' && Character <= '9';
}

static
BOOL
OidIsNumber(const char *Text, const char *End)
{
    if (Text == End)
        return FALSE;
    while (Text < End && OidIsDigit(*Text))
        Text++;
    return Text == End;
}

static
ULONG64
OidReadNumber(const char *Text)
{
    ULONG64 Number = 0, Limit = MAXLONGLONG;
    BOOL Negative;

    while (*Text == ' ' || (*Text >= '\t' && *Text <= '\r'))
        Text++;
    Negative = *Text == '-';
    if (Negative)
        Limit++;
    if (Negative || *Text == '+')
        Text++;
    for (; OidIsDigit(*Text); Text++)
    {
        DWORD Digit = *Text - '0';

        Number = Number > (Limit - Digit) / 10 ? Limit : Number * 10 + Digit;
    }
    return Negative ? 0 - Number : Number;
}

static
DWORD
OidParse(const char *Text, BOOL InName, BYTE *Data, DWORD *Size)
{
    const char *Next;
    ULONG64 Number;
    DWORD First;

    *Size = 0;
    if (!*Text)
        return E_INVALIDARG;
    if (*Text < '0' || *Text > '2' || Text[1] != '.' || !OidIsDigit(Text[2]))
        return CRYPT_E_ASN1_BADARGS;
    First = *Text - '0';
    Text += 2;
    Number = OidReadNumber(Text);
    if (First < 2 && Number >= 40)
        return CRYPT_E_ASN1_BADARGS;
    *Size = OidPutNumber(First * 40 + Number, Data);
    for (Text = strchr(Text, '.'); Text; Text = Next)
    {
        Text++;
        Next = strchr(Text, '.');
        if (!*Text || (Next && !OidIsNumber(Text, Next)))
            return CRYPT_E_ASN1_BADARGS;
        /* Of the numbers above the signed range only the highest one is kept, and only at the end */
        Number = InName || strcmp(Text, "18446744073709551615") ? OidReadNumber(Text) : MAXULONG64;
        *Size += OidPutNumber(Number, Data ? Data + *Size : NULL);
    }
    return ERROR_SUCCESS;
}

static
BOOL
OidEncode(const char *Text, BOOL InName, BYTE *pbEncoded, DWORD *pcbEncoded)
{
    DWORD Size = 0, LengthBytes, Needed, Error;

    if (Text && (Error = OidParse(Text, InName, NULL, &Size)))
    {
        SetLastError(Error);
        return FALSE;
    }
    CRYPT_EncodeLen(Size, NULL, &LengthBytes);
    Needed = 1 + LengthBytes + Size;
    if (pbEncoded)
    {
        if (*pcbEncoded < Needed)
        {
            *pcbEncoded = Needed;
            SetLastError(ERROR_MORE_DATA);
            return FALSE;
        }
        *pbEncoded++ = ASN_OBJECTIDENTIFIER;
        CRYPT_EncodeLen(Size, pbEncoded, &LengthBytes);
        if (Text)
            OidParse(Text, InName, pbEncoded + LengthBytes, &Size);
        assert(Needed == 1 + LengthBytes + Size);
    }
    *pcbEncoded = Needed;
    return TRUE;
}

BOOL
WINAPI
CRYPT_AsnEncodeOid(DWORD dwCertEncodingType, LPCSTR lpszStructType, const void *pvStructInfo, DWORD dwFlags,
                   PCRYPT_ENCODE_PARA pEncodePara, BYTE *pbEncoded, DWORD *pcbEncoded)
{
    return OidEncode(pvStructInfo, FALSE, pbEncoded, pcbEncoded);
}

BOOL
CRYPT_AsnEncodeNameOid(const char *Text, BYTE *Encoded, DWORD *EncodedSize)
{
    return OidEncode(Text, TRUE, Encoded, EncodedSize);
}
