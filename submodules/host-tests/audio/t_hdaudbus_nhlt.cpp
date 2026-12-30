/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The HD Audio bus reports a firmware audio table only when the answer names one
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/wdm/audio/hdaudbus/driver.h"
#include "drivers/wdm/audio/hdaudbus/nhlt.h"
#include <acpiioct.h>
#include <hostrt.h>

static UCHAR Answer[256];
static ULONG Deleted;

static NTSTATUS Query(WDFDEVICE Device, ULONG Revision, ULONG Function, WDFMEMORY *Memory)
{
    *Memory = (WDFMEMORY)Answer;
    return STATUS_SUCCESS;
}

#define NHLTQuery Query
#define WdfMemoryGetBuffer(Memory, Size) ((PVOID)(Memory))
#define WdfObjectDelete(Object) ((void)(Object), Deleted++)
#include "hdaudbus_nhlt.h"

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

    Deleted = 0;
    Status = NHLTQueryTableAddress(NULL, &FoundAddress, &FoundSize);
    HOST_CHECK_MSG((NT_SUCCESS(Status) ? TRUE : FALSE) == Table, "%s: status %#x", What, (unsigned)Status);
    HOST_CHECK_MSG(!Table || (FoundAddress == Address && FoundSize == Size), "%s: table %#llx, %#llx bytes", What,
                   (unsigned long long)FoundAddress, (unsigned long long)FoundSize);
    HOST_CHECK_MSG(Deleted == 1, "%s: the answer is deleted %u times", What, (unsigned)Deleted);
}

int main()
{
    AML_RESOURCE_ADDRESS64 *Descriptor;
    USHORT Length;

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
