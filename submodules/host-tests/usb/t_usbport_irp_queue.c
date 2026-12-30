/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The queues of idle and refused USB requests, and the tables of the requests that have a transfer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbport/usbport.h"
#include "drivers/usb/usbport/irpqueue.c"
#include <hostrt.h>
#include <setjmp.h>
#include <stdlib.h>
#include <string.h>
#undef ExAllocatePoolWithTag

#define TABLE_SIZE 0x200

static USBPORT_DEVICE_EXTENSION Extension;
static DEVICE_OBJECT Fdo;
static struct
{
    IRP Irp;
    IO_STACK_LOCATION Stack[2];
} Requests[4];
static URB Urbs[4];
static char Completions[64];
static BOOLEAN IsWithoutMemory;
static ULONG Tables;
static jmp_buf BugCheck;
static ULONG_PTR BugCheckValues[5];

PVOID NTAPI USBPORT_AllocPoolWithTagDbg(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag, PCSTR File, ULONG Line)
{
    PVOID Block;

    HOST_CHECK(PoolType == NonPagedPool && Tag == USB_PORT_TAG);
    if (IsWithoutMemory)
        return NULL;
    Tables++;
    Block = malloc(NumberOfBytes);
    memset(Block, 0xA5, NumberOfBytes);
    return Block;
}

DECLSPEC_NORETURN VOID NTAPI KeBugCheckEx(ULONG Code, ULONG_PTR First, ULONG_PTR Second, ULONG_PTR Third, ULONG_PTR Fourth)
{
    BugCheckValues[0] = Code;
    BugCheckValues[1] = First;
    BugCheckValues[2] = Second;
    BugCheckValues[3] = Third;
    BugCheckValues[4] = Fourth;
    longjmp(BugCheck, 1);
}

static ULONG NumberOf(PIRP Irp)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Requests) && Irp != &Requests[i].Irp; i++)
        ;
    return i;
}

VOID NTAPI IofCompleteRequest(PIRP Irp, CCHAR PriorityBoost)
{
    size_t Length = strlen(Completions);

    HOST_CHECK(!Irp->IoStatus.Information && !PriorityBoost);
    snprintf(Completions + Length, sizeof(Completions) - Length, "%u=%x ", (unsigned)NumberOf(Irp), (unsigned)Irp->IoStatus.Status);
}

static VOID CheckCompletions(const char *Expected, const char *Name)
{
    HOST_CHECK_MSG(!strcmp(Completions, Expected), "%s: \"%s\" was completed, not \"%s\"", Name, Completions, Expected);
    Completions[0] = 0;
}

static VOID InitRequests(VOID)
{
    ULONG i;

    memset(Requests, 0, sizeof(Requests));
    memset(Urbs, 0, sizeof(Urbs));
    for (i = 0; i < RTL_NUMBER_OF(Requests); i++)
    {
        Requests[i].Irp.StackCount = 1;
        Requests[i].Irp.CurrentLocation = 1;
        Requests[i].Irp.IoStatus.Information = 7;
        Requests[i].Irp.Tail.Overlay.CurrentStackLocation = Requests[i].Stack;
        Requests[i].Stack[0].DeviceObject = &Fdo;
        Requests[i].Stack[0].Parameters.Others.Argument1 = &Urbs[i];
    }
}

static VOID InitExtension(VOID)
{
    memset(&Extension, 0, sizeof(Extension));
    Fdo.DeviceExtension = &Extension;
    InitializeListHead(&Extension.IdleIrpList);
    InitializeListHead(&Extension.BadRequestList);
    IoCsqInitialize(&Extension.IdleIoCsq, USBPORT_InsertIdleIrp, USBPORT_RemoveIdleIrp, USBPORT_PeekNextIdleIrp, USBPORT_AcquireIdleLock,
                    USBPORT_ReleaseIdleLock, USBPORT_CompleteCanceledIdleIrp);
    IoCsqInitialize(&Extension.BadRequestIoCsq, USBPORT_InsertBadRequest, USBPORT_RemoveBadRequest, USBPORT_PeekNextBadRequest,
                    USBPORT_AcquireBadRequestLock, USBPORT_ReleaseBadRequestLock, USBPORT_CompleteCanceledBadRequest);
}

static VOID TestQueue(PIO_CSQ Csq, volatile LONG *Counter, volatile LONG *OtherCounter, PKSPIN_LOCK Lock, const char *Name)
{
    ULONG i;

    InitRequests();
    HOST_CHECK(!IoCsqRemoveNextIrp(Csq, NULL));

    for (i = 0; i < RTL_NUMBER_OF(Requests); i++)
    {
        IoCsqInsertIrp(Csq, &Requests[i].Irp, NULL);
        HOST_CHECK(Requests[i].Stack[0].Control & SL_PENDING_RETURNED);
    }
    *Counter = RTL_NUMBER_OF(Requests);
    *OtherCounter = 9;

    HOST_CHECK(IoCsqRemoveNextIrp(Csq, NULL) == &Requests[0].Irp);
    HOST_CHECK(IoCancelIrp(&Requests[2].Irp));
    CheckCompletions("2=c0000120 ", Name);
    HOST_CHECK_MSG(*Counter == RTL_NUMBER_OF(Requests) - 1 && *OtherCounter == 9, "%s: a cancel left the counters at %d and %d", Name,
                   (int)*Counter, (int)*OtherCounter);
    HOST_CHECK(IoCsqRemoveNextIrp(Csq, NULL) == &Requests[1].Irp && IoCsqRemoveNextIrp(Csq, NULL) == &Requests[3].Irp);
    HOST_CHECK(!IoCsqRemoveNextIrp(Csq, NULL) && !IoCancelIrp(&Requests[3].Irp));

    /* One that was cancelled before it came */
    InitRequests();
    Requests[0].Irp.Cancel = TRUE;
    IoCsqInsertIrp(Csq, &Requests[0].Irp, NULL);
    CheckCompletions("0=c0000120 ", Name);
    HOST_CHECK(!IoCsqRemoveNextIrp(Csq, NULL) && *Counter == RTL_NUMBER_OF(Requests) - 2);
    HOST_CHECK(!*Lock && KeGetCurrentIrql() == PASSIVE_LEVEL);
}

static VOID TestFlush(VOID)
{
    InitRequests();
    USBPORT_BadRequestFlush(&Fdo);
    CheckCompletions("", "nothing to flush");
    IoCsqInsertIrp(&Extension.BadRequestIoCsq, &Requests[1].Irp, NULL);
    IoCsqInsertIrp(&Extension.BadRequestIoCsq, &Requests[0].Irp, NULL);
    IoCsqInsertIrp(&Extension.IdleIoCsq, &Requests[2].Irp, NULL);
    USBPORT_BadRequestFlush(&Fdo);
    CheckCompletions("1=c000009d 0=c000009d ", "refused requests");
    HOST_CHECK(!IoCsqRemoveNextIrp(&Extension.BadRequestIoCsq, NULL) && IoCsqRemoveNextIrp(&Extension.IdleIoCsq, NULL) == &Requests[2].Irp);
}

static PIRP FakeIrp(ULONG Number)
{
    return (PIRP)(ULONG_PTR)(0x10000 + Number * 0x100);
}

static VOID TestTable(PUSBPORT_IRP_TABLE *Place, PIRP (NTAPI *Remove)(PDEVICE_OBJECT, PIRP), const char *Name)
{
    PUSBPORT_IRP_TABLE Table = calloc(1, sizeof(*Table));
    ULONG i;

    *Place = Table;
    Tables = 0;
    HOST_CHECK(!Remove(&Fdo, FakeIrp(0)));

    for (i = 0; i < 2 * TABLE_SIZE + 1; i++)
    {
        USBPORT_InsertIrpInTable(Table, FakeIrp(i));
        HOST_CHECK_MSG(Tables == i / TABLE_SIZE, "%s: %u tables after %u requests", Name, (unsigned)Tables + 1, (unsigned)i + 1);
    }

    /* A free place is used before there is another table */
    HOST_CHECK(Remove(&Fdo, FakeIrp(TABLE_SIZE + 5)) == FakeIrp(TABLE_SIZE + 5) && !Remove(&Fdo, FakeIrp(TABLE_SIZE + 5)));
    USBPORT_InsertIrpInTable(Table, FakeIrp(5000));
    HOST_CHECK(Table->LinkNextTable->irp[5] == FakeIrp(5000) && Tables == 2);

    for (i = 0; i < 2 * TABLE_SIZE + 1; i++)
        HOST_CHECK(Remove(&Fdo, FakeIrp(i == TABLE_SIZE + 5 ? 5000 : i)));
    for (i = 0; i < TABLE_SIZE; i++)
        HOST_CHECK(!Table->irp[i] && !Table->LinkNextTable->irp[i]);
    *Place = NULL;
}

static VOID CheckBugCheck(ULONG_PTR First, ULONG_PTR Second, ULONG_PTR Third, ULONG_PTR Fourth, const char *Name)
{
    HOST_CHECK_MSG(BugCheckValues[0] == (First ? BUGCODE_USB_DRIVER : 0) && BugCheckValues[1] == First && BugCheckValues[2] == Second &&
                   BugCheckValues[3] == Third && BugCheckValues[4] == Fourth, "%s: bug check %lx (%lx, %lx, %lx, %lx)", Name,
                   (unsigned long)BugCheckValues[0], (unsigned long)BugCheckValues[1], (unsigned long)BugCheckValues[2],
                   (unsigned long)BugCheckValues[3], (unsigned long)BugCheckValues[4]);
    memset(BugCheckValues, 0, sizeof(BugCheckValues));
}

static VOID TestBugChecks(VOID)
{
    PUSBPORT_IRP_TABLE Table = calloc(1, sizeof(*Table)), Next = calloc(1, sizeof(*Table));
    ULONG i;

    for (i = 0; i < TABLE_SIZE; i++)
        USBPORT_InsertIrpInTable(Table, FakeIrp(i));
    IsWithoutMemory = TRUE;
    if (!setjmp(BugCheck))
        USBPORT_InsertIrpInTable(Table, FakeIrp(TABLE_SIZE));
    IsWithoutMemory = FALSE;
    CheckBugCheck(1, 0, 0, 0, "no memory for a table");

    InitRequests();
    memset(Table, 0, sizeof(*Table));
    Table->LinkNextTable = Next;
    USBPORT_FindUrbInIrpTable(Table, &Urbs[0], &Requests[0].Irp);
    Table->irp[3] = &Requests[1].Irp;
    Next->irp[7] = &Requests[0].Irp;
    USBPORT_FindUrbInIrpTable(Table, &Urbs[2], &Requests[2].Irp);
    CheckBugCheck(0, 0, 0, 0, "a new request");
}

static VOID TestDoubleSubmit(VOID)
{
    PUSBPORT_IRP_TABLE Table = calloc(1, sizeof(*Table));

    InitRequests();
    Table->LinkNextTable = calloc(1, sizeof(*Table));
    Table->LinkNextTable->irp[7] = &Requests[0].Irp;

    if (!setjmp(BugCheck))
        USBPORT_FindUrbInIrpTable(Table, &Urbs[0], &Requests[0].Irp);
    CheckBugCheck(4, (ULONG_PTR)&Requests[0].Irp, (ULONG_PTR)&Urbs[0], 0, "a request that is still pending");

    if (!setjmp(BugCheck))
        USBPORT_FindUrbInIrpTable(Table, &Urbs[0], &Requests[1].Irp);
    CheckBugCheck(2, (ULONG_PTR)&Requests[0].Irp, (ULONG_PTR)&Requests[1].Irp, (ULONG_PTR)&Urbs[0], "an URB in two requests");
}

int main(void)
{
    InitExtension();
    TestQueue(&Extension.IdleIoCsq, (volatile LONG *)&Extension.IdleLockCounter, (volatile LONG *)&Extension.BadRequestLockCounter,
              &Extension.IdleIoCsqSpinLock, "idle requests");
    TestQueue(&Extension.BadRequestIoCsq, (volatile LONG *)&Extension.BadRequestLockCounter, (volatile LONG *)&Extension.IdleLockCounter,
              &Extension.BadRequestIoCsqSpinLock, "refused requests");
    TestFlush();
    TestTable(&Extension.PendingIrpTable, USBPORT_RemovePendingTransferIrp, "pending requests");
    TestTable(&Extension.ActiveIrpTable, USBPORT_RemoveActiveTransferIrp, "active requests");
    TestBugChecks();
    TestDoubleSubmit();
    return HOST_CHECK_DONE();
}
