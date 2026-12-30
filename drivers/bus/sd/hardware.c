/*
 * PROJECT:     LiberNT SD/SDIO/eMMC Bus Driver
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Hardware-specific SDHCI hook dispatcher
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "hardware.h"

#include <acpiioct.h>
#include <libernt/drivers/fdtdrv.h>

#define NDEBUG
#include <debug.h>

NTSTATUS
SdBusHardwareMapResources(
    _In_ PFDO_EXTENSION FdoExtension,
    _In_ PHYSICAL_ADDRESS HostPhysicalAddress,
    _In_ PCM_PARTIAL_RESOURCE_LIST PartialList)
{
    UNREFERENCED_PARAMETER(FdoExtension);
    UNREFERENCED_PARAMETER(HostPhysicalAddress);
    UNREFERENCED_PARAMETER(PartialList);

    return STATUS_SUCCESS;
}

VOID
SdBusHardwareRelease(
    _In_ PFDO_EXTENSION FdoExtension)
{
    PSDBUS_HARDWARE_EXTENSION HardwareExtension;

    if (FdoExtension->Gl9755Pll)
    {
        FdoExtension->Gl9755Pll = FALSE;
        if (FdoExtension->Gl9755Bus.InterfaceDereference)
            FdoExtension->Gl9755Bus.InterfaceDereference(FdoExtension->Gl9755Bus.Context);
    }

    HardwareExtension = FdoExtension->HardwareExtension;
    if (HardwareExtension == NULL)
    {
        return;
    }

    if (HardwareExtension->Ops != NULL &&
        HardwareExtension->Ops->Release != NULL)
    {
        HardwareExtension->Ops->Release(FdoExtension);
        return;
    }

    ExFreePoolWithTag(HardwareExtension, TAG_SDBUS);
    FdoExtension->HardwareExtension = NULL;
}

VOID
SdBusHardwareInitializeController(
    _In_ PFDO_EXTENSION FdoExtension)
{
    PSDBUS_HARDWARE_EXTENSION HardwareExtension;

    HardwareExtension = FdoExtension->HardwareExtension;
    if (HardwareExtension == NULL ||
        HardwareExtension->Ops == NULL ||
        HardwareExtension->Ops->InitializeController == NULL)
    {
        return;
    }

    HardwareExtension->Ops->InitializeController(FdoExtension);
}

VOID
SdBusHardwareSelectPins(
    _In_ PFDO_EXTENSION FdoExtension,
    _In_ BOOLEAN MmcTiming)
{
    PSDBUS_HARDWARE_EXTENSION HardwareExtension;

    HardwareExtension = FdoExtension->HardwareExtension;
    if (HardwareExtension == NULL ||
        HardwareExtension->Ops == NULL ||
        HardwareExtension->Ops->SelectPins == NULL)
    {
        return;
    }

    HardwareExtension->Ops->SelectPins(FdoExtension, MmcTiming);
}

BOOLEAN
SdBusHardwareCanVoltageSwitch(
    _In_ PFDO_EXTENSION FdoExtension)
{
    PSDBUS_HARDWARE_EXTENSION HardwareExtension;

    HardwareExtension = FdoExtension->HardwareExtension;
    if (HardwareExtension == NULL ||
        HardwareExtension->Ops == NULL ||
        HardwareExtension->Ops->CanVoltageSwitch == NULL)
    {
        return FALSE;
    }

    return HardwareExtension->Ops->CanVoltageSwitch(FdoExtension);
}

NTSTATUS
SdBusHardwareVoltageSwitch(
    _In_ PFDO_EXTENSION FdoExtension,
    _In_ BOOLEAN To18)
{
    PSDBUS_HARDWARE_EXTENSION HardwareExtension;

    HardwareExtension = FdoExtension->HardwareExtension;
    if (HardwareExtension == NULL ||
        HardwareExtension->Ops == NULL ||
        HardwareExtension->Ops->VoltageSwitch == NULL)
    {
        return STATUS_NOT_SUPPORTED;
    }

    return HardwareExtension->Ops->VoltageSwitch(FdoExtension, To18);
}

NTSTATUS
SdBusHardwareQueryUhsModes(
    _In_ PFDO_EXTENSION FdoExtension,
    _Out_ PULONG Modes)
{
    PSDBUS_HARDWARE_EXTENSION HardwareExtension;

    *Modes = 0;

    HardwareExtension = FdoExtension->HardwareExtension;
    if (HardwareExtension == NULL ||
        HardwareExtension->Ops == NULL ||
        HardwareExtension->Ops->QueryUhsModes == NULL)
    {
        return STATUS_NOT_SUPPORTED;
    }

    return HardwareExtension->Ops->QueryUhsModes(FdoExtension, Modes);
}

VOID
SdBusHardwareGetSlotCapabilities(
    _In_ PFDO_EXTENSION FdoExtension,
    _Inout_ PULONG Capabilities,
    _Inout_ PULONG Capabilities2)
{
    PSDBUS_HARDWARE_EXTENSION HardwareExtension;

    HardwareExtension = FdoExtension->HardwareExtension;
    if (HardwareExtension == NULL ||
        HardwareExtension->Ops == NULL ||
        HardwareExtension->Ops->GetSlotCapabilities == NULL)
    {
        return;
    }

    HardwareExtension->Ops->GetSlotCapabilities(FdoExtension, Capabilities, Capabilities2);
}

#define SDBUS_DSM_FUNC0_V18_CAPABLE  0x08
#define SDBUS_BCM2847_CAPABILITIES   0x0120FA81UL

static const UCHAR SdBusBrcmDsmUuid[16] =
{
    0xA5, 0x3E, 0xC1, 0xF6, 0xCD, 0x65, 0x1F, 0x46,
    0xAB, 0x7A, 0x29, 0xF7, 0xE8, 0xD5, 0xBD, 0x61
};

static const UCHAR SdBusDsdUuid[16] =
{
    0x14, 0xD8, 0xFF, 0xDA, 0xBA, 0x6E, 0x8C, 0x4D,
    0x8A, 0x91, 0xBC, 0x9B, 0xBF, 0x4A, 0xA3, 0x01
};

static NTSTATUS
SdBusAcpiEvaluate(
    _In_ PFDO_EXTENSION FdoExtension,
    _In_reads_bytes_(InputSize) PVOID Input,
    _In_ ULONG InputSize,
    _Out_writes_bytes_(OutputSize) PACPI_EVAL_OUTPUT_BUFFER Output,
    _In_ ULONG OutputSize)
{
    PDEVICE_OBJECT AcpiDevice;
    PIRP Irp;
    KEVENT Event;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;

    AcpiDevice = FdoExtension->PhysicalDevice;
    if (AcpiDevice == NULL)
    {
        return STATUS_INVALID_DEVICE_STATE;
    }

    KeInitializeEvent(&Event, NotificationEvent, FALSE);

    Irp = IoBuildDeviceIoControlRequest(IOCTL_ACPI_EVAL_METHOD,
                                        AcpiDevice,
                                        Input,
                                        InputSize,
                                        Output,
                                        OutputSize,
                                        FALSE,
                                        &Event,
                                        &IoStatus);
    if (Irp == NULL)
    {
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Status = IoCallDriver(AcpiDevice, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }

    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    if (Output->Signature != ACPI_EVAL_OUTPUT_BUFFER_SIGNATURE)
    {
        return STATUS_ACPI_INVALID_DATA;
    }

    return STATUS_SUCCESS;
}

static BOOLEAN
SdBusAcpiQueryDsdInteger(
    _In_ PFDO_EXTENSION FdoExtension,
    _In_ PCSTR Name,
    _Out_ PULONG Value)
{
    ULONG OutputStorage[128];
    ACPI_EVAL_INPUT_BUFFER Input;
    PACPI_EVAL_OUTPUT_BUFFER Output;
    PACPI_METHOD_ARGUMENT Argument;
    PACPI_METHOD_ARGUMENT Properties;
    PUCHAR Cursor;
    PUCHAR End;
    NTSTATUS Status;

    *Value = 0;

    RtlZeroMemory(&Input, sizeof(Input));
    RtlZeroMemory(OutputStorage, sizeof(OutputStorage));
    Input.Signature = ACPI_EVAL_INPUT_BUFFER_SIGNATURE;
    Input.MethodNameAsUlong = 'DSD_';

    Output = (PACPI_EVAL_OUTPUT_BUFFER)OutputStorage;
    Status = SdBusAcpiEvaluate(FdoExtension,
                               &Input,
                               sizeof(Input),
                               Output,
                               sizeof(OutputStorage));
    if (!NT_SUCCESS(Status) || Output->Count < 2)
    {
        return FALSE;
    }

    Argument = Output->Argument;
    if (Argument->Type != ACPI_METHOD_ARGUMENT_BUFFER ||
        Argument->DataLength != sizeof(SdBusDsdUuid) ||
        RtlCompareMemory(Argument->Data,
                         SdBusDsdUuid,
                         sizeof(SdBusDsdUuid)) != sizeof(SdBusDsdUuid))
    {
        return FALSE;
    }

    Properties = ACPI_METHOD_NEXT_ARGUMENT(Argument);
    if (Properties->Type != ACPI_METHOD_ARGUMENT_PACKAGE)
    {
        return FALSE;
    }

    Cursor = Properties->Data;
    End = Properties->Data + Properties->DataLength;
    while (Cursor + sizeof(ACPI_METHOD_ARGUMENT) <= End)
    {
        PACPI_METHOD_ARGUMENT Pair = (PACPI_METHOD_ARGUMENT)Cursor;

        if (Pair->Type == ACPI_METHOD_ARGUMENT_PACKAGE &&
            Pair->DataLength >= 2 * sizeof(ACPI_METHOD_ARGUMENT) &&
            Pair->Data + Pair->DataLength <= End)
        {
            PACPI_METHOD_ARGUMENT NameArg = (PACPI_METHOD_ARGUMENT)Pair->Data;

            if (NameArg->Type == ACPI_METHOD_ARGUMENT_STRING &&
                NameArg->DataLength != 0 &&
                NameArg->Data[NameArg->DataLength - 1] == '\0' &&
                strcmp((PCSTR)NameArg->Data, Name) == 0)
            {
                PACPI_METHOD_ARGUMENT ValueArg = ACPI_METHOD_NEXT_ARGUMENT(NameArg);

                if ((PUCHAR)ValueArg + sizeof(ACPI_METHOD_ARGUMENT) <=
                        Pair->Data + Pair->DataLength &&
                    ValueArg->Type == ACPI_METHOD_ARGUMENT_INTEGER)
                {
                    *Value = ValueArg->Argument;
                    return TRUE;
                }
            }
        }

        Cursor = (PUCHAR)ACPI_METHOD_NEXT_ARGUMENT(Pair);
    }

    return FALSE;
}

static NTSTATUS
SdBusBrcmDsmEvaluate(
    _In_ PFDO_EXTENSION FdoExtension,
    _In_ ULONG FunctionIndex,
    _Out_opt_ PULONG ResultInteger)
{
    ULONG InputStorage[32];
    ULONG OutputStorage[64];
    PACPI_EVAL_INPUT_BUFFER_COMPLEX Input;
    PACPI_EVAL_OUTPUT_BUFFER Output;
    PACPI_METHOD_ARGUMENT Argument;
    NTSTATUS Status;

    if (ResultInteger != NULL)
    {
        *ResultInteger = 0;
    }

    RtlZeroMemory(InputStorage, sizeof(InputStorage));
    RtlZeroMemory(OutputStorage, sizeof(OutputStorage));

    Input = (PACPI_EVAL_INPUT_BUFFER_COMPLEX)InputStorage;
    Output = (PACPI_EVAL_OUTPUT_BUFFER)OutputStorage;

    Input->Signature = ACPI_EVAL_INPUT_BUFFER_COMPLEX_SIGNATURE;
    Input->MethodNameAsUlong = 'MSD_';
    Input->ArgumentCount = 4;

    Argument = Input->Argument;
    ACPI_METHOD_SET_ARGUMENT_BUFFER(Argument, SdBusBrcmDsmUuid, sizeof(SdBusBrcmDsmUuid));

    Argument = ACPI_METHOD_NEXT_ARGUMENT(Argument);
    ACPI_METHOD_SET_ARGUMENT_INTEGER(Argument, 0);

    Argument = ACPI_METHOD_NEXT_ARGUMENT(Argument);
    ACPI_METHOD_SET_ARGUMENT_INTEGER(Argument, FunctionIndex);

    Argument = ACPI_METHOD_NEXT_ARGUMENT(Argument);
    Argument->Type = ACPI_METHOD_ARGUMENT_PACKAGE;
    Argument->DataLength = 0;
    Argument->Argument = 0;

    Argument = ACPI_METHOD_NEXT_ARGUMENT(Argument);
    Input->Size = (ULONG)((PUCHAR)Argument - (PUCHAR)Input);

    Status = SdBusAcpiEvaluate(FdoExtension,
                               Input,
                               Input->Size,
                               Output,
                               sizeof(OutputStorage));
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("SdBusBrcmDsmEvaluate: _DSM function %lu failed (0x%08lx)\n",
                FunctionIndex, Status);
        return Status;
    }

    if (ResultInteger != NULL && Output->Count > 0)
    {
        if (Output->Argument[0].Type == ACPI_METHOD_ARGUMENT_INTEGER)
        {
            *ResultInteger = Output->Argument[0].Argument;
        }
        else if (Output->Argument[0].Type == ACPI_METHOD_ARGUMENT_BUFFER &&
                 Output->Argument[0].DataLength > 0)
        {
            *ResultInteger = Output->Argument[0].Data[0];
        }
    }

    DPRINT1("SdBusBrcmDsmEvaluate: _DSM function %lu succeeded (0x%08lx)\n",
            FunctionIndex, Status);
    return STATUS_SUCCESS;
}

static NTSTATUS
SdBusBrcmDsmProbe(
    _In_ PFDO_EXTENSION FdoExtension,
    _Out_opt_ PULONG SupportedModes)
{
    ULONG Supported = 0;
    NTSTATUS Status;

    Status = SdBusBrcmDsmEvaluate(FdoExtension, 0, &Supported);
    DPRINT1("SdBusBrcmDsmProbe: query status 0x%08lx, function mask 0x%08lx\n",
            Status, Supported);
    if (SupportedModes != NULL)
    {
        *SupportedModes = Supported;
    }
    return Status;
}

static NTSTATUS
SdBusBrcmDsmQueryModes(
    _In_ PFDO_EXTENSION FdoExtension,
    _Out_ PULONG Modes)
{
    ULONG Bitmap = 0;
    NTSTATUS Status;

    Status = SdBusBrcmDsmEvaluate(FdoExtension, 8, &Bitmap);
    if (!NT_SUCCESS(Status))
    {
        *Modes = 0;
        DPRINT1("SdBusBrcmDsmQueryModes: _DSM func8 failed (0x%08lx)\n", Status);
        return Status;
    }

    *Modes = Bitmap & 0xFF;
    DPRINT1("SdBusBrcmDsmQueryModes: firmware UHS mode bitmap 0x%02lx\n", *Modes);
    return STATUS_SUCCESS;
}

static NTSTATUS
SdBusBrcmDsmSetVoltage(
    _In_ PFDO_EXTENSION FdoExtension,
    _In_ BOOLEAN To18)
{
    ULONG FunctionIndex;
    NTSTATUS Status;

    FunctionIndex = To18 ? 3 : 4;
    Status = SdBusBrcmDsmEvaluate(FdoExtension, FunctionIndex, NULL);
    DPRINT1("SdBusBrcmDsmSetVoltage: %s status 0x%08lx\n",
            To18 ? "1.8V" : "3.3V", Status);
    return Status;
}

static BOOLEAN
SdBusBrcmstbCanVoltageSwitch(
    _In_ PFDO_EXTENSION FdoExtension)
{
    UNREFERENCED_PARAMETER(FdoExtension);
    return TRUE;
}

static NTSTATUS
SdBusBrcmstbVoltageSwitch(
    _In_ PFDO_EXTENSION FdoExtension,
    _In_ BOOLEAN To18)
{
    return SdBusBrcmDsmSetVoltage(FdoExtension, To18);
}

static NTSTATUS
SdBusBrcmstbQueryUhsModes(
    _In_ PFDO_EXTENSION FdoExtension,
    _Out_ PULONG Modes)
{
    return SdBusBrcmDsmQueryModes(FdoExtension, Modes);
}

static const SDBUS_HARDWARE_OPS SdBusBrcmstbOps =
{
    NULL,
    NULL,
    NULL,
    SdBusBrcmstbCanVoltageSwitch,
    SdBusBrcmstbVoltageSwitch,
    SdBusBrcmstbQueryUhsModes,
    NULL
};

static VOID
SdBusBcm2847GetSlotCapabilities(
    _In_ PFDO_EXTENSION FdoExtension,
    _Inout_ PULONG Capabilities,
    _Inout_ PULONG Capabilities2)
{
    ULONG DsdCaps = 0;
    ULONG DsdCapsMask = 0;
    BOOLEAN HasCaps;
    BOOLEAN HasCapsMask;

    HasCapsMask = SdBusAcpiQueryDsdInteger(FdoExtension, "sdhci-caps-mask", &DsdCapsMask);
    HasCaps = SdBusAcpiQueryDsdInteger(FdoExtension, "sdhci-caps", &DsdCaps);

    if (HasCapsMask)
    {
        *Capabilities &= ~DsdCapsMask;
    }
    if (HasCaps)
    {
        *Capabilities |= DsdCaps;
    }
    if (HasCaps || HasCapsMask)
    {
        DPRINT("SDHCI: firmware _DSD sdhci-caps 0x%08lx mask 0x%08lx -> capabilities 0x%08lx\n",
                DsdCaps, DsdCapsMask, *Capabilities);
        return;
    }

    /*
     * The BCM2835 Arasan block returns zero from its standard capability
     * registers.  Raspberry Pi firmware publishes the usable value as the
     * BCM2847 _DSD "sdhci-caps" property; fall back to that value if the
     * firmware did not expose the property.
     */
    if (*Capabilities == 0)
    {
        *Capabilities = SDBUS_BCM2847_CAPABILITIES;
        *Capabilities2 = 0;
        DPRINT1("SDHCI: BCM2847 zero capabilities overridden with firmware value 0x%08lx\n",
                *Capabilities);
    }
}

static const SDBUS_HARDWARE_OPS SdBusBcm2847Ops =
{
    NULL,
    NULL,
    NULL,
    NULL,
    NULL,
    NULL,
    SdBusBcm2847GetSlotCapabilities
};

static VOID
SdBusAmdEmmcGetSlotCapabilities(
    _In_ PFDO_EXTENSION FdoExtension,
    _Inout_ PULONG Capabilities,
    _Inout_ PULONG Capabilities2)
{
    UNREFERENCED_PARAMETER(FdoExtension);
    UNREFERENCED_PARAMETER(Capabilities2);

    /* AMD AMDI0040/AMDI0041 eMMC controllers have broken 64-bit DMA and an 8-bit non-removable slot */
    *Capabilities &= ~(SDHCI_CAP_64BIT_SYSTEM_BUS | SDHCI_CAP_SLOT_TYPE_MASK);
    *Capabilities |= SDHCI_CAP_SLOT_TYPE_EMBEDDED | SDHCI_CAP_8BIT_SUPPORT;
}

static const SDBUS_HARDWARE_OPS SdBusAmdEmmcOps =
{
    NULL,
    NULL,
    NULL,
    NULL,
    NULL,
    NULL,
    SdBusAmdEmmcGetSlotCapabilities
};

static BOOLEAN
SdBusStringContainsId(
    _In_ PCWSTR String,
    _In_ PCWSTR Id)
{
    SIZE_T StringLen;
    SIZE_T IdLen;
    SIZE_T i;
    SIZE_T j;

    StringLen = wcslen(String);
    IdLen = wcslen(Id);

    if (IdLen == 0 || IdLen > StringLen)
    {
        return FALSE;
    }

    for (i = 0; i + IdLen <= StringLen; i++)
    {
        for (j = 0; j < IdLen; j++)
        {
            WCHAR a = String[i + j];
            WCHAR b = Id[j];

            if (a >= L'a' && a <= L'z')
            {
                a = a - L'a' + L'A';
            }
            if (b >= L'a' && b <= L'z')
            {
                b = b - L'a' + L'A';
            }
            if (a != b)
            {
                break;
            }
        }

        if (j == IdLen)
        {
            return TRUE;
        }
    }

    return FALSE;
}

static BOOLEAN
SdBusStringEqualsId(
    _In_ PCWSTR String,
    _In_ PCWSTR Id)
{
    SIZE_T i;

    for (i = 0; String[i] != L'\0' && Id[i] != L'\0'; i++)
    {
        WCHAR a = String[i];
        WCHAR b = Id[i];

        if (a >= L'a' && a <= L'z')
        {
            a = a - L'a' + L'A';
        }
        if (b >= L'a' && b <= L'z')
        {
            b = b - L'a' + L'A';
        }
        if (a != b)
        {
            return FALSE;
        }
    }

    return String[i] == L'\0' && Id[i] == L'\0';
}

static BOOLEAN
SdBusMultiSzContainsAnyId(
    _In_ PCWSTR MultiSz,
    _In_ ULONG ByteLength,
    _In_reads_(IdCount) const PCWSTR *Ids,
    _In_ ULONG IdCount,
    _In_ BOOLEAN Exact)
{
    ULONG Chars;
    ULONG Index;
    ULONG IdIndex;

    Chars = ByteLength / sizeof(WCHAR);
    Index = 0;

    while (Index < Chars && MultiSz[Index] != L'\0')
    {
        PCWSTR Current = &MultiSz[Index];
        SIZE_T CurrentLen = wcslen(Current);

        for (IdIndex = 0; IdIndex < IdCount; IdIndex++)
        {
            if (Exact ? SdBusStringEqualsId(Current, Ids[IdIndex]) :
                        SdBusStringContainsId(Current, Ids[IdIndex]))
            {
                return TRUE;
            }
        }

        Index += (ULONG)(CurrentLen + 1);
    }

    return FALSE;
}

static BOOLEAN
SdBusDevicePropertyContainsAnyId(
    _In_ PDEVICE_OBJECT Pdo,
    _In_ DEVICE_REGISTRY_PROPERTY Property,
    _In_reads_(IdCount) const PCWSTR *Ids,
    _In_ ULONG IdCount,
    _In_ BOOLEAN Exact)
{
    NTSTATUS Status;
    ULONG Length = 0;
    PWCHAR Buffer;
    BOOLEAN Match = FALSE;

    (VOID)IoGetDeviceProperty(Pdo, Property, 0, NULL, &Length);
    if (Length == 0)
    {
        return FALSE;
    }

    Buffer = ExAllocatePoolWithTag(PagedPool, Length + sizeof(WCHAR), TAG_SDBUS);
    if (Buffer == NULL)
    {
        return FALSE;
    }

    RtlZeroMemory(Buffer, Length + sizeof(WCHAR));

    Status = IoGetDeviceProperty(Pdo, Property, Length, Buffer, &Length);
    if (NT_SUCCESS(Status))
    {
        Match = SdBusMultiSzContainsAnyId(Buffer, Length, Ids, IdCount, Exact);
    }

    ExFreePoolWithTag(Buffer, TAG_SDBUS);
    return Match;
}

static BOOLEAN
SdBusDeviceMatchesAnyId(
    _In_ PDEVICE_OBJECT Pdo,
    _In_reads_(IdCount) const PCWSTR *Ids,
    _In_ ULONG IdCount)
{
    return SdBusDevicePropertyContainsAnyId(Pdo, DevicePropertyHardwareID, Ids, IdCount, FALSE) ||
           SdBusDevicePropertyContainsAnyId(Pdo, DevicePropertyCompatibleIDs, Ids, IdCount, FALSE);
}

static BOOLEAN
SdBusDeviceMatchesAnyExactId(
    _In_ PDEVICE_OBJECT Pdo,
    _In_reads_(IdCount) const PCWSTR *Ids,
    _In_ ULONG IdCount)
{
    return SdBusDevicePropertyContainsAnyId(Pdo, DevicePropertyHardwareID, Ids, IdCount, TRUE) ||
           SdBusDevicePropertyContainsAnyId(Pdo, DevicePropertyCompatibleIDs, Ids, IdCount, TRUE);
}

static NTSTATUS
SdBusHardwareAttachOps(
    _In_ PFDO_EXTENSION FdoExtension,
    _In_ const SDBUS_HARDWARE_OPS *Ops)
{
    PSDBUS_HARDWARE_EXTENSION HardwareExtension;

    HardwareExtension = ExAllocatePoolWithTag(NonPagedPool,
                                              sizeof(SDBUS_HARDWARE_EXTENSION),
                                              TAG_SDBUS);
    if (HardwareExtension == NULL)
    {
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    RtlZeroMemory(HardwareExtension, sizeof(*HardwareExtension));
    HardwareExtension->Ops = Ops;
    FdoExtension->HardwareExtension = HardwareExtension;
    return STATUS_SUCCESS;
}

ULONG
SdBusHardwareGetBaseClock(
    _In_ PFDO_EXTENSION FdoExtension)
{
    PSDBUS_HARDWARE_EXTENSION HardwareExtension;

    HardwareExtension = FdoExtension->HardwareExtension;
    if (HardwareExtension == NULL ||
        HardwareExtension->Ops == NULL ||
        HardwareExtension->Ops->GetBaseClock == NULL)
    {
        return 0;
    }

    return HardwareExtension->Ops->GetBaseClock(FdoExtension);
}

#define GL9755_CONFIG_WT            0x800
#define GL9755_CONFIG_WT_EN         0x00000001UL
#define GL9755_CONFIG_PECONF        0x44
#define GL9755_PECONF_LFCLK         0x00007000UL
#define GL9755_PECONF_DMACLK        0x20000000UL
#define GL9755_PECONF_INVERT_CD     0x40000000UL
#define GL9755_PECONF_INVERT_WP     0x80000000UL
#define GL9755_CONFIG_PLL           0x64
#define GL9755_PLL_LDIV             0x000003FFUL
#define GL9755_PLL_PDIV             0x00007000UL
#define GL9755_PLL_DIR              0x00008000UL
#define GL9755_PLLSSC_STEP          0x1F000000UL
#define GL9755_PLLSSC_EN            0x80000000UL
#define GL9755_CONFIG_PLLSSC        0x68
#define GL9755_PLLSSC_PPM           0x0000FFFFUL
#define GL9755_CONFIG_MISC          0x78
#define GL9755_MISC_SSC_OFF         0x04000000UL

static
NTSTATUS
SdBusQueryPciBusInterface(
    _In_ PFDO_EXTENSION FdoExtension,
    _Out_ PBUS_INTERFACE_STANDARD Bus)
{
    PDEVICE_OBJECT Top;
    IO_STATUS_BLOCK IoStatus;
    PIO_STACK_LOCATION Stack;
    KEVENT Event;
    PIRP Irp;
    NTSTATUS Status;

    RtlZeroMemory(Bus, sizeof(*Bus));
    Top = IoGetAttachedDeviceReference(FdoExtension->PhysicalDevice);
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildSynchronousFsdRequest(IRP_MJ_PNP, Top, NULL, 0, NULL, &Event, &IoStatus);
    if (!Irp)
    {
        ObDereferenceObject(Top);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->MinorFunction = IRP_MN_QUERY_INTERFACE;
    Stack->Parameters.QueryInterface.InterfaceType = &GUID_BUS_INTERFACE_STANDARD;
    Stack->Parameters.QueryInterface.Size = sizeof(*Bus);
    Stack->Parameters.QueryInterface.Version = 1;
    Stack->Parameters.QueryInterface.Interface = (PINTERFACE)Bus;
    Stack->Parameters.QueryInterface.InterfaceSpecificData = NULL;
    Status = IoCallDriver(Top, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    ObDereferenceObject(Top);
    if (NT_SUCCESS(Status) && (!Bus->GetBusData || !Bus->SetBusData))
        Status = STATUS_NOT_SUPPORTED;
    return Status;
}

static
BOOLEAN
SdBusGl9755ConfigWrite(
    _In_ PBUS_INTERFACE_STANDARD Bus,
    _In_ ULONG Offset,
    _In_ ULONG Value)
{
    return Bus->SetBusData(Bus->Context, PCI_WHICHSPACE_CONFIG, &Value, Offset, sizeof(Value)) == sizeof(Value);
}

static
BOOLEAN
SdBusGl9755ConfigRead(
    _In_ PBUS_INTERFACE_STANDARD Bus,
    _In_ ULONG Offset,
    _Out_ PULONG Value)
{
    return Bus->GetBusData(Bus->Context, PCI_WHICHSPACE_CONFIG, Value, Offset, sizeof(*Value)) == sizeof(*Value);
}

static
VOID
SdBusGl9755DisablePll(
    _In_ PBUS_INTERFACE_STANDARD Bus)
{
    ULONG WriteEnable, Pll;

    if (!SdBusGl9755ConfigRead(Bus, GL9755_CONFIG_WT, &WriteEnable))
        return;
    SdBusGl9755ConfigWrite(Bus, GL9755_CONFIG_WT, WriteEnable | GL9755_CONFIG_WT_EN);
    if (SdBusGl9755ConfigRead(Bus, GL9755_CONFIG_PLL, &Pll))
        SdBusGl9755ConfigWrite(Bus, GL9755_CONFIG_PLL, Pll & ~(GL9755_PLL_DIR | GL9755_PLLSSC_EN));
    SdBusGl9755ConfigWrite(Bus, GL9755_CONFIG_WT, WriteEnable & ~GL9755_CONFIG_WT_EN);
}

static
VOID
SdBusGl9755SetPll(
    _In_ PBUS_INTERFACE_STANDARD Bus,
    _In_ ULONG Step,
    _In_ ULONG Ppm,
    _In_ ULONG Ldiv,
    _In_ ULONG Pdiv)
{
    ULONG WriteEnable, Misc, Pll, Ssc;
    LARGE_INTEGER Delay;

    if (!SdBusGl9755ConfigRead(Bus, GL9755_CONFIG_WT, &WriteEnable))
        return;
    SdBusGl9755ConfigWrite(Bus, GL9755_CONFIG_WT, WriteEnable | GL9755_CONFIG_WT_EN);
    if (SdBusGl9755ConfigRead(Bus, GL9755_CONFIG_MISC, &Misc) &&
        SdBusGl9755ConfigRead(Bus, GL9755_CONFIG_PLL, &Pll) &&
        SdBusGl9755ConfigRead(Bus, GL9755_CONFIG_PLLSSC, &Ssc))
    {
        Pll &= ~(GL9755_PLLSSC_STEP | GL9755_PLLSSC_EN);
        Pll |= (Step << 24) | ((Misc & GL9755_MISC_SSC_OFF) ? 0 : GL9755_PLLSSC_EN);
        Ssc = (Ssc & ~GL9755_PLLSSC_PPM) | Ppm;
        SdBusGl9755ConfigWrite(Bus, GL9755_CONFIG_PLLSSC, Ssc);
        SdBusGl9755ConfigWrite(Bus, GL9755_CONFIG_PLL, Pll);
        Pll &= ~(GL9755_PLL_LDIV | GL9755_PLL_PDIV | GL9755_PLL_DIR);
        Pll |= Ldiv | (Pdiv << 12) | GL9755_PLL_DIR;
        SdBusGl9755ConfigWrite(Bus, GL9755_CONFIG_PLL, Pll);
    }
    SdBusGl9755ConfigWrite(Bus, GL9755_CONFIG_WT, WriteEnable & ~GL9755_CONFIG_WT_EN);
    if (KeGetCurrentIrql() <= APC_LEVEL)
    {
        Delay.QuadPart = -10000LL;
        KeDelayExecutionThread(KernelMode, FALSE, &Delay);
    }
    else
    {
        KeStallExecutionProcessor(1000);
    }
}

VOID
SdBusHardwareSetPllClock(
    _In_ PFDO_EXTENSION FdoExtension,
    _In_ ULONG TargetClockKhz)
{
    if (!FdoExtension->Gl9755Pll)
        return;
    SdBusGl9755DisablePll(&FdoExtension->Gl9755Bus);
    if (TargetClockKhz == 100000)
        SdBusGl9755SetPll(&FdoExtension->Gl9755Bus, 0xE, 0x51EC, 0x244, 1);
    else if (TargetClockKhz == 50000)
        SdBusGl9755SetPll(&FdoExtension->Gl9755Bus, 0xE, 0x51EC, 0x244, 3);
}

static
VOID
SdBusGl9755ApplyPlatformConfig(
    _In_ PFDO_EXTENSION FdoExtension)
{
    BUS_INTERFACE_STANDARD Bus;
    FDT_DRIVER_TREE Tree;
    ULONG Length, WriteEnable, Peconf, Updated;
    BOOLEAN InvertCd = FALSE, InvertWp = FALSE, Done = FALSE;

    if (NT_SUCCESS(FdtDriverOpenByCompatible("pci17a0,9755", &Tree)))
    {
        InvertCd = FdtGetProperty(&Tree.Fdt, Tree.Node, "cd-inverted", &Length) != NULL;
        InvertWp = FdtGetProperty(&Tree.Fdt, Tree.Node, "wp-inverted", &Length) != NULL;
        FdtDriverClose(&Tree);
    }
    if (!NT_SUCCESS(SdBusQueryPciBusInterface(FdoExtension, &Bus)))
    {
        DPRINT1("SdBusHardwareAttach: GL9755 configuration space is not reachable\n");
        return;
    }
    if (SdBusGl9755ConfigRead(&Bus, GL9755_CONFIG_WT, &WriteEnable) &&
        SdBusGl9755ConfigWrite(&Bus, GL9755_CONFIG_WT, WriteEnable | GL9755_CONFIG_WT_EN) &&
        SdBusGl9755ConfigRead(&Bus, GL9755_CONFIG_PECONF, &Peconf))
    {
        Updated = Peconf & ~(GL9755_PECONF_LFCLK | GL9755_PECONF_DMACLK);
        if (InvertCd)
            Updated |= GL9755_PECONF_INVERT_CD;
        if (InvertWp)
            Updated |= GL9755_PECONF_INVERT_WP;
        Done = SdBusGl9755ConfigWrite(&Bus, GL9755_CONFIG_PECONF, Updated);
        SdBusGl9755ConfigWrite(&Bus, GL9755_CONFIG_WT, WriteEnable & ~GL9755_CONFIG_WT_EN);
        DPRINT1("SdBusHardwareAttach: GL9755 PECONF %08lx -> %08lx (card detect %s, write protect %s): %s\n", Peconf,
                Updated, InvertCd ? "inverted" : "normal", InvertWp ? "inverted" : "normal", Done ? "ok" : "failed");
    }
    else
    {
        DPRINT1("SdBusHardwareAttach: GL9755 vendor configuration registers are not accessible\n");
    }
    SdBusGl9755DisablePll(&Bus);
    FdoExtension->Gl9755Bus = Bus;
    FdoExtension->Gl9755Pll = TRUE;
}

NTSTATUS
SdBusHardwareAttach(
    _In_ PFDO_EXTENSION FdoExtension)
{
    static const PCWSTR SpacemitK1Ids[] = { L"spacemit_k1-x-sdhci" };
    static const PCWSTR StarfiveJh7110Ids[] = { L"starfive_jh7110-mmc" };
    static const PCWSTR Bcm2835SdHostIds[] = { L"BCM2855", L"brcm_bcm2835-sdhost" };
    static const PCWSTR BrcmstbIds[] = { L"BRCM5D12", L"80860F16" };
    static const PCWSTR Bcm2711Emmc2Ids[] = { L"BRCME88C" };
    static const PCWSTR Tegra3Ids[] = { L"NVDA0112" };
    static const PCWSTR AmdEmmcIds[] = {
        L"ACPI\\AMDI0040", L"*AMDI0040",
        L"ACPI\\AMDI0041", L"*AMDI0041"
    };
    static const PCWSTR Bcm2847Ids[] = { L"BCM2847", L"brcm_bcm2835-sdhci" };
    static const PCWSTR GenesysGl975xIds[] = { L"VEN_17A0&DEV_9750", L"VEN_17A0&DEV_9755" };
    PDEVICE_OBJECT Pdo;
    BOOLEAN IsAcpiDevice = FALSE;
    ULONG SupportedModes = 0;
    NTSTATUS Status;

    if (FdoExtension->HardwareExtension != NULL)
    {
        return STATUS_SUCCESS;
    }

    Pdo = FdoExtension->PhysicalDevice;
    if (Pdo == NULL)
    {
        return STATUS_SUCCESS;
    }

    {
        GUID BusType;
        ULONG Length;

        if (NT_SUCCESS(IoGetDeviceProperty(Pdo, DevicePropertyBusTypeGuid, sizeof(BusType), &BusType, &Length)))
        {
            if (IsEqualGUID(&BusType, &GUID_BUS_TYPE_PCI))
            {
                FdoExtension->PciDevice = TRUE;
            }
            else if (IsEqualGUID(&BusType, &GUID_BUS_TYPE_ACPI))
            {
                IsAcpiDevice = TRUE;
            }
        }
    }

    if (SdBusDeviceMatchesAnyId(Pdo, GenesysGl975xIds, RTL_NUMBER_OF(GenesysGl975xIds)))
    {
        FdoExtension->DwordReadsOnly = TRUE;
        DPRINT1("SdBusHardwareAttach: Genesys GL975x, 8 and 16-bit registers are read as 32-bit words\n");
        if (SdBusDeviceMatchesAnyId(Pdo, &GenesysGl975xIds[1], 1))
            SdBusGl9755ApplyPlatformConfig(FdoExtension);
    }

    if (SdBusDeviceMatchesAnyId(Pdo, SpacemitK1Ids, RTL_NUMBER_OF(SpacemitK1Ids)))
    {
        return SdBusK1xAttach(FdoExtension);
    }

    if (SdBusDeviceMatchesAnyId(Pdo, StarfiveJh7110Ids, RTL_NUMBER_OF(StarfiveJh7110Ids)))
    {
        return SdBusJh7110Attach(FdoExtension);
    }

    if (SdBusDeviceMatchesAnyId(Pdo, Bcm2835SdHostIds, RTL_NUMBER_OF(Bcm2835SdHostIds)))
    {
        FdoExtension->HostType = SdBusHostBcm2835;
        return STATUS_SUCCESS;
    }

    if (SdBusDeviceMatchesAnyId(Pdo, Bcm2847Ids, RTL_NUMBER_OF(Bcm2847Ids)))
    {
        Status = SdBusHardwareAttachOps(FdoExtension, &SdBusBcm2847Ops);
        if (NT_SUCCESS(Status))
        {
            DPRINT("SdBusHardwareAttach: BCM2847 hardware ops attached\n");
        }
        return STATUS_SUCCESS;
    }

    if (SdBusDeviceMatchesAnyId(Pdo, Bcm2711Emmc2Ids, RTL_NUMBER_OF(Bcm2711Emmc2Ids)))
    {
        ASSERT(!FdoExtension->PciDevice);
        FdoExtension->Adma2ViaAdapter = TRUE;
        return STATUS_SUCCESS;
    }

    if (SdBusDeviceMatchesAnyId(Pdo, Tegra3Ids, RTL_NUMBER_OF(Tegra3Ids)))
    {
        ASSERT(!FdoExtension->PciDevice);
        FdoExtension->Adma2ViaAdapter = TRUE;
        /* Tegra 3 SDHCI fails a 64 KiB ADMA2 descriptor, which the spec encodes as length 0. */
        FdoExtension->Adma2NoZeroLengthDescriptor = TRUE;
        return STATUS_SUCCESS;
    }

    if (IsAcpiDevice &&
        SdBusDeviceMatchesAnyExactId(Pdo, AmdEmmcIds, RTL_NUMBER_OF(AmdEmmcIds)))
    {
        ASSERT(!FdoExtension->PciDevice);
        Status = SdBusHardwareAttachOps(FdoExtension, &SdBusAmdEmmcOps);
        if (!NT_SUCCESS(Status))
        {
            return Status;
        }
        return STATUS_SUCCESS;
    }

    if (!SdBusDeviceMatchesAnyId(Pdo, BrcmstbIds, RTL_NUMBER_OF(BrcmstbIds)))
    {
        DPRINT1("SdBusHardwareAttach: not a brcmstb SD host; UHS voltage switch disabled\n");
        return STATUS_SUCCESS;
    }

    Status = SdBusBrcmDsmProbe(FdoExtension, &SupportedModes);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("SdBusHardwareAttach: brcmstb _DSM probe failed (0x%08lx); staying at 3.3V\n",
                Status);
        return STATUS_SUCCESS;
    }

    DPRINT1("SdBusHardwareAttach: brcmstb _DSM func0 bitmap 0x%08lx\n", SupportedModes);
    if (!(SupportedModes & SDBUS_DSM_FUNC0_V18_CAPABLE))
    {
        DPRINT1("SdBusHardwareAttach: firmware does not advertise 1.8V signalling "
                "(func0 bit3 clear); staying at 3.3V HS\n");
        return STATUS_SUCCESS;
    }

    Status = SdBusHardwareAttachOps(FdoExtension, &SdBusBrcmstbOps);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("SdBusHardwareAttach: hardware extension allocation failed; staying at 3.3V\n");
        return STATUS_SUCCESS;
    }

    DPRINT1("SdBusHardwareAttach: brcmstb UHS hardware ops attached; voltage switch enabled\n");
    return STATUS_SUCCESS;
}

NTSTATUS
SdBusHardwareSetHs400EnhancedStrobe(
    _In_ PFDO_EXTENSION FdoExtension,
    _In_ BOOLEAN Enable)
{
    PSDBUS_HARDWARE_EXTENSION HardwareExtension;

    HardwareExtension = FdoExtension->HardwareExtension;
    if (HardwareExtension == NULL ||
        HardwareExtension->Ops == NULL ||
        HardwareExtension->Ops->SetHs400EnhancedStrobe == NULL)
    {
        return STATUS_NOT_SUPPORTED;
    }

    return HardwareExtension->Ops->SetHs400EnhancedStrobe(FdoExtension, Enable);
}

static
NTSTATUS
SdBusAcpiRequest(
    _In_ PFDO_EXTENSION FdoExtension,
    _In_ ULONG IoControlCode,
    _In_reads_bytes_(InputSize) PVOID Input,
    _In_ ULONG InputSize,
    _Out_writes_bytes_(OutputSize) PVOID Output,
    _In_ ULONG OutputSize,
    _Out_ PULONG_PTR Information)
{
    IO_STATUS_BLOCK IoStatus;
    KEVENT Event;
    PIRP Irp;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    *Information = 0;
    if (FdoExtension->PhysicalDevice == NULL)
        return STATUS_INVALID_DEVICE_STATE;

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildDeviceIoControlRequest(IoControlCode, FdoExtension->PhysicalDevice, Input, InputSize,
                                        Output, OutputSize, FALSE, &Event, &IoStatus);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = IoCallDriver(FdoExtension->PhysicalDevice, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    *Information = IoStatus.Information;
    return Status;
}

/* The ACPI companion of an SDIO function is the host's child whose _ADR is (slot << 16) | function. */
static
BOOLEAN
SdBusFindAcpiCompanion(
    _In_ PFDO_EXTENSION FdoExtension,
    _In_ ULONG Address,
    _Out_writes_z_(PathSize) PCHAR Path,
    _In_ ULONG PathSize)
{
    ACPI_ENUM_CHILDREN_INPUT_BUFFER Input;
    PACPI_ENUM_CHILDREN_OUTPUT_BUFFER Children;
    PACPI_ENUM_CHILD Child;
    ACPI_EVAL_INPUT_BUFFER_EX AddressInput;
    ULONG AddressStorage[8];
    PACPI_EVAL_OUTPUT_BUFFER AddressOutput = (PACPI_EVAL_OUTPUT_BUFFER)AddressStorage;
    ULONG64 Value;
    ULONG_PTR Information;
    PUCHAR End;
    ULONG Index;
    BOOLEAN Found = FALSE;
    NTSTATUS Status;

    ASSERT(PathSize != 0);
    Path[0] = ANSI_NULL;
    Children = ExAllocatePoolWithTag(PagedPool, PAGE_SIZE, TAG_SDBUS);
    if (Children == NULL)
        return FALSE;

    RtlZeroMemory(&Input, sizeof(Input));
    Input.Signature = ACPI_ENUM_CHILDREN_INPUT_BUFFER_SIGNATURE;
    Input.Flags = ENUM_CHILDREN_IMMEDIATE_ONLY;
    Status = SdBusAcpiRequest(FdoExtension, IOCTL_ACPI_ENUM_CHILDREN, &Input, sizeof(Input),
                              Children, PAGE_SIZE, &Information);
    if (!NT_SUCCESS(Status) || Information < FIELD_OFFSET(ACPI_ENUM_CHILDREN_OUTPUT_BUFFER, Children) ||
        Children->Signature != ACPI_ENUM_CHILDREN_OUTPUT_BUFFER_SIGNATURE)
    {
        ExFreePoolWithTag(Children, TAG_SDBUS);
        return FALSE;
    }

    End = (PUCHAR)Children + min(Information, PAGE_SIZE);
    Child = Children->Children;
    for (Index = 0; Index < Children->NumberOfChildren && !Found; Index++)
    {
        if ((PUCHAR)Child + FIELD_OFFSET(ACPI_ENUM_CHILD, Name) > End ||
            Child->NameLength == 0 || (PUCHAR)Child->Name + Child->NameLength > End ||
            Child->Name[Child->NameLength - 1] != ANSI_NULL)
        {
            break;
        }

        RtlZeroMemory(&AddressInput, sizeof(AddressInput));
        RtlZeroMemory(AddressStorage, sizeof(AddressStorage));
        AddressInput.Signature = ACPI_EVAL_INPUT_BUFFER_SIGNATURE_EX;
        Value = MAXULONG64;
        if (NT_SUCCESS(RtlStringCbPrintfA(AddressInput.MethodName, sizeof(AddressInput.MethodName), "%s._ADR",
                                          Child->Name)) &&
            NT_SUCCESS(SdBusAcpiRequest(FdoExtension, IOCTL_ACPI_EVAL_METHOD_EX, &AddressInput, sizeof(AddressInput),
                                        AddressStorage, sizeof(AddressStorage), &Information)) &&
            Information >= FIELD_OFFSET(ACPI_EVAL_OUTPUT_BUFFER, Argument) +
                               ACPI_METHOD_ARGUMENT_LENGTH(sizeof(ULONG)) &&
            AddressOutput->Signature == ACPI_EVAL_OUTPUT_BUFFER_SIGNATURE && AddressOutput->Count != 0 &&
            AddressOutput->Argument[0].Type == ACPI_METHOD_ARGUMENT_INTEGER &&
            (AddressOutput->Argument[0].DataLength == sizeof(ULONG) ||
             AddressOutput->Argument[0].DataLength == sizeof(ULONG64)))
        {
            Value = 0;
            RtlCopyMemory(&Value, AddressOutput->Argument[0].Data, AddressOutput->Argument[0].DataLength);
        }
        if (Value == Address)
            Found = NT_SUCCESS(RtlStringCbCopyA(Path, PathSize, Child->Name));
        Child = ACPI_ENUM_CHILD_NEXT(Child);
    }

    ExFreePoolWithTag(Children, TAG_SDBUS);
    return Found;
}

/* The extended evaluation returns 8-byte integers; a child's plain evaluation returns 4-byte ones. */
static
NTSTATUS
SdBusNarrowAcpiArguments(
    _In_reads_bytes_(SourceLength) PUCHAR Source,
    _In_ ULONG SourceLength,
    _In_ ULONG Depth,
    _Out_writes_bytes_to_opt_(TargetSize, *TargetLength) PUCHAR Target,
    _In_ ULONG TargetSize,
    _Out_ PULONG TargetLength)
{
    PUCHAR End = Source + SourceLength;
    ULONG Length = 0;

    *TargetLength = 0;
    if (Depth > 8)
        return STATUS_ACPI_INVALID_DATA;

    while (Source < End)
    {
        PACPI_METHOD_ARGUMENT Argument = (PACPI_METHOD_ARGUMENT)Source;
        PACPI_METHOD_ARGUMENT Out;
        ULONG ArgumentLength;
        ULONG OutLength;
        ULONG64 Value;
        NTSTATUS Status;

        if (Source + FIELD_OFFSET(ACPI_METHOD_ARGUMENT, Data) > End)
            return STATUS_ACPI_INVALID_DATA;
        ArgumentLength = ACPI_METHOD_ARGUMENT_LENGTH(Argument->DataLength);
        if (ArgumentLength > (ULONG)(End - Source))
            return STATUS_ACPI_INVALID_DATA;

        Out = Target != NULL ? (PACPI_METHOD_ARGUMENT)(Target + Length) : NULL;
        if (Argument->Type == ACPI_METHOD_ARGUMENT_INTEGER)
        {
            if (Argument->DataLength != sizeof(ULONG) && Argument->DataLength != sizeof(ULONG64))
                return STATUS_ACPI_INVALID_DATA;
            Value = 0;
            RtlCopyMemory(&Value, Argument->Data, Argument->DataLength);
            if (Value > MAXULONG)
                return STATUS_ACPI_INVALID_DATA;
            OutLength = ACPI_METHOD_ARGUMENT_LENGTH(sizeof(ULONG));
            if (Target != NULL && Length + OutLength <= TargetSize)
            {
                Out->Type = ACPI_METHOD_ARGUMENT_INTEGER;
                Out->DataLength = sizeof(ULONG);
                Out->Argument = (ULONG)Value;
            }
        }
        else if (Argument->Type == ACPI_METHOD_ARGUMENT_PACKAGE)
        {
            ULONG Inner;
            BOOLEAN Fits = Target != NULL && Length + FIELD_OFFSET(ACPI_METHOD_ARGUMENT, Data) <= TargetSize;

            Status = SdBusNarrowAcpiArguments(Argument->Data, Argument->DataLength, Depth + 1,
                                              Fits ? Out->Data : NULL,
                                              Fits ? TargetSize - Length - FIELD_OFFSET(ACPI_METHOD_ARGUMENT, Data) : 0,
                                              &Inner);
            if (!NT_SUCCESS(Status))
                return Status;
            if (Inner > MAXUSHORT)
                return STATUS_ACPI_INVALID_DATA;
            OutLength = ACPI_METHOD_ARGUMENT_LENGTH(Inner);
            if (Fits && Length + OutLength <= TargetSize)
            {
                Out->Type = ACPI_METHOD_ARGUMENT_PACKAGE;
                Out->DataLength = (USHORT)Inner;
            }
        }
        else
        {
            OutLength = ArgumentLength;
            if (Target != NULL && Length + OutLength <= TargetSize)
                RtlCopyMemory(Out, Argument, ArgumentLength);
        }

        Length += OutLength;
        Source += ArgumentLength;
    }

    *TargetLength = Length;
    return STATUS_SUCCESS;
}

NTSTATUS
SdBusPdoEvaluateAcpiMethod(
    _In_ PPDO_EXTENSION PdoExtension,
    _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION IoStack = IoGetCurrentIrpStackLocation(Irp);
    PACPI_EVAL_INPUT_BUFFER Input = Irp->AssociatedIrp.SystemBuffer;
    ACPI_EVAL_INPUT_BUFFER_EX Method;
    CHAR Companion[128];
    PACPI_EVAL_OUTPUT_BUFFER Extended = NULL;
    PACPI_EVAL_OUTPUT_BUFFER Output = Irp->AssociatedIrp.SystemBuffer;
    ULONG OutputSize = IoStack->Parameters.DeviceIoControl.OutputBufferLength;
    ULONG ExtendedSize;
    ULONG Narrowed = 0;
    ULONG_PTR Information = 0;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(PdoExtension->FdoExtension != NULL);

    if (Input == NULL ||
        IoStack->Parameters.DeviceIoControl.InputBufferLength < sizeof(ACPI_EVAL_INPUT_BUFFER) ||
        Input->Signature != ACPI_EVAL_INPUT_BUFFER_SIGNATURE)
    {
        return STATUS_INVALID_PARAMETER;
    }

    Status = IoAcquireRemoveLock(&PdoExtension->RemoveLock, Irp);
    if (!NT_SUCCESS(Status))
        return Status;

    /* TODO: SD hosts with more than one slot; these hosts expose slot 0 only */
    if (!SdBusFindAcpiCompanion(PdoExtension->FdoExtension, PdoExtension->FunctionNumber,
                                Companion, sizeof(Companion)))
    {
        Status = STATUS_NOT_FOUND;
    }
    else
    {
        RtlZeroMemory(&Method, sizeof(Method));
        Method.Signature = ACPI_EVAL_INPUT_BUFFER_SIGNATURE_EX;
        Status = RtlStringCbPrintfA(Method.MethodName, sizeof(Method.MethodName), "%s.%.4s",
                                    Companion, (PCSTR)Input->MethodName);
        ExtendedSize = 2 * OutputSize + PAGE_SIZE;
        if (NT_SUCCESS(Status))
        {
            Extended = ExAllocatePoolWithTag(PagedPool, ExtendedSize, TAG_SDBUS);
            if (Extended == NULL)
                Status = STATUS_INSUFFICIENT_RESOURCES;
        }
        if (NT_SUCCESS(Status))
        {
            Status = SdBusAcpiRequest(PdoExtension->FdoExtension, IOCTL_ACPI_EVAL_METHOD_EX, &Method,
                                      sizeof(Method), Extended, ExtendedSize, &Information);
            if (NT_SUCCESS(Status) &&
                (Information < FIELD_OFFSET(ACPI_EVAL_OUTPUT_BUFFER, Argument) ||
                 Extended->Signature != ACPI_EVAL_OUTPUT_BUFFER_SIGNATURE ||
                 Extended->Length > Information || Extended->Length < FIELD_OFFSET(ACPI_EVAL_OUTPUT_BUFFER, Argument)))
            {
                Status = STATUS_ACPI_INVALID_DATA;
            }
        }
        Information = 0;
        if (NT_SUCCESS(Status))
        {
            ULONG ArgumentSpace = OutputSize > FIELD_OFFSET(ACPI_EVAL_OUTPUT_BUFFER, Argument) ?
                                      OutputSize - FIELD_OFFSET(ACPI_EVAL_OUTPUT_BUFFER, Argument) : 0;
            UCHAR Header[FIELD_OFFSET(ACPI_EVAL_OUTPUT_BUFFER, Argument)];

            RtlCopyMemory(Header, Extended, sizeof(Header));
            Status = SdBusNarrowAcpiArguments((PUCHAR)Extended->Argument,
                                              Extended->Length - FIELD_OFFSET(ACPI_EVAL_OUTPUT_BUFFER, Argument), 0,
                                              NULL, 0, &Narrowed);
            if (NT_SUCCESS(Status) && OutputSize >= FIELD_OFFSET(ACPI_EVAL_OUTPUT_BUFFER, Argument))
            {
                Output->Signature = ACPI_EVAL_OUTPUT_BUFFER_SIGNATURE;
                Output->Length = FIELD_OFFSET(ACPI_EVAL_OUTPUT_BUFFER, Argument) + Narrowed;
                Output->Count = ((PACPI_EVAL_OUTPUT_BUFFER)Header)->Count;
                if (Narrowed <= ArgumentSpace)
                {
                    RtlZeroMemory(Output->Argument, Narrowed);
                    Status = SdBusNarrowAcpiArguments((PUCHAR)Extended->Argument,
                                                      Extended->Length -
                                                          FIELD_OFFSET(ACPI_EVAL_OUTPUT_BUFFER, Argument),
                                                      0, (PUCHAR)Output->Argument, ArgumentSpace, &Narrowed);
                    Information = Output->Length;
                }
                else
                {
                    Status = STATUS_BUFFER_OVERFLOW;
                    Information = FIELD_OFFSET(ACPI_EVAL_OUTPUT_BUFFER, Argument);
                }
            }
            else if (NT_SUCCESS(Status))
            {
                Status = STATUS_BUFFER_TOO_SMALL;
            }
        }
        if (Extended != NULL)
            ExFreePoolWithTag(Extended, TAG_SDBUS);
    }

    IoReleaseRemoveLock(&PdoExtension->RemoveLock, Irp);
    ASSERT(Information <= OutputSize);
    Irp->IoStatus.Information = Information;
    return Status;
}
