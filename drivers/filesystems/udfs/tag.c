/*
 * PROJECT:     LiberNT UDF file system driver
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Descriptor tags, OSTA compressed Unicode and timestamps
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "udfsp.h"

USHORT
UdfsCrc(
    _In_reads_bytes_(Length) const UCHAR *Data,
    _In_ ULONG Length)
{
    USHORT Crc = 0;
    ULONG Index, Bit;

    for (Index = 0; Index < Length; Index++)
    {
        Crc ^= (USHORT)(Data[Index] << 8);
        for (Bit = 0; Bit < 8; Bit++)
            Crc = (Crc & 0x8000) ? (USHORT)((Crc << 1) ^ 0x1021) : (USHORT)(Crc << 1);
    }
    return Crc;
}

BOOLEAN
UdfsCheckTag(
    _In_reads_bytes_(Length) const VOID *Descriptor,
    _In_ ULONG Length,
    _In_ USHORT Identifier,
    _In_ ULONG Location)
{
    const UDF_TAG *Tag = Descriptor;
    const UCHAR *Bytes = Descriptor;
    UCHAR Sum = 0;
    ULONG Index;

    if (Length < sizeof(UDF_TAG)) return FALSE;
    if (Tag->Identifier != Identifier) return FALSE;
    if (Tag->Version != 2 && Tag->Version != 3) return FALSE;
    for (Index = 0; Index < sizeof(UDF_TAG); Index++)
    {
        if (Index != FIELD_OFFSET(UDF_TAG, Checksum)) Sum += Bytes[Index];
    }
    if (Sum != Tag->Checksum) return FALSE;
    if (Tag->Location != Location) return FALSE;
    if (Tag->CrcLength > Length - sizeof(UDF_TAG)) return FALSE;
    return UdfsCrc(Bytes + sizeof(UDF_TAG), Tag->CrcLength) == Tag->Crc;
}

NTSTATUS
UdfsDecodeCs0(
    _In_reads_bytes_(Length) const UCHAR *Data,
    _In_ ULONG Length,
    _Out_writes_(Capacity) PWCHAR Name,
    _In_ ULONG Capacity,
    _Out_ PUSHORT NameLength)
{
    ULONG Count, Index;

    *NameLength = 0;
    if (Length == 0) return STATUS_SUCCESS;

    switch (Data[0])
    {
        case UDF_CS0_COMPRESSION_8:
            Count = Length - 1;
            if (Count > Capacity) return STATUS_FILE_CORRUPT_ERROR;
            for (Index = 0; Index < Count; Index++)
                Name[Index] = Data[1 + Index];
            break;

        case UDF_CS0_COMPRESSION_16:
            if (((Length - 1) & 1) != 0) return STATUS_FILE_CORRUPT_ERROR;
            Count = (Length - 1) / 2;
            if (Count > Capacity) return STATUS_FILE_CORRUPT_ERROR;
            for (Index = 0; Index < Count; Index++)
                Name[Index] = (WCHAR)((Data[1 + Index * 2] << 8) | Data[2 + Index * 2]);
            break;

        default:
            return STATUS_FILE_CORRUPT_ERROR;
    }

    *NameLength = (USHORT)(Count * sizeof(WCHAR));
    return STATUS_SUCCESS;
}

NTSTATUS
UdfsDecodeDString(
    _In_reads_bytes_(FieldLength) const UCHAR *Field,
    _In_ ULONG FieldLength,
    _Out_writes_(Capacity) PWCHAR Name,
    _In_ ULONG Capacity,
    _Out_ PUSHORT NameLength)
{
    ULONG Used;

    *NameLength = 0;
    if (FieldLength < 2) return STATUS_FILE_CORRUPT_ERROR;
    Used = Field[FieldLength - 1];
    if (Used == 0) return STATUS_SUCCESS;
    if (Used > FieldLength - 1) return STATUS_FILE_CORRUPT_ERROR;
    return UdfsDecodeCs0(Field, Used, Name, Capacity, NameLength);
}

LARGE_INTEGER
UdfsTime(
    _In_ const UDF_TIMESTAMP *Time)
{
    TIME_FIELDS Fields;
    LARGE_INTEGER Result;
    SHORT Zone;

    Result.QuadPart = 0;
    Fields.Year = Time->Year;
    Fields.Month = Time->Month;
    Fields.Day = Time->Day;
    Fields.Hour = Time->Hour;
    Fields.Minute = Time->Minute;
    Fields.Second = Time->Second;
    Fields.Milliseconds = 0;
    Fields.Weekday = 0;
    if (!RtlTimeFieldsToTime(&Fields, &Result))
    {
        Result.QuadPart = 0;
        return Result;
    }

    Result.QuadPart += (LONGLONG)Time->Centiseconds * 100000 + (LONGLONG)Time->HundredsOfMicroseconds * 1000 +
                       (LONGLONG)Time->Microseconds * 10;

    if ((Time->TypeAndZone >> 12) == UDF_TIMESTAMP_TYPE_LOCAL)
    {
        Zone = (SHORT)(Time->TypeAndZone << 4) >> 4;
        if (Zone != UDF_TIMESTAMP_ZONE_UNSPECIFIED && Zone >= -1440 && Zone <= 1440)
            Result.QuadPart -= (LONGLONG)Zone * 60 * 10000000;
    }
    return Result;
}
