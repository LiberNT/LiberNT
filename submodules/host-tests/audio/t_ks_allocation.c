/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     KsAllocateExtraData frees the block it allocated, and a software device reference frees the name it built
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifdef CASE_SWENUM
#include "drivers/ksfilter/ks/swenum.c"
#else
#include "drivers/ksfilter/ks/irp.c"
#endif
#include <hostrt.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>

#define MAX_BLOCKS 16

static PVOID Blocks[MAX_BLOCKS];
static int Live, BadFree;

PVOID AllocateItem(IN POOL_TYPE PoolType, IN SIZE_T NumberOfBytes)
{
    int i;

    for (i = 0; i < MAX_BLOCKS; i++)
    {
        if (!Blocks[i])
        {
            Blocks[i] = calloc(1, NumberOfBytes ? NumberOfBytes : 1);
            Live++;
            return Blocks[i];
        }
    }
    return NULL;
}

VOID FreeItem(IN PVOID Item)
{
    int i;

    for (i = 0; i < MAX_BLOCKS; i++)
    {
        if (Blocks[i] == Item)
        {
            free(Item);
            Blocks[i] = NULL;
            Live--;
            return;
        }
    }
    BadFree++;
}

#ifdef CASE_SWENUM
NTSTATUS NTAPI ZwOpenKey(PHANDLE KeyHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes)
{
    *KeyHandle = (HANDLE)1;
    return STATUS_SUCCESS;
}

/* The device has no subkey left to enumerate */
NTSTATUS NTAPI ZwQueryKey(HANDLE KeyHandle, KEY_INFORMATION_CLASS KeyInformationClass, PVOID KeyInformation, ULONG Length,
                          PULONG ResultLength)
{
    RtlZeroMemory(KeyInformation, Length);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    return STATUS_SUCCESS;
}

int main(void)
{
    static WCHAR DeviceId[] = L"{1}", InterfaceId[] = L"Wave", Name[] = L"{1}&Wave";
    static BUS_ENUM_DEVICE_EXTENSION Bus;
    static BUS_DEVICE_ENTRY Existing;
    static LIST_ENTRY Interface;
    NTSTATUS Status;

    InitializeListHead(&Bus.Common.Entry);
    InitializeListHead(&Existing.DeviceInterfaceList);
    InitializeListHead(&Existing.IrpPendingList);
    InsertTailList(&Existing.DeviceInterfaceList, &Interface);
    Existing.DeviceName = Name;
    InsertTailList(&Bus.Common.Entry, &Existing.Entry);
    Status = KspCreateDeviceReference(NULL, &Bus, NULL, InterfaceId, DeviceId);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Bus.Common.Entry.Flink == &Existing.Entry &&
                   Existing.Entry.Flink == &Bus.Common.Entry, "a reference to an existing device did not reuse its entry");
    HOST_CHECK_MSG(Live == 0 && BadFree == 0, "a reference to an existing device left %d blocks allocated", Live);
    return HOST_CHECK_DONE();
}
#else
int main(void)
{
    size_t Page = getpagesize();
    PUCHAR Pages = mmap(NULL, 2 * Page, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);
    PKSSTREAM_HEADER Headers = (PKSSTREAM_HEADER)(Pages + Page - 2 * sizeof(KSSTREAM_HEADER));
    static IO_STACK_LOCATION Stack[2];
    static IRP Irp;
    PVOID Extra = NULL;
    NTSTATUS Status;
    int Before;

    /* The third header lies on a page the copy cannot read */
    mprotect(Pages + Page, Page, PROT_NONE);
    Headers[0].Size = 1;
    Headers[1].Size = 2;
    Irp.Tail.Overlay.CurrentStackLocation = &Stack[1];
    Stack[1].Parameters.DeviceIoControl.InputBufferLength = 3 * sizeof(KSSTREAM_HEADER);
    Stack[1].Parameters.DeviceIoControl.Type3InputBuffer = Headers;
    Status = KsAllocateExtraData(&Irp, 16, &Extra);
    HOST_CHECK_MSG(!NT_SUCCESS(Status) && BadFree == 0,
                   "a fault in the copy gave the pool a pointer inside the block instead of its start");
    HOST_CHECK_MSG(Live == 0, "a fault in the copy left the block allocated");

    Stack[1].Parameters.DeviceIoControl.InputBufferLength = 2 * sizeof(KSSTREAM_HEADER);
    Before = Live;
    Status = KsAllocateExtraData(&Irp, 16, &Extra);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Extra && ((PKSSTREAM_HEADER)Extra)->Size == 1 &&
                   ((PKSSTREAM_HEADER)((PUCHAR)Extra + sizeof(KSSTREAM_HEADER) + 16))->Size == 2 && Live == Before + 1,
                   "the headers were not copied with room for the extra data after each");
    return HOST_CHECK_DONE();
}
#endif
