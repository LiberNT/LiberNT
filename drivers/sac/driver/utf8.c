/*
 * PROJECT:     LiberNT Special Administration Console Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     UTF-8 text from and to the terminal
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sacdrv.h"

PCHAR Utf8ConversionBuffer;
ULONG Utf8ConversionBufferSize = PAGE_SIZE;

typedef struct _SAC_UTF8_STATE
{
    WCHAR Value;
    USHORT Missing;
} SAC_UTF8_STATE, *PSAC_UTF8_STATE;

static
BOOLEAN
DecodeByte(
    _Inout_ PSAC_UTF8_STATE State,
    _In_ UCHAR Byte)
{
    USHORT Missing = State->Missing;

    State->Missing = 0;

    if (Byte < 0x80)
    {
        State->Value = Byte;
        return TRUE;
    }

    if ((Byte & 0xE0) == 0xC0)
    {
        State->Value = Byte & 0x1F;
        State->Missing = (State->Value >= 0x80 >> 6) ? 1 : 0;
    }
    else if ((Byte & 0xF0) == 0xE0)
    {
        State->Value = Byte & 0x0F;
        State->Missing = 2;
    }
    else if ((Byte & 0xC0) == 0x80 && Missing != 0)
    {
        State->Value = (WCHAR)((State->Value << 6) | (Byte & 0x3F));
        if (Missing == 1)
            return TRUE;

        State->Missing = (State->Value >= 0x800 >> 6) ? 1 : 0;
    }

    return FALSE;
}

BOOLEAN
NTAPI
SacTranslateUtf8ToUnicode(
    _In_ CHAR Utf8Char,
    _Inout_ PCHAR Utf8Buffer,
    _Out_ PWCHAR Utf8Value)
{
    SAC_UTF8_STATE State;
    BOOLEAN Complete;

    RtlCopyMemory(&State, Utf8Buffer, sizeof(State));
    Complete = DecodeByte(&State, (UCHAR)Utf8Char);
    RtlCopyMemory(Utf8Buffer, &State, sizeof(State));

    if (Complete)
        *Utf8Value = State.Value;

    return Complete;
}

BOOLEAN
NTAPI
SacTranslateUnicodeToUtf8(
    _In_reads_(SourceBufferLength) PWCHAR SourceBuffer,
    _In_ ULONG SourceBufferLength,
    _Out_writes_to_(DestinationBufferSize, *UTF8Count) PCHAR DestinationBuffer,
    _In_ ULONG DestinationBufferSize,
    _Out_ PULONG UTF8Count,
    _Out_ PULONG ProcessedCount)
{
    ULONG Read, Written = 0;

    for (Read = 0; Read < SourceBufferLength && Written < DestinationBufferSize; Read++)
    {
        WCHAR Character = SourceBuffer[Read];

        if (Character == UNICODE_NULL)
            break;

        if (Character < 0x80)
        {
            DestinationBuffer[Written++] = (CHAR)Character;
        }
        else if (Character < 0x800)
        {
            if (Written + 2 >= DestinationBufferSize)
                break;

            DestinationBuffer[Written++] = (CHAR)(0xC0 | (Character >> 6));
            DestinationBuffer[Written++] = (CHAR)(0x80 | (Character & 0x3F));
        }
        else
        {
            if (Written + 3 >= DestinationBufferSize)
                break;

            DestinationBuffer[Written++] = (CHAR)(0xE0 | (Character >> 12));
            DestinationBuffer[Written++] = (CHAR)(0x80 | ((Character >> 6) & 0x3F));
            DestinationBuffer[Written++] = (CHAR)(0x80 | (Character & 0x3F));
        }
    }

    *UTF8Count = Written;
    *ProcessedCount = Read;
    return TRUE;
}

NTSTATUS
NTAPI
UTF8EncodeAndSend(
    _In_ PWCHAR String)
{
    ULONG Characters, Bytes, i;
    NTSTATUS Status = STATUS_SUCCESS;

    if (!SacTranslateUnicodeToUtf8(String,
                                   (ULONG)wcslen(String),
                                   Utf8ConversionBuffer,
                                   Utf8ConversionBufferSize,
                                   &Bytes,
                                   &Characters))
    {
        return STATUS_UNSUCCESSFUL;
    }

    for (i = 0; i < Bytes && NT_SUCCESS(Status); i++)
        Status = HeadlessDispatch(HeadlessCmdPutData, &Utf8ConversionBuffer[i], sizeof(CHAR), NULL, NULL);

    return Status;
}
