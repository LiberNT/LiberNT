/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Where a create request carries its extra parameters
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include "ecpp.h"
#define NDEBUG
#include <debug.h>

/* PUBLIC FUNCTIONS ***********************************************************/

NTSTATUS
NTAPI
FsRtlGetEcpListFromIrp(
    _In_ PIRP Irp,
    _Outptr_result_maybenull_ PECP_LIST *EcpList)
{
    PAGED_CODE();

    if ((Irp == NULL) || (EcpList == NULL)) return STATUS_INVALID_PARAMETER;

    if (!(Irp->Flags & IRP_CREATE_OPERATION)) return STATUS_INVALID_PARAMETER;

    *EcpList = Irp->UserBuffer;

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
FsRtlSetEcpListIntoIrp(
    _Inout_ PIRP Irp,
    _In_ PECP_LIST EcpList)
{
    PAGED_CODE();

    if (Irp == NULL || !(Irp->Flags & IRP_CREATE_OPERATION)) return STATUS_INVALID_PARAMETER_1;
    if (Irp->UserBuffer != NULL) return STATUS_INVALID_PARAMETER_2;

    Irp->UserBuffer = EcpList;

    return STATUS_SUCCESS;
}

/* EOF */
