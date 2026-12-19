/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A handle open that fails gives the handle count back the way a close does
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/ob/obhandles.c"
#include <hostrt.h>
#include <stdlib.h>

POBJECT_TYPE ObTypeIndexTable[256];
UCHAR ObHeaderCookie;

static struct
{
    OBJECT_HEADER_HANDLE_INFO HandleInfo;
    OBJECT_HEADER Header;
} Object;
static OBJECT_TYPE Type;
static EPROCESS Mine, Other;
static int FailAllocation, Frees;

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag)
{
    return FailAllocation ? NULL : calloc(1, NumberOfBytes);
}

VOID NTAPI ExFreePoolWithTag(PVOID P, ULONG Tag)
{
    Frees++;
    free(P);
}

static NTSTATUS NTAPI OtherClosesThenRefuse(OB_OPEN_REASON Reason, KPROCESSOR_MODE Mode, PEPROCESS Process, PVOID Body,
                                            PACCESS_MASK Granted, ULONG Count)
{
    InterlockedDecrementSizeT(&Object.Header.HandleCount);
    ObpDecrementHandleDataBase(&Object.Header, &Other);
    Type.TotalNumberOfHandles--;
    return STATUS_ACCESS_DENIED;
}

int main(void)
{
    POBJECT_HEADER_HANDLE_INFO HandleInfo = &Object.HandleInfo;
    POBJECT_HANDLE_COUNT_DATABASE Database;
    NTSTATUS Status;

    Type.Index = 2;
    ObTypeIndexTable[2] = &Type;
    Object.Header.InfoMask = OBP_HANDLE_INFO_MASK;
    ObpEncodeObjectTypeIndex(&Object.Header, &Type);
    HOST_CHECK(OBJECT_HEADER_TO_HANDLE_INFO(&Object.Header) == HandleInfo);

    Type.TypeInfo.MaintainHandleCount = TRUE;
    Object.Header.Flags = OB_FLAG_SINGLE_PROCESS;
    Object.Header.HandleCount = 1;
    HandleInfo->SingleEntry.Process = &Other;
    HandleInfo->SingleEntry.HandleCount = 1;
    Type.TotalNumberOfHandles = 1;
    FailAllocation = 1;
    Status = ObpIncrementHandleCount(&Object.Header.Body, NULL, KernelMode, 0, &Mine, ObOpenHandle, FALSE);
    FailAllocation = 0;
    HOST_CHECK_MSG(Status == STATUS_INSUFFICIENT_RESOURCES && (Object.Header.Flags & OB_FLAG_SINGLE_PROCESS) &&
                   HandleInfo->SingleEntry.Process == &Other && HandleInfo->SingleEntry.HandleCount == 1,
                   "a failed second-process database took a handle away from the process that holds the object");
    HOST_CHECK_MSG(Object.Header.HandleCount == 1, "the object's handle count was not given back");
    HOST_CHECK_MSG(Type.TotalNumberOfHandles == 1, "the type's handle total was not given back");

    Database = calloc(1, FIELD_OFFSET(OBJECT_HANDLE_COUNT_DATABASE, HandleCountEntries) +
                         4 * sizeof(OBJECT_HANDLE_COUNT_ENTRY));
    Database->CountEntries = 4;
    Database->HandleCountEntries[0].Process = &Other;
    Database->HandleCountEntries[0].HandleCount = 1;
    HandleInfo->HandleCountDataBase = Database;
    Object.Header.Flags = 0;
    Object.Header.HandleCount = 1;
    Type.TotalNumberOfHandles = 1;
    Type.TypeInfo.OpenProcedure = OtherClosesThenRefuse;
    Frees = 0;
    Status = ObpIncrementHandleCount(&Object.Header.Body, NULL, KernelMode, 0, &Mine, ObOpenHandle, FALSE);
    HOST_CHECK_MSG(Status == STATUS_ACCESS_DENIED && Object.Header.HandleCount == 0 && Frees == 1 &&
                   (Object.Header.Flags & OB_FLAG_SINGLE_PROCESS),
                   "rolling back the last handle kept the per-process database");
    return HOST_CHECK_DONE();
}
