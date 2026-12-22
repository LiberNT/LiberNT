/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A resource to destroy is found without walking every resource
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/directx/dxgkrnl/dxgkrnl_private.h"

/* Every list entry the code looks at counts as a step */
static ULONG Steps;
#undef CONTAINING_RECORD
#define CONTAINING_RECORD(Address, Type, Field) (Steps++, (Type *)((PCHAR)(Address) - FIELD_OFFSET(Type, Field)))
#include "drivers/directx/dxgkrnl/vidmm.c"
#include <hostrt.h>

#define RESOURCES 4000
#define STEP_LIMIT 64

static DXGKRNL_ADAPTER Adapter;
static DXGKVMM_RESOURCE Resources[RESOURCES + 1];

int
main(void)
{
    ULONG i, Worst = 0;
    NTSTATUS Status;

    /* An uncertain close makes the call return once it has found the resource */
    Adapter.MiniportDeviceStopped = TRUE;
    DxgkpVidMmEnsureGlobalsInitialized();
    for (i = 0; i <= RESOURCES; i++)
    {
        Resources[i].Adapter = &Adapter;
        Resources[i].Handle = 0x4D4D4552 ^ (i + 1);
        Resources[i].ReferenceCount = 1;
        Resources[i].CloseUncertain = 1;
        KeInitializeMutex(&Resources[i].ResourceOperationLock, 0);
        InitializeListHead(&Resources[i].AllocationList);
        InitializeListHead(&Resources[i].GlobalResourceEntry);
        InitializeListHead(&Resources[i].HandleHashEntry);
        if (i == RESOURCES)
            break;
        InsertTailList(&DxgkVidMmResourceListHead, &Resources[i].GlobalResourceEntry);
        InsertTailList(&DxgkVidMmResourceHashHeads[(ULONG)Resources[i].Handle & (DXGKVMM_ALLOCATION_HASH_BUCKETS - 1)],
                       &Resources[i].HandleHashEntry);
    }
    for (i = 0; i < RESOURCES; i++)
    {
        Steps = 0;
        Status = DxgkpVidMmDestroyResourceBehindWork(&Adapter, &Resources[i], NULL, FALSE);
        Worst = max(Worst, Steps);
        HOST_CHECK_MSG(Status == STATUS_DEVICE_BUSY, "resource %u: 0x%08X", i, Status);
        HOST_CHECK_MSG(Resources[i].ReferenceCount == 1, "resource %u has %d references", i, Resources[i].ReferenceCount);
        HOST_CHECK(KeReadStateMutex(&Resources[i].ResourceOperationLock) == 1);
    }
    HOST_CHECK_MSG(Worst <= STEP_LIMIT, "destroying one of %u resources looked at %u entries", RESOURCES, Worst);

    Status = DxgkpVidMmDestroyResourceBehindWork(&Adapter, &Resources[RESOURCES], NULL, FALSE);
    HOST_CHECK_MSG(Status == STATUS_INVALID_PARAMETER, "a resource that was never published: 0x%08X", Status);
    HOST_CHECK(Resources[RESOURCES].ReferenceCount == 1);

    Resources[0].Destroying = 1;
    Status = DxgkpVidMmDestroyResourceBehindWork(&Adapter, &Resources[0], NULL, FALSE);
    HOST_CHECK_MSG(Status == STATUS_INVALID_PARAMETER, "a resource that is being destroyed: 0x%08X", Status);
    HOST_CHECK(Resources[0].ReferenceCount == 1);
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
    return HOST_CHECK_DONE();
}
