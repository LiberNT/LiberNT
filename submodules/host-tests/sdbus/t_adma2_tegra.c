/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Tegra 3 SD host takes ADMA2 through the DMA adapter and never gets a 64 KiB (length 0) descriptor
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/bus/sd/request.c"
#include "drivers/bus/sd/hardware.h"
#include <hostrt.h>

static const WCHAR *HardwareIds;
static ULONG HardwareIdsSize;
static const GUID *BusType;

NTSTATUS NTAPI
IoGetDeviceProperty(PDEVICE_OBJECT Device, DEVICE_REGISTRY_PROPERTY Property, ULONG Size, PVOID Buffer, PULONG Length)
{
    const VOID *Data = NULL;
    ULONG DataSize = 0;

    if (Property == DevicePropertyBusTypeGuid && BusType)
    {
        Data = BusType;
        DataSize = sizeof(*BusType);
    }
    else if (Property == DevicePropertyHardwareID && HardwareIds)
    {
        Data = HardwareIds;
        DataSize = HardwareIdsSize;
    }
    *Length = DataSize;
    if (!Data)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    if (Size < DataSize)
        return STATUS_BUFFER_TOO_SMALL;
    RtlCopyMemory(Buffer, Data, DataSize);
    return STATUS_SUCCESS;
}

static UCHAR ListBuffer[FIELD_OFFSET(SCATTER_GATHER_LIST, Elements) + sizeof(SCATTER_GATHER_ELEMENT)] __attribute__((aligned(8)));
#define MappedList ((PSCATTER_GATHER_LIST)ListBuffer)
static int Puts;

static NTSTATUS NTAPI
GetScatterGatherList(PDMA_ADAPTER Adapter, PDEVICE_OBJECT Device, PMDL Mdl, PVOID CurrentVa, ULONG Length,
                     PDRIVER_LIST_CONTROL Routine, PVOID Context, BOOLEAN WriteToDevice)
{
    HOST_CHECK(KeGetCurrentIrql() == DISPATCH_LEVEL);
    Routine(Device, NULL, MappedList, Context);
    return STATUS_SUCCESS;
}

static VOID NTAPI
PutScatterGatherList(PDMA_ADAPTER Adapter, PSCATTER_GATHER_LIST List, BOOLEAN WriteToDevice)
{
    HOST_CHECK(KeGetCurrentIrql() == DISPATCH_LEVEL && List == MappedList);
    Puts++;
}

static FDO_EXTENSION *
AttachHost(const WCHAR *Id)
{
    static DEVICE_OBJECT Pdo;
    static FDO_EXTENSION Fdo;
    static WCHAR Ids[32];

    RtlZeroMemory(&Fdo, sizeof(Fdo));
    RtlZeroMemory(Ids, sizeof(Ids));
    wcscpy(Ids, L"ACPI\\");
    wcscat(Ids, Id);
    HardwareIds = Ids;
    HardwareIdsSize = (ULONG)(wcslen(Ids) + 2) * sizeof(WCHAR);
    Fdo.PhysicalDevice = &Pdo;
    HOST_CHECK_MSG(SdBusHardwareAttach(&Fdo) == STATUS_SUCCESS, "attach succeeds");
    return &Fdo;
}

static void TestAttach(void)
{
    FDO_EXTENSION *Fdo;

    Fdo = AttachHost(L"NVDA0112");
    HOST_CHECK_MSG(Fdo->Adma2ViaAdapter, "the Tegra 3 host takes ADMA2 through the DMA adapter");
    HOST_CHECK_MSG(Fdo->Adma2NoZeroLengthDescriptor, "the Tegra 3 host gets no 64 KiB descriptor");
    HOST_CHECK_MSG(!Fdo->PciDevice, "the Tegra 3 host is a platform host");

    Fdo = AttachHost(L"BRCME88C");
    HOST_CHECK_MSG(Fdo->Adma2ViaAdapter, "the Pi 4 eMMC2 host keeps adapter ADMA2");
    HOST_CHECK_MSG(!Fdo->Adma2NoZeroLengthDescriptor, "the Pi 4 eMMC2 host keeps 64 KiB descriptors");

    Fdo = AttachHost(L"PNP0D40");
    HOST_CHECK_MSG(!Fdo->Adma2ViaAdapter, "a generic ACPI host keeps ADMA2 masked");
    HOST_CHECK_MSG(!Fdo->Adma2NoZeroLengthDescriptor, "a generic ACPI host keeps 64 KiB descriptors");

    Fdo = AttachHost(L"NVDA0212");
    HOST_CHECK_MSG(!Fdo->Adma2ViaAdapter, "the untested Tegra 4 host is not opted in");
}

/* Maps 192 KiB at a 64 KiB boundary as one element, which a 64 KiB descriptor would cover exactly */
static ULONG BuildTable(BOOLEAN NoZeroLength, SDHCI_ADMA2_DESCRIPTOR_32 *Table, ULONG MaxDescriptors, ULONG Length,
                        NTSTATUS *Status)
{
    static DMA_OPERATIONS Ops = { .GetScatterGatherList = GetScatterGatherList, .PutScatterGatherList = PutScatterGatherList };
    static DMA_ADAPTER Adapter = { .DmaOperations = &Ops };
    FDO_EXTENSION Fdo;
    PSCATTER_GATHER_LIST List = NULL;
    SD_ADMA2_BUILD_STATUS BuildStatus;
    ULONG Count = 0;
    MDL Mdl = { 0 };

    memset(&Fdo, 0, sizeof(Fdo));
    memset(Table, 0xCC, MaxDescriptors * sizeof(*Table));
    Fdo.Adma2NoZeroLengthDescriptor = NoZeroLength;
    Fdo.Adma2Table = Table;
    Fdo.Adma2MaxDescriptors = MaxDescriptors;
    Fdo.DmaAdapter = &Adapter;
    MappedList->NumberOfElements = 1;
    MappedList->Elements[0].Address.QuadPart = 0x80000000ULL;
    MappedList->Elements[0].Length = 3 * 0x10000;
    Puts = 0;
    *Status = SdBusBuildAdma2TableFromDmaMapping(&Fdo, &Mdl, Length, FALSE, &Count, &List, &BuildStatus);
    return Count;
}

static void CheckTable(const SDHCI_ADMA2_DESCRIPTOR_32 *Table, ULONG Count, ULONG Length, BOOLEAN NoZeroLength)
{
    ULONGLONG Address = 0x80000000ULL;
    ULONG Total = 0;
    ULONG ZeroLength = 0;
    ULONG Contiguous = 1;
    ULONG Unaligned = 0;
    ULONG Ends = 0;
    ULONG i;

    for (i = 0; i < Count; i++)
    {
        ULONG DescLength = Table[i].Length ? Table[i].Length : SDHCI_ADMA2_MAX_LENGTH;

        if (Table[i].Length == 0)
            ZeroLength++;
        if (Table[i].Address != (ULONG)Address)
            Contiguous = 0;
        if ((Table[i].Address & 3) || (i + 1 < Count && (DescLength & 3)))
            Unaligned++;
        if (Table[i].Attributes & SDHCI_ADMA2_END)
            Ends++;
        Address += DescLength;
        Total += DescLength;
    }
    HOST_CHECK_MSG(Total == Length, "the descriptors cover the transfer");
    HOST_CHECK_MSG(Contiguous, "each descriptor starts where the previous one ended");
    HOST_CHECK_MSG(Unaligned == 0, "descriptor addresses and lengths stay 32-bit aligned");
    HOST_CHECK_MSG(Ends == 1 && Count > 0 && (Table[Count - 1].Attributes & SDHCI_ADMA2_END), "only the last descriptor ends the table");
    if (NoZeroLength)
        HOST_CHECK_MSG(ZeroLength == 0, "no descriptor has length 0 (64 KiB) on a host that cannot take it");
    else
        HOST_CHECK_MSG(ZeroLength == 2, "a host that takes 64 KiB descriptors keeps them");
}

static void TestTable(void)
{
    SDHCI_ADMA2_DESCRIPTOR_32 Table[8];
    NTSTATUS Status;
    ULONG Count;

    Count = BuildTable(TRUE, Table, 8, 0x20000, &Status);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "128 KiB maps on a no-zero-length host");
    CheckTable(Table, Count, 0x20000, TRUE);

    Count = BuildTable(FALSE, Table, 8, 0x20000, &Status);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "128 KiB maps on a standard host");
    HOST_CHECK_MSG(Count == 2, "a standard host describes 128 KiB at a 64 KiB boundary in two descriptors");
    CheckTable(Table, Count, 0x20000, FALSE);

    Count = BuildTable(TRUE, Table, 8, 0x4000, &Status);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Count == 1 && Table[0].Length == 0x4000, "16 KiB stays one descriptor");
    CheckTable(Table, Count, 0x4000, TRUE);

    Count = BuildTable(TRUE, Table, 2, 0x20000, &Status);
    HOST_CHECK_MSG(Status == STATUS_BUFFER_TOO_SMALL && Count == 0 && Puts == 1,
          "a table too small for the split fails and releases the mapping");
}

int
main(void)
{
    TestAttach();
    TestTable();
    return HOST_CHECK_DONE();
}
