/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Secure pools, deferred RCU pool frees and device address translation
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>

#define NDEBUG
#include <debug.h>

typedef struct _EXP_RCU_FREE
{
    WORK_QUEUE_ITEM WorkItem;
    PVOID Pointer;
} EXP_RCU_FREE, *PEXP_RCU_FREE;

C_ASSERT(sizeof(EXP_RCU_FREE) <= sizeof(EX_RCU_FREE_POOL_CONTEXT));

NTSTATUS
NTAPI
ExCreatePool(
    _In_ ULONG Flags,
    _In_ ULONG_PTR Tag,
    _In_opt_ POOL_CREATE_EXTENDED_PARAMS *Params,
    _Out_ HANDLE *PoolHandle)
{
    PPOOL_CREATE_EXTENDED_PARAMETER Name = NULL;
    ULONG Index;

    UNREFERENCED_PARAMETER(Tag);

    PAGED_CODE();

    if (Params != NULL)
    {
        for (Index = 0; Index < Params->ParameterCount; Index++)
        {
            if (Params->Parameters[Index].Type != PoolCreateExtendedParameterName || Name != NULL)
                return STATUS_INVALID_PARAMETER_3;
            Name = &Params->Parameters[Index];
        }
    }
    switch (Flags & POOL_CREATE_FLG_POOL_TYPES)
    {
        case POOL_CREATE_FLG_SECURE_POOL:
            if (Name != NULL)
                return STATUS_INVALID_PARAMETER_3;
            break;
        case POOL_CREATE_FLG_PAGED_POOL:
        case POOL_CREATE_FLG_NONPAGED_POOL:
            if (Name == NULL)
                return STATUS_INVALID_PARAMETER_3;
            break;
        default:
            return STATUS_INVALID_PARAMETER_1;
    }
    ASSERT(PoolHandle != NULL);
    /* FIXME: no secure or named private pool can be created */
    return STATUS_NOT_SUPPORTED;
}

VOID
NTAPI
ExDestroyPool(
    _In_ HANDLE PoolHandle)
{
    UNREFERENCED_PARAMETER(PoolHandle);

    /* FIXME: no secure pool can be created, so every handle passed here is unknown */
    KeBugCheckEx(BAD_POOL_CALLER, 0x9E, 0, 0, 0);
}

NTSTATUS
NTAPI
ExSecurePoolUpdate(
    _In_ HANDLE SecurePoolHandle,
    _In_ ULONG Tag,
    _In_ PVOID Allocation,
    _In_ ULONG_PTR Cookie,
    _In_ SIZE_T Offset,
    _In_ SIZE_T Size,
    _In_ PVOID Buffer)
{
    UNREFERENCED_PARAMETER(SecurePoolHandle);
    UNREFERENCED_PARAMETER(Tag);
    UNREFERENCED_PARAMETER(Allocation);
    UNREFERENCED_PARAMETER(Cookie);
    UNREFERENCED_PARAMETER(Offset);
    UNREFERENCED_PARAMETER(Size);
    UNREFERENCED_PARAMETER(Buffer);
    return STATUS_INVALID_PARAMETER;
}

LOGICAL
NTAPI
ExSecurePoolValidate(
    _In_ HANDLE SecurePoolHandle,
    _In_ ULONG Tag,
    _In_ PVOID Allocation,
    _In_ ULONG_PTR Cookie)
{
    UNREFERENCED_PARAMETER(SecurePoolHandle);
    UNREFERENCED_PARAMETER(Tag);
    UNREFERENCED_PARAMETER(Allocation);
    UNREFERENCED_PARAMETER(Cookie);
    return FALSE;
}

static
VOID
NTAPI
ExpRcuFreeWorker(
    _In_ PVOID Parameter)
{
    PEXP_RCU_FREE Free = Parameter;
    PVOID Pointer = Free->Pointer;

    KeRcuSynchronize();
    ExFreePool(Pointer);
}

VOID
NTAPI
ExRcuFreePool(
    _In_ PEX_RCU_FREE_POOL_CONTEXT Context,
    _In_ PVOID Ptr)
{
    PEXP_RCU_FREE Free = (PEXP_RCU_FREE)Context;

    ASSERT_IRQL_LESS_OR_EQUAL(DISPATCH_LEVEL);
    ASSERT(Context != NULL && Ptr != NULL);

    Free->Pointer = Ptr;
    ExInitializeWorkItem(&Free->WorkItem, ExpRcuFreeWorker, Free);
    ExQueueWorkItem(&Free->WorkItem, DelayedWorkQueue);
}

NTSTATUS
NTAPI
ExInitializeDeviceAts(
    _In_ struct _DEVICE_OBJECT *PhysicalDeviceObject,
    _In_ ULONG Flags)
{
    UNREFERENCED_PARAMETER(Flags);

    PAGED_CODE();

    if (PhysicalDeviceObject == NULL)
        return STATUS_INVALID_PARAMETER;
    /* FIXME: no input-output memory management unit driver offers address translation services */
    return STATUS_NOT_SUPPORTED;
}
