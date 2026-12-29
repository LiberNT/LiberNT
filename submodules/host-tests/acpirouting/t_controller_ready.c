/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tell firmware through _REG that its embedded controller is driven
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define AML_HOST_REGIONS
#include "aml_host.h"
#include "ntos/bus/ec.h"
#include <oprghdlr.h>

static int LbpNotify(AML_CONTEXT *Context, AML_NODE *Node, uint64_t Code) { return 1; }

typedef struct _BUS_WORK { ULONG Unused; } BUS_WORK;
static struct { ULONG Unused; } Events, *LbpEvents = (PVOID)&Events;
static PBUS_DEVICE LbpEventBus = &Bus;
static const EC_HOST LbpControllerHost;
static ULONG Maps, Works, Flag, PeerRan;

static PVOID LbpEventAllocate(size_t Size) { return malloc(Size); }
static VOID LbpEventFree(PVOID Block) { free(Block); }
static PVOID LbpCreateWork(VOID) { ++Works; return calloc(1, sizeof(BUS_WORK)); }
static VOID LbpDeleteWork(PVOID Work) { --Works; free(Work); }
static BOOLEAN LbpMapEventRegister(unsigned Space, uint64_t Address, unsigned Length, void **Handle) { ++Maps; *Handle = &Maps; return Address != 0; }
static VOID LbpUnmapEventRegister(void *Handle, unsigned Length) { HOST_CHECK(Handle == &Maps); --Maps; }

int LbpSpaceAvailable(const AML_NODE *Region, unsigned Space) { return 0; }

int
LbpAccessRegion(AML_NODE *Node, uint64_t Offset, unsigned Width, int Write, uint64_t *Value)
{
    HOST_CHECK(Node->Space == 3 && !Offset && Width == 1);
    if (Write)
        Flag = (ULONG)*Value;
    else
        *Value = Flag;
    return 1;
}

#include "controller_module.h"

static ULONG
Evaluate(PCSTR Path)
{
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;
    AML_VALUE Value = {0};

    LbpAcquireAml();
    LbpOpenContext(&Context, &Heap);
    HOST_CHECK(AmlEvaluate(&Context, Firmware(Path), NULL, 0, &Value) && Value.Kind == AmlInteger);
    LbpFreeHeap(&Heap);
    LbpReleaseAml();
    return (ULONG)Value.Number;
}

static VOID
Add(PCSTR Path, ULONGLONG Data)
{
    BUS_CONTROLLER_INFO Info = {.Address = {Data, 0x66}, .Space = {1, 1}, .Gpe = 11};

    LbpAcquireAml();
    LbpAddController(Firmware(Path), &Info);
    HOST_CHECK(LbpAmlOwned() && IsListEmpty(&LbpWaiters));
    LbpReleaseAml();
}

static NTSTATUS
OtherMethod(PVOID Parameter)
{
    PeerRan = Evaluate("\\_SB.ECSH.TEMP");
    return STATUS_SUCCESS;
}

static PEER Peer;
static VOID RunPeer(VOID) { StartPeer(&Peer, OtherMethod, NULL); }

int
main(void)
{
    LoadFirmware(TEST_AML);

    /* The registers are in shared memory: only _REG says that the temperature there is valid */
    HOST_CHECK(Evaluate("\\_SB.ECSH.TEMP") == 0x0B74);
    DuringSleep = RunPeer;
    Add("\\_SB.ECSH", 0x62);
    HOST_CHECK(Read("\\_SB.ECSH.CALL") == 1 && Read("\\_SB.ECSH.STAT") == 1);
    HOST_CHECK(Read("\\_SB.ECSH.DONE") == 1 && Slept == 200);
    HOST_CHECK(Evaluate("\\_SB.ECSH.TEMP") == 0x0AAC + 710);
    HOST_CHECK(JoinPeer(&Peer) == STATUS_SUCCESS && PeerRan == 0x0AAC + 710);

    /* One call for each controller, however often it is found */
    Add("\\_SB.ECSH", 0x62);
    HOST_CHECK(Read("\\_SB.ECSH.CALL") == 1 && Maps == 2 && Works == 1);

    /* With a region the call is the same, and the region works inside it, after the sleep too */
    Add("\\_SB.ECRG", 0x62);
    HOST_CHECK(Read("\\_SB.ECRG.CALL") == 1 && Read("\\_SB.ECRG.STAT") == 1);
    HOST_CHECK(Read("\\_SB.ECRG.DONE") == 1 && Slept == 250 && Flag == 1);
    HOST_CHECK(Firmware("\\_SB.ECRG.ERAM")->Registered && !Firmware("\\_SB.ECRG.ERAM")->Owner);

    /* Without _REG, or with one that fails, the controller is still driven */
    Add("\\_SB.ECNR", 0x62);
    Add("\\_SB.ECBD", 0x62);
    HOST_CHECK(Read("\\_SB.ECBD.CALL") == 1 && Maps == 8 && Works == 4);

    /* Registers that cannot be mapped: firmware is not told that the controller is there */
    while (LbpControllers)
    {
        BUS_CONTROLLER *Controller = LbpControllers;
        LbpControllers = Controller->Next;
        LbpFreeController(Controller);
    }
    HOST_CHECK(!Maps && !Works);
    Add("\\_SB.ECSH", 0);
    HOST_CHECK(!LbpControllers && !Maps && !Works && Read("\\_SB.ECSH.CALL") == 1);

    LbpFreeHeap(&LbpNamespaceHeap);
    return HOST_CHECK_DONE();
}
