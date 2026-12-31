/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A request that ends keeps the count of the bytes it returns, and gives its IRP up under the lock of the list
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma GCC diagnostic ignored "-Wincompatible-pointer-types"
#include "sdk/lib/drivers/rxce/rxce.c"
#include <hostrt.h>

static ULONG Completed, Locked, GivenUp;
static PRX_CONTEXT Ending;

KIRQL NTAPI KeAcquireSpinLockRaiseToDpc(PKSPIN_LOCK Lock)
{
    HOST_CHECK(!Locked);
    Locked = Lock == &RxStrucSupSpinLock && Ending != NULL && Ending->CurrentIrp != NULL ? 2 : 1;
    return PASSIVE_LEVEL;
}

VOID NTAPI KeReleaseSpinLock(PKSPIN_LOCK Lock, KIRQL OldIrql)
{
    if (Locked == 2 && Ending->CurrentIrp == NULL)
        GivenUp++;
    Locked = 0;
}

VOID FASTCALL IofCompleteRequest(PIRP Irp, CCHAR PriorityBoost) { Completed++; }

static ULONG_PTR Complete(ULONG Flags, NTSTATUS Status)
{
    static struct { IRP Irp; IO_STACK_LOCATION Stack; } Packet;
    PIRP Irp = &Packet.Irp;

    RtlZeroMemory(&Packet, sizeof(Packet));
    Irp->Flags = Flags;
    Irp->IoStatus.Information = 16;
    Irp->CurrentLocation = Irp->StackCount = 1;
    Irp->Tail.Overlay.CurrentStackLocation = &Packet.Stack;
    Packet.Stack.MajorFunction = IRP_MJ_FILE_SYSTEM_CONTROL;
    Completed = 0;
    RxCompleteRequest_Real(NULL, Irp, Status);
    HOST_CHECK(Completed == 1 && Irp->IoStatus.Status == Status);
    return Irp->IoStatus.Information;
}

/* whoever finds the request in the list, with the lock held, may look at its IRP */
static VOID CheckGivenUp(VOID)
{
    static struct { IRP Irp; IO_STACK_LOCATION Stack; } Packet;
    static RX_CONTEXT Context;

    ZeroAndInitializeNodeType(&Context, RDBSS_NTC_RX_CONTEXT, sizeof(Context));
    Packet.Irp.Tail.Overlay.CurrentStackLocation = &Packet.Stack;
    Packet.Stack.MajorFunction = Context.MajorFunction = IRP_MJ_LOCK_CONTROL;
    Context.CurrentIrp = &Packet.Irp;
    Context.ReferenceCount = 2;
    Completed = 0;
    Ending = &Context;
    HOST_CHECK(RxCompleteRequest(&Context, STATUS_SUCCESS) == STATUS_SUCCESS);
    HOST_CHECK(Completed == 1 && Context.CurrentIrp == NULL && Context.ReferenceCount == 1);
    HOST_CHECK_MSG(GivenUp == 1, "the IRP was given up without the lock");
    Ending = NULL;
}

int main(void)
{
    static const ULONG Buffered = IRP_BUFFERED_IO | IRP_DEALLOCATE_BUFFER | IRP_INPUT_OPERATION;
    static const ULONG Paging = IRP_PAGING_IO | IRP_SYNCHRONOUS_PAGING_IO | IRP_NOCACHE;

    HOST_CHECK(Complete(Buffered, STATUS_SUCCESS) == 16);
    HOST_CHECK_MSG(Complete(Buffered, STATUS_BUFFER_OVERFLOW) == 16, "the caller does not learn what it got");
    HOST_CHECK(Complete(0, STATUS_BUFFER_OVERFLOW) == 16);
    HOST_CHECK(Complete(Paging, STATUS_SUCCESS) == 16);
    HOST_CHECK(Complete(Paging, STATUS_UNEXPECTED_NETWORK_ERROR) == 0);
    CheckGivenUp();
    return HOST_CHECK_DONE();
}
