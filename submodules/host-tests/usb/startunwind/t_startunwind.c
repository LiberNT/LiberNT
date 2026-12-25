/*
 * Host-native test: usbxhci XHCI_StartController failure-path unwind.
 *
 * Compiles the real driver translation unit against a kernel-type shim and
 * drives StartController/StopController against an emulated xHC register
 * file, injecting allocation failures at every ordinal and scripting
 * hardware failure modes. Asserts that no allocation, contiguous buffer or
 * callback object survives any failure exit, and that a successful
 * start/stop cycle is leak-free.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "ntddk.h"

/* ---------- allocation / object tracking ---------- */

#define TRACK_MAX 4096
typedef enum { TRK_POOL, TRK_CONTIG, TRK_CALLBACK } TRACK_KIND;
typedef struct {
    void *Ptr;
    size_t Size;
    TRACK_KIND Kind;
    int Ordinal;
    int Live;
} TRACK_ENTRY;
static TRACK_ENTRY g_Track[TRACK_MAX];
static int g_TrackCount = 0;
static int g_AllocOrdinal = 0;
static int g_FailOrdinal = -1;   /* allocation ordinal that must fail; -1 = none */
static int g_LiveCount = 0;
static uint64_t g_NextFakePA = 0x100000; /* fake physical addresses stay low for 32-bit reachability */
static int g_DoubleFree = 0;
static int g_BadFree = 0;
static int g_WorkItemQueued = 0;

static void TrackReset(void) {
    for (int i = 0; i < g_TrackCount; i++) g_Track[i].Live = 0;
    g_TrackCount = 0;
    g_LiveCount = 0;
    g_AllocOrdinal = 0;
    g_NextFakePA = 0x100000;
    g_DoubleFree = 0;
    g_BadFree = 0;
    g_WorkItemQueued = 0;
}

static int g_TraceAllocs = 0;
static TRACK_ENTRY *TrackAlloc(void *Ptr, size_t Size, TRACK_KIND Kind, int Ordinal) {
    if (g_TraceAllocs) printf("    alloc ord=%d kind=%d size=%zu\n", Ordinal, (int)Kind, Size);
    if (!Ptr) return NULL;
    if (g_TrackCount >= TRACK_MAX) { fprintf(stderr, "track overflow\n"); exit(2); }
    TRACK_ENTRY *E = &g_Track[g_TrackCount++];
    E->Ptr = Ptr; E->Size = Size; E->Kind = Kind; E->Ordinal = Ordinal; E->Live = 1;
    g_LiveCount++;
    return E;
}

static int TrackFree(void *Ptr, TRACK_KIND Kind) {
    if (!Ptr) return 0;
    /* prefer the live entry for this pointer: malloc reuse means a dead entry
     * from an earlier cycle can share the address */
    for (int pass = 0; pass < 2; pass++) {
    for (int i = 0; i < g_TrackCount; i++) {
        if (g_Track[i].Ptr == Ptr && g_Track[i].Kind == Kind && (pass == 0 ? g_Track[i].Live : 1)) {
            if (!g_Track[i].Live) { g_DoubleFree++; return -1; }
            if (g_TraceAllocs) printf("    free ord=%d kind=%d size=%zu\n", g_Track[i].Ordinal, (int)Kind, g_Track[i].Size);
            g_Track[i].Live = 0;
            g_LiveCount--;
            return 0;
        }
    }
    }
    g_BadFree++;
    return -1;
}

/* ---------- kernel API implementations ---------- */


PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE Type, SIZE_T Size, ULONG Tag) {
    (void)Type; (void)Tag;
    int Ord = ++g_AllocOrdinal;
    if (g_FailOrdinal == Ord) return NULL;
    void *P = calloc(1, Size ? Size : 1);
    TrackAlloc(P, Size, TRK_POOL, Ord);
    return P;
}
PVOID NTAPI ExAllocatePoolZero(POOL_TYPE Type, SIZE_T Size, ULONG Tag) {
    return ExAllocatePoolWithTag(Type, Size, Tag);
}
VOID NTAPI ExFreePoolWithTag(PVOID Ptr, ULONG Tag) {
    (void)Tag;
    if (!Ptr) return;
    if (TrackFree(Ptr, TRK_POOL) == 0) free(Ptr);
}

NTSTATUS NTAPI ExCreateCallback(PCALLBACK_OBJECT *Out, POBJECT_ATTRIBUTES Attr, BOOLEAN Create, BOOLEAN AllowMultiple) {
    (void)Attr; (void)Create; (void)AllowMultiple;
    int Ord = ++g_AllocOrdinal;
    if (g_FailOrdinal == Ord) return STATUS_INSUFFICIENT_RESOURCES;
    void *P = calloc(1, 64);
    TrackAlloc(P, 64, TRK_CALLBACK, Ord);
    *Out = P;
    return STATUS_SUCCESS;
}
VOID NTAPI ObfDereferenceObject(PVOID Ptr) {
    if (!Ptr) return;
    if (TrackFree(Ptr, TRK_CALLBACK) == 0) free(Ptr);
}

static KIRQL g_Irql = PASSIVE_LEVEL;
KIRQL NTAPI KeGetCurrentIrql(VOID) { return g_Irql; }
VOID NTAPI KeRaiseIrql(KIRQL New, PKIRQL Old) { *Old = g_Irql; g_Irql = New; }
VOID NTAPI KeLowerIrql(KIRQL New) { g_Irql = New; }
VOID NTAPI KeAcquireSpinLock(PKSPIN_LOCK L, PKIRQL Old) { (void)L; *Old = g_Irql; g_Irql = DISPATCH_LEVEL; }
VOID NTAPI KeReleaseSpinLock(PKSPIN_LOCK L, KIRQL Old) { (void)L; g_Irql = Old; }
VOID NTAPI KeAcquireSpinLockAtDpcLevel(PKSPIN_LOCK L) { (void)L; }
VOID NTAPI KeReleaseSpinLockFromDpcLevel(PKSPIN_LOCK L) { (void)L; }
VOID NTAPI KeInitializeSpinLock(PKSPIN_LOCK L) { *L = 0; }

VOID NTAPI KeInitializeEvent(PKEVENT E, EVENT_TYPE T, BOOLEAN S) { E->Type = T; E->Signaled = S; }
VOID NTAPI KeClearEvent(PKEVENT E) { E->Signaled = 0; }
LONG NTAPI KeSetEvent(PKEVENT E, LONG Inc, BOOLEAN Wait) { (void)Inc; (void)Wait; LONG p = E->Signaled; E->Signaled = 1; return p; }
LONG NTAPI KeReadStateEvent(PKEVENT E) { return E->Signaled; }
NTSTATUS NTAPI KeWaitForSingleObject(PVOID Obj, int Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout) {
    (void)Reason; (void)Mode; (void)Alertable; (void)Timeout;
    KEVENT *E = (KEVENT *)Obj;
    /* events in this harness are always already signaled unless a worker is
     * in flight, and workers never run; a nonzero timeout means "poll" */
    return E->Signaled ? STATUS_SUCCESS : STATUS_SUCCESS;
}
NTSTATUS NTAPI KeDelayExecutionThread(KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout) {
    (void)Mode; (void)Alertable; (void)Timeout;
    extern void MmioModelStep(int);
    MmioModelStep(20);
    return STATUS_SUCCESS;
}

VOID NTAPI KeInitializeDpc(PKDPC D, PVOID Routine, PVOID Context) { D->Routine = Routine; D->Context = Context; D->Queued = 0; }
BOOLEAN NTAPI KeInsertQueueDpc(PKDPC D, PVOID A, PVOID B) { (void)A; (void)B; D->Queued = 1; return 1; }
BOOLEAN NTAPI KeRemoveQueueDpc(PKDPC D) { BOOLEAN w = (BOOLEAN)D->Queued; D->Queued = 0; return w; }
VOID NTAPI KeFlushQueuedDpcs(VOID) { }
VOID NTAPI KeInitializeTimerEx(PKTIMER T, TIMER_TYPE Ty) { T->Type = Ty; T->Signaled = 0; }
BOOLEAN NTAPI KeSetTimer(PKTIMER T, LARGE_INTEGER Due, PKDPC D) { (void)Due; (void)D; T->Signaled = 0; return 0; }
BOOLEAN NTAPI KeCancelTimer(PKTIMER T) { (void)T; return 0; }
VOID NTAPI KeMemoryBarrier(VOID) { __sync_synchronize(); }

ULONG NTAPI KeQueryMaximumProcessorCountEx(USHORT Group) { (void)Group; return 1; }
ULONG NTAPI KeGetCurrentProcessorNumberEx(PVOID P) { (void)P; return 0; }
static uint64_t g_PerfCounter = 1000000;
LARGE_INTEGER NTAPI KeQueryPerformanceCounter(PLARGE_INTEGER Freq) {
    LARGE_INTEGER R;
    g_PerfCounter += 100;
    R.QuadPart = (int64_t)g_PerfCounter;
    if (Freq) Freq->QuadPart = 10000000;
    return R;
}
ULONG NTAPI ExSetTimerResolution(ULONG R, BOOLEAN Set) { (void)R; (void)Set; return 10000; }
VOID NTAPI ExInitializeWorkItem(PVOID Item, PVOID Routine, PVOID Context) { (void)Item; (void)Routine; (void)Context; }
VOID NTAPI ExQueueWorkItem(PVOID Item, WORK_QUEUE_TYPE Q) { (void)Item; (void)Q; g_WorkItemQueued++; }
VOID NTAPI ExNotifyCallback(PVOID Cb, PVOID A1, PVOID A2) { (void)Cb; (void)A1; (void)A2; }

NTSTATUS NTAPI ZwOpenKey(PHANDLE H, ACCESS_MASK A, POBJECT_ATTRIBUTES O) {
    (void)H; (void)A; (void)O;
    return STATUS_UNSUCCESSFUL;
}
NTSTATUS NTAPI ZwClose(HANDLE H) { (void)H; return STATUS_SUCCESS; }
NTSTATUS NTAPI ZwQueryValueKey(HANDLE H, PUNICODE_STRING N, int C, PVOID B, ULONG L, PULONG R) {
    (void)H; (void)N; (void)C; (void)B; (void)L; (void)R;
    return STATUS_UNSUCCESSFUL;
}
BOOLEAN NTAPI MmIsAddressValid(PVOID P) { return P != NULL; }

/* contiguous memory: page-aligned, tracked, low fake PA */
static void *g_PaMapPtr[TRACK_MAX];
static uint64_t g_PaMapPA[TRACK_MAX];
static int g_PaMapCount = 0;

static uint64_t FakePaFor(void *Ptr, size_t Size) {
    for (int i = 0; i < g_PaMapCount; i++)
        if (g_PaMapPtr[i] == Ptr) return g_PaMapPA[i];
    uint64_t Pa = g_NextFakePA;
    g_NextFakePA += ((uint64_t)Size + 0xFFFF) & ~0xFFFFULL;
    if (g_PaMapCount < TRACK_MAX) {
        g_PaMapPtr[g_PaMapCount] = Ptr;
        g_PaMapPA[g_PaMapCount] = Pa;
        g_PaMapCount++;
    }
    return Pa;
}

PVOID NTAPI MmAllocateContiguousMemorySpecifyCache(SIZE_T Size, PHYSICAL_ADDRESS Low, PHYSICAL_ADDRESS High, PHYSICAL_ADDRESS Boundary, MEMORY_CACHING_TYPE Cache) {
    (void)Low; (void)High; (void)Boundary; (void)Cache;
    int Ord = ++g_AllocOrdinal;
    if (g_FailOrdinal == Ord) return NULL;
    void *P = NULL;
    if (posix_memalign(&P, 4096, (Size + 4095) & ~4095ULL) != 0) return NULL;
    memset(P, 0, (Size + 4095) & ~4095ULL);
    TrackAlloc(P, Size, TRK_CONTIG, Ord);
    FakePaFor(P, Size);
    return P;
}
VOID NTAPI MmFreeContiguousMemory(PVOID Ptr) {
    if (!Ptr) return;
    if (TrackFree(Ptr, TRK_CONTIG) == 0) free(Ptr);
}
PHYSICAL_ADDRESS NTAPI MmGetPhysicalAddress(PVOID Ptr) {
    PHYSICAL_ADDRESS R;
    R.QuadPart = (int64_t)FakePaFor(Ptr, 4096);
    return R;
}

/* MMIO model step is defined further below; KeStall hooks into it */
VOID NTAPI KeStallExecutionProcessor(ULONG Microseconds) {
    extern void MmioModelStep(int);
    MmioModelStep((int)Microseconds);
}


/* ---------- xHC MMIO model ----------
 * A 64 KiB register file. Capability registers are preset before start;
 * USBCMD/USBSTS transitions are applied by MmioModelStep, which runs on
 * every stall/delay the driver performs while polling. */

#define MMIO_SIZE 0x10000
static uint8_t g_Mmio[MMIO_SIZE];

/* model scripting */
static int g_ModelSteps = 0;
static int g_ResetStepsRemaining = -1;
static int g_HceMode = 0;       /* 0 = never, 1 = always report HCE after run */

/* register offsets within the operational register space */
#define OP_USBCMD   0x00
#define OP_USBSTS   0x04
#define OP_PAGESIZE 0x08

static uint32_t MmioRead32(uint64_t Off) {
    uint32_t V;
    memcpy(&V, g_Mmio + Off, 4);
    return V;
}
static void MmioWrite32(uint64_t Off, uint32_t V) {
    memcpy(g_Mmio + Off, &V, 4);
}

static uint64_t g_OpBase = 0x20;   /* operational regs = base + CAPLENGTH */

void MmioModelStep(int Microseconds) {
    (void)Microseconds;
    g_ModelSteps++;
    uint32_t Cmd = MmioRead32(g_OpBase + OP_USBCMD);
    uint32_t Sts = MmioRead32(g_OpBase + OP_USBSTS);

    if ((Cmd & 0x2) != 0) {
        /* HCRST written: complete the reset after a few steps */
        if (g_HceMode == 2) return;   /* reset never completes */
        if (g_ResetStepsRemaining < 0) g_ResetStepsRemaining = 3;
        if (--g_ResetStepsRemaining == 0) {
            Cmd &= ~0x2u;          /* HCRST clears */
            Cmd &= ~0x1u;          /* RS cleared by reset */
            Sts |= 0x1u;           /* HCH: halted */
            Sts &= ~0x800u;        /* CNR clear: controller ready */
            MmioWrite32(g_OpBase + OP_USBCMD, Cmd);
            MmioWrite32(g_OpBase + OP_USBSTS, Sts);
        }
        return;
    }

    if ((Cmd & 0x1) != 0) {
        /* RS=1: running, not halted */
        Sts &= ~0x1u;
        if (g_HceMode) Sts |= 0x1000u;  /* inject host controller error */
        else Sts &= ~0x1000u;
    } else {
        /* RS=0: halted */
        Sts |= 0x1u;
    }
    MmioWrite32(g_OpBase + OP_USBSTS, Sts);
}

/* preset a plausible qemu-like xHC capability profile */
static unsigned g_Addr64 = 1;
static void MmioPreset(unsigned HciVersion, unsigned MaxSlots, unsigned MaxPorts, unsigned MaxScratch) {
    memset(g_Mmio, 0, sizeof(g_Mmio));
    g_ModelSteps = 0;
    g_ResetStepsRemaining = -1;
    /* capability registers (offsets from xHCI spec) */
    g_Mmio[0x00] = 0x20;                          /* CAPLENGTH */
    g_Mmio[0x02] = (uint8_t)(HciVersion & 0xFF);  /* HCIVERSION lo */
    g_Mmio[0x03] = (uint8_t)(HciVersion >> 8);    /* HCIVERSION hi */
    /* HCSPARAMS1: MaxSlots[7:0] MaxInterrupters[18:8] MaxPorts[31:24] */
    MmioWrite32(0x04, (MaxSlots & 0xFF) | (8u << 8) | ((uint32_t)MaxPorts << 24));
    /* HCSPARAMS2: IST[3:0]=2 ERST Max[7:4]=4 MaxScratch[25:21|31:27] */
    uint32_t scratchHi = (MaxScratch >> 5) & 0x1F, scratchLo = MaxScratch & 0x1F;
    MmioWrite32(0x08, 2u | (4u << 4) | (scratchLo << 21) | (scratchHi << 27));
    /* HCSPARAMS3: no latency */
    MmioWrite32(0x0C, 0);
    /* HCCPARAMS: 64bit[0]=1 64b-context[2]=0 ppc[3]=1 indicators[4]=1
     *            lightreset[5]=0 pstreams[15:12]=0 extcapptr[31:16] */
    uint32_t extcapPtr = 0x100 >> 2; /* first extcap at byte 0x100, in dwords */
    MmioWrite32(0x10, (g_Addr64 ? 1u : 0u) | (1u << 3) | (1u << 4) | ((uint32_t)extcapPtr << 16));
    /* DBOFF, RTSOFF */
    MmioWrite32(0x14, 0x3000);
    MmioWrite32(0x18, 0x2000);

    /* extended capability chain at 0x100: one USB3 protocol cap covering
     * ports 1..MaxPorts, then end of chain */
    /* byte 0x100 dword0: id=2 next=0 ; dword1 revision: major=3 minor=0 + name 'USB ' ; dword2 portinfo */
    MmioWrite32(0x100, 0x02);
    MmioWrite32(0x104, (3u << 24) | (0u << 16) | 0x20);  /* rev major/minor + misc */
    MmioWrite32(0x108, 1u | ((uint32_t)MaxPorts << 8));  /* port offset 1, count */
    MmioWrite32(0x10C, 0);

    /* initial operational state: halted, ready */
    MmioWrite32(g_OpBase + OP_USBCMD, 0);
    MmioWrite32(g_OpBase + OP_USBSTS, 0x1);  /* HCH set */
    MmioWrite32(g_OpBase + OP_PAGESIZE, 0x1); /* 4 KiB pages */
}



/* ---------- link-time stubs for symbols outside start/stop paths ---------- */
#ifndef min
#define min(a, b) ((a) < (b) ? (a) : (b))
#endif
#ifndef max
#define max(a, b) ((a) > (b) ? (a) : (b))
#endif

/* ---------- the driver under test ---------- */

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmultichar"
#include "../../../../drivers/usb/usbxhci/usbxhci.c"
#pragma GCC diagnostic pop


/* min/max as functions too: the driver uses them unqualified in places where
 * the macro forms above already apply; these cover any residual references. */
static int g_StubTtUsed = 0;

BOOLEAN XHCI_EndpointNeedsTt(_In_ PUSBPORT_ENDPOINT_PROPERTIES EndpointProperties) {
    (void)EndpointProperties;
    g_StubTtUsed++;
    return FALSE;
}
VOID XHCI_ApplyTtInfo(_In_ PUSBPORT_ENDPOINT_PROPERTIES EndpointProperties,
                      _In_opt_ PXHCI_DEVICE_SLOT HubSlot,
                      _Inout_ PXHCI_SLOT_CONTEXT SlotContext) {
    (void)EndpointProperties; (void)HubSlot; (void)SlotContext;
    g_StubTtUsed++;
}
ULONG NTAPI USBPORT_GetHciMn(VOID) { return USBPORT_HCI_MN; }
NTSTATUS NTAPI USBPORT_RegisterUSBPortDriver(PDRIVER_OBJECT D, ULONG V, PUSBPORT_REGISTRATION_PACKET P) {
    (void)D; (void)V; (void)P;
    return STATUS_SUCCESS;
}

/* ---------- scenario engine ---------- */

#define SHARED_BUFFER_SIZE (4 * 1024 * 1024)
static void *g_SharedBuffer = NULL;
static uint64_t g_SharedBufferPA = 0;

typedef struct {
    const char *Name;
    int FailOrdinal;
    int HceMode;
    unsigned HciVersion;
    unsigned MaxSlots;
    unsigned MaxPorts;
    unsigned Addr64;
    int ExpectSuccess;   /* -1 = don't care */
} SCENARIO;

static int g_Failures = 0;
static int g_Checks = 0;

#define CHECK(cond, ...) do { \
    g_Checks++; \
    if (!(cond)) { g_Failures++; printf("  FAIL: "); printf(__VA_ARGS__); printf("\n"); } \
} while (0)

static void SetupResources(USBPORT_RESOURCES *Res) {
    memset(Res, 0, sizeof(*Res));
    Res->ResourcesTypes = USBPORT_RESOURCES_MEMORY | USBPORT_RESOURCES_INTERRUPT;
    Res->InterruptVector = 11;
    Res->InterruptLevel = 11;
    Res->InterruptAffinity = 1;
    Res->ShareVector = TRUE;
    Res->InterruptMode = LevelSensitive;
    Res->InterruptFlags = 0;
    Res->ResourceBase = g_Mmio;
    Res->IoSpaceLength = MMIO_SIZE;
    Res->StartVA = (ULONG_PTR)g_SharedBuffer;
    Res->StartPA = g_SharedBufferPA;
    Res->LegacySupport = 0;
}

static int RunScenario(const SCENARIO *Sc, int Verbose) {
    int LeaksBefore, Result = 0;
    MPSTATUS MpStatus;
    USBPORT_RESOURCES Res;
    PXHCI_EXTENSION Extension;

    TrackReset();
    g_FailOrdinal = Sc->FailOrdinal;
    g_HceMode = Sc->HceMode;
    g_Addr64 = Sc->Addr64;
    MmioPreset(Sc->HciVersion, Sc->MaxSlots, Sc->MaxPorts, 8);

    /* usbport preallocates the common buffer reservation; size advertised
     * through the registration packet the DriverEntry fill-in leaves behind.
     * The harness seeds it directly. */
    XhciRegPacket.MiniPortResourcesSize = SHARED_BUFFER_SIZE;

    SetupResources(&Res);

    Extension = calloc(1, sizeof(XHCI_EXTENSION));
    Extension->Signature = 0x2E494348; /* arbitrary nonzero; driver does not validate it on start */

    MpStatus = XHCI_StartController(Extension, &Res);

    int Success = (MpStatus == MP_STATUS_SUCCESS);
    if (Success) {
        XHCI_StopController(Extension, FALSE);
    }

    /* accounting: every tracked object must be released, no matter how the
     * start ended. The shared buffer is usbport-owned and not tracked. */
    CHECK(g_LiveCount == 0,
          "%s: %d tracked allocation(s) still live after %s (ordinal=%d)",
          Sc->Name, g_LiveCount, Success ? "start+stop" : "failed start", Sc->FailOrdinal);
    if (g_LiveCount != 0) {
        for (int i = 0; i < g_TrackCount; i++) {
            if (g_Track[i].Live) {
                printf("    leaked: kind=%d size=%zu ordinal=%d\n",
                       (int)g_Track[i].Kind, g_Track[i].Size, g_Track[i].Ordinal);
            }
        }
    }
    CHECK(g_DoubleFree == 0, "%s: %d double-free(s)", Sc->Name, g_DoubleFree);
    CHECK(g_BadFree == 0, "%s: %d free(s) of untracked memory", Sc->Name, g_BadFree);
    if (Sc->ExpectSuccess >= 0) {
        CHECK(Success == Sc->ExpectSuccess,
              "%s: start %s but expected %s (MpStatus=0x%lx)",
              Sc->Name, Success ? "succeeded" : "failed",
              Sc->ExpectSuccess ? "success" : "failure", (unsigned long)MpStatus);
    }
    if (Verbose) {
        printf("  %s: MpStatus=0x%lx allocs=%d leaks=%d\n",
               Sc->Name, (unsigned long)MpStatus, g_AllocOrdinal, g_LiveCount);
    }
    LeaksBefore = g_LiveCount;
    free(Extension);
    (void)LeaksBefore;
    return Success;
}

int main(void) {
    int BaselineAllocs;

    /* page-aligned usbport-owned shared common buffer */
    if (posix_memalign(&g_SharedBuffer, 4096, SHARED_BUFFER_SIZE) != 0) {
        fprintf(stderr, "no shared buffer\n");
        return 2;
    }
    memset(g_SharedBuffer, 0, SHARED_BUFFER_SIZE);
    g_SharedBufferPA = 0x2000000; /* low, 32-bit reachable */
    /* register it so MmGetPhysicalAddress on the shared buffer stays consistent */
    FakePaFor(g_SharedBuffer, SHARED_BUFFER_SIZE);
    /* force the exact PA the resources advertise */
    for (int i = 0; i < g_PaMapCount; i++)
        if (g_PaMapPtr[i] == g_SharedBuffer) g_PaMapPA[i] = g_SharedBufferPA;

    printf("== usbxhci start-unwind host test ==\n");

    /* 1. baseline: successful start then stop */
    {
        SCENARIO Sc = { "baseline-success", -1, 0, 0x0110, 64, 4, 1, 1 };
        g_TraceAllocs = 1;
        RunScenario(&Sc, 1);
        g_TraceAllocs = 0;
        BaselineAllocs = g_AllocOrdinal;
        printf("baseline consumed %d allocations\n", BaselineAllocs);
        /* depth markers: a real start programs CRCR and DCBAAP and sets RS */
        printf("  depth: USBCMD=0x%x DCBAAPlo=0x%x CRCRlo=0x%x ERSTBA=0x%x\n",
               MmioRead32(g_OpBase + 0x00),
               MmioRead32(g_OpBase + 0x30),
               MmioRead32(g_OpBase + 0x18),
               MmioRead32(0x2000 + 0x20));
    }

    /* 2. inject a failure at every allocation ordinal the baseline hit */
    for (int Ord = 1; Ord <= BaselineAllocs; Ord++) {
        char Name[80];
        snprintf(Name, sizeof(Name), "fail-alloc-%d", Ord);
        SCENARIO Sc = { "", Ord, 0, 0x0110, 64, 4, 1, -1 };
        Sc.Name = strdup(Name);
        RunScenario(&Sc, 1);
    }

    /* 2b. 32-bit controller profile: the bounce pool and the deeper unwind
     * paths only engage when DMA is constrained */
    {
        int Allocs32;
        SCENARIO Base32 = { "baseline-32bit", -1, 0, 0x0110, 64, 4, 0, 1 };
        g_TraceAllocs = 1;
        RunScenario(&Base32, 1);
        g_TraceAllocs = 0;
        Allocs32 = g_AllocOrdinal;
        printf("32-bit baseline consumed %d allocations\n", Allocs32);
        for (int Ord = 1; Ord <= Allocs32; Ord++) {
            char Name[80];
            snprintf(Name, sizeof(Name), "fail32-alloc-%d", Ord);
            SCENARIO Sc = { "", Ord, 0, 0x0110, 64, 4, 0, -1 };
            Sc.Name = strdup(Name);
            if (Ord == 2) g_TraceAllocs = 1;
            RunScenario(&Sc, 1);
            g_TraceAllocs = 0;
        }
        /* HCE failure after a fully-programmed 32-bit start: the deepest exit */
        SCENARIO Hce32 = { "hce-persistent-32bit", -1, 1, 0x0110, 64, 4, 0, 0 };
        RunScenario(&Hce32, 1);
    }

    /* 2c. reset never completes: failure after every allocation succeeded,
     * before the controller ever ran */
    {
        SCENARIO Sc = { "reset-stuck", -1, 2, 0x0110, 64, 4, 1, 0 };
        RunScenario(&Sc, 1);
    }
    {
        SCENARIO Sc = { "reset-stuck-32bit", -1, 2, 0x0110, 64, 4, 0, 0 };
        RunScenario(&Sc, 1);
    }

    /* 3. hardware failure modes */
    {
        SCENARIO Sc = { "hci-version-zero", -1, 0, 0x0000, 64, 4, 1, 0 };
        RunScenario(&Sc, 1);
    }
    {
        SCENARIO Sc = { "zero-slots", -1, 0, 0x0110, 0, 4, 1, 0 };
        RunScenario(&Sc, 1);
    }
    {
        SCENARIO Sc = { "hce-persistent", -1, 1, 0x0110, 64, 4, 1, 0 };
        RunScenario(&Sc, 1);
    }

    /* 4. repeated start/stop cycling on one extension */
    {
        USBPORT_RESOURCES Res;
        PXHCI_EXTENSION Extension = calloc(1, sizeof(XHCI_EXTENSION));
        int CycleLeaks = 0;
        TrackReset();
        g_FailOrdinal = -1;
        g_HceMode = 0;
        g_Addr64 = 1;
        MmioPreset(0x0110, 64, 4, 8);
        XhciRegPacket.MiniPortResourcesSize = SHARED_BUFFER_SIZE;
        SetupResources(&Res);
        g_TraceAllocs = 1;
        for (int Cycle = 0; Cycle < 3; Cycle++) {
            if (Cycle == 2) {
                memset(g_Mmio, 0xff, sizeof(g_Mmio));
                XhciRegPacket.MiniPortResourcesSize = 929792;
                CHECK(XHCI_StartController(Extension, &Res) != MP_STATUS_SUCCESS,
                      "unavailable controller accepted on restart");
                CHECK(g_LiveCount == 0, "unavailable controller leaked resources");
                XhciRegPacket.MiniPortResourcesSize = SHARED_BUFFER_SIZE;
                MmioPreset(0x0110, 64, 4, 8);
                MmioWrite32(0x18, 0xffffffe0);
                CHECK(XHCI_StartController(Extension, &Res) != MP_STATUS_SUCCESS,
                      "out-of-range runtime offset accepted");
                MmioWrite32(0x18, MMIO_SIZE - 0x20);
                CHECK(XHCI_StartController(Extension, &Res) != MP_STATUS_SUCCESS,
                      "truncated interrupter accepted");
                MmioWrite32(0x18, 0x2000);
                MmioWrite32(0x14, 0xfffffffc);
                CHECK(XHCI_StartController(Extension, &Res) != MP_STATUS_SUCCESS,
                      "out-of-range doorbell offset accepted");
                CHECK(g_LiveCount == 0, "invalid offsets leaked resources");
                MmioPreset(0x0110, 64, 4, 8);
            }
            printf("    -- cycle %d start --\n", Cycle);
            MPSTATUS Ms = XHCI_StartController(Extension, &Res);
            g_Checks++;
            if (Ms != MP_STATUS_SUCCESS) {
                g_Failures++;
                printf("  FAIL: cycle %d start failed (0x%lx)\n", Cycle, (unsigned long)Ms);
                break;
            }
            printf("    -- cycle %d stop --\n", Cycle);
            XHCI_StopController(Extension, FALSE);
        }
        g_TraceAllocs = 0;
        CHECK(g_LiveCount == 0, "start-stop-cycles: %d live allocation(s) after 3 cycles", g_LiveCount);
        for (int i = 0; i < g_TrackCount; i++)
            if (g_Track[i].Live)
                printf("    cycle-leak: kind=%d size=%zu ordinal=%d\n", (int)g_Track[i].Kind, g_Track[i].Size, g_Track[i].Ordinal);
        printf("  start-stop-cycles: leaks=%d\n", g_LiveCount);
        free(Extension);
        (void)CycleLeaks;
    }

    printf("== %d checks, %d failures ==\n", g_Checks, g_Failures);
    free(g_SharedBuffer);
    return g_Failures ? 1 : 0;
}
