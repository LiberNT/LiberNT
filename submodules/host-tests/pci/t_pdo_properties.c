/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Check PCI PDO property snapshots and resource selection
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */
#include "drivers/bus/pci/pci.h"
#include <hostrt.h>

static CM_RESOURCE_LIST Allocated, Boot;
static IO_RESOURCE_REQUIREMENTS_LIST Requirements;
static ULONG BootReads, Actual, NameLength;
static DEVPROPTYPE NameType;
static NTSTATUS AllocationStatus;

static NTSTATUS
ReadResource(PDEVICE_OBJECT Pdo, DEVICE_REGISTRY_PROPERTY Key, ULONG Size, PVOID Buffer, PULONG Length)
{
    PVOID Source;

    if (Key == DevicePropertyAllocatedResources)
    {
        if (AllocationStatus != STATUS_SUCCESS)
            return AllocationStatus;
        Source = &Allocated;
        *Length = Allocated.Count ? sizeof(Allocated) : 0;
    }
    else if (Key == DevicePropertyBootConfiguration)
    {
        BootReads++;
        Source = &Boot;
        *Length = sizeof(Boot);
    }
    else
    {
        Source = &Requirements;
        *Length = sizeof(Requirements);
    }

    if (*Length > Size)
        return STATUS_BUFFER_TOO_SMALL;
    if (*Length)
    {
        RtlCopyMemory(Buffer, Source, *Length);
        *Length = Actual;
    }
    return STATUS_SUCCESS;
}

static NTSTATUS
ReadName(PDEVICE_OBJECT Pdo, const DEVPROPKEY *Key, LCID Locale, ULONG Flags,
         ULONG Size, PVOID Buffer, PULONG Length, DEVPROPTYPE *Type)
{
    *Type = Size ? NameType : DEVPROP_TYPE_STRING;
    *Length = Size ? NameLength : sizeof(L"x");
    if (!Size)
        return STATUS_BUFFER_TOO_SMALL;
    RtlCopyMemory(Buffer, L"x", sizeof(L"x"));
    return STATUS_SUCCESS;
}

#define IoGetDeviceProperty ReadResource
#define IoGetDevicePropertyData ReadName
#include "drivers/bus/pci/pdo.c"

int main(void)
{
    PCI_DEVICE Device = {0};
    PDO_DEVICE_EXTENSION Extension = {0};
    UNICODE_STRING Name;
    PVOID Data;
    NTSTATUS Status;

    Device.Pdo = (PDEVICE_OBJECT)&Device;
    Extension.PciDevice = &Device;
    NameLength = sizeof(L"x");
    NameType = DEVPROP_TYPE_UINT32;
    Status = PciPdoQueryStringProperty(&Extension, &DEVPKEY_Device_Service, NULL, &Name);
    HOST_CHECK(!NT_SUCCESS(Status) && !Name.Buffer);
    if (Name.Buffer)
        ExFreePoolWithTag(Name.Buffer, TAG_PCI);

    Allocated.Count = 1;
    Actual = sizeof(Allocated) - 1;
    Allocated.List[0].PartialResourceList.Count = 1;
    Status = PciPdoQueryResourceProperty(Device.Pdo, DevicePropertyAllocatedResources, &Data);
    HOST_CHECK(!NT_SUCCESS(Status) && !Data);
    if (Data)
        ExFreePoolWithTag(Data, TAG_PCI);
    NameType = DEVPROP_TYPE_STRING;
    NameLength += sizeof(WCHAR);
    Status = PciPdoQueryStringProperty(&Extension, &DEVPKEY_Device_Service, NULL, &Name);
    HOST_CHECK(!NT_SUCCESS(Status) && !Name.Buffer);
    NameLength = sizeof(L"x");
    Status = PciPdoQueryStringProperty(&Extension, &DEVPKEY_Device_Service, NULL, &Name);
    HOST_CHECK(NT_SUCCESS(Status) && Name.Length == sizeof(WCHAR) && Name.Buffer[0] == L'x');
    if (Name.Buffer)
        ExFreePoolWithTag(Name.Buffer, TAG_PCI);

    Actual = sizeof(Allocated);
    Allocated.List[0].PartialResourceList.PartialDescriptors[0].Type = CmResourceTypeInterrupt;
    Allocated.List[0].PartialResourceList.PartialDescriptors[0].Flags = CM_RESOURCE_INTERRUPT_MESSAGE;
    Boot.Count = 1;
    Boot.List[0].PartialResourceList.Count = 1;
    Boot.List[0].PartialResourceList.PartialDescriptors[0].Type = CmResourceTypeInterrupt;
    Status = PciPdoQueryEffectiveResources(Device.Pdo, &Data);
    HOST_CHECK(NT_SUCCESS(Status) && Data && PciPdoResourceListHasMessageInterrupt(Data));
    HOST_CHECK(BootReads == 0);
    if (Data)
        ExFreePoolWithTag(Data, TAG_PCI);

    Allocated.Count = 0;
    Status = PciPdoQueryEffectiveResources(Device.Pdo, &Data);
    HOST_CHECK(NT_SUCCESS(Status) && Data && PciPdoResourceListHasLegacyInterrupt(Data));
    HOST_CHECK(BootReads == 2);
    if (Data)
        ExFreePoolWithTag(Data, TAG_PCI);

    AllocationStatus = STATUS_UNSUCCESSFUL;
    Status = PciPdoQueryEffectiveResources(Device.Pdo, &Data);
    HOST_CHECK(Status == STATUS_UNSUCCESSFUL && !Data && BootReads == 2);
    AllocationStatus = STATUS_SUCCESS;
    Allocated.Count = 1;
    Allocated.List[0].PartialResourceList.Count = MAXULONG;
    HOST_CHECK(!PciPdoValidResourceProperty(DevicePropertyAllocatedResources, &Allocated, sizeof(Allocated)));
    Allocated.List[0].PartialResourceList.Count = 1;
    Allocated.List[0].PartialResourceList.PartialDescriptors[0].Type = CmResourceTypeDeviceSpecific;
    Allocated.List[0].PartialResourceList.PartialDescriptors[0].u.DeviceSpecificData.DataSize = MAXULONG;
    HOST_CHECK(!PciPdoValidResourceProperty(DevicePropertyAllocatedResources, &Allocated, sizeof(Allocated)));

    Requirements.ListSize = sizeof(Requirements);
    Requirements.AlternativeLists = 1;
    Requirements.List[0].Count = 1;
    HOST_CHECK(PciPdoValidResourceProperty(DevicePropertyResourceRequirements, &Requirements, sizeof(Requirements)));
    Requirements.List[0].Count = MAXULONG;
    HOST_CHECK(!PciPdoValidResourceProperty(DevicePropertyResourceRequirements, &Requirements, sizeof(Requirements)));
    Requirements.List[0].Count = 1;
    Requirements.AlternativeLists = 2;
    HOST_CHECK(!PciPdoValidResourceProperty(DevicePropertyResourceRequirements, &Requirements, sizeof(Requirements)));
    return HOST_CHECK_DONE();
}
