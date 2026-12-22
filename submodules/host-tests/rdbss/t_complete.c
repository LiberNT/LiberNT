/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A request that ends with a warning keeps the count of the bytes it returns
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma GCC diagnostic ignored "-Wincompatible-pointer-types"
#include "sdk/lib/drivers/rxce/rxce.c"
#include <hostrt.h>

static ULONG Completed;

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

int main(void)
{
    static const ULONG Buffered = IRP_BUFFERED_IO | IRP_DEALLOCATE_BUFFER | IRP_INPUT_OPERATION;
    static const ULONG Paging = IRP_PAGING_IO | IRP_SYNCHRONOUS_PAGING_IO | IRP_NOCACHE;

    HOST_CHECK(Complete(Buffered, STATUS_SUCCESS) == 16);
    HOST_CHECK_MSG(Complete(Buffered, STATUS_BUFFER_OVERFLOW) == 16, "the caller does not learn what it got");
    HOST_CHECK(Complete(0, STATUS_BUFFER_OVERFLOW) == 16);
    HOST_CHECK(Complete(Paging, STATUS_SUCCESS) == 16);
    HOST_CHECK(Complete(Paging, STATUS_UNEXPECTED_NETWORK_ERROR) == 0);
    return HOST_CHECK_DONE();
}
