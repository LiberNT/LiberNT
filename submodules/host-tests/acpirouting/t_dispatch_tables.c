/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Every table the ACPI root table lists reaches the kernel namespace
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/bus/dispatchtables.c"
#include <hostrt.h>
#include <sys/wait.h>
#include <unistd.h>

#define FIRMWARE_BASE 0x7F000000ULL
#define DSDT_AT       0x00800
#define DSDT_LENGTH   0x0DD60
#define FADT_AT       0x10000
#define MADT_AT       0x10200
#define SSDT_AT       0x11000
#define SSDT_COUNT    3
#define ROOT_AT       0x18000
#define BROKEN_AT     0x19000

static DECLSPEC_ALIGN(16) UCHAR Firmware[0x20000];
static DECLSPEC_ALIGN(16) UCHAR Override[0x100];
HAL_DISPATCH HalDispatchTable;
static LONG Mapped, AmlLocks;
static ULONG WideRoot, OverrideSignature;

static PDESCRIPTION_HEADER
Table(ULONG Offset, ULONG Signature, ULONG Length, UCHAR Mark)
{
    PDESCRIPTION_HEADER Header = (PVOID)(Firmware + Offset);
    UCHAR Sum = 0;

    memset(Header, Mark, Length);
    Header->Signature = Signature;
    Header->Length = Length;
    Header->Revision = 2;
    Header->Checksum = 0;
    for (ULONG I = 0; I < Length; I++)
        Sum += ((PUCHAR)Header)[I];
    Header->Checksum = (UCHAR)-Sum;
    return Header;
}

PVOID NTAPI MmMapIoSpace(PHYSICAL_ADDRESS Address, SIZE_T Size, MEMORY_CACHING_TYPE Type)
{
    ULONGLONG Offset = Address.QuadPart - FIRMWARE_BASE;

    if ((ULONGLONG)Address.QuadPart < FIRMWARE_BASE || Size > sizeof(Firmware) || Offset > sizeof(Firmware) - Size)
        return NULL;
    Mapped++;
    return Firmware + Offset;
}

VOID NTAPI MmUnmapIoSpace(PVOID Address, SIZE_T Size) { Mapped--; }
VOID LbpAcquireAml(VOID) { AmlLocks++; }
VOID LbpReleaseAml(VOID) { AmlLocks--; }

/* The HAL has no memory map after phase 0: it hands out the first table of a signature, if two pages hold it. */
static PVOID NTAPI
CachedTable(ULONG Signature, PCSTR OemId, PCSTR OemTableId)
{
    static const ULONG Offsets[] = { DSDT_AT, FADT_AT, MADT_AT, SSDT_AT, ROOT_AT };

    if (Signature == OverrideSignature)
        return Override;
    for (ULONG I = 0; I < RTL_NUMBER_OF(Offsets); I++)
    {
        PDESCRIPTION_HEADER Header = (PVOID)(Firmware + Offsets[I]);

        if (Header->Signature == Signature)
            return Header->Length <= 2 * PAGE_SIZE - (Offsets[I] & (PAGE_SIZE - 1)) ? Header : NULL;
    }
    return NULL;
}

static VOID
BuildFirmware(BOOLEAN Wide)
{
    ULONG Offsets[4 + SSDT_COUNT + 1], Count = 0, Width = Wide ? sizeof(ULONGLONG) : sizeof(ULONG);
    UCHAR Entries[sizeof(Offsets) * 2];
    PDESCRIPTION_HEADER Root;
    PFADT Fadt;
    UCHAR Sum = 0;

    memset(Firmware, 0, sizeof(Firmware));
    WideRoot = Wide;
    Table(DSDT_AT, DSDT_SIGNATURE, DSDT_LENGTH, 0x10);
    Fadt = (PFADT)Table(FADT_AT, FADT_SIGNATURE, sizeof(FADT), 0);
    Fadt->dsdt = (ULONG)(FIRMWARE_BASE + DSDT_AT);
    if (Wide)
        Fadt->x_dsdt.QuadPart = FIRMWARE_BASE + DSDT_AT;
    Table(MADT_AT, APIC_SIGNATURE, 0x90, 0x20);
    Offsets[Count++] = FADT_AT;
    Offsets[Count++] = MADT_AT;
    for (ULONG I = 0; I < SSDT_COUNT; I++)
    {
        Table(SSDT_AT + I * 0x2000, SSDT_SIGNATURE, 0x100 + I, (UCHAR)(0x30 + I));
        Offsets[Count++] = SSDT_AT + I * 0x2000;
    }
    ((PDESCRIPTION_HEADER)(Firmware + BROKEN_AT))->Signature = 'NEKB';
    ((PDESCRIPTION_HEADER)(Firmware + BROKEN_AT))->Length = 4;
    Offsets[Count++] = BROKEN_AT;
    for (ULONG I = 0; I < Count; I++)
    {
        ULONGLONG Address = FIRMWARE_BASE + Offsets[I];
        memcpy(Entries + I * Width, &Address, Width);
    }
    memset(Entries + Count * Width, 0, Width);
    Count++;
    Root = Table(ROOT_AT, Wide ? XSDT_SIGNATURE : RSDT_SIGNATURE, sizeof(*Root) + Count * Width, 0);
    memcpy(Root + 1, Entries, Count * Width);
    Root->Checksum = 0;
    for (ULONG I = 0; I < Root->Length; I++)
        Sum += ((PUCHAR)Root)[I];
    Root->Checksum = (UCHAR)-Sum;
}

static ULONG
CountTables(ULONG Signature)
{
    PDESCRIPTION_HEADER Header;
    ULONG Found = 0;

    for (ULONG I = 0; (Header = LbpFirmwareTable(I)) != NULL; I++)
        Found += Header->Signature == Signature;
    return Found;
}

static VOID
CheckTables(VOID)
{
    PDESCRIPTION_HEADER Header;
    ULONG Seen = 0;

    HOST_CHECK(CountTables(DSDT_SIGNATURE) == 1);
    HOST_CHECK(CountTables(SSDT_SIGNATURE) == SSDT_COUNT);
    HOST_CHECK(CountTables(FADT_SIGNATURE) == 1);
    HOST_CHECK(CountTables(APIC_SIGNATURE) == 1);
    HOST_CHECK(CountTables(WideRoot ? XSDT_SIGNATURE : RSDT_SIGNATURE) == 1);
    HOST_CHECK(CountTables('NEKB') == 0);
    for (ULONG I = 0; (Header = LbpFirmwareTable(I)) != NULL; I++)
    {
        HOST_CHECK(LbpFirmwareTable(I) == Header);
        if (Header->Signature == DSDT_SIGNATURE)
            HOST_CHECK(Header->Length == DSDT_LENGTH && !memcmp(Header, Firmware + DSDT_AT, DSDT_LENGTH));
        if (Header->Signature == SSDT_SIGNATURE && Seen < SSDT_COUNT)
        {
            HOST_CHECK(!memcmp(Header, Firmware + SSDT_AT + Seen * 0x2000, 0x100 + Seen));
            Seen++;
        }
    }
    HOST_CHECK(Mapped == 0);
    HOST_CHECK(AmlLocks == 0);
}

static int
Run(int (*Case)(void), const char *Name)
{
    int Status;
    pid_t Child;

    fflush(NULL);
    Child = fork();
    if (!Child)
    {
        int Result = Case();
        fflush(NULL);
        _exit(Result);
    }
    waitpid(Child, &Status, 0);
    if (Status)
        printf("case failed: %s\n", Name);
    return Status != 0;
}

static int WideCase(void) { BuildFirmware(TRUE); CheckTables(); return HOST_CHECK_DONE(); }
static int NarrowCase(void) { BuildFirmware(FALSE); CheckTables(); return HOST_CHECK_DONE(); }

static int
OverrideCase(void)
{
    PDESCRIPTION_HEADER Header;
    ULONG Found = 0;

    BuildFirmware(TRUE);
    memcpy(Override, Table(BROKEN_AT, DSDT_SIGNATURE, 0x80, 0x55), 0x80);
    OverrideSignature = DSDT_SIGNATURE;
    for (ULONG I = 0; (Header = LbpFirmwareTable(I)) != NULL; I++)
    {
        if (Header->Signature != DSDT_SIGNATURE)
            continue;
        Found++;
        HOST_CHECK(Header->Length == 0x80 && !memcmp(Header, Override, 0x80));
    }
    HOST_CHECK(Found == 1);
    return HOST_CHECK_DONE();
}

static int NoHalCase(void) { HalGetCachedAcpiTable = NULL; HOST_CHECK(LbpFirmwareTable(0) == NULL); return HOST_CHECK_DONE(); }

int
main(void)
{
    int Failed = 0;

    HalGetCachedAcpiTable = CachedTable;
    Failed += Run(WideCase, "64-bit root table");
    Failed += Run(NarrowCase, "32-bit root table");
    Failed += Run(OverrideCase, "loader override of the DSDT");
    Failed += Run(NoHalCase, "no HAL table routine");
    return Failed != 0;
}
