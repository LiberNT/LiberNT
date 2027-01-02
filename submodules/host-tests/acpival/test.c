/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Firmware table validation and fault reporting tests
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "hal/arch/common/acpi/acpival.c"
#include "hal/arch/common/acpi/acpifault.c"
#include <hostrt.h>

static char LastPrint[256];
static unsigned Prints;

ULONG
DbgPrint(
    PCSTR Format,
    ...)
{
    va_list Arguments;

    va_start(Arguments, Format);
    vsnprintf(LastPrint, sizeof(LastPrint), Format, Arguments);
    va_end(Arguments);
    Prints++;
    return STATUS_SUCCESS;
}

static
VOID
MakeTable(
    _Out_writes_(Length) UCHAR *Table,
    _In_ ULONG Length,
    _In_ const char Signature[4])
{
    ULONG Index, Sum = 0;

    memset(Table, 0, Length);
    memcpy(Table, Signature, 4);
    Table[4] = (UCHAR)(Length & 0xFF);
    Table[5] = (UCHAR)((Length >> 8) & 0xFF);
    Table[6] = (UCHAR)((Length >> 16) & 0xFF);
    Table[7] = (UCHAR)((Length >> 24) & 0xFF);
    Table[8] = 2;

    for (Index = 0; Index < Length; Index++)
        Sum += Table[Index];

    Table[9] = (UCHAR)(0 - Sum);
}

static
VOID
TestTableHeader(VOID)
{
    UCHAR Table[64];
    HALP_ACPI_CHECK Check;

    MakeTable(Table, 36, "TEST");
    HOST_CHECK(HalpAcpiCheckTable(Table, 36, &Check) == HalpAcpiAccepted);
    HOST_CHECK(Check.Signature == 0x54534554);
    HOST_CHECK(Check.Length == 36);
    HOST_CHECK(Check.Sum == 0);
    HOST_CHECK(Check.Revision == 2);

    /* Extra mapped bytes beyond the declared length are not an error */
    HOST_CHECK(HalpAcpiCheckTable(Table, sizeof(Table), &Check) == HalpAcpiAccepted);

    /* Nothing readable at all */
    HOST_CHECK(HalpAcpiCheckTable(Table, 8, &Check) == HalpAcpiBadLength);

    /* A lowercase fourth byte is not a name character */
    MakeTable(Table, 36, "TESx");
    HOST_CHECK(HalpAcpiCheckTable(Table, 36, &Check) == HalpAcpiBadSignature);

    /* The Alert Standard Format table ends its signature with an exclamation mark */
    MakeTable(Table, 36, "ASF!");
    HOST_CHECK(HalpAcpiCheckTable(Table, 36, &Check) == HalpAcpiAccepted);
    HOST_CHECK(Check.Signature == 0x21465341);

    /* It is accepted in that position only */
    MakeTable(Table, 36, "A!SF");
    HOST_CHECK(HalpAcpiCheckTable(Table, 36, &Check) == HalpAcpiBadSignature);
    MakeTable(Table, 36, "!ASF");
    HOST_CHECK(HalpAcpiCheckTable(Table, 36, &Check) == HalpAcpiBadSignature);

    /* Declared length below the header size */
    MakeTable(Table, 36, "TEST");
    Table[4] = 20;
    Table[5] = 0;
    Table[9] = 0;
    HOST_CHECK(HalpAcpiCheckTable(Table, 36, &Check) == HalpAcpiBadLength);
    HOST_CHECK(Check.Length == 20);

    /* Declared length beyond the mapped bytes */
    MakeTable(Table, 36, "TEST");
    Table[4] = 64;
    HOST_CHECK(HalpAcpiCheckTable(Table, 36, &Check) == HalpAcpiBadLength);

    /* One byte off in the checksum */
    MakeTable(Table, 36, "TEST");
    Table[9] ^= 1;
    HOST_CHECK(HalpAcpiCheckTable(Table, 36, &Check) == HalpAcpiBadChecksum);
    HOST_CHECK(Check.Sum != 0);
}

static UCHAR BigTable[0x10000];

static
VOID
TestTableRange(VOID)
{
    UCHAR Table[0x100];
    HALP_ACPI_CHECK Check;
    ULONG Available;

    /* The range starts at the table and ends where the firmware says */
    HOST_CHECK(HalpAcpiRangeLength(0x1000, 0x2000, 0x1000) == 0x1000);
    HOST_CHECK(HalpAcpiRangeLength(0x1000, 0x2000, 0x1800) == 0x800);
    HOST_CHECK(HalpAcpiRangeLength(0x1000, 0x2000, 0x2000) == 0);
    HOST_CHECK(HalpAcpiRangeLength(0x1000, 0x2000, 0xFFF) == 0);

    /* A range wider than a 32-bit length is clamped */
    HOST_CHECK(HalpAcpiRangeLength(0, 0x100000000ULL, 0) == MAXULONG);
    HOST_CHECK(HalpAcpiRangeLength(0, 0x100000000ULL, 0x80000000ULL) == 0x80000000);

    /* A table inside its region is accepted */
    MakeTable(Table, 0x80, "TEST");
    Available = HalpAcpiRangeLength(0x1000, 0x2000, 0x1000);
    HOST_CHECK(HalpAcpiCheckTable(Table, Available, &Check) == HalpAcpiAccepted);

    /* A header claiming 64 KiB inside a 4 KiB region is too long */
    MakeTable(Table, 36, "TEST");
    Table[4] = 0x00;
    Table[5] = 0x00;
    Table[6] = 0x01;
    Table[7] = 0x00;
    Available = HalpAcpiRangeLength(0x1000, 0x2000, 0x1000);
    HOST_CHECK(Available == 0x1000);
    HOST_CHECK(HalpAcpiCheckTable(Table, Available, &Check) == HalpAcpiBadLength);
    HOST_CHECK(Check.Length == 0x10000);

    /* A sound 64 KiB table passes on its own length and fails on the region */
    MakeTable(BigTable, sizeof(BigTable), "TEST");
    HOST_CHECK(HalpAcpiCheckTable(BigTable, sizeof(BigTable), &Check) == HalpAcpiAccepted);
    HOST_CHECK(HalpAcpiCheckTable(BigTable, Available, &Check) == HalpAcpiBadLength);
    HOST_CHECK(Check.Length == 0x10000);
}

static
VOID
TestSubtables(VOID)
{
    UCHAR Table[32];
    ULONG Offset;
    UCHAR Type;

    memset(Table, 0, sizeof(Table));

    /* No entries at all */
    HOST_CHECK(HalpAcpiCheckSubtables(Table, 0, 0, &Offset, &Type) == HalpAcpiAccepted);

    /* Three well-formed entries: 8 + 8 + 4 bytes */
    Table[0] = 1;
    Table[1] = 8;
    Table[8] = 2;
    Table[9] = 8;
    Table[16] = 3;
    Table[17] = 4;
    HOST_CHECK(HalpAcpiCheckSubtables(Table, 0, 20, &Offset, &Type) == HalpAcpiAccepted);

    /* An entry cannot be shorter than its own two header bytes */
    Table[17] = 1;
    HOST_CHECK(HalpAcpiCheckSubtables(Table, 0, 20, &Offset, &Type) == HalpAcpiBadSubtable);
    HOST_CHECK(Offset == 16);
    HOST_CHECK(Type == 3);

    /* An entry that runs past the end of the table */
    Table[17] = 30;
    HOST_CHECK(HalpAcpiCheckSubtables(Table, 0, 20, &Offset, &Type) == HalpAcpiBadSubtable);
    HOST_CHECK(Offset == 16);

    /* A trailing byte that cannot hold an entry header */
    Table[17] = 4;
    HOST_CHECK(HalpAcpiCheckSubtables(Table, 0, 21, &Offset, &Type) == HalpAcpiBadSubtable);
    HOST_CHECK(Offset == 20);
    HOST_CHECK(Type == 0);

    /* A first-entry offset beyond the table */
    HOST_CHECK(HalpAcpiCheckSubtables(Table, 21, 20, &Offset, &Type) == HalpAcpiBadSubtable);
    HOST_CHECK(Offset == 21);
}

static
VOID
TestFaults(VOID)
{
    HALP_ACPI_FAULT Fault, Faults[HALP_ACPI_FAULT_SLOTS];
    ULONG Copied = 1, Total;
    unsigned Index;

    /* A clean boot reports nothing */
    HOST_CHECK(HalpAcpiFaultCount() == 0);
    Total = HalpAcpiQueryFaults(NULL, 0, &Copied);
    HOST_CHECK(Total == 0);
    HOST_CHECK(Copied == 0);
    Prints = 0;
    HalpAcpiReportFaults();
    HOST_CHECK(Prints == 0);

    HalpAcpiRecordFault(0x54534554, HalpAcpiFaultBadChecksum, 0, 0, 0x7F, 36);
    HalpAcpiRecordFault(0x54534554, HalpAcpiFaultProcessorIgnored, 0, 64, 1, 0x100);
    HOST_CHECK(HalpAcpiFaultCount() == 2);
    HOST_CHECK(HalpAcpiGetFault(0, &Fault) == TRUE);
    HOST_CHECK(Fault.Signature == 0x54534554);
    HOST_CHECK(Fault.Reason == HalpAcpiFaultBadChecksum);
    HOST_CHECK(Fault.Value1 == 0x7F);
    HOST_CHECK(HalpAcpiGetFault(1, &Fault) == TRUE);
    HOST_CHECK(Fault.Reason == HalpAcpiFaultProcessorIgnored);
    HOST_CHECK(Fault.Type == 0);
    HOST_CHECK(Fault.Offset == 64);
    HOST_CHECK(HalpAcpiGetFault(2, &Fault) == FALSE);

    Copied = 0;
    Total = HalpAcpiQueryFaults(Faults, sizeof(Faults), &Copied);
    HOST_CHECK(Total == 2);
    HOST_CHECK(Copied == 2);
    HOST_CHECK(Faults[0].Signature == 0x54534554);
    HOST_CHECK(Faults[0].Reason == HalpAcpiFaultBadChecksum);
    HOST_CHECK(Faults[1].Offset == 64);

    /* A buffer that holds one whole record copies exactly one */
    Copied = 0;
    Total = HalpAcpiQueryFaults(Faults, sizeof(HALP_ACPI_FAULT) + 4, &Copied);
    HOST_CHECK(Total == 2);
    HOST_CHECK(Copied == 1);

    Prints = 0;
    HalpAcpiReportFaults();
    HOST_CHECK(Prints == 2);
    HOST_CHECK(strstr(LastPrint, "processor ignored") != NULL);

    /* The detail window is bounded; the count is not */
    for (Index = 0; Index < 20; Index++)
        HalpAcpiRecordFault(0x54534554, HalpAcpiFaultBadChecksum, 0, 0, Index, 36);

    HOST_CHECK(HalpAcpiFaultCount() == 22);
    HOST_CHECK(HalpAcpiGetFault(15, &Fault) == TRUE);
    HOST_CHECK(HalpAcpiGetFault(16, &Fault) == FALSE);

    Copied = 0;
    Total = HalpAcpiQueryFaults(Faults, sizeof(Faults), &Copied);
    HOST_CHECK(Total == 22);
    HOST_CHECK(Copied == HALP_ACPI_FAULT_SLOTS);
    HOST_CHECK(Faults[HALP_ACPI_FAULT_SLOTS - 1].Value1 == 13);
    HOST_CHECK(HalpAcpiQueryFaults(Faults, sizeof(Faults), NULL) == 22);

    Prints = 0;
    HalpAcpiReportFaults();
    HOST_CHECK(Prints == HALP_ACPI_FAULT_SLOTS + 1);
    HOST_CHECK(strstr(LastPrint, "6 further fault(s) not retained") != NULL);
}

int
main(VOID)
{
    TestTableHeader();
    TestTableRange();
    TestSubtables();
    TestFaults();

    return HOST_CHECK_DONE();
}
