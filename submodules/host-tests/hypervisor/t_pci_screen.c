/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     This system leaves the screen in the memory of a device before a virtual machine gets the device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>
#include <hostrt.h>

/* The engine defines these names as Windows does, the C library of the host its own way */
#define int64_t hv_int64_t
#define uint64_t hv_uint64_t
#define u_int64_t hv_u_int64_t
#define uintmax_t hv_uintmax_t
#define u_long hv_u_long
#define register_t hv_register_t
#define ffs hv_ffs
#include "ntos/hypervisor/hvpci.c"
#undef printf

#define SCREEN_BAR 0xE0000000ULL

/* The engine's memset and memcpy are the kernel's */
void *HvpMemset(void *To, int Value, size_t Length) { return __builtin_memset(To, Value, Length); }
void *HvpMemcpy(void *To, const void *From, size_t Length) { return __builtin_memcpy(To, From, Length); }

static struct vm Vm;
static PHV_PCI_DEVICE Device;
static ULONG Steps, GivenUp, GivenUpAt, ResetAt, AttachedAt, Resets;
static ULONG64 Addresses[HV_PCI_BARS], Lengths[HV_PCI_BARS];
static NTSTATUS ScreenStatus;

NTSTATUS NTAPI InbvGiveUpScreenMemory(ULONG64 Address, ULONG64 Length)
{
    HOST_CHECK(GivenUp < HV_PCI_BARS);
    Addresses[GivenUp] = Address;
    Lengths[GivenUp++] = Length;
    if (Address != SCREEN_BAR)
        return STATUS_SUCCESS;
    GivenUpAt = ++Steps;
    return ScreenStatus;
}

int HvpAttachGuestMemory(struct vm *vm)
{
    return STATUS_SUCCESS;
}

static ULONG NTAPI GetBusData(PVOID Context, ULONG Type, PVOID Buffer, ULONG Offset, ULONG Length)
{
    RtlZeroMemory(Buffer, Length);
    return Length;
}

static ULONG NTAPI SetBusData(PVOID Context, ULONG Type, PVOID Buffer, ULONG Offset, ULONG Length)
{
    return Length;
}

static NTSTATUS NTAPI Reset(PVOID Context, DEVICE_RESET_TYPE Type, ULONG Flags, PVOID Parameters)
{
    ResetAt = ++Steps;
    Resets++;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI Connect(PVOID Context, PHV_PCI_MESSAGE_ROUTINE Routine, PVOID RoutineContext, PIO_INTERRUPT_MESSAGE_INFO *Info)
{
    return STATUS_NOT_SUPPORTED;
}

static NTSTATUS CreateDmaDevice(PDEVICE_OBJECT Pdo, PIOMMU_DEVICE_CREATION_CONFIGURATION Configuration, PIOMMU_DMA_DEVICE *DmaDevice)
{
    static int Object;

    *DmaDevice = (PIOMMU_DMA_DEVICE)&Object;
    return STATUS_SUCCESS;
}

static NTSTATUS AttachDevice(PIOMMU_DMA_DOMAIN Domain, PIOMMU_DMA_DEVICE DmaDevice)
{
    AttachedAt = ++Steps;
    return STATUS_SUCCESS;
}

static NTSTATUS SetUp(VOID)
{
    static HV_PCI_DEVICE Storage;

    Steps = GivenUp = GivenUpAt = ResetAt = AttachedAt = Resets = 0;
    RtlZeroMemory(&Storage, sizeof(Storage));
    Device = &Storage;
    Device->vm = &Vm;
    Device->Proxy.Bars[0].Address = SCREEN_BAR;
    Device->Proxy.Bars[0].Length = 0x10000000;
    Device->Proxy.Bars[0].Flags = HV_PCI_BAR_64BIT | HV_PCI_BAR_PREFETCHABLE;
    Device->Proxy.Bars[2].Address = 0xE000;
    Device->Proxy.Bars[2].Length = 0x100;
    Device->Proxy.Bars[2].Flags = HV_PCI_BAR_IO;
    Device->Proxy.Bars[5].Address = 0xFE400000;
    Device->Proxy.Bars[5].Length = 0x80000;
    Device->Proxy.Bus.GetBusData = GetBusData;
    Device->Proxy.Bus.SetBusData = SetBusData;
    Device->Proxy.Reset.DeviceReset = Reset;
    Device->Proxy.Connect = Connect;
    Vm.Iommu.V2.CreateDevice = CreateDmaDevice;
    Vm.Iommu.V2.AttachDeviceEx = AttachDevice;
    return HvpPciSetUp(&Vm, Device);
}

int main(void)
{
    HOST_CHECK_MSG(SetUp() == STATUS_SUCCESS && Device->Attached, "the device is given to the guest");
    HOST_CHECK_MSG(GivenUp == 2 && Addresses[0] == SCREEN_BAR && Lengths[0] == 0x10000000 && Addresses[1] == 0xFE400000 &&
                   Lengths[1] == 0x80000, "%u ranges are given up, not the two of memory", GivenUp);
    HOST_CHECK_MSG(GivenUpAt == 1 && ResetAt == 2 && AttachedAt == 3, "left at %u, reset at %u, given at %u", GivenUpAt, ResetAt, AttachedAt);

    ScreenStatus = STATUS_INSUFFICIENT_RESOURCES;
    HOST_CHECK_MSG(SetUp() == STATUS_INSUFFICIENT_RESOURCES, "a device whose memory still holds the screen is given away");
    HOST_CHECK_MSG(Resets == 0 && !Device->Attached, "a device that stays with this system is reset");
    return HOST_CHECK_DONE();
}
