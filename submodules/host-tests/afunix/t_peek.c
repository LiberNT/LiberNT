/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Receives of the local stream transport that only look at the data
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/afunix/afunix.h"
#include <hostrt.h>
#include "drivers/network/afunix/afunix.c"

typedef struct _TRANSFER
{
    PIRP Irp;
    MDL Mdl;
    CHAR Data[8];
} TRANSFER;

static DEVICE_OBJECT Device;
static FILE_OBJECT File;
static AFUNIX_FCB Fcb;

static NTSTATUS
Start(TRANSFER *Transfer, UCHAR Minor, ULONG Flags, ULONG Length)
{
    PIO_STACK_LOCATION Stack;

    Transfer->Irp = HostAllocateIrp(1);
    Transfer->Mdl = (MDL){ .MdlFlags = MDL_SOURCE_IS_NONPAGED_POOL, .MappedSystemVa = Transfer->Data, .ByteCount = Length };
    Transfer->Irp->MdlAddress = &Transfer->Mdl;
    Stack = IoGetCurrentIrpStackLocation(Transfer->Irp);
    Stack->MinorFunction = Minor;
    Stack->DeviceObject = &Device;
    Stack->FileObject = &File;
    if (Minor == TDI_SEND)
    {
        ((PTDI_REQUEST_KERNEL_SEND)&Stack->Parameters)->SendLength = Length;
    }
    else
    {
        ((PTDI_REQUEST_KERNEL_RECEIVE)&Stack->Parameters)->ReceiveLength = Length;
        ((PTDI_REQUEST_KERNEL_RECEIVE)&Stack->Parameters)->ReceiveFlags = Flags;
    }
    return AfunixInternalDeviceControl(&Device, Transfer->Irp);
}

static BOOLEAN
Got(TRANSFER *Transfer, const char *Expected)
{
    ULONG_PTR Length = strlen(Expected);
    BOOLEAN Result;

    if (Transfer->Irp->CancelRoutine != NULL)
        IoCancelIrp(Transfer->Irp);
    Result = Transfer->Irp->IoStatus.Status == STATUS_SUCCESS && Transfer->Irp->IoStatus.Information == Length &&
             !memcmp(Transfer->Data, Expected, Length);

    free(Transfer->Irp);
    return Result;
}

int
main(void)
{
    static UCHAR Skip[AFUNIX_PIPE_SIZE - 2];
    PAFUNIX_CONNECTION Connection;
    TRANSFER Look, Second, Take, Send = { .Data = "abcd" };
    PAFUNIX_PIPE Pipe;

    AfunixDeviceObject = &Device;
    HOST_CHECK(AfunixCreateConnection(&Fcb) == STATUS_SUCCESS);
    Connection = Fcb.Connection;
    File.FsContext = &Fcb;
    Pipe = Connection->Rx = Connection->Tx = AfunixCreatePipe();

    /* The data goes over the end of the ring */
    Pipe->Head = sizeof(Skip);
    HOST_CHECK(Start(&Send, TDI_SEND, 0, 4) == STATUS_SUCCESS);
    free(Send.Irp);
    HOST_CHECK(Start(&Look, TDI_RECEIVE, TDI_RECEIVE_NORMAL | TDI_RECEIVE_PEEK, 8) == STATUS_SUCCESS && Got(&Look, "abcd"));
    HOST_CHECK_MSG(Pipe->Count == 4, "%u bytes are left", (unsigned)Pipe->Count);
    HOST_CHECK(Start(&Look, TDI_RECEIVE, TDI_RECEIVE_NORMAL | TDI_RECEIVE_PEEK, 1) == STATUS_SUCCESS && Got(&Look, "a"));
    HOST_CHECK(Start(&Take, TDI_RECEIVE, TDI_RECEIVE_NORMAL, 3) == STATUS_SUCCESS && Got(&Take, "abc"));
    HOST_CHECK(Start(&Take, TDI_RECEIVE, TDI_RECEIVE_NORMAL, 8) == STATUS_SUCCESS && Got(&Take, "d"));

    /* The same for receives that wait */
    HOST_CHECK(Start(&Look, TDI_RECEIVE, TDI_RECEIVE_NORMAL | TDI_RECEIVE_PEEK, 1) == STATUS_PENDING);
    HOST_CHECK(Start(&Second, TDI_RECEIVE, TDI_RECEIVE_NORMAL | TDI_RECEIVE_PEEK, 8) == STATUS_PENDING);
    HOST_CHECK(Start(&Take, TDI_RECEIVE, TDI_RECEIVE_NORMAL, 8) == STATUS_PENDING);
    HOST_CHECK(Start(&Send, TDI_SEND, 0, 4) == STATUS_SUCCESS);
    free(Send.Irp);
    HOST_CHECK(Got(&Look, "a"));
    HOST_CHECK(Got(&Second, "abcd"));
    HOST_CHECK(Got(&Take, "abcd"));
    HOST_CHECK(Pipe->Count == 0 && IsListEmpty(&Pipe->ReceiveQueue));

    /* The end */
    AfunixCloseWriteSide(Pipe);
    HOST_CHECK(Start(&Look, TDI_RECEIVE, TDI_RECEIVE_NORMAL | TDI_RECEIVE_PEEK, 1) == STATUS_SUCCESS && Got(&Look, ""));

    Connection->Rx = Connection->Tx = NULL;
    AfunixDereferencePipe(Pipe);
    AfunixDereferenceConnection(Connection);
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
    return HOST_CHECK_DONE();
}
