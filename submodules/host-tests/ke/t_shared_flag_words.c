/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     A flag of an enlistment, object header, ALPC port or device node is kept while another one changes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/tm/enlist.c"
#include "ntos/ob/oblifetime.c"
#include "ntos/alpc/alpccompl.c"
#include "ntos/io/pnpmgr/pnpnode.c"
#include <hostrt.h>
#include <sys/mman.h>

#define PAGE 0x1000
#define OBJECT_BYTES (4 * PAGE)

KSPIN_LOCK IopDeviceTreeLock;

static PUCHAR Pages;
static PVOID Word;
static UCHAR Other;
static ULONG Changes;

/* The object lies across two pages and the one that ends with its flags is read-only: another processor sets a flag just before the store */
static BOOLEAN ChangeBeforeStore(PVOID Address)
{
    if (Address != Word || Changes != 0)
        return FALSE;
    if (mprotect(Pages, PAGE, PROT_READ | PROT_WRITE) != 0)
        return FALSE;
    Changes++;
    InterlockedOr8((PCHAR)Word, (CHAR)Other);
    return TRUE;
}

static PVOID Place(SIZE_T FlagsOffset, UCHAR OtherFlag)
{
    PUCHAR Object = Pages + PAGE - ((FlagsOffset + 16) & ~(SIZE_T)15);

    HostFaultHook = NULL;
    HOST_CHECK(mprotect(Pages, PAGE, PROT_READ | PROT_WRITE) == 0);
    RtlZeroMemory(Pages, OBJECT_BYTES);
    Word = Object + FlagsOffset;
    Other = OtherFlag;
    Changes = 0;
    return Object;
}

static VOID Arm(VOID)
{
    HostFaultHook = ChangeBeforeStore;
    HOST_CHECK(mprotect(Pages, PAGE, PROT_READ) == 0);
}

static VOID CheckFlags(PCSTR What, ULONG Flags, ULONG Expected)
{
    HostFaultHook = NULL;
    HOST_CHECK_MSG(Changes == 1, "%s: %u changes from the other processor", What, Changes);
    HOST_CHECK_MSG(Flags == Expected, "%s: flags %#x, expected %#x", What, Flags, Expected);
}

VOID TmpAcquireMutex(PKMUTANT Mutex) { }
VOID TmpReleaseMutex(PKMUTANT Mutex) { }
BOOLEAN TmpPumpTransaction(PKTRANSACTION Transaction) { return FALSE; }
VOID NTAPI AlpcpAcquireDomainLock(PALPC_PORT_DOMAIN Domain) { }
VOID NTAPI AlpcpReleaseDomainLock(PALPC_PORT_DOMAIN Domain) { }

/* The handle of an enlistment and that of its resource manager close at the same time, each under a mutex of its own */
static VOID TestEnlistment(VOID)
{
    static KTRANSACTION Transaction;
    PKENLISTMENT Enlistment = Place(FIELD_OFFSET(KENLISTMENT, Flags), KENLISTMENT_FLAG_OFFLINE);

    Enlistment->Transaction = &Transaction;
    Enlistment->Flags = KENLISTMENT_FLAG_SUPERIOR;
    Arm();
    TmpAbandonEnlistment(Enlistment, 0);
    CheckFlags("enlistment", Enlistment->Flags,
               KENLISTMENT_FLAG_SUPERIOR | KENLISTMENT_FLAG_CLOSED | KENLISTMENT_FLAG_OFFLINE);
}

static VOID TestObjectHeader(VOID)
{
    POBJECT_HEADER Header = Place(FIELD_OFFSET(OBJECT_HEADER, Flags), OB_FLAG_PERMANENT);

    Header->Flags = OB_FLAG_CREATE_INFO | OB_FLAG_KERNEL_MODE;
    Arm();
    ObDeleteCapturedInsertInfo(&Header->Body);
    CheckFlags("object header", Header->Flags, OB_FLAG_KERNEL_MODE | OB_FLAG_PERMANENT);
}

static VOID TestPort(VOID)
{
    static KALPC_COMPLETION_LIST_HEADER ListHeader;
    static KALPC_COMPLETION_LIST List;
    static LONG Bitmap[4];
    PALPC_PORT Port = Place(FIELD_OFFSET(ALPC_PORT, Flags), ALPC_PORT_FLAG_CLOSED);

    List.Header = &ListHeader;
    List.Bitmap = Bitmap;
    List.BitmapSize = sizeof(Bitmap);
    Port->CompletionList = &List;
    Port->Flags = ALPC_PORT_FLAG_HAS_COMPLETION_LIST;
    Arm();
    HOST_CHECK(AlpcpRundownCompletionList(Port) == STATUS_SUCCESS);
    CheckFlags("port", Port->Flags,
               ALPC_PORT_FLAG_HAS_COMPLETION_LIST | ALPC_PORT_FLAG_COMPLETION_RUNDOWN | ALPC_PORT_FLAG_CLOSED);
}

static VOID TestDeviceNode(VOID)
{
    PDEVICE_NODE Node = Place(FIELD_OFFSET(DEVICE_NODE, Flags), DNF_MADEUP);

    Node->Flags = DNF_HAS_PROBLEM;
    Arm();
    PiClearDevNodeProblem(Node);
    CheckFlags("device node problem", Node->Flags, DNF_MADEUP);

    Node = Place(FIELD_OFFSET(DEVICE_NODE, Flags), DNF_MADEUP);
    Arm();
    PiSetDevNodeFlag(Node, DNF_ENUMERATED);
    CheckFlags("device node flag", Node->Flags, DNF_ENUMERATED | DNF_MADEUP);
}

int main(void)
{
    Pages = mmap(NULL, OBJECT_BYTES, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    HOST_CHECK(Pages != MAP_FAILED);

    TestEnlistment();
    TestObjectHeader();
    TestPort();
    TestDeviceNode();
    return HOST_CHECK_DONE();
}
