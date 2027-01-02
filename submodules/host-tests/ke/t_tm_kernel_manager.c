/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Only the kernel enlists in a resource manager that the kernel has created
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/tm/enlist.c"
#include <hostrt.h>

static struct { OBJECT_HEADER Header; UCHAR Body[sizeof(KRESOURCEMANAGER)]; } Manager;
static int Referenced, Dereferenced, Transactions;

POBJECT_TYPE TmResourceManagerObjectType = (POBJECT_TYPE)1;
POBJECT_TYPE TmTransactionObjectType = (POBJECT_TYPE)2;

/* The transaction is looked up once the resource manager is accepted, and is not found here */
NTSTATUS NTAPI ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK DesiredAccess, POBJECT_TYPE ObjectType,
                                         KPROCESSOR_MODE AccessMode, PVOID *Object,
                                         POBJECT_HANDLE_INFORMATION HandleInformation)
{
    if (ObjectType != TmResourceManagerObjectType)
    {
        Transactions++;
        return STATUS_INVALID_HANDLE;
    }
    Referenced++;
    *Object = &Manager.Header.Body;
    return STATUS_SUCCESS;
}

LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object)
{
    return ++Dereferenced;
}

static VOID Test(KPROCESSOR_MODE Creator, KPROCESSOR_MODE Caller)
{
    BOOLEAN Refused = Creator == KernelMode && Caller == UserMode;
    HANDLE Handle;
    NTSTATUS Status;

    Referenced = Dereferenced = Transactions = 0;
    Manager.Header.Flags = Creator == KernelMode ? OB_FLAG_KERNEL_MODE : 0;
    KeGetCurrentThread()->PreviousMode = Caller;
    Status = NtCreateEnlistment(&Handle, 0, NULL, NULL, NULL, 0, 0, (PVOID)0x1000);
    KeGetCurrentThread()->PreviousMode = KernelMode;
    HOST_CHECK_MSG(Status == (Refused ? STATUS_ACCESS_DENIED : STATUS_INVALID_HANDLE) && Transactions == !Refused,
                   "creator mode %d, caller mode %d: 0x%x", Creator, Caller, (unsigned)Status);
    HOST_CHECK_MSG(Referenced == 1 && Dereferenced == 1, "the resource manager has %d references more",
                   Referenced - Dereferenced);
}

int main(void)
{
    Test(KernelMode, UserMode);
    Test(KernelMode, KernelMode);
    Test(UserMode, UserMode);
    Test(UserMode, KernelMode);
    return HOST_CHECK_DONE();
}
