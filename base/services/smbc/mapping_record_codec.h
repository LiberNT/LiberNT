/*
 * PROJECT:         LiberNT SMB client engine
 * FILE:            base/services/smbc/mapping_record_codec.h
 * PURPOSE:         The REG_MULTI_SZ codec of one mapping record: SmbcMappingEncode and
 *                  SmbcMappingDecode (mapping_record.h has the record and the name helpers).
 *                  Included by mappings.c and by the lane's host test only.
 */

#ifndef _MAPPING_RECORD_CODEC_H_
#define _MAPPING_RECORD_CODEC_H_

#include "mapping_record.h"

/* appends Text and its NUL at Buffer[*Used]; the caller checked the size */
static
VOID
SmbcMappingAppend(WCHAR *Buffer, ULONG *Used, const WCHAR *Text)
{
    while (*Text != 0)
        Buffer[(*Used)++] = *Text++;
    Buffer[(*Used)++] = 0;
}

/* case-insensitive compare, ASCII letters only (the names are host and share names) */
static
BOOL
SmbcMappingEqualCi(const WCHAR *A, const WCHAR *B)
{
    ULONG Index = 0;
    WCHAR Left, Right;

    for (;; Index++)
    {
        Left = A[Index];
        Right = B[Index];
        if (Left >= L'a' && Left <= L'z')
            Left = (WCHAR)(Left - L'a' + L'A');
        if (Right >= L'a' && Right <= L'z')
            Right = (WCHAR)(Right - L'a' + L'A');
        if (Left != Right)
            return FALSE;
        if (Left == 0)
            return TRUE;
    }
}

/* decimal without a sign; Value fits in ten characters */
static
ULONG
SmbcMappingPutDecimal(WCHAR *Text, ULONG Value)
{
    WCHAR Digits[10];
    ULONG Count = 0, Index;

    do
    {
        Digits[Count++] = (WCHAR)(L'0' + Value % 10);
        Value /= 10;
    } while (Value != 0);
    for (Index = 0; Index < Count; Index++)
        Text[Index] = Digits[Count - Index - 1];
    Text[Count] = 0;
    return Count + 1;
}

/* the record as the four strings and the final empty string; returns the characters written
 * including the last NUL, 0 when it does not fit */
static
ULONG
SmbcMappingEncode(const SMBC_MAPPING *Mapping, WCHAR *Buffer, ULONG BufferChars)
{
    WCHAR Flags[11], Status[11];
    ULONG Needed, Used = 0;

    SmbcMappingPutDecimal(Flags, Mapping->Flags);
    SmbcMappingPutDecimal(Status, Mapping->Status);
    Needed = SmbcMappingStrLen(Mapping->Remote) + SmbcMappingStrLen(Mapping->User) +
             SmbcMappingStrLen(Flags) + SmbcMappingStrLen(Status) + 5;
    if (BufferChars < Needed)
        return 0;

    SmbcMappingAppend(Buffer, &Used, Mapping->Remote);
    SmbcMappingAppend(Buffer, &Used, Mapping->User);
    SmbcMappingAppend(Buffer, &Used, Flags);
    SmbcMappingAppend(Buffer, &Used, Status);
    Buffer[Used++] = 0;
    return Used;
}

/* DataChars = DataBytes / sizeof(WCHAR), the double NUL included; the value name is the local
 * name, or the remote name for a device-less record; FALSE when anything is malformed */
static
BOOL
SmbcMappingDecode(const WCHAR *ValueName, const WCHAR *Data, ULONG DataChars, SMBC_MAPPING *Mapping)
{
    WCHAR Local[SMBC_MAPPING_LOCAL_CHARS];
    const WCHAR *Strings[5];
    ULONG Count = 0, Position = 0;

    if (Data == NULL || DataChars < 2 || Data[DataChars - 1] != 0 || Data[DataChars - 2] != 0)
        return FALSE;
    if (SmbcMappingIsLocalName(ValueName))
        SmbcMappingNormalizeLocal(ValueName, Local);
    else if (SmbcMappingIsRemoteName(ValueName))
        Local[0] = 0;   /* a device-less record: named by its remote name */
    else
        return FALSE;

    while (Position < DataChars)
    {
        if (Count == 5)
            return FALSE;  /* a sixth string */
        Strings[Count++] = Data + Position;
        while (Position < DataChars && Data[Position] != 0)
            Position++;
        Position++;  /* the string's NUL; the final empty string is the next "string" */
    }
    if (Count != 5 || Strings[4][0] != 0)
        return FALSE;

    if (!SmbcMappingIsRemoteName(Strings[0]))
        return FALSE;
    /* a device-less record is named by its own remote name */
    if (Local[0] == 0 && !SmbcMappingEqualCi(ValueName, Strings[0]))
        return FALSE;

    SmbcMappingCopy(Mapping->Remote, SMBC_MAPPING_REMOTE_CHARS, Strings[0]);
    if (SmbcMappingStrLen(Mapping->Remote) != SmbcMappingStrLen(Strings[0]))
        return FALSE;
    SmbcMappingCopy(Mapping->User, SMBC_MAPPING_USER_CHARS, Strings[1]);
    if (SmbcMappingStrLen(Mapping->User) != SmbcMappingStrLen(Strings[1]))
        return FALSE;
    if (!SmbcMappingGetDecimal(Strings[2], &Mapping->Flags))
        return FALSE;
    if (!SmbcMappingGetDecimal(Strings[3], &Mapping->Status))
        return FALSE;
    SmbcMappingCopy(Mapping->Local, SMBC_MAPPING_LOCAL_CHARS, Local);
    Mapping->LogonId = 0;
    return TRUE;
}

#endif /* _MAPPING_RECORD_CODEC_H_ */
