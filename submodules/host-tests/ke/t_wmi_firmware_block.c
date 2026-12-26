/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A WMI request for the firmware tables stays inside its buffer, whatever sizes and names a program sends
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>
#include <initguid.h>
#include "ntos/wmi/smbiostable.c"
#undef WMIP_TAG
#include "ntos/wmi/wmidevice.c"
#include <hostrt.h>

#define TABLE_LENGTH 21
#define EDGE 0xC5
#define EDGE_SIZE 64


static const GUID OtherGuid = { 0x12345678, 1, 2, { 3, 4, 5, 6, 7, 8, 9, 10 } };
POBJECT_TYPE WmipGuidObjectType;

static UCHAR Table[TABLE_LENGTH];
static WMIP_GUID_OBJECT Object;
static LONG References;
static ULONG Forwarded;
static NTSTATUS ReferenceStatus;

NTSTATUS NTAPI ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK Access, POBJECT_TYPE Type, KPROCESSOR_MODE Mode, PVOID *Body, POBJECT_HANDLE_INFORMATION Information)
{
    (void)Type; (void)Information;
    HOST_CHECK(Handle == (HANDLE)(ULONG_PTR)0x44 && Access == WMIGUID_QUERY && Mode == UserMode);
    if (!NT_SUCCESS(ReferenceStatus))
        return ReferenceStatus;
    References++;
    *Body = &Object;
    return STATUS_SUCCESS;
}

LONG_PTR FASTCALL ObfDereferenceObject(PVOID Body) { HOST_CHECK(Body == &Object); return --References; }

/* What a driver offers is not the matter here */
NTSTATUS NTAPI WmipQueryAllData(LPCGUID Guid, PULONG Size, PVOID Buffer)
{
    (void)Buffer; (void)Size;
    HOST_CHECK(IsEqualGUID(Guid, &OtherGuid));
    Forwarded++;
    return STATUS_WMI_GUID_NOT_FOUND;
}
NTSTATUS NTAPI WmipQuerySingleInstance(LPCGUID Guid, PCUNICODE_STRING Name, PULONG Size, PVOID Buffer)
{
    (void)Name;
    return WmipQueryAllData(Guid, Size, Buffer);
}

typedef struct _ANSWER
{
    NTSTATUS Status;
    ULONG_PTR Information;
    ULONG Size;
    UCHAR Data[512];
} ANSWER;

/* The buffer of a buffered request has the larger of the two sizes, and nothing outside of it may change */
static ANSWER Ask(BOOLEAN Single, const VOID *In, ULONG InSize, ULONG OutSize)
{
    ULONG Size = max(InSize, OutSize), i;
    PUCHAR Block = malloc(Size + 2 * EDGE_SIZE);
    PIO_STACK_LOCATION Stack;
    ANSWER Answer = { 0 };
    PIRP Irp = HostAllocateIrp(1);

    memset(Block, EDGE, Size + 2 * EDGE_SIZE);
    memcpy(Block + EDGE_SIZE, In, InSize);
    Irp->AssociatedIrp.SystemBuffer = Block + EDGE_SIZE;
    Irp->RequestorMode = UserMode;
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->Parameters.DeviceIoControl.InputBufferLength = InSize;
    Stack->Parameters.DeviceIoControl.OutputBufferLength = OutSize;
    Answer.Status = Single ? WmipIoControlSingleInstance(Irp, Stack) : WmipIoControlQueryAllData(Irp, Stack);
    Answer.Information = Irp->IoStatus.Information;
    HOST_CHECK_MSG(Answer.Information <= OutSize, "%u bytes come back into %u", (ULONG)Answer.Information, OutSize);
    HOST_CHECK(References == 0);
    for (i = 0; i < EDGE_SIZE; i++)
        HOST_CHECK_MSG(Block[i] == EDGE && Block[EDGE_SIZE + Size + i] == EDGE, "in %u, out %u: written outside", InSize, OutSize);
    if (OutSize >= sizeof(ULONG))
        Answer.Size = *(PULONG)(Block + EDGE_SIZE);
    memcpy(Answer.Data, Block + EDGE_SIZE, min(Answer.Information, sizeof(Answer.Data)));
    free(Block);
    free(Irp);
    return Answer;
}

static VOID CheckTables(const UCHAR *Data, ULONG Offset, ULONG Size)
{
    const MSSmBios_RawSMBiosTables *Tables = (const VOID *)(Data + Offset);

    HOST_CHECK(Size == FIELD_OFFSET(MSSmBios_RawSMBiosTables, SMBiosData) + TABLE_LENGTH);
    HOST_CHECK(Tables->Size == TABLE_LENGTH && !memcmp(Tables->SMBiosData, Table, TABLE_LENGTH));
}

/* Every size of the output, from none at all */
static VOID Sizes(BOOLEAN Single, const VOID *In, ULONG InSize)
{
    ANSWER Answer = Ask(Single, In, InSize, 4096);
    ULONG Needed = (ULONG)Answer.Information, Size;

    HOST_CHECK(Answer.Status == STATUS_SUCCESS && Needed != 0 && Answer.Size == Needed);
    if (Single)
    {
        PWNODE_SINGLE_INSTANCE Node = (PVOID)Answer.Data;
        CheckTables(Answer.Data, Node->DataBlockOffset, Node->SizeDataBlock);
        HOST_CHECK(Node->DataBlockOffset + Node->SizeDataBlock <= Needed);
    }
    else
    {
        PWNODE_ALL_DATA Node = (PVOID)Answer.Data;
        CheckTables(Answer.Data, Node->OffsetInstanceDataAndLength[0].OffsetInstanceData, Node->OffsetInstanceDataAndLength[0].LengthInstanceData);
        HOST_CHECK(Node->OffsetInstanceNameOffsets + sizeof(ULONG) <= Needed);
    }
    for (Size = 0; Size < Needed + 9; Size++)
    {
        Answer = Ask(Single, In, InSize, Size);
        if (Size >= Needed)
            HOST_CHECK_MSG(Answer.Status == STATUS_SUCCESS && Answer.Information == Needed, "%u of %u: 0x%x", Size, Needed, Answer.Status);
        else if (Size >= sizeof(ULONG))
            HOST_CHECK_MSG(Answer.Status == STATUS_BUFFER_OVERFLOW && Answer.Information == sizeof(ULONG) && Answer.Size == Needed,
                           "%u of %u: 0x%x, %u", Size, Needed, Answer.Status, Answer.Size);
        else
            HOST_CHECK_MSG(Answer.Status == STATUS_BUFFER_TOO_SMALL && Answer.Information == 0, "%u of %u: 0x%x", Size, Needed, Answer.Status);
    }
}

static ULONG Named(PUCHAR Buffer, PCWSTR Name, ULONG Bytes)
{
    PWNODE_SINGLE_INSTANCE Node = (PVOID)Buffer;

    memset(Buffer, 0, 256);
    Node->WnodeHeader.KernelHandle = (HANDLE)(ULONG_PTR)0x44;
    Node->OffsetInstanceName = FIELD_OFFSET(WNODE_SINGLE_INSTANCE, VariableData);
    *(PUSHORT)(Buffer + Node->OffsetInstanceName) = (USHORT)Bytes;
    memcpy(Buffer + Node->OffsetInstanceName + sizeof(USHORT), Name, Bytes);
    return Node->OffsetInstanceName + sizeof(USHORT) + Bytes;
}

static VOID Name(PCWSTR Text, ULONG Bytes, NTSTATUS Expected)
{
    UCHAR Buffer[256];
    ULONG Size = Named(Buffer, Text, Bytes);
    ANSWER Answer = Ask(TRUE, Buffer, max(Size, (ULONG)sizeof(WNODE_SINGLE_INSTANCE)), 4096);

    HOST_CHECK_MSG(Answer.Status == Expected, "name of %u bytes: 0x%x", Bytes, Answer.Status);
}

/* The name is placed so that it, its length or its offset reach over the end of the input */
static VOID NamesOutside(VOID)
{
    static const ULONG Offsets[] = { 0, 1, 0x7FFFFFFF, 0xFFFFFFFE, 0xFFFFFFFF };
    PWNODE_SINGLE_INSTANCE Node;
    UCHAR Buffer[256];
    ULONG Size, i;

    Size = Named(Buffer, L"SMBiosData", 20);
    Node = (PVOID)Buffer;
    for (i = sizeof(*Node); i < Size; i++)
        HOST_CHECK_MSG(Ask(TRUE, Buffer, i, 4096).Status == STATUS_INVALID_PARAMETER, "input of %u bytes, %u needed", i, Size);
    for (i = 0; i < sizeof(*Node); i++)
        HOST_CHECK(Ask(TRUE, Buffer, i, 4096).Status == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Ask(TRUE, Buffer, Size, 4096).Status == STATUS_SUCCESS);
    for (i = 0; i < RTL_NUMBER_OF(Offsets); i++)
    {
        Node->OffsetInstanceName = Offsets[i];
        if (Offsets[i] != 1)
            HOST_CHECK_MSG(Ask(TRUE, Buffer, Size, 4096).Status == STATUS_INVALID_PARAMETER, "offset 0x%x", Offsets[i]);
    }
    for (i = Size - 1; i <= Size + 2; i++)
    {
        Node->OffsetInstanceName = i;
        HOST_CHECK(Ask(TRUE, Buffer, Size, 4096).Status == STATUS_INVALID_PARAMETER);
    }
    Named(Buffer, L"SMBiosData", 20);
    for (i = 21; i <= 0xFFFF; i += (i < 64) ? 1 : 997)
    {
        *(PUSHORT)(Buffer + Node->OffsetInstanceName) = (USHORT)i;
        HOST_CHECK(Ask(TRUE, Buffer, Size, 4096).Status == STATUS_INVALID_PARAMETER);
    }
}

int main(void)
{
    WNODE_HEADER All = { 0 };
    UCHAR Buffer[256];
    ULONG Size, i;

    for (i = 0; i < TABLE_LENGTH; i++)
        Table[i] = (UCHAR)(i + 1);
    WmipSMBiosTable = Table;
    WmipSMBiosTableLength = TABLE_LENGTH;
    ReferenceStatus = STATUS_SUCCESS;
    All.KernelHandle = (HANDLE)(ULONG_PTR)0x44;

    Object.Guid = MSSmBios_RawSMBiosTables_GUID;
    Sizes(FALSE, &All, sizeof(All));
    Size = Named(Buffer, L"SMBiosData", 20);
    Sizes(TRUE, Buffer, Size);
    for (i = 0; i < sizeof(All); i++)
        HOST_CHECK(Ask(FALSE, &All, i, 4096).Status == STATUS_INVALID_PARAMETER);

    Name(L"SMBiosData", 20, STATUS_SUCCESS);
    Name(L"smbIOSdata", 20, STATUS_SUCCESS);
    Name(L"SMBiosData", 18, STATUS_WMI_INSTANCE_NOT_FOUND);
    Name(L"SMBiosData", 19, STATUS_WMI_INSTANCE_NOT_FOUND);
    Name(L"SMBiosData", 22, STATUS_WMI_INSTANCE_NOT_FOUND);
    Name(L"SMBiosDatb", 20, STATUS_WMI_INSTANCE_NOT_FOUND);
    Name(L"", 0, STATUS_WMI_INSTANCE_NOT_FOUND);
    NamesOutside();
    HOST_CHECK(Forwarded == 0);

    /* An identifier the kernel does not answer for goes to the drivers, and a bad handle nowhere */
    Object.Guid = OtherGuid;
    HOST_CHECK(Ask(FALSE, &All, sizeof(All), 4096).Status == STATUS_WMI_GUID_NOT_FOUND && Forwarded == 1);
    Size = Named(Buffer, L"SMBiosData", 20);
    HOST_CHECK(Ask(TRUE, Buffer, Size, 4096).Status == STATUS_WMI_GUID_NOT_FOUND && Forwarded == 2);
    ReferenceStatus = STATUS_INVALID_HANDLE;
    HOST_CHECK(Ask(FALSE, &All, sizeof(All), 4096).Status == STATUS_INVALID_HANDLE);
    All.KernelHandle = NULL;
    HOST_CHECK(Ask(FALSE, &All, sizeof(All), 4096).Status == STATUS_INVALID_HANDLE);

    /* A machine without the tables */
    Object.Guid = MSSmBios_RawSMBiosTables_GUID;
    ReferenceStatus = STATUS_SUCCESS;
    All.KernelHandle = (HANDLE)(ULONG_PTR)0x44;
    WmipSMBiosTable = NULL;
    WmipSMBiosTableLength = 0;
    for (i = 0; i < 200; i += 7)
        HOST_CHECK(Ask(FALSE, &All, sizeof(All), i).Status == STATUS_NOT_SUPPORTED);
    return HOST_CHECK_DONE();
}
