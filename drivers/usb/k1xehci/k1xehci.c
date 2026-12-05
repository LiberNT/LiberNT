/*
 * PROJECT:     LiberNT SpacemiT K1 EHCI Filter Driver
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Clock, reset, transceiver and VBUS of the SpacemiT K1 USB 2.0 host controllers
 * COPYRIGHT:   Copyright 2026 Matt Coburn <matt@coburntechsolutions.com.au>
 */

#include <ntddk.h>

#define NDEBUG
#include <debug.h>

DRIVER_INITIALIZE DriverEntry;

#define K1XEHCI_APMU_BASE               0xD4282800ULL
#define K1XEHCI_APMU_SIZE               0x400
#define K1XEHCI_APMU_USB                0x05C
#define K1XEHCI_APMU_VBUS_DRIVE         (1UL << 21)

#define K1XEHCI_PHY_SIZE                0x200
#define K1XEHCI_PHY_CONTROL             0x004
#define K1XEHCI_PHY_CONTROL_PLL_READY   (1UL << 0)
#define K1XEHCI_PHY_CONTROL_RUN         0x60EFUL
#define K1XEHCI_PHY_HOST                0x010
#define K1XEHCI_PHY_HOST_DISCONNECT     (1UL << 2)
#define K1XEHCI_PHY_PATH                0x018
#define K1XEHCI_PHY_PATH_HS_SERIAL      (1UL << 0)
#define K1XEHCI_PHY_HSTX                0x034
#define K1XEHCI_PHY_HSTX_HW_CONTROL     0x1CUL
#define K1XEHCI_PHY_ANALOG              0x0A4
#define K1XEHCI_PHY_ANALOG_ISEL_MASK    0xFUL
#define K1XEHCI_PHY_ANALOG_ISEL_15      0xCUL
#define K1XEHCI_PHY_ANALOG_IREG         (1UL << 4)

#define K1XEHCI_GPIO_BASE               0xD4019000ULL
#define K1XEHCI_GPIO_SIZE               0x800
#define K1XEHCI_GPIO_COUNT              128
#define K1XEHCI_GPIO_LEVEL              0x000
#define K1XEHCI_GPIO_SET                0x018
#define K1XEHCI_GPIO_CLEAR              0x024
#define K1XEHCI_GPIO_SET_OUTPUT         0x054
#define K1XEHCI_GPIO_ACTIVE_LOW         (1UL << 0)

#define K1XEHCI_CLOCK_SETTLE_US         150
#define K1XEHCI_PLL_TIMEOUT_US          50000
#define K1XEHCI_PLL_POLL_US             50

typedef struct _K1XEHCI_PORT
{
    ULONG64 CoreBase;
    ULONG Clock;
    ULONG Reset;
    ULONG64 PhyBase;
    ULONG VbusControl;
} K1XEHCI_PORT, *PK1XEHCI_PORT;

typedef const K1XEHCI_PORT *PCK1XEHCI_PORT;

static FAST_MUTEX K1EhciApmuLock;

static const K1XEHCI_PORT K1EhciPorts[] =
{
    { 0xC0900100ULL, 1UL << 1, 1UL << 0, 0xC0940000ULL, 0 },
    { 0xC0980100ULL, 1UL << 5, 1UL << 4, 0xC09C0000ULL, 0x3C4 },
};

typedef struct _K1XEHCI_DEVICE
{
    PDEVICE_OBJECT Self;
    PDEVICE_OBJECT Lower;
    PDEVICE_OBJECT Physical;
} K1XEHCI_DEVICE, *PK1XEHCI_DEVICE;

static
ULONG
K1EhciRead(
    _In_ PUCHAR Base,
    _In_ ULONG Offset)
{
    return READ_REGISTER_ULONG((PULONG)(Base + Offset));
}

static
VOID
K1EhciWrite(
    _In_ PUCHAR Base,
    _In_ ULONG Offset,
    _In_ ULONG Value)
{
    WRITE_REGISTER_ULONG((PULONG)(Base + Offset), Value);
}

static
VOID
K1EhciUpdate(
    _In_ PUCHAR Base,
    _In_ ULONG Offset,
    _In_ ULONG Mask,
    _In_ ULONG Value)
{
    ASSERT((Value & ~Mask) == 0);
    K1EhciWrite(Base, Offset, (K1EhciRead(Base, Offset) & ~Mask) | Value);
}

static
PUCHAR
K1EhciMap(
    _In_ ULONG64 Base,
    _In_ SIZE_T Size)
{
    PHYSICAL_ADDRESS Address;

    Address.QuadPart = (LONGLONG)Base;
    return MmMapIoSpace(Address, Size, MmNonCached);
}

static
ULONG
K1EhciReadBigEndian(
    _In_reads_bytes_(sizeof(ULONG)) const UCHAR *Bytes)
{
    return ((ULONG)Bytes[0] << 24) | ((ULONG)Bytes[1] << 16) | ((ULONG)Bytes[2] << 8) | Bytes[3];
}

static
PCK1XEHCI_PORT
K1EhciFindPort(
    _In_opt_ PCM_RESOURCE_LIST Resources)
{
    PCM_PARTIAL_RESOURCE_LIST List;
    ULONG Index;
    ULONG Port;

    if (!Resources || Resources->Count == 0)
        return NULL;

    List = &Resources->List[0].PartialResourceList;
    for (Index = 0; Index < List->Count; Index++)
    {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor = &List->PartialDescriptors[Index];

        if (Descriptor->Type != CmResourceTypeMemory)
            continue;

        for (Port = 0; Port < RTL_NUMBER_OF(K1EhciPorts); Port++)
        {
            if ((ULONG64)Descriptor->u.Memory.Start.QuadPart == K1EhciPorts[Port].CoreBase)
                return &K1EhciPorts[Port];
        }

        return NULL;
    }

    return NULL;
}

static
BOOLEAN
K1EhciReadVbusGpio(
    _In_ PDEVICE_OBJECT Physical,
    _Out_ PULONG Number,
    _Out_ PBOOLEAN ActiveLow)
{
    ULONG Storage[(FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + 4 * sizeof(ULONG) - 1) / sizeof(ULONG)];
    PKEY_VALUE_PARTIAL_INFORMATION Information = (PKEY_VALUE_PARTIAL_INFORMATION)Storage;
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"vbus-gpios");
    HANDLE Parameters;
    ULONG Length;
    NTSTATUS Status;

    PAGED_CODE();

    *Number = 0;
    *ActiveLow = FALSE;

    if (!NT_SUCCESS(IoOpenDeviceRegistryKey(Physical, PLUGPLAY_REGKEY_DEVICE, KEY_READ, &Parameters)))
        return FALSE;

    Status = ZwQueryValueKey(Parameters, &Name, KeyValuePartialInformation, Information, sizeof(Storage), &Length);
    ZwClose(Parameters);

    if (!NT_SUCCESS(Status) || Information->DataLength != 3 * sizeof(ULONG))
        return FALSE;

    *Number = K1EhciReadBigEndian(Information->Data + sizeof(ULONG));
    *ActiveLow = (K1EhciReadBigEndian(Information->Data + 2 * sizeof(ULONG)) & K1XEHCI_GPIO_ACTIVE_LOW) != 0;
    return *Number < K1XEHCI_GPIO_COUNT;
}

static
NTSTATUS
K1EhciDriveVbusGpio(
    _In_ ULONG Number,
    _In_ BOOLEAN ActiveLow,
    _Out_ PBOOLEAN Level)
{
    static const ULONG Banks[] = { 0x000, 0x004, 0x008, 0x100 };
    PUCHAR Gpio;
    PUCHAR Bank;
    ULONG Bit;

    ASSERT(Number < K1XEHCI_GPIO_COUNT);
    C_ASSERT(RTL_NUMBER_OF(Banks) * 32 == K1XEHCI_GPIO_COUNT);

    Gpio = K1EhciMap(K1XEHCI_GPIO_BASE, K1XEHCI_GPIO_SIZE);
    if (!Gpio)
        return STATUS_INSUFFICIENT_RESOURCES;

    Bank = Gpio + Banks[Number / 32];
    Bit = 1UL << (Number % 32);
    K1EhciWrite(Bank, ActiveLow ? K1XEHCI_GPIO_CLEAR : K1XEHCI_GPIO_SET, Bit);
    K1EhciWrite(Bank, K1XEHCI_GPIO_SET_OUTPUT, Bit);
    *Level = (K1EhciRead(Bank, K1XEHCI_GPIO_LEVEL) & Bit) != 0;

    MmUnmapIoSpace(Gpio, K1XEHCI_GPIO_SIZE);
    return STATUS_SUCCESS;
}

static
NTSTATUS
K1EhciStartPhy(
    _In_ PUCHAR Phy)
{
    ULONG Waited;

    for (Waited = 0; Waited < K1XEHCI_PLL_TIMEOUT_US; Waited += K1XEHCI_PLL_POLL_US)
    {
        if (K1EhciRead(Phy, K1XEHCI_PHY_CONTROL) & K1XEHCI_PHY_CONTROL_PLL_READY)
            break;

        KeStallExecutionProcessor(K1XEHCI_PLL_POLL_US);
    }

    if (!(K1EhciRead(Phy, K1XEHCI_PHY_CONTROL) & K1XEHCI_PHY_CONTROL_PLL_READY))
        return STATUS_IO_TIMEOUT;

    K1EhciWrite(Phy, K1XEHCI_PHY_CONTROL, K1XEHCI_PHY_CONTROL_RUN);
    K1EhciWrite(Phy, K1XEHCI_PHY_HSTX, K1XEHCI_PHY_HSTX_HW_CONTROL);
    K1EhciUpdate(Phy,
                 K1XEHCI_PHY_ANALOG,
                 K1XEHCI_PHY_ANALOG_ISEL_MASK | K1XEHCI_PHY_ANALOG_IREG,
                 K1XEHCI_PHY_ANALOG_ISEL_15 | K1XEHCI_PHY_ANALOG_IREG);
    K1EhciUpdate(Phy, K1XEHCI_PHY_PATH, K1XEHCI_PHY_PATH_HS_SERIAL, 0);
    K1EhciUpdate(Phy, K1XEHCI_PHY_HOST, K1XEHCI_PHY_HOST_DISCONNECT, K1XEHCI_PHY_HOST_DISCONNECT);

    ASSERT(K1EhciRead(Phy, K1XEHCI_PHY_CONTROL) & K1XEHCI_PHY_CONTROL_PLL_READY);
    return STATUS_SUCCESS;
}

static
NTSTATUS
K1EhciPowerUp(
    _In_ PK1XEHCI_DEVICE Device,
    _In_ PCK1XEHCI_PORT Port)
{
    PUCHAR Apmu;
    PUCHAR Phy;
    ULONG VbusGpio;
    BOOLEAN VbusActiveLow;
    BOOLEAN VbusLevel = FALSE;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Port >= &K1EhciPorts[0] && Port < &K1EhciPorts[RTL_NUMBER_OF(K1EhciPorts)]);

    Apmu = K1EhciMap(K1XEHCI_APMU_BASE, K1XEHCI_APMU_SIZE);
    Phy = K1EhciMap(Port->PhyBase, K1XEHCI_PHY_SIZE);
    if (!Apmu || !Phy)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Done;
    }

    ExAcquireFastMutex(&K1EhciApmuLock);
    K1EhciUpdate(Apmu, K1XEHCI_APMU_USB, Port->Clock, Port->Clock);
    K1EhciUpdate(Apmu, K1XEHCI_APMU_USB, Port->Reset, Port->Reset);
    ExReleaseFastMutex(&K1EhciApmuLock);
    KeStallExecutionProcessor(K1XEHCI_CLOCK_SETTLE_US);

    Status = K1EhciStartPhy(Phy);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("K1XEHCI: transceiver PLL of %I64x not ready, control 0x%08lx\n",
                Port->CoreBase,
                K1EhciRead(Phy, K1XEHCI_PHY_CONTROL));
        goto Done;
    }

    if (Port->VbusControl)
    {
        ExAcquireFastMutex(&K1EhciApmuLock);
        K1EhciUpdate(Apmu, Port->VbusControl, K1XEHCI_APMU_VBUS_DRIVE, K1XEHCI_APMU_VBUS_DRIVE);
        ExReleaseFastMutex(&K1EhciApmuLock);
    }

    if (K1EhciReadVbusGpio(Device->Physical, &VbusGpio, &VbusActiveLow))
    {
        Status = K1EhciDriveVbusGpio(VbusGpio, VbusActiveLow, &VbusLevel);
        if (!NT_SUCCESS(Status))
            goto Done;
    }
    else
    {
        VbusGpio = MAXULONG;
    }

    ASSERT((K1EhciRead(Apmu, K1XEHCI_APMU_USB) & (Port->Clock | Port->Reset)) == (Port->Clock | Port->Reset));
    if (VbusGpio != MAXULONG)
        DPRINT1("K1XEHCI: USB 2.0 controller %I64x powered, VBUS on GPIO %lu, which reads %u\n",
                Port->CoreBase, VbusGpio, VbusLevel);
    else
        DPRINT1("K1XEHCI: USB 2.0 controller %I64x powered\n", Port->CoreBase);

Done:
    if (Phy)
        MmUnmapIoSpace(Phy, K1XEHCI_PHY_SIZE);
    if (Apmu)
        MmUnmapIoSpace(Apmu, K1XEHCI_APMU_SIZE);
    return Status;
}

static
NTSTATUS
NTAPI
K1EhciPnp(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PK1XEHCI_DEVICE Device = DeviceObject->DeviceExtension;
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status;

    ASSERT(Device->Self == DeviceObject);
    ASSERT(Device->Lower != NULL);

    if (Stack->MinorFunction == IRP_MN_START_DEVICE)
    {
        PCK1XEHCI_PORT Port;

        ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

        Status = IoForwardIrpSynchronously(Device->Lower, Irp) ? Irp->IoStatus.Status : STATUS_UNSUCCESSFUL;

        if (NT_SUCCESS(Status))
        {
            Port = K1EhciFindPort(Stack->Parameters.StartDevice.AllocatedResourcesTranslated);

            if (Port)
            {
                Status = K1EhciPowerUp(Device, Port);
                if (!NT_SUCCESS(Status))
                    DPRINT1("K1XEHCI: start failed 0x%08lx\n", Status);
            }
            else
            {
                DPRINT1("K1XEHCI: not a K1 USB 2.0 controller, passing the start through\n");
            }
        }

        Irp->IoStatus.Status = Status;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return Status;
    }
    else if (Stack->MinorFunction == IRP_MN_REMOVE_DEVICE)
    {
        PDEVICE_OBJECT Lower = Device->Lower;

        IoSkipCurrentIrpStackLocation(Irp);
        Status = IoCallDriver(Lower, Irp);
        IoDetachDevice(Lower);
        IoDeleteDevice(DeviceObject);
        return Status;
    }

    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(Device->Lower, Irp);
}

static
NTSTATUS
NTAPI
K1EhciPass(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PK1XEHCI_DEVICE Device = DeviceObject->DeviceExtension;

    ASSERT(Device->Lower != NULL);
    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(Device->Lower, Irp);
}

static
NTSTATUS
NTAPI
K1EhciPower(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PK1XEHCI_DEVICE Device = DeviceObject->DeviceExtension;

    ASSERT(Device->Lower != NULL);
    PoStartNextPowerIrp(Irp);
    IoSkipCurrentIrpStackLocation(Irp);
    return PoCallDriver(Device->Lower, Irp);
}

static
NTSTATUS
NTAPI
K1EhciAddDevice(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PDEVICE_OBJECT PhysicalDeviceObject)
{
    PDEVICE_OBJECT DeviceObject;
    PK1XEHCI_DEVICE Device;
    NTSTATUS Status;

    PAGED_CODE();

    Status = IoCreateDevice(DriverObject,
                            sizeof(K1XEHCI_DEVICE),
                            NULL,
                            FILE_DEVICE_CONTROLLER,
                            FILE_DEVICE_SECURE_OPEN,
                            FALSE,
                            &DeviceObject);
    if (!NT_SUCCESS(Status))
        return Status;

    Device = DeviceObject->DeviceExtension;
    RtlZeroMemory(Device, sizeof(*Device));
    Device->Self = DeviceObject;
    Device->Physical = PhysicalDeviceObject;

    Status = IoAttachDeviceToDeviceStackSafe(DeviceObject, PhysicalDeviceObject, &Device->Lower);
    if (!NT_SUCCESS(Status))
    {
        IoDeleteDevice(DeviceObject);
        return Status;
    }

    ASSERT(Device->Lower != NULL);
    DeviceObject->Flags |= Device->Lower->Flags & (DO_BUFFERED_IO | DO_DIRECT_IO | DO_POWER_PAGABLE);
    DeviceObject->DeviceType = Device->Lower->DeviceType;
    DeviceObject->Characteristics = Device->Lower->Characteristics;
    DeviceObject->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    ULONG Index;

    UNREFERENCED_PARAMETER(RegistryPath);

    ExInitializeFastMutex(&K1EhciApmuLock);

    for (Index = 0; Index <= IRP_MJ_MAXIMUM_FUNCTION; Index++)
        DriverObject->MajorFunction[Index] = K1EhciPass;

    DriverObject->MajorFunction[IRP_MJ_PNP] = K1EhciPnp;
    DriverObject->MajorFunction[IRP_MJ_POWER] = K1EhciPower;
    DriverObject->DriverExtension->AddDevice = K1EhciAddDevice;
    return STATUS_SUCCESS;
}
