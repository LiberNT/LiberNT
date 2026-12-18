/*
 * PROJECT:     LiberNT ACPI Bus Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Vendor-qualified identifiers built from _HID, _SUB and _HRV
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <precomp.h>

typedef struct _ACPI_ID_WRITER
{
    PWCHAR Buffer;
    ULONG Count;
    ULONG Length;
    BOOLEAN Overflow;
} ACPI_ID_WRITER, *PACPI_ID_WRITER;

static
VOID
AcpiIdPutChar(
    _Inout_ PACPI_ID_WRITER Writer,
    _In_ WCHAR Character)
{
    ASSERT(Writer->Length <= Writer->Count);

    if (Writer->Length >= Writer->Count)
    {
        Writer->Overflow = TRUE;
        return;
    }
    Writer->Buffer[Writer->Length++] = Character;
}

static
VOID
AcpiIdPutString(
    _Inout_ PACPI_ID_WRITER Writer,
    _In_ PCSTR String,
    _In_ ULONG Length)
{
    ULONG Index;

    for (Index = 0; Index < Length; Index++)
        AcpiIdPutChar(Writer, (WCHAR)(UCHAR)String[Index]);
}

static
VOID
AcpiIdPutRevision(
    _Inout_ PACPI_ID_WRITER Writer,
    _In_ ULONG Revision)
{
    static const CHAR Digits[] = "0123456789ABCDEF";
    CHAR Text[8];
    ULONG Count = 0;

    do
    {
        Text[Count++] = Digits[Revision & 0xF];
        Revision >>= 4;
    } while (Revision != 0);

    while (Count < 4)
        Text[Count++] = '0';

    ASSERT(Count <= sizeof(Text));
    while (Count != 0)
        AcpiIdPutChar(Writer, (WCHAR)(UCHAR)Text[--Count]);
}

/* ACPI\VEN_vvv[v]&DEV_dddd[&SUBSYS_sss[s]nnnn][&REV_rrrr], one MULTI_SZ entry */
static
VOID
AcpiIdPutVendorId(
    _Inout_ PACPI_ID_WRITER Writer,
    _In_ PCSTR Hid,
    _In_ ULONG HidLength,
    _In_opt_ PCSTR Sub,
    _In_ BOOLEAN HasRevision,
    _In_ ULONG Revision)
{
    ASSERT(HidLength == 7 || HidLength == 8);

    AcpiIdPutString(Writer, "ACPI\\VEN_", 9);
    AcpiIdPutString(Writer, Hid, HidLength - 4);
    AcpiIdPutString(Writer, "&DEV_", 5);
    AcpiIdPutString(Writer, Hid + HidLength - 4, 4);
    if (Sub != NULL)
    {
        AcpiIdPutString(Writer, "&SUBSYS_", 8);
        AcpiIdPutString(Writer, Sub, (ULONG)strlen(Sub));
    }
    if (HasRevision)
    {
        AcpiIdPutString(Writer, "&REV_", 5);
        AcpiIdPutRevision(Writer, Revision);
    }
    AcpiIdPutChar(Writer, UNICODE_NULL);
}

static
BOOLEAN
AcpiIsVendorDeviceId(
    _In_opt_ PCSTR Id)
{
    SIZE_T Length;

    if (Id == NULL)
        return FALSE;
    Length = strlen(Id);
    return Length == 7 || Length == 8;
}

/* Hardware IDs before ACPI\<_HID> and *<_HID>; _SUB, when present, qualifies all of them */
ULONG
AcpiFormatVendorHardwareIds(
    _Out_writes_to_(Count, return) PWCHAR Buffer,
    _In_ ULONG Count,
    _In_ PCSTR Hid,
    _In_opt_ PCSTR Sub,
    _In_ BOOLEAN HasRevision,
    _In_ ULONG Revision)
{
    ACPI_ID_WRITER Writer = { Buffer, Count, 0, FALSE };
    ULONG HidLength;

    ASSERT(Buffer != NULL);
    ASSERT(Hid != NULL);

    if (!AcpiIsVendorDeviceId(Hid))
        return 0;
    if (!AcpiIsVendorDeviceId(Sub))
        Sub = NULL;

    HidLength = (ULONG)strlen(Hid);
    if (HasRevision)
        AcpiIdPutVendorId(&Writer, Hid, HidLength, Sub, TRUE, Revision);
    AcpiIdPutVendorId(&Writer, Hid, HidLength, Sub, FALSE, 0);

    if (Writer.Overflow)
        return 0;
    ASSERT(Writer.Length <= Count);
    return Writer.Length;
}

/* With a _SUB, the unqualified vendor IDs rank as compatible IDs, before every _CID */
ULONG
AcpiFormatVendorCompatibleIds(
    _Out_writes_to_(Count, return) PWCHAR Buffer,
    _In_ ULONG Count,
    _In_ PCSTR Hid,
    _In_opt_ PCSTR Sub,
    _In_ BOOLEAN HasRevision,
    _In_ ULONG Revision)
{
    ACPI_ID_WRITER Writer = { Buffer, Count, 0, FALSE };
    ULONG HidLength;

    ASSERT(Buffer != NULL);
    ASSERT(Hid != NULL);

    if (!AcpiIsVendorDeviceId(Hid) || !AcpiIsVendorDeviceId(Sub))
        return 0;

    HidLength = (ULONG)strlen(Hid);
    if (HasRevision)
        AcpiIdPutVendorId(&Writer, Hid, HidLength, NULL, TRUE, Revision);
    AcpiIdPutVendorId(&Writer, Hid, HidLength, NULL, FALSE, 0);

    if (Writer.Overflow)
        return 0;
    ASSERT(Writer.Length <= Count);
    return Writer.Length;
}
