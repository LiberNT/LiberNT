# PROJECT:     LiberNT graphics host tests
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     Exercise the Pi 4 miniport's V3D power, bridge and reset sequences against a firmware model
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--root", type=Path, required=True)
parser.add_argument("--cc", required=True)
args = parser.parse_args()
driver = args.root / "drivers/directx/rpi4v3d"
source = (driver / "wddm_hw.c").read_text()
header = (driver / "wddm_hw.h").read_text()
code = source[source.index("#define V3D42_MBOX_BASE"):source.index("NTSTATUS\nV3d42OpenHardware(")]
hw = header[header.index("typedef struct"):header.index("} V3D42_HW;") + len("} V3D42_HW;")]
interrupt = (args.root / "drivers/platform/rpi3winsync/drivers/mailbox/bcm2836/interrupt.c").read_text()
dpc = interrupt[interrupt.index("_Use_decl_annotations_\nVOID RpiqMailboxDpc"):interrupt.index("RPIQ_NONPAGED_SEGMENT_END")]
broker = (args.root / "drivers/platform/rpi3winsync/reactos-compat/mailbox/firmware.c").read_text()
broker = broker[broker.index("enum\n"):]
device_source = (args.root / "drivers/platform/rpi3winsync/drivers/mailbox/bcm2836/device.c").read_text()
prepare_start = device_source.index("_Use_decl_annotations_\nNTSTATUS RpiqPrepareHardware")
prepare = device_source[prepare_start:device_source.index("\n/*++", prepare_start)]
filter_start = device_source.find("static NTSTATUS NTAPI\nRpiqFilterResourceRequirements(")
resource_filter = ""
filter_call = ""
registration = ""
framework = (args.root / "sdk/lib/drivers/wdf/shared/core/fxdeviceinitapi.cpp").read_text()
setter_start = framework.index("__drv_maxIRQL(PASSIVE_LEVEL)\nVOID\nNTAPI\nWDFEXPORT(WdfFdoInitSetEventCallbacks)(")
setter = framework[setter_start:framework.index("\n__drv_maxIRQL", setter_start + 1)]
if filter_start >= 0:
    resource_filter = device_source[filter_start:device_source.index("\n/*++", filter_start)]
    registration_start = device_source.index("    WDF_FDO_EVENT_CALLBACKS_INIT(&fdoCallbacks);")
    registration_end = device_source.index("    WdfFdoInitSetEventCallbacks(DeviceInit, &fdoCallbacks);", registration_start)
    registration = """
static void register_callbacks(PWDFDEVICE_INIT DeviceInit) {
    WDF_FDO_EVENT_CALLBACKS fdoCallbacks;
""" + device_source[registration_start:registration_end] + """
    WdfFdoInitSetEventCallbacks(DeviceInit, &fdoCallbacks);
}
"""
    filter_call = r"""
    WDFDEVICE_INIT DeviceInit = {0}, rejected = {0};
    WDF_FDO_EVENT_CALLBACKS incomplete = {
        .Size = sizeof(WDF_FDO_EVENT_CALLBACKS),
        .EvtDeviceFilterAddResourceRequirements = RpiqFilterResourceRequirements
    };
    WdfFdoInitSetEventCallbacks(&rejected, &incomplete);
    assert(rejected_callbacks == 1 && !rejected.Fdo.EventCallbacks.EvtDeviceFilterAddResourceRequirements);
    register_callbacks(&DeviceInit);
    assert(rejected_callbacks == 1);
    assert(DeviceInit.Fdo.EventCallbacks.EvtDeviceFilterAddResourceRequirements);
    assert(DeviceInit.Fdo.EventCallbacks.EvtDeviceRemoveAddedResources);
    assert(DeviceInit.Fdo.EventCallbacks.EvtDeviceFilterAddResourceRequirements(NULL, &requirements) == STATUS_SUCCESS);
"""

fixture = r"""
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include <pthread.h>
#include <stdlib.h>
typedef unsigned ULONG, *PULONG;
typedef uintptr_t ULONG_PTR;
typedef int NTSTATUS;
typedef long long LONGLONG;
typedef unsigned char UCHAR, *PUCHAR, BOOLEAN;
typedef void VOID, *PVOID;
typedef PVOID PUNICODE_STRING;
typedef union { struct { ULONG LowPart; int HighPart; }; long long QuadPart; } PHYSICAL_ADDRESS;
#define TRUE 1
#define FALSE 0
#define MAXULONG (~0u)
#define PASSIVE_LEVEL 0
#define KeGetCurrentIrql() PASSIVE_LEVEL
#define NT_ASSERT assert
#define RtlZeroMemory(p, n) memset((p), 0, (n))
#define STATUS_SUCCESS 0
#define STATUS_INVALID_DEVICE_STATE -1
#define STATUS_DEVICE_HARDWARE_ERROR -2
#define STATUS_INSUFFICIENT_RESOURCES -3
#define STATUS_DEVICE_NOT_READY -4
#define STATUS_DEVICE_POWER_FAILURE -5
#define STATUS_INVALID_PARAMETER -6
#define STATUS_DEVICE_CONFIGURATION_ERROR -7
#define STATUS_INTEGER_OVERFLOW -8
#define STATUS_IO_TIMEOUT -9
#define STATUS_DEVICE_BUSY -10
#define STATUS_UNSUCCESSFUL -11
#define NT_SUCCESS(s) ((s) >= 0)
static int DbgPrint(const char *format, ...) { (void)format; return 0; }
#define MmNonCached 0
#define _ARM64_BARRIER_SY 0
static unsigned barriers;
#define __dsb(kind) ((void)(kind), ++barriers)
#define KeMemoryBarrier() (++barriers)
#define NTAPI
#define DPRINT1 DbgPrint
#define Executive 0
#define KernelMode 0
typedef struct { pthread_mutex_t lock; int complete; } RTL_RUN_ONCE, *PRTL_RUN_ONCE;
#define RTL_RUN_ONCE_INIT {PTHREAD_MUTEX_INITIALIZER, 0}
typedef struct { pthread_mutex_t lock; int held; } KMUTEX;
static NTSTATUS RtlRunOnceExecuteOnce(PRTL_RUN_ONCE once,
    ULONG (*init)(PRTL_RUN_ONCE, PVOID, PVOID *), PVOID parameter, PVOID *context) {
    assert(!pthread_mutex_lock(&once->lock));
    if (!once->complete) once->complete = init(once, parameter, context);
    assert(!pthread_mutex_unlock(&once->lock));
    return once->complete ? STATUS_SUCCESS : STATUS_INVALID_DEVICE_STATE;
}
static void KeInitializeMutex(KMUTEX *mutex, int level) {
    (void)level; assert(!pthread_mutex_init(&mutex->lock, NULL)); mutex->held = 0;
}
static NTSTATUS KeWaitForSingleObject(KMUTEX *mutex, int reason, int mode, int alert, void *timeout) {
    (void)reason; (void)mode; assert(!alert && !timeout);
    assert(!pthread_mutex_lock(&mutex->lock)); assert(!mutex->held); mutex->held = 1; return 0;
}
static int KeReadStateMutex(KMUTEX *mutex) { return !mutex->held; }
static void KeReleaseMutex(KMUTEX *mutex, int wait) {
    assert(!wait && mutex->held); mutex->held = 0; assert(!pthread_mutex_unlock(&mutex->lock));
}
""" + hw + r"""
static ULONG mbox[16], grafx, asb[2], *buffer, hub[0x1000], core[0x1000];
static int mapped, allocated;
static unsigned inbox[4], queued, messages, stalls, stall_us, sets, clock_writes, grafx_writes;
static int domain, clock_on, domain_sticks = 1, reply = 1, grafx_stuck, asb_stuck;
static unsigned clock_fault;
static unsigned tx_full_reads;
static int allocation_fails, mapping_fails;
static void (*on_submit)(void);
static int rpiq_running;
static void RpiqMailboxDpc(void *interrupt, void *object);
static PVOID MmMapIoSpace(PHYSICAL_ADDRESS address, ULONG bytes, int type) {
    assert(type == MmNonCached);
    if (mapping_fails) return NULL;
    ++mapped;
    if (address.QuadPart == 0xfe00b880 && bytes == 0x40) return mbox;
    if (address.QuadPart == 0xfe10010c && bytes == 4) return &grafx;
    if (address.QuadPart == 0xfec11008 && bytes == 8) return asb;
    assert(0); return NULL;
}
static void MmUnmapIoSpace(PVOID address, ULONG bytes) { (void)address; (void)bytes; --mapped; }
static PVOID MmAllocateContiguousMemorySpecifyCache(ULONG bytes, PHYSICAL_ADDRESS low, PHYSICAL_ADDRESS high,
                                                    PHYSICAL_ADDRESS boundary, int type) {
    assert(bytes <= 512 && !low.QuadPart && high.QuadPart == 0x3fffffff && !boundary.QuadPart && type == MmNonCached);
    if (allocation_fails) return NULL;
    buffer = calloc(1, bytes);
    assert(buffer && !((uintptr_t)buffer & 15));
    ++allocated; return buffer;
}
static void MmFreeContiguousMemorySpecifyCache(PVOID address, ULONG bytes, int type) {
    assert(address && bytes && type == MmNonCached); --allocated;
    if (address == buffer) buffer = NULL;
    free(address);
}
static PHYSICAL_ADDRESS MmGetPhysicalAddress(PVOID address) {
    assert(address == buffer); PHYSICAL_ADDRESS p = {.QuadPart = 0x2000}; return p;
}
static void KeStallExecutionProcessor(ULONG us) { ++stalls; stall_us = us; }
static void firmware(ULONG message) {
    if ((message & 15) == 3) { assert(message == 0xc0004003); return; }
    assert(message == (0xc0002000u | 8) && (buffer[0] == 32 || buffer[0] == 64) &&
           !buffer[1] && buffer[3] == 8 && !buffer[4] && !buffer[7]);
    ++messages;
    if (on_submit) { void (*hook)(void) = on_submit; on_submit = NULL; hook(); }
    ULONG tag = buffer[2], id = buffer[5];
    if (tag == 0x00030030 || tag == 0x00038030) {
        assert(id == 11);
        if (tag == 0x00038030 && !buffer[6]) assert(asb[0] == 7 && asb[1] == 7);
        if (tag == 0x00038030) { ++sets; if (domain_sticks) domain = buffer[6]; buffer[5] = 0; }
        buffer[6] = domain;
    } else {
        assert(id == 5);
        if (tag == 0x00038001) {
            assert(asb[0] == 7 && asb[1] == 7);
            if (++clock_writes == clock_fault) return;
            clock_on = buffer[6];
        }
        buffer[6] = tag == 0x00030047 ? (clock_on ? 2000000 : 0) : clock_on;
    }
    buffer[1] = 0x80000000; buffer[4] = 0x80000008;
    if (reply) {
        inbox[queued++] = message;
        if (rpiq_running && (mbox[0x1c / 4] & 1)) RpiqMailboxDpc(NULL, NULL);
    }
}
static ULONG READ_REGISTER_ULONG(PULONG address) {
    if (address == &mbox[0x18 / 4]) return queued ? 0 : 0x40000000;
    if (address == &mbox[0x38 / 4]) return tx_full_reads ? (--tx_full_reads, 0x80000000u) : 0;
    if (address == &mbox[0]) { assert(queued); ULONG v = inbox[0]; memmove(inbox, inbox + 1, --queued * sizeof(*inbox)); return v; }
    return *address;
}
static void WRITE_REGISTER_ULONG(PULONG address, ULONG value) {
    if (address == &mbox[0x1c / 4]) { *address = value; return; }
    if (address == &mbox[0x20 / 4]) { firmware(value); return; }
    if (address == &hub[0x60 / 4] || address == &core[0x60 / 4]) {
        assert(clock_on && asb[0] == 4 && asb[1] == 4);
        address[-1] |= value & (address == &hub[0x60 / 4] ? 0x3fu : 0x0fff00ffu);
        return;
    }
    assert((value & 0xff000000) == 0x5a000000);
    if (address == &grafx) {
        assert(!clock_on && asb[0] == 7 && asb[1] == 7); ++grafx_writes;
        if (!grafx_stuck) grafx = value & 0x00ffffff;
        if (!(grafx & 0x40)) hub[0x5c / 4] = core[0x5c / 4] = 0;
        return;
    }
    assert(address == &asb[0] || address == &asb[1]);
    if (!(value & 1)) assert(clock_on && (address == &asb[1] || asb[1] == 4));
    if (!asb_stuck) *address = value & 1 ? 7 : 4;
}
typedef void *WDFINTERRUPT, *WDFOBJECT, *WDFREQUEST;
typedef struct { ULONG Read, unused[5], Status, Config; } MAILBOX;
typedef struct { MAILBOX *Mailbox; void *ChannelQueue[9]; PVOID FirmwareMailbox; } DEVICE_CONTEXT;
typedef struct { void *PropertyMemory; ULONG PropertyMemorySize; } RPIQ_REQUEST_CONTEXT;
static DEVICE_CONTEXT rpiq_context;
#define _Use_decl_annotations_
#define UNREFERENCED_PARAMETER(p) ((void)(p))
#define RpiqGetContext(d) ((void)(d), &rpiq_context)
#define WdfInterruptGetDevice(i) (i)
#define MAILBOX_STATUS_EMPTY 0x40000000u
#define MAILBOX_CHANNEL_MASK 15u
#define MAILBOX_CHANNEL_MAX 9u
#define MAILBOX_DATA_AVAIL_ENABLE_IRQ 1u
#define READ_REGISTER_NOFENCE_ULONG READ_REGISTER_ULONG
#define WRITE_REGISTER_NOFENCE_ULONG(p, v) (*(p) = (v))
#define RPIQ_LOG_WARNING(...) ((void)0)
#define RPIQ_LOG_ERROR(...) ((void)0)
#define WdfIoQueueRetrieveNextRequest(q, r) ((void)(q), *(r) = NULL, -1)
#define RpiqGetRequestContext(r) ((RPIQ_REQUEST_CONTEXT *)(r))
#define WdfRequestRetrieveOutputBuffer(r, n, p, l) ((void)(r), (void)(n), (void)(l), *(p) = NULL, -1)
#define WdfRequestComplete(r, s) ((void)(r), (void)(s))
#define WdfRequestCompleteWithInformation(r, s, n) ((void)(r), (void)(s), (void)(n))
#define WdfInterruptAcquireLock(i) ((void)(i))
#define WdfInterruptReleaseLock(i) ((void)(i))
#define RtlCopyMemory memcpy
"""

resources = r"""
#define MAXLONGLONG INT64_MAX
#define PAGED_CODE() assert(KeGetCurrentIrql() == PASSIVE_LEVEL)
#define RPIQ_LOG_INFORMATION(...) ((void)0)
#define RPIQ_MEMORY_RESOURCE_TOTAL 1
enum { CmResourceTypeInterrupt = 2, CmResourceTypeMemory = 3 };
typedef PVOID WDFDEVICE;
typedef struct {
    ULONG Type, Flags;
    union {
        struct { ULONG Length, Alignment; PHYSICAL_ADDRESS MinimumAddress, MaximumAddress; } Memory;
    } u;
} IO_RESOURCE_DESCRIPTOR, *PIO_RESOURCE_DESCRIPTOR;
typedef struct {
    ULONG Count;
    IO_RESOURCE_DESCRIPTOR Items[3];
} IO_LIST, *WDFIORESLIST;
typedef struct {
    ULONG Count;
    IO_LIST Lists[2];
} IO_REQUIREMENTS, *WDFIORESREQLIST;
static ULONG WdfIoResourceRequirementsListGetCount(WDFIORESREQLIST list) { return list->Count; }
static WDFIORESLIST WdfIoResourceRequirementsListGetIoResList(WDFIORESREQLIST list, ULONG index) {
    assert(index < list->Count); return &list->Lists[index];
}
static ULONG WdfIoResourceListGetCount(WDFIORESLIST list) { return list->Count; }
static IO_RESOURCE_DESCRIPTOR *WdfIoResourceListGetDescriptor(WDFIORESLIST list, ULONG index) {
    assert(index < list->Count); return &list->Items[index];
}
static void WdfIoResourceListUpdateDescriptor(WDFIORESLIST list, IO_RESOURCE_DESCRIPTOR *item, ULONG index) {
    assert(index < list->Count); list->Items[index] = *item;
}
typedef struct {
    ULONG Type;
    union {
        struct { PHYSICAL_ADDRESS Start; ULONG Length; } Memory;
        struct { ULONG Level, Vector; } Interrupt;
    } u;
} CM_PARTIAL_RESOURCE_DESCRIPTOR, *PCM_PARTIAL_RESOURCE_DESCRIPTOR;
typedef struct {
    ULONG Count;
    CM_PARTIAL_RESOURCE_DESCRIPTOR Items[2];
} CM_LIST, *WDFCMRESLIST;
static ULONG WdfCmResourceListGetCount(WDFCMRESLIST list) { return list->Count; }
static PCM_PARTIAL_RESOURCE_DESCRIPTOR WdfCmResourceListGetDescriptor(WDFCMRESLIST list, ULONG index) {
    assert(index < list->Count); return &list->Items[index];
}
typedef PVOID PWDF_DRIVER_GLOBALS, PFX_DRIVER_GLOBALS;
typedef struct {
    ULONG Size;
    NTSTATUS (*EvtDeviceFilterAddResourceRequirements)(WDFDEVICE, WDFIORESREQLIST);
    NTSTATUS (*EvtDeviceRemoveAddedResources)(WDFDEVICE, WDFCMRESLIST, WDFCMRESLIST);
} WDF_FDO_EVENT_CALLBACKS, *PWDF_FDO_EVENT_CALLBACKS;
typedef struct {
    PVOID DriverGlobals;
    int NotFdo;
    struct { WDF_FDO_EVENT_CALLBACKS EventCallbacks; } Fdo;
} WDFDEVICE_INIT, *PWDFDEVICE_INIT;
static unsigned rejected_callbacks;
#define __drv_maxIRQL(level)
#define __in
#define WDFEXPORT(name) Test##name
#define DDI_ENTRY() ((void)0)
#define FxPointerNotNull(g, p) ((void)(g), assert(p))
#define GetFxDriverGlobals(g) (g)
#define FxVerifierCheckIrqlLevel(g, level) ((void)(g), (void)(level), STATUS_SUCCESS)
#define IsNotFdoInit() NotFdo
#define DoTraceLevelMessage(...) ((void)0)
#define FxVerifierDbgBreakPoint(g) ((void)(g), ++rejected_callbacks)
#define WDF_FDO_EVENT_CALLBACKS_INIT(p) (memset((p), 0, sizeof(*(p))), (p)->Size = sizeof(*(p)))
#define WdfFdoInitSetEventCallbacks(d, c) TestWdfFdoInitSetEventCallbacks(NULL, (d), (c))
"""

resource_cases = r"""
    assert(RpiqFilterResourceRequirements(NULL, &requirements) == STATUS_SUCCESS);
    assert(requirements.Lists[0].Items[0].u.Memory.Length == 0x40 &&
           requirements.Lists[0].Items[0].u.Memory.MaximumAddress.QuadPart == 0xfe00b8bf &&
           requirements.Lists[0].Items[0].u.Memory.Alignment == 1);
    requirements.Count = 2;
    requirements.Lists[1] = requirements.Lists[0];
    requirements.Lists[0].Count = 0;
    IO_RESOURCE_DESCRIPTOR *memory = &requirements.Lists[1].Items[0];
    memory->u.Memory.Length = 0x24;
    memory->u.Memory.MaximumAddress.QuadPart = 0xfe00b8a3;
    assert(RpiqFilterResourceRequirements(NULL, &requirements) == STATUS_SUCCESS);
    assert(!requirements.Lists[0].Count && memory->u.Memory.Length == 0x40 &&
           memory->u.Memory.MinimumAddress.QuadPart == 0xfe00b880 &&
           memory->u.Memory.MaximumAddress.QuadPart == 0xfe00b8bf);

    memory->u.Memory.Length = 0x24;
    memory->u.Memory.MinimumAddress.QuadPart = MAXLONGLONG - 0x3f;
    memory->u.Memory.MaximumAddress.QuadPart = MAXLONGLONG - 0x1c;
    assert(RpiqFilterResourceRequirements(NULL, &requirements) == STATUS_SUCCESS);
    assert(memory->u.Memory.MaximumAddress.QuadPart == MAXLONGLONG);
    memory->u.Memory.Length = 0x24;
    memory->u.Memory.MinimumAddress.QuadPart = MAXLONGLONG - 0x1f;
    assert(RpiqFilterResourceRequirements(NULL, &requirements) == STATUS_DEVICE_CONFIGURATION_ERROR);
    assert(memory->u.Memory.Length == 0x24 && memory->u.Memory.MaximumAddress.QuadPart == MAXLONGLONG);
    memory->u.Memory.MinimumAddress.QuadPart = 0xfe00b880;
    memory->u.Memory.MaximumAddress.QuadPart = 0xfe00b8a2;
    assert(RpiqFilterResourceRequirements(NULL, &requirements) == STATUS_DEVICE_CONFIGURATION_ERROR);
    assert(memory->u.Memory.Length == 0x24 && memory->u.Memory.MaximumAddress.QuadPart == 0xfe00b8a2);

    requirements.Count = 0;
    assert(RpiqFilterResourceRequirements(NULL, &requirements) == STATUS_SUCCESS);
    assigned.Count = 0;
    assert(RpiqPrepareHardware(NULL, NULL, &assigned) == STATUS_UNSUCCESSFUL);
    assigned.Count = 1;
    assigned.Items[0].u.Memory.Length = 0x20;
    assert(RpiqPrepareHardware(NULL, NULL, &assigned) == STATUS_DEVICE_CONFIGURATION_ERROR);
    assert(!rpiq_context.FirmwareMailbox && !mapped);
""" if filter_call else ""

cases = r"""
static void reset_model(void) {
    assert(!mapped && !allocated && !buffer);
    memset(mbox, 0, sizeof(mbox));
    grafx = 0x65; asb[0] = asb[1] = 7; queued = messages = stalls = stall_us = sets = clock_writes = grafx_writes = 0;
    domain = 0; clock_on = 1; domain_sticks = 1; reply = 1; clock_fault = 0; grafx_stuck = asb_stuck = 0;
    rpiq_running = 0; rpiq_context.Mailbox = (MAILBOX *)mbox;
    tx_full_reads = 0; allocation_fails = mapping_fails = 0; on_submit = NULL;
    memset(hub, 0, sizeof(hub)); memset(core, 0, sizeof(core));
}
static int masked(void) { return hub[0x5c / 4] == 0x3f && core[0x5c / 4] == 0x0fff00ff; }
static void power_on(V3D42_HW *hw, NTSTATUS expected) {
    memset(hw, 0, sizeof(*hw));
    hw->Hub = hub; hw->Core = core; mapped += 2;
    assert(V3d42PowerOn(hw) == expected);
}
static pthread_mutex_t gate = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed = PTHREAD_COND_INITIALIZER;
static int submitted, resume, closing, closed;
static void hold_submit(void) {
    assert(!pthread_mutex_lock(&gate));
    submitted = 1; assert(!pthread_cond_broadcast(&changed));
    while (!resume) assert(!pthread_cond_wait(&changed, &gate));
    assert(!pthread_mutex_unlock(&gate));
}
static void *query_worker(void *context) {
    for (unsigned i = 0; i < 32; ++i) {
        ULONG request[8] = {32, 0, 0x00030030, 8, 0, 11, MAXULONG, 0};
        assert(RpiqFirmwareProperty(context, request, sizeof(request)) == STATUS_SUCCESS);
        assert(request[1] == 0x80000000 && request[5] == 11 && request[6] == 1);
    }
    return NULL;
}
static void *close_worker(void *context) {
    assert(!pthread_mutex_lock(&gate));
    closing = 1; assert(!pthread_cond_broadcast(&changed));
    assert(!pthread_mutex_unlock(&gate));
    RpiqFirmwareClose(context);
    assert(!pthread_mutex_lock(&gate));
    closed = 1; assert(!pthread_cond_broadcast(&changed));
    assert(!pthread_mutex_unlock(&gate));
    return NULL;
}
int main(void) {
    V3D42_HW hw;
    assert(DllInitialize(NULL) == STATUS_SUCCESS);

    reset_model();
    IO_REQUIREMENTS requirements = {.Count = 1, .Lists = {{.Count = 2, .Items = {
        {.Type = CmResourceTypeMemory, .u.Memory = {.Length = 0x24, .Alignment = 1,
         .MinimumAddress.QuadPart = 0xfe00b880, .MaximumAddress.QuadPart = 0xfe00b8a3}},
        {.Type = CmResourceTypeInterrupt, .Flags = 0x1234}
    }}}};
""" + filter_call + r"""
    CM_LIST assigned = {.Count = 1, .Items = {{.Type = CmResourceTypeMemory,
        .u.Memory = {.Start = requirements.Lists[0].Items[0].u.Memory.MinimumAddress,
                     .Length = requirements.Lists[0].Items[0].u.Memory.Length}}}};
    assert(RpiqPrepareHardware(NULL, NULL, &assigned) == STATUS_SUCCESS);
    assert(rpiq_context.FirmwareMailbox && mapped == 1);
    assert(requirements.Lists[0].Items[0].u.Memory.MaximumAddress.QuadPart == 0xfe00b8bf);
    assert(requirements.Lists[0].Items[1].Type == CmResourceTypeInterrupt &&
           requirements.Lists[0].Items[1].Flags == 0x1234);
""" + (r"""
    CM_LIST lower = assigned;
    assert(DeviceInit.Fdo.EventCallbacks.EvtDeviceRemoveAddedResources(NULL, &lower, &lower) == STATUS_SUCCESS);
    assert(!memcmp(&assigned, &lower, sizeof(lower)));
""" if filter_call else "") + r"""
    RpiqFirmwareClose(rpiq_context.FirmwareMailbox);
    rpiq_context.FirmwareMailbox = NULL;
""" + resource_cases + r"""

    reset_model();
    power_on(&hw, STATUS_SUCCESS);
    assert(hw.Open && domain == 1 && sets == 1 && asb[0] == 4 && asb[1] == 4 && barriers && masked());
    assert(!allocated);
    assert(V3d42CloseHardware(&hw) == STATUS_SUCCESS && !hw.Open && asb[0] == 7 && asb[1] == 7 && !mapped && !allocated);
    assert(domain == 0 && sets == 2);
    power_on(&hw, STATUS_SUCCESS);
    assert(hw.Open && domain == 1 && sets == 3);
    assert(V3d42CloseHardware(&hw) == STATUS_SUCCESS && domain == 0 && sets == 4);

    reset_model(); domain = 1;
    power_on(&hw, STATUS_SUCCESS);
    assert(!sets && hw.Open);
    assert(V3d42CloseHardware(&hw) == STATUS_SUCCESS && domain == 1 && !sets && asb[0] == 7 && asb[1] == 7);

    reset_model();
    power_on(&hw, STATUS_SUCCESS);
    domain_sticks = 0;
    assert(V3d42CloseHardware(&hw) == STATUS_DEVICE_POWER_FAILURE && domain == 1 && sets == 2);
    assert(!hw.Open && !mapped && !allocated);

    reset_model(); inbox[queued++] = 0x12345679;
    power_on(&hw, STATUS_SUCCESS);
    assert(!queued && hw.Open);
    V3d42CloseHardware(&hw);

    reset_model(); domain_sticks = 0;
    power_on(&hw, STATUS_DEVICE_POWER_FAILURE);
    assert(!hw.Open && asb[0] == 7 && V3d42CloseHardware(&hw) == STATUS_SUCCESS && !mapped && !allocated);

    reset_model(); reply = 0;
    power_on(&hw, STATUS_DEVICE_NOT_READY);
    assert(messages == 1);
    ULONG state = MAXULONG;
    reply = 1;
    assert(!V3d42Property(&hw, 0x00030030, 11, &state) && messages == 1);
    inbox[queued++] = 0xc0002008;
    assert(V3d42Property(&hw, 0x00030030, 11, &state) && !state && messages == 2 && !queued);
    assert(V3d42CloseHardware(&hw) == STATUS_SUCCESS && !mapped && !allocated);

    reset_model(); reply = 0;
    power_on(&hw, STATUS_DEVICE_NOT_READY);
    assert(V3d42CloseHardware(&hw) == STATUS_SUCCESS && mapped == 1 && allocated == 1);
    assert(DllUnload() == STATUS_DEVICE_BUSY);
    PVOID late_owner;
    PHYSICAL_ADDRESS mailbox_address = {.QuadPart = 0xfe00b880};
    assert(RpiqFirmwareOpen(mailbox_address, &late_owner) == STATUS_SUCCESS);
    inbox[queued++] = 0xc0002008;
    RpiqFirmwareClose(late_owner);
    assert(!mapped && !allocated);
    assert(DllUnload() == STATUS_SUCCESS);

    reset_model(); reply = 0;
    power_on(&hw, STATUS_DEVICE_NOT_READY);
    inbox[queued++] = 0xc0002008;
    assert(V3d42CloseHardware(&hw) == STATUS_SUCCESS && !mapped && !allocated && !queued);

    reset_model(); grafx = 0x25;
    power_on(&hw, STATUS_DEVICE_NOT_READY);
    assert(asb[0] == 7 && asb[1] == 7 && domain == 1);
    assert(V3d42CloseHardware(&hw) == STATUS_SUCCESS && domain == 0 && sets == 2);

    reset_model(); asb[0] = 4;
    power_on(&hw, STATUS_DEVICE_NOT_READY);
    assert(V3d42CloseHardware(&hw) == STATUS_SUCCESS && asb[0] == 7 && domain == 0);

    reset_model(); clock_on = 0;
    power_on(&hw, STATUS_DEVICE_HARDWARE_ERROR);
    assert(!hw.Open && asb[0] == 7 && asb[1] == 7 && !core[0x5c / 4]);
    V3d42CloseHardware(&hw);

    reset_model();
    memset(&hw, 0, sizeof(hw));
    assert(V3d42ResetHardware(&hw) == STATUS_INVALID_DEVICE_STATE);
    power_on(&hw, STATUS_SUCCESS);
    hub[0x5c / 4] = core[0x5c / 4] = 0;
    assert(V3d42ResetHardware(&hw) == STATUS_SUCCESS);
    assert(hw.Open && clock_writes == 4 && grafx_writes == 2 && grafx == 0x65 && clock_on && masked());
    assert(stalls && stall_us == 16 && asb[0] == 4 && asb[1] == 4);
    V3d42CloseHardware(&hw);

    for (unsigned fault = 1; fault <= 4; ++fault) {
        reset_model();
        power_on(&hw, STATUS_SUCCESS);
        clock_fault = fault;
        assert(V3d42ResetHardware(&hw) == STATUS_DEVICE_HARDWARE_ERROR);
        assert(!hw.Open && asb[0] == 7 && asb[1] == 7 && clock_writes == fault);
        assert(V3d42ResetHardware(&hw) == STATUS_INVALID_DEVICE_STATE);
        inbox[queued++] = 0xc0002008;
        assert(V3d42CloseHardware(&hw) == STATUS_SUCCESS && domain == 0 && !mapped && !allocated);
    }

    reset_model();
    power_on(&hw, STATUS_SUCCESS);
    grafx_stuck = 1;
    assert(V3d42ResetHardware(&hw) == STATUS_DEVICE_HARDWARE_ERROR && !hw.Open && clock_writes == 1);
    V3d42CloseHardware(&hw);

    reset_model();
    power_on(&hw, STATUS_SUCCESS);
    asb_stuck = 1;
    assert(V3d42ResetHardware(&hw) == STATUS_DEVICE_HARDWARE_ERROR && !hw.Open && !clock_writes);
    asb_stuck = 0;
    assert(V3d42CloseHardware(&hw) == STATUS_SUCCESS && domain == 0);

    reset_model();
    power_on(&hw, STATUS_SUCCESS);
    asb_stuck = 1;
    assert(V3d42CloseHardware(&hw) == STATUS_DEVICE_HARDWARE_ERROR && domain == 1 && sets == 1);
    assert(!hw.Open && !mapped && !allocated);

    reset_model();
    power_on(&hw, STATUS_SUCCESS);
    PVOID rpiq_owner;
    assert(RpiqFirmwareOpen(mailbox_address, &rpiq_owner) == STATUS_SUCCESS);
    assert(DllUnload() == STATUS_DEVICE_BUSY);
    assert(mapped == 5 && !allocated && !mbox[0x1c / 4]);
    rpiq_running = 1;
    pthread_t query, closer, peers[3];
    on_submit = hold_submit;
    assert(!pthread_create(&query, NULL, query_worker, hw.FirmwareMailbox));
    assert(!pthread_mutex_lock(&gate));
    while (!submitted) assert(!pthread_cond_wait(&changed, &gate));
    assert(!pthread_mutex_unlock(&gate));
    assert(!pthread_create(&closer, NULL, close_worker, rpiq_owner));
    assert(!pthread_mutex_lock(&gate));
    while (!closing) assert(!pthread_cond_wait(&changed, &gate));
    assert(!closed);
    resume = 1; assert(!pthread_cond_broadcast(&changed));
    assert(!pthread_mutex_unlock(&gate));
    for (unsigned i = 0; i < 3; ++i)
        assert(!pthread_create(&peers[i], NULL, query_worker, hw.FirmwareMailbox));
    assert(!pthread_join(query, NULL) && !pthread_join(closer, NULL) && closed);
    for (unsigned i = 0; i < 3; ++i) assert(!pthread_join(peers[i], NULL));
    assert(mapped == 5 && !allocated && !queued);
    assert(V3d42ResetHardware(&hw) == STATUS_SUCCESS);
    assert(hw.Open && clock_writes == 4 && clock_on && masked());
    assert(V3d42CloseHardware(&hw) == STATUS_SUCCESS && !mapped && !allocated);

    reset_model();
    mapping_fails = 1;
    assert(RpiqFirmwareOpen(mailbox_address, &rpiq_owner) == STATUS_INSUFFICIENT_RESOURCES && !rpiq_owner);
    mapping_fails = 0;
    assert(RpiqFirmwareOpen(mailbox_address, &rpiq_owner) == STATUS_SUCCESS);
    PHYSICAL_ADDRESS different = {.QuadPart = 0x3f00b880};
    PVOID wrong_owner;
    assert(RpiqFirmwareOpen(different, &wrong_owner) == STATUS_DEVICE_CONFIGURATION_ERROR && !wrong_owner);
    ULONG request[16] = {32, 0, 0x00030030, 8, 0, 11, MAXULONG, 0};
    ULONG before[16]; memcpy(before, request, sizeof(before));
    allocation_fails = 1;
    assert(RpiqFirmwareProperty(rpiq_owner, request, 32) == STATUS_INSUFFICIENT_RESOURCES);
    assert(!memcmp(before, request, sizeof(before)) && !allocated && !messages);
    allocation_fails = 0;
    tx_full_reads = 100000;
    assert(RpiqFirmwareProperty(rpiq_owner, request, 32) == STATUS_IO_TIMEOUT);
    assert(!memcmp(before, request, sizeof(before)) && !messages);
    assert(RpiqFirmwareProperty(rpiq_owner, request, 32) == STATUS_SUCCESS && messages == 1);
    request[0] = 64; request[1] = request[4] = 0;
    assert(RpiqFirmwareProperty(rpiq_owner, request, 64) == STATUS_SUCCESS && !allocated);
    assert(RpiqFirmwareProperty(rpiq_owner, request, 64) == STATUS_INVALID_PARAMETER);
    assert(RpiqFirmwareProperty(rpiq_owner, request, 11) == STATUS_INVALID_PARAMETER);
    assert(RpiqFirmwareVchiq(rpiq_owner, 0xc0004001) == STATUS_INVALID_PARAMETER);
    assert(RpiqFirmwareVchiq(rpiq_owner, 0xc0004000) == STATUS_SUCCESS);
    RpiqFirmwareClose(rpiq_owner);
    assert(!mapped && !allocated);
    assert(DllUnload() == STATUS_SUCCESS);
    return 0;
}
"""

with tempfile.TemporaryDirectory() as temp:
    exe = Path(temp) / "power-test"
    subprocess.run([args.cc, "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function",
                    "-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-g",
                    "-pthread", "-x", "c", "-", "-o", str(exe)],
                   input=fixture + dpc + broker + resources + setter + resource_filter + registration + prepare + code + cases,
                   text=True, check=True)
    subprocess.run([str(exe)], check=True)
print("v3d42 power: pass")
