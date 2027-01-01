/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Start of memory-mapped serial ports and rejection of an unresponsive UART
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <cfg.h>
#include <initguid.h>
#include <devpkey.h>
#include <ntddser.h>

#define NDEBUG
#include <debug.h>

#define SERIAL_LIST_SIZE (FIELD_OFFSET(CM_RESOURCE_LIST, List[0].PartialResourceList.PartialDescriptors) + \
                          2 * sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR))

static VOID
CheckTransmit(PCWSTR Path)
{
    UNICODE_STRING Name;
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK Io;
    HANDLE Handle;
    SERIAL_BAUD_RATE Baud = {9600};
    CHAR Data[] = "UART";
    NTSTATUS Status;

    RtlInitUnicodeString(&Name, Path);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwCreateFile(&Handle, GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE, &Attributes, &Io, NULL, 0,
                          0, FILE_OPEN, FILE_SYNCHRONOUS_IO_NONALERT, NULL, 0);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    Status = ZwDeviceIoControlFile(Handle, NULL, NULL, NULL, &Io, IOCTL_SERIAL_SET_BAUD_RATE, &Baud, sizeof(Baud), NULL, 0);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Baud.BaudRate = 0;
    Status = ZwDeviceIoControlFile(Handle, NULL, NULL, NULL, &Io, IOCTL_SERIAL_GET_BAUD_RATE, NULL, 0, &Baud, sizeof(Baud));
    ok(Status == STATUS_SUCCESS && Io.Information == sizeof(Baud) && Baud.BaudRate == 9600,
       "baud status %lx rate %lu\n", Status, Baud.BaudRate);
    Status = ZwWriteFile(Handle, NULL, NULL, NULL, &Io, Data, sizeof(Data) - 1, NULL, NULL);
    ok(Status == STATUS_SUCCESS && Io.Information == sizeof(Data) - 1, "write %lx bytes %Iu\n", Status, Io.Information);
    ZwClose(Handle);
}

static BOOLEAN
Resources(PCM_RESOURCE_LIST List, ULONG Size, ULONGLONG Base, ULONG Vector)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR D = List->List->PartialResourceList.PartialDescriptors;

    return Size >= SERIAL_LIST_SIZE &&
           List->Count == 1 && List->List->InterfaceType == PNPBus && List->List->PartialResourceList.Count == 2 &&
           D[0].Type == CmResourceTypeMemory && D[0].ShareDisposition == CmResourceShareDeviceExclusive &&
           D[0].u.Memory.Start.QuadPart == Base && D[0].u.Memory.Length == 8 &&
           D[1].Type == CmResourceTypeInterrupt && D[1].ShareDisposition == CmResourceShareShared &&
           D[1].Flags == CM_RESOURCE_INTERRUPT_LEVEL_SENSITIVE &&
           D[1].u.Interrupt.Level == Vector && D[1].u.Interrupt.Vector == Vector;
}

static VOID
CheckPort(PDEVICE_OBJECT Device, PCWSTR Id, ULONGLONG Base, ULONG Vector, BOOLEAN Empty, BOOLEAN Transmit)
{
    ULONGLONG Buffer[32];
    ULONG Size, Flags = 0, Problem = MAXULONG;
    NTSTATUS Status, Reason = STATUS_SUCCESS;
    DEVPROPTYPE Type;
    WCHAR Path[128] = {0};

    Status = IoGetDeviceProperty(Device, DevicePropertyBootConfiguration, sizeof(Buffer), Buffer, &Size);
    ok(Status == STATUS_SUCCESS && Resources((PVOID)Buffer, Size, Base, Vector), "%ls boot %lx size %lu\n", Id, Status, Size);
    Status = IoGetDevicePropertyData(Device, &DEVPKEY_Device_ProblemCode, 0, 0, sizeof(Problem), &Problem, &Size, &Type);
    ok(Status == STATUS_SUCCESS && Type == DEVPROP_TYPE_UINT32 && Problem == (Empty ? CM_PROB_FAILED_START : 0),
       "%ls problem %lu (%lx)\n", Id, Problem, Status);
    Status = IoGetDevicePropertyData(Device, &DEVPKEY_Device_DevNodeStatus, 0, 0, sizeof(Flags), &Flags, &Size, &Type);
    ok(Status == STATUS_SUCCESS && Type == DEVPROP_TYPE_UINT32 &&
       (Flags & (DN_STARTED | DN_HAS_PROBLEM)) == (Empty ? DN_HAS_PROBLEM : DN_STARTED),
       "%ls flags %lx (%lx)\n", Id, Flags, Status);
    Status = IoGetDevicePropertyData(Device, &DEVPKEY_Device_ProblemStatus, 0, 0, sizeof(Reason), &Reason, &Size, &Type);
    ok(Empty ? Status == STATUS_SUCCESS && Size == sizeof(Reason) && Type == DEVPROP_TYPE_NTSTATUS && Reason == STATUS_NO_SUCH_DEVICE
             : Status == STATUS_OBJECT_NAME_NOT_FOUND, "%ls reason %lx status %lx\n", Id, Reason, Status);
    Status = IoGetDeviceProperty(Device, DevicePropertyAllocatedResources, sizeof(Buffer), Buffer, &Size);
    ok(Status == STATUS_SUCCESS && (Empty ? !Size : Resources((PVOID)Buffer, Size, Base, Vector)),
       "%ls allocation %lx size %lu\n", Id, Status, Size);
    if (Transmit && (Flags & DN_STARTED) && Status == STATUS_SUCCESS && Resources((PVOID)Buffer, Size, Base, Vector))
    {
        Status = IoGetDeviceProperty(Device, DevicePropertyPhysicalDeviceObjectName, sizeof(Path) - sizeof(WCHAR), Path, &Size);
        ok(Status == STATUS_SUCCESS && *Path, "%ls PDO name %lx\n", Id, Status);
        if (Status == STATUS_SUCCESS && *Path)
            CheckTransmit(Path);
    }
}

START_TEST(IoSerialResources)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Driver\\ACPI");
    PDRIVER_OBJECT Driver;
    PDEVICE_OBJECT *List;
    ULONG Count = 0, Bytes, I, Found = 0, Fixtures = 0;
    NTSTATUS Status;

    Status = ObReferenceObjectByName(&Name, OBJ_CASE_INSENSITIVE, NULL, 0, IoDriverObjectType, KernelMode, NULL, (PVOID *)&Driver);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    IoEnumerateDeviceObjectList(Driver, NULL, 0, &Count);
    Bytes = (Count + 16) * sizeof(*List);
    List = (PDEVICE_OBJECT *)ExAllocatePoolWithTag(NonPagedPool, Bytes, 'rSmK');
    Status = List ? IoEnumerateDeviceObjectList(Driver, List, Bytes, &Count) : STATUS_NO_MEMORY;
    ObDereferenceObject(Driver);
    ok_eq_hex(Status, STATUS_SUCCESS);
    for (I = 0; NT_SUCCESS(Status) && I < Count; ++I)
    {
        PDEVICE_OBJECT Device = List[I];
        WCHAR Id[128] = {0};
        DEVPROPTYPE Type;
        ULONG Size;
        ULONGLONG Buffer[32];
        PCM_RESOURCE_LIST Boot = (PVOID)Buffer;
        PCM_PARTIAL_RESOURCE_DESCRIPTOR D = Boot->List->PartialResourceList.PartialDescriptors;

        if ((Device->Flags & DO_BUS_ENUMERATED_DEVICE) &&
            NT_SUCCESS(IoGetDevicePropertyData(Device, &DEVPKEY_Device_InstanceId, 0, 0, sizeof(Id) - sizeof(WCHAR), Id, &Size, &Type)) &&
            Type == DEVPROP_TYPE_STRING && !_wcsnicmp(Id, L"ACPI\\PNP0501\\", 13))
        {
            if (!_wcsicmp(Id + 13, L"UM01") || !_wcsicmp(Id + 13, L"UM02"))
            {
                BOOLEAN Empty = Id[16] == L'2';

                Fixtures |= Empty ? 2 : 1;
                CheckPort(Device, Id, Empty ? 0xcf690000 : 0xcf680000, Empty ? 21 : 20, Empty, !Empty && KmtIsVirtualMachine);
            }
            else if (NT_SUCCESS(IoGetDeviceProperty(Device, DevicePropertyBootConfiguration, sizeof(Buffer), Boot, &Size)) &&
                     Size >= SERIAL_LIST_SIZE &&
                     Boot->Count == 1 && Boot->List->PartialResourceList.Count == 2 && D[0].Type == CmResourceTypeMemory &&
                     D[0].u.Memory.Length == 8 && D[1].Type == CmResourceTypeInterrupt &&
                     D[1].ShareDisposition == CmResourceShareShared && !D[1].Flags)
            {
                ++Found;
                CheckPort(Device, Id, D[0].u.Memory.Start.QuadPart, D[1].u.Interrupt.Vector, FALSE, FALSE);
            }
        }
        ObDereferenceObject(Device);
    }
    if (List)
        ExFreePoolWithTag((PVOID)List, 'rSmK');
    if (!skip(Found || Fixtures, "No memory-mapped UART or IoSerialResources.asl\n") && Fixtures)
        ok_eq_ulong(Fixtures, 3);
}
