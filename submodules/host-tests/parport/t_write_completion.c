/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A parport PDO write must complete with the number of bytes actually written
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * WriteFile reports the IRP's IoStatus.Information. The bit-banged parallel
 * port write loop transferred every byte to the hardware but completed the
 * IRP with Information zeroed, so a fully successful write reported a zero
 * byte count, and a partial write after a busy timeout reported nothing at
 * all. The completion has to carry the bytes the port actually accepted.
 */

#include <ndis.h>
#include "drivers/parallel/parport/parport.h"

#define NDEBUG
#include <debug.h>

#include "drivers/parallel/parport/pdo.c"
#include <hostrt.h>

static UCHAR Written[1024];
static ULONG WrittenCount;

PVOID
GetUserBuffer(IN PIRP Irp)
{
    return Irp->AssociatedIrp.SystemBuffer;
}

static ULONG BusyBudget;
static ULONG Stalls;

UCHAR NTAPI READ_PORT_UCHAR(PUCHAR Port)
{
    ULONG Offset = (ULONG)(Port - (PUCHAR)(ULONG_PTR)0x378);

    if (Offset == 1)
    {
        /* Status port: busy bit set while the budget lasts */
        if (BusyBudget)
        {
            BusyBudget--;
            return LP_PBUSY;
        }
        return 0;
    }
    return 0;
}

VOID NTAPI WRITE_PORT_UCHAR(PUCHAR Port, UCHAR Value)
{
    ULONG Offset = (ULONG)(Port - (PUCHAR)(ULONG_PTR)0x378);

    if (Offset == 0 && WrittenCount < sizeof(Written))
        Written[WrittenCount++] = Value;
}

VOID NTAPI KeStallExecutionProcessor(ULONG Microseconds)
{
    (void)Microseconds;
    Stalls++;
}

static VOID SetupIrp(PIRP Irp, PIO_STACK_LOCATION Stack, PVOID Buffer, ULONG Length)
{
    RtlZeroMemory(Irp, sizeof(*Irp));
    RtlZeroMemory(Stack, sizeof(*Stack) * 2);
    Irp->AssociatedIrp.SystemBuffer = Buffer;
    Irp->Tail.Overlay.CurrentStackLocation = Stack + 1;
    Stack[1].Parameters.Write.Length = Length;
    Stack[1].MajorFunction = IRP_MJ_WRITE;
}

int main(void)
{
    static PDO_DEVICE_EXTENSION PdoExtension;
    static FDO_DEVICE_EXTENSION FdoExtension;
    static DEVICE_OBJECT PdoDevice, FdoDevice;
    static IO_STACK_LOCATION Stack[2];
    static UCHAR Out[64];
    static IRP Irp;
    NTSTATUS Status;
    ULONG i;

    FdoExtension.BaseAddress = 0x378;
    FdoExtension.Common.IsFDO = FALSE;
    FdoDevice.DeviceExtension = &FdoExtension;
    PdoExtension.AttachedFdo = &FdoDevice;
    PdoDevice.DeviceExtension = &PdoExtension;

    /* A full write: every byte accepted, the completion carries the length */
    for (i = 0; i < sizeof(Out); i++)
        Out[i] = (UCHAR)(i ^ 0x5A);
    WrittenCount = 0;
    BusyBudget = 1000000;
    SetupIrp(&Irp, Stack, Out, sizeof(Out));
    Status = PdoWrite(&PdoDevice, &Irp);
    HOST_CHECK(Status == STATUS_SUCCESS);
    HOST_CHECK(Irp.IoStatus.Information == sizeof(Out));
    HOST_CHECK(WrittenCount == sizeof(Out));
    HOST_CHECK(memcmp(Written, Out, sizeof(Out)) == 0);

    /* A write that the port stops accepting after five bytes: partial count */
    WrittenCount = 0;
    BusyBudget = 1000000;
    SetupIrp(&Irp, Stack, Out, sizeof(Out));
    /* first five bytes handshaken, then the port never goes busy again */
    BusyBudget = 5;
    Status = PdoWrite(&PdoDevice, &Irp);
    HOST_CHECK(Status == STATUS_TIMEOUT);
    HOST_CHECK(Irp.IoStatus.Information == 5);
    HOST_CHECK(WrittenCount == 5);

    return HOST_CHECK_DONE();
}
