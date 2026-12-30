/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The HD Audio bus reports a firmware audio table only when the answer names one
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/wdm/audio/hdaudbus/nhlt.cpp"
#include <hostrt.h>
#include <hostwdf.h>

#define DEVICE ((WDFDEVICE)(ULONG_PTR)0x40)
#define TARGET ((WDFIOTARGET)(ULONG_PTR)0x44)

typedef struct _TEST_MEMORY
{
    size_t Size;
    ULONG Deleted;
    UCHAR Data[512];
} TEST_MEMORY;

static UCHAR Answer[256];
static TEST_MEMORY Memories[2];
static ULONG MemoryCount, Sent;

static NTSTATUS TestCreateMemory(PWDF_DRIVER_GLOBALS, PWDF_OBJECT_ATTRIBUTES, POOL_TYPE, ULONG, size_t Size, WDFMEMORY *Memory,
                                 PVOID *Buffer)
{
    TEST_MEMORY *New = &Memories[MemoryCount++];

    if (MemoryCount > RTL_NUMBER_OF(Memories) || Size == 0 || Size > sizeof(New->Data))
        HostFail("memory %u of %zu bytes is asked for", (unsigned)MemoryCount, Size);
    New->Size = Size;
    New->Deleted = 0;
    *Memory = (WDFMEMORY)New;
    if (Buffer != NULL)
        *Buffer = New->Data;
    return STATUS_SUCCESS;
}

static PVOID TestGetBuffer(PWDF_DRIVER_GLOBALS, WDFMEMORY Memory, size_t *Size)
{
    TEST_MEMORY *Asked = (TEST_MEMORY *)Memory;

    if (Size != NULL)
        *Size = Asked->Size;
    return Asked->Data;
}

static VOID TestDeleteObject(PWDF_DRIVER_GLOBALS, WDFOBJECT Object)
{
    ((TEST_MEMORY *)Object)->Deleted++;
}

static WDFIOTARGET TestGetTarget(PWDF_DRIVER_GLOBALS, WDFDEVICE Device)
{
    HOST_CHECK(Device == DEVICE);
    return TARGET;
}

/* The firmware: the length first, then the whole answer to the question where the table is */
static NTSTATUS TestSendIoctl(PWDF_DRIVER_GLOBALS, WDFIOTARGET Target, WDFREQUEST, ULONG Code, PWDF_MEMORY_DESCRIPTOR Input,
                              PWDF_MEMORY_DESCRIPTOR Output, PWDF_REQUEST_SEND_OPTIONS, PULONG_PTR Returned)
{
    PACPI_EVAL_INPUT_BUFFER_COMPLEX_EX Question =
        (PACPI_EVAL_INPUT_BUFFER_COMPLEX_EX)((TEST_MEMORY *)Input->u.HandleType.Memory)->Data;
    PACPI_METHOD_ARGUMENT Function = ACPI_METHOD_NEXT_ARGUMENT(ACPI_METHOD_NEXT_ARGUMENT(Question->Argument));

    HOST_CHECK(Target == TARGET && Code == IOCTL_ACPI_EVAL_METHOD_EX);
    HOST_CHECK(Question->ArgumentCount == 4 && !strcmp(Question->MethodName, "_DSM") && Function->Argument == NHLTMemoryAddress);
    Sent++;
    if (Output->Type == WdfMemoryDescriptorTypeBuffer)
    {
        memcpy(Output->u.BufferType.Buffer, Answer, Output->u.BufferType.Length);
        *Returned = Output->u.BufferType.Length;
        return STATUS_BUFFER_OVERFLOW;
    }
    HOST_CHECK(((TEST_MEMORY *)Output->u.HandleType.Memory)->Size == sizeof(Answer));
    memcpy(((TEST_MEMORY *)Output->u.HandleType.Memory)->Data, Answer, sizeof(Answer));
    *Returned = sizeof(Answer);
    return STATUS_SUCCESS;
}

static const UINT64 Address = 0x7F123000, Size = 0x1C00;

static AML_RESOURCE_ADDRESS64 *Give(ULONG Count, USHORT Length)
{
    PACPI_EVAL_OUTPUT_BUFFER Buffer = (PACPI_EVAL_OUTPUT_BUFFER)Answer;
    AML_RESOURCE_ADDRESS64 *Descriptor = (AML_RESOURCE_ADDRESS64 *)Buffer->Argument[0].Data;

    RtlZeroMemory(Answer, sizeof(Answer));
    Buffer->Signature = ACPI_EVAL_OUTPUT_BUFFER_SIGNATURE;
    Buffer->Length = sizeof(Answer);
    Buffer->Count = Count;
    Buffer->Argument[0].Type = ACPI_METHOD_ARGUMENT_BUFFER;
    Buffer->Argument[0].DataLength = Length;
    Descriptor->DescriptorType = ACPI_RESOURCE_NAME_ADDRESS64;
    Descriptor->ResourceLength = sizeof(*Descriptor) - 3;
    Descriptor->Minimum = Address;
    Descriptor->AddressLength = Size;
    return Descriptor;
}

static VOID Check(const char *What, BOOLEAN Table)
{
    UINT64 FoundAddress = 0x55, FoundSize = 0x55;
    NTSTATUS Status;

    MemoryCount = Sent = 0;
    Status = NHLTQueryTableAddress(DEVICE, &FoundAddress, &FoundSize);
    HOST_CHECK_MSG((NT_SUCCESS(Status) ? TRUE : FALSE) == Table, "%s: status %#x", What, (unsigned)Status);
    HOST_CHECK_MSG(!Table || (FoundAddress == Address && FoundSize == Size), "%s: table %#llx, %#llx bytes", What,
                   (unsigned long long)FoundAddress, (unsigned long long)FoundSize);
    HOST_CHECK(Sent == 2 && MemoryCount == 2);
    HOST_CHECK_MSG(Memories[0].Deleted == 1, "%s: the question is deleted %u times", What, (unsigned)Memories[0].Deleted);
    HOST_CHECK_MSG(Memories[1].Deleted == 1, "%s: the answer is deleted %u times", What, (unsigned)Memories[1].Deleted);
}

int main()
{
    AML_RESOURCE_ADDRESS64 *Descriptor;
    USHORT Length;

    HostWdfSet(WdfMemoryCreate, TestCreateMemory);
    HostWdfSet(WdfMemoryGetBuffer, TestGetBuffer);
    HostWdfSet(WdfObjectDelete, TestDeleteObject);
    HostWdfSet(WdfDeviceGetIoTarget, TestGetTarget);
    HostWdfSet(WdfIoTargetSendIoctlSynchronously, TestSendIoctl);

    Give(1, sizeof(*Descriptor));
    Check("a table", TRUE);

    Descriptor = Give(1, sizeof(*Descriptor) * 2);
    Descriptor[1] = Descriptor[0];
    RtlZeroMemory(Descriptor, sizeof(*Descriptor));
    Descriptor->DescriptorType = 0x86;
    Descriptor->ResourceLength = sizeof(*Descriptor) - 3;
    Check("a table after another descriptor", TRUE);

    Give(0, sizeof(*Descriptor));
    Check("no argument", FALSE);
    Give(1, 0);
    Check("an empty argument", FALSE);
    Give(1, sizeof(*Descriptor))->DescriptorType = 0x86;
    Check("another descriptor", FALSE);
    Give(1, sizeof(*Descriptor))->Minimum = 0;
    Check("no address", FALSE);
    Give(1, sizeof(*Descriptor))->AddressLength = 0;
    Check("no length", FALSE);
    for (Length = 3; Length < sizeof(*Descriptor); Length++)
    {
        Give(1, Length);
        Check("a descriptor that is cut", FALSE);
    }
    return HOST_CHECK_DONE();
}
