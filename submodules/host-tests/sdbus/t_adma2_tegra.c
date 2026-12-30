/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Tegra 3 SD host takes ADMA2 through the DMA adapter and never gets a 64 KiB (length 0) descriptor
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#define VOID void
#define PVOID void *
#define NTAPI
#define _In_
#define _In_opt_
#define _Out_
#define _Out_opt_
#define _Inout_
#define FALSE 0
#define TRUE 1
#define ASSERT(x) do { if (!(x)) { printf("ASSERT failed: %s (line %d)\n", #x, __LINE__); exit(2); } } while (0)
#define DPRINT(...) do { } while (0)
#define DPRINT1(...) do { } while (0)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BB)
#define STATUS_IO_DEVICE_ERROR ((NTSTATUS)0xC0000185)
#define STATUS_BUFFER_TOO_SMALL ((NTSTATUS)0xC0000023)
#define RTL_NUMBER_OF(a) (sizeof(a) / sizeof((a)[0]))
#define Executive 0
#define KernelMode 0
#define NotificationEvent 0
#define DevicePropertyBusTypeGuid 0
#define SDBUS_DSM_FUNC0_V18_CAPABLE 0x8
typedef unsigned char UCHAR;
typedef unsigned short USHORT;
typedef unsigned int ULONG, *PULONG;
typedef long LONG;
typedef int NTSTATUS;
typedef unsigned long long ULONGLONG;
typedef long long LONGLONG;
typedef unsigned char BOOLEAN;
typedef const wchar_t *PCWSTR;
typedef union { struct { ULONG LowPart; LONG HighPart; }; LONGLONG QuadPart; } PHYSICAL_ADDRESS;
typedef struct { ULONG Data1; USHORT Data2, Data3; UCHAR Data4[8]; } GUID;
typedef struct { int Unused; } KEVENT, MDL, *PMDL, SDBUS_HARDWARE_OPS;
typedef struct { const wchar_t *Id; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct { PHYSICAL_ADDRESS Address; ULONG Length; } SCATTER_GATHER_ELEMENT;
typedef struct { ULONG NumberOfElements; SCATTER_GATHER_ELEMENT Elements[8]; } SCATTER_GATHER_LIST, *PSCATTER_GATHER_LIST;
typedef void (*PDRIVER_LIST_CONTROL)(void);
typedef struct { void *GetScatterGatherList; void *PutScatterGatherList; } DMA_OPERATIONS;
typedef struct { DMA_OPERATIONS *DmaOperations; } DMA_ADAPTER;

#include <libernt/drivers/sd/sdhci.h>

typedef enum { SdBusHostSdhci, SdBusHostBcm2835 } SD_HOST_TYPE;
typedef struct
{
    PVOID HardwareExtension;
    PDEVICE_OBJECT PhysicalDevice;
    SD_HOST_TYPE HostType;
    BOOLEAN PciDevice;
    BOOLEAN DwordReadsOnly;
    BOOLEAN Adma2ViaAdapter;
    BOOLEAN Adma2NoZeroLengthDescriptor;
    BOOLEAN Adma2Use64;
    PSDHCI_ADMA2_DESCRIPTOR_32 Adma2Table;
    ULONG Adma2MaxDescriptors;
    DMA_ADAPTER *DmaAdapter;
} FDO_EXTENSION, *PFDO_EXTENSION;

typedef enum { SdAdma2BuildSuccess = 0, SdAdma2BuildAddressTooHigh, SdAdma2BuildDescriptorOverflow, SdAdma2BuildMapFailed } SD_ADMA2_BUILD_STATUS;
typedef struct { KEVENT Event; PSCATTER_GATHER_LIST ScatterGatherList; NTSTATUS Status; } SD_ADMA2_SG_CONTEXT;

static const GUID GUID_BUS_TYPE_PCI = { 0xc8ebdfb0, 0xb510, 0x11d0, { 0x80, 0xe5, 0x00, 0xa0, 0xc9, 0x25, 0x42, 0xe3 } };
static const GUID GUID_BUS_TYPE_ACPI = { 0xd7b46895, 0x001a, 0x4942, { 0x89, 0x1f, 0xa7, 0xd4, 0x66, 0x10, 0xa8, 0x43 } };
static SDBUS_HARDWARE_OPS SdBusBcm2847Ops, SdBusBrcmstbOps, SdBusAmdEmmcOps;
static SCATTER_GATHER_LIST MappedList;
static int Puts;

static void SdBusAdma2ScatterGatherCallback(void) { }
static void KeInitializeEvent(KEVENT *Event, int Type, BOOLEAN State) { (void)Event; (void)Type; (void)State; }
static void KeWaitForSingleObject(KEVENT *Event, int Reason, int Mode, BOOLEAN Alertable, void *Timeout)
{
    (void)Event; (void)Reason; (void)Mode; (void)Alertable; (void)Timeout;
}

static NTSTATUS SdBusGetScatterGatherListAtDispatch(PFDO_EXTENSION Fdo, PMDL Mdl, ULONG Length, BOOLEAN WriteToDevice,
                                                    void (*Callback)(void), SD_ADMA2_SG_CONTEXT *Context)
{
    (void)Fdo; (void)Mdl; (void)Length; (void)WriteToDevice; (void)Callback;
    Context->ScatterGatherList = &MappedList;
    Context->Status = STATUS_SUCCESS;
    return STATUS_SUCCESS;
}

static void SdBusPutScatterGatherListAtDispatch(PFDO_EXTENSION Fdo, PSCATTER_GATHER_LIST List, BOOLEAN WriteToDevice)
{
    (void)Fdo; (void)List; (void)WriteToDevice;
    Puts++;
}

static BOOLEAN SdBusDeviceMatchesAnyId(PDEVICE_OBJECT Pdo, const PCWSTR *Ids, ULONG Count)
{
    ULONG i;

    for (i = 0; i < Count; i++)
    {
        if (wcscmp(Pdo->Id, Ids[i]) == 0)
            return TRUE;
    }
    return FALSE;
}

static BOOLEAN SdBusDeviceMatchesAnyExactId(PDEVICE_OBJECT Pdo, const PCWSTR *Ids, ULONG Count)
{
    return SdBusDeviceMatchesAnyId(Pdo, Ids, Count);
}

static NTSTATUS IoGetDeviceProperty(PDEVICE_OBJECT Pdo, int Property, ULONG Size, GUID *Buffer, PULONG Length)
{
    (void)Pdo; (void)Property; (void)Size; (void)Buffer; (void)Length;
    return STATUS_NOT_SUPPORTED;
}

static BOOLEAN IsEqualGUID(const GUID *A, const GUID *B) { return memcmp(A, B, sizeof(*A)) == 0; }
static void SdBusGl9755ApplyPlatformConfig(PFDO_EXTENSION Fdo) { (void)Fdo; }
static NTSTATUS SdBusK1xAttach(PFDO_EXTENSION Fdo) { (void)Fdo; return STATUS_SUCCESS; }
static NTSTATUS SdBusJh7110Attach(PFDO_EXTENSION Fdo) { (void)Fdo; return STATUS_SUCCESS; }
static NTSTATUS SdBusHardwareAttachOps(PFDO_EXTENSION Fdo, SDBUS_HARDWARE_OPS *Ops) { (void)Fdo; (void)Ops; return STATUS_SUCCESS; }
static NTSTATUS SdBusBrcmDsmProbe(PFDO_EXTENSION Fdo, PULONG Modes) { (void)Fdo; *Modes = 0; return STATUS_NOT_SUPPORTED; }

#include "sdbus_adma2_code.h"
#include "sdbus_attach_code.h"

static int Checks, Failures;

static void Check(int Condition, const char *What)
{
    Checks++;
    if (!Condition)
    {
        Failures++;
        printf("FAIL: %s\n", What);
    }
}

static FDO_EXTENSION *AttachHost(const wchar_t *Id)
{
    static DEVICE_OBJECT Pdo;
    static FDO_EXTENSION Fdo;

    memset(&Fdo, 0, sizeof(Fdo));
    Pdo.Id = Id;
    Fdo.PhysicalDevice = &Pdo;
    Check(SdBusHardwareAttach(&Fdo) == STATUS_SUCCESS, "attach succeeds");
    return &Fdo;
}

static void TestAttach(void)
{
    FDO_EXTENSION *Fdo;

    Fdo = AttachHost(L"NVDA0112");
    Check(Fdo->Adma2ViaAdapter, "the Tegra 3 host takes ADMA2 through the DMA adapter");
    Check(Fdo->Adma2NoZeroLengthDescriptor, "the Tegra 3 host gets no 64 KiB descriptor");
    Check(!Fdo->PciDevice, "the Tegra 3 host is a platform host");

    Fdo = AttachHost(L"BRCME88C");
    Check(Fdo->Adma2ViaAdapter, "the Pi 4 eMMC2 host keeps adapter ADMA2");
    Check(!Fdo->Adma2NoZeroLengthDescriptor, "the Pi 4 eMMC2 host keeps 64 KiB descriptors");

    Fdo = AttachHost(L"PNP0D40");
    Check(!Fdo->Adma2ViaAdapter, "a generic ACPI host keeps ADMA2 masked");
    Check(!Fdo->Adma2NoZeroLengthDescriptor, "a generic ACPI host keeps 64 KiB descriptors");

    Fdo = AttachHost(L"NVDA0212");
    Check(!Fdo->Adma2ViaAdapter, "the untested Tegra 4 host is not opted in");
}

/* Maps 192 KiB at a 64 KiB boundary as one element, which a 64 KiB descriptor would cover exactly */
static ULONG BuildTable(BOOLEAN NoZeroLength, SDHCI_ADMA2_DESCRIPTOR_32 *Table, ULONG MaxDescriptors, ULONG Length,
                        NTSTATUS *Status)
{
    static DMA_OPERATIONS Ops = { (void *)1, (void *)1 };
    static DMA_ADAPTER Adapter = { &Ops };
    FDO_EXTENSION Fdo;
    PSCATTER_GATHER_LIST List = NULL;
    SD_ADMA2_BUILD_STATUS BuildStatus;
    ULONG Count = 0;
    MDL Mdl;

    memset(&Fdo, 0, sizeof(Fdo));
    memset(Table, 0xCC, MaxDescriptors * sizeof(*Table));
    Fdo.Adma2NoZeroLengthDescriptor = NoZeroLength;
    Fdo.Adma2Table = Table;
    Fdo.Adma2MaxDescriptors = MaxDescriptors;
    Fdo.DmaAdapter = &Adapter;
    MappedList.NumberOfElements = 1;
    MappedList.Elements[0].Address.QuadPart = 0x80000000ULL;
    MappedList.Elements[0].Length = 3 * 0x10000;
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
    Check(Total == Length, "the descriptors cover the transfer");
    Check(Contiguous, "each descriptor starts where the previous one ended");
    Check(Unaligned == 0, "descriptor addresses and lengths stay 32-bit aligned");
    Check(Ends == 1 && Count > 0 && (Table[Count - 1].Attributes & SDHCI_ADMA2_END), "only the last descriptor ends the table");
    if (NoZeroLength)
        Check(ZeroLength == 0, "no descriptor has length 0 (64 KiB) on a host that cannot take it");
    else
        Check(ZeroLength == 2, "a host that takes 64 KiB descriptors keeps them");
}

static void TestTable(void)
{
    SDHCI_ADMA2_DESCRIPTOR_32 Table[8];
    NTSTATUS Status;
    ULONG Count;

    Count = BuildTable(TRUE, Table, 8, 0x20000, &Status);
    Check(Status == STATUS_SUCCESS, "128 KiB maps on a no-zero-length host");
    CheckTable(Table, Count, 0x20000, TRUE);

    Count = BuildTable(FALSE, Table, 8, 0x20000, &Status);
    Check(Status == STATUS_SUCCESS, "128 KiB maps on a standard host");
    Check(Count == 2, "a standard host describes 128 KiB at a 64 KiB boundary in two descriptors");
    CheckTable(Table, Count, 0x20000, FALSE);

    Count = BuildTable(TRUE, Table, 8, 0x4000, &Status);
    Check(Status == STATUS_SUCCESS && Count == 1 && Table[0].Length == 0x4000, "16 KiB stays one descriptor");
    CheckTable(Table, Count, 0x4000, TRUE);

    Count = BuildTable(TRUE, Table, 2, 0x20000, &Status);
    Check(Status == STATUS_BUFFER_TOO_SMALL && Count == 0 && Puts == 1,
          "a table too small for the split fails and releases the mapping");
}

int main(void)
{
    TestAttach();
    TestTable();
    printf("sdbus.adma2_tegra: %d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
