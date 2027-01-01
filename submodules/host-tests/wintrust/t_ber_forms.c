/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Decode signature data with indefinite lengths, texts in parts and odd object identifiers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dll/win32/wintrust/asn.c"
#include <hostcheck.h>

typedef BOOL (WINAPI *DECODER)(DWORD, LPCSTR, const BYTE *, DWORD, DWORD, void *, DWORD *);

#define DECODER_ENTRY(Name) { "WVTAsn1" #Name "Decode", WVTAsn1##Name##Decode }

static const struct
{
    PCSTR Name;
    DECODER Decode;
} Decoders[] =
{
    DECODER_ENTRY(SpcLink),
    DECODER_ENTRY(SpcPeImageData),
    DECODER_ENTRY(SpcIndirectDataContent),
    DECODER_ENTRY(SpcSpOpusInfo),
    DECODER_ENTRY(CatMemberInfo),
    DECODER_ENTRY(CatNameValue),
    DECODER_ENTRY(SpcFinancialCriteriaInfo),
    DECODER_ENTRY(SpcMinimalCriteriaInfo),
    DECODER_ENTRY(SpcStatementType),
    DECODER_ENTRY(SpcSpAgencyInfo),
    DECODER_ENTRY(SpcSigInfo),
    DECODER_ENTRY(IntentToSealAttribute),
    DECODER_ENTRY(SealingTimestampAttribute),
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

int WINAPI MultiByteToWideChar(UINT CodePage, DWORD Flags, const char *Source, int Size, WCHAR *Target, int TargetSize)
{
    int Count = 0, i;

    HOST_CHECK(CodePage == CP_UTF8 && Flags == MB_ERR_INVALID_CHARS && Size > 0);
    for (i = 0; i < Size; i++, Count++)
    {
        WCHAR Character = (BYTE)Source[i];

        if (Character >= 0x80)
        {
            if ((Character & 0xe0) != 0xc0 || i + 1 == Size || (Source[i + 1] & 0xc0) != 0x80)
                return 0;
            Character = (Character & 0x1f) << 6 | (Source[++i] & 0x3f);
        }
        if (!Target)
            continue;
        HOST_CHECK(Count < TargetSize);
        Target[Count] = Character;
    }
    return Count;
}

int WINAPI lstrcmpW(PCWSTR First, PCWSTR Second)
{
    return wcscmp(First, Second);
}

static DECODER
FindDecoder(PCSTR Name)
{
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Decoders); i++)
    {
        if (!strcmp(Decoders[i].Name, Name))
            return Decoders[i].Decode;
    }
    HOST_CHECK_MSG(FALSE, "%s is missing", Name);
    return NULL;
}

#define CHECK HOST_CHECK_MSG
#include "modules/rostests/apitests/wintrust/bercases.h"

/* Every shorter version of the data is refused, and nothing behind it is read */
static VOID
CheckCutForms(VOID)
{
    static ULONG64 Buffer[BUFFER_SIZE / 8];
    DECODER Decode = NULL;
    DWORD Error, Used, Size;
    PBYTE Data;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Forms); i++)
    {
        if (Forms[i].Decoder)
            Decode = FindDecoder(Forms[i].Decoder);
        for (Size = 1; Size < Forms[i].Size; Size++)
        {
            Data = malloc(Size);
            memcpy(Data, Forms[i].Data, Size);
            Error = DecodeItem(Decode, Data, Size, Buffer, &Used);
            HOST_CHECK_MSG(Error == (DWORD)CRYPT_E_ASN1_EOD, "%s cut to %u bytes: error 0x%x", Forms[i].Name,
                           (unsigned)Size, (unsigned)Error);
            free(Data);
        }
    }
}

/* Any changed byte gives a result or an error, but no access outside of the data or the buffer */
static VOID
CheckChangedForms(VOID)
{
    static const BYTE Values[] = { 0x00, 0x01, 0x04, 0x24, 0x30, 0x7f, 0x80, 0x84, 0xa0, 0xff };
    DECODER Decode = NULL;
    DWORD Needed, Position;
    PBYTE Data, Buffer;
    ULONG i, j;

    for (i = 0; i < ARRAYSIZE(Forms); i++)
    {
        if (Forms[i].Decoder)
            Decode = FindDecoder(Forms[i].Decoder);
        Data = malloc(Forms[i].Size);
        for (Position = 0; Position < Forms[i].Size; Position++)
        {
            for (j = 0; j < ARRAYSIZE(Values); j++)
            {
                memcpy(Data, Forms[i].Data, Forms[i].Size);
                Data[Position] = Values[j];
                Needed = 0;
                if (!Decode(X509_ASN_ENCODING, NULL, Data, Forms[i].Size, 0, NULL, &Needed))
                    continue;
                HOST_CHECK_MSG(Needed <= BUFFER_SIZE, "%s: %u bytes", Forms[i].Name, (unsigned)Needed);
                Buffer = calloc(1, Needed);
                HOST_CHECK_MSG(Decode(X509_ASN_ENCODING, NULL, Data, Forms[i].Size, 0, Buffer, &Needed),
                               "%s with %x at %u: error 0x%x", Forms[i].Name, Values[j], (unsigned)Position,
                               (unsigned)LastError);
                free(Buffer);
            }
        }
        free(Data);
    }
}

/* Many open items need no more stack than a few */
static VOID
CheckDeepValue(VOID)
{
    enum { Levels = 200000 };
    PBYTE Data = calloc(2, 2 * Levels + 8);
    DWORD Needed = 0;
    ULONG i;

    for (i = 0; i < Levels; i++)
    {
        Data[2 * i] = 0x30;
        Data[2 * i + 1] = 0x80;
    }
    WVTAsn1SpcIndirectDataContentDecode(X509_ASN_ENCODING, NULL, Data, 4 * Levels, 0, NULL, &Needed);
    Data[0] = 0xa0;
    for (i = 1; i < Levels; i++)
        Data[2 * i] = 0x24;
    LastError = 0;
    HOST_CHECK(!WVTAsn1SpcLinkDecode(X509_ASN_ENCODING, NULL, Data, 4 * Levels, 0, NULL, &Needed));
    HOST_CHECK_MSG(LastError == (DWORD)CRYPT_E_ASN1_CORRUPT, "error 0x%x", (unsigned)LastError);
    free(Data);
}

int main(void)
{
    CheckForms();
    CheckErrors();
    CheckTexts();
    CheckBits();
    CheckImages();
    CheckNoCopy();
    CheckCutForms();
    CheckChangedForms();
    CheckDeepValue();
    return HOST_CHECK_DONE();
}
