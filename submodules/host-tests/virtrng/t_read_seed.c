/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin how the VirtIO entropy driver reads its seed from slow, short, broken and failing devices
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "drivers/crypto/virtrng/virtrng.c"
#include <hostrt.h>
#include <string.h>

#define SILENT 0xFFFFFFFF

static UCHAR Page[PAGE_SIZE];
static struct virtqueue FakeQueue;
static const unsigned *Lengths;
static unsigned Step, Filled, DelayPolls, Polls;
static BOOLEAN FailAllocate, FailAdd, Posted;
static NTSTATUS InitializeStatus, FeatureStatus, QueueStatus;
static char Events[16];
static unsigned EventCount;

static void Event(char Name)
{
    HOST_CHECK(EventCount < sizeof(Events) - 1);
    Events[EventCount++] = Name;
    Events[EventCount] = 0;
}

PVOID MmAllocateContiguousMemory(SIZE_T Size, PHYSICAL_ADDRESS Highest)
{
    HOST_CHECK(Size == sizeof(Page));
    return FailAllocate ? NULL : Page;
}

VOID MmFreeContiguousMemory(PVOID Address)
{
    unsigned i;

    HOST_CHECK(Address == Page);
    for (i = 0; i < VIRTRNG_SEED_SIZE; i++)
        HOST_CHECK(Page[i] == 0);
    Event('F');
}

PHYSICAL_ADDRESS MmGetPhysicalAddress(PVOID Address)
{
    PHYSICAL_ADDRESS Physical;

    Physical.QuadPart = (ULONG_PTR)Address;
    return Physical;
}

static int AddBuffer(struct virtqueue *Queue, struct scatterlist Segments[], unsigned Out, unsigned In, void *Opaque, void *Indirect, ULONGLONG PhysicalIndirect)
{
    HOST_CHECK(Out == 0 && In == 1 && Opaque != NULL && !Posted);
    HOST_CHECK(Segments[0].physAddr.QuadPart == (LONGLONG)(ULONG_PTR)(Page + Filled));
    HOST_CHECK(Segments[0].length == VIRTRNG_SEED_SIZE - Filled);
    if (FailAdd)
        return -1;
    Posted = TRUE;
    Polls = 0;
    return 0;
}

static void *GetBuffer(struct virtqueue *Queue, unsigned *Length)
{
    unsigned i;

    HOST_CHECK(Posted);
    if (Lengths[Step] == SILENT || Polls++ < DelayPolls)
        return NULL;
    *Length = Lengths[Step++];
    for (i = 0; i < *Length && Filled < VIRTRNG_SEED_SIZE; i++, Filled++)
        Page[Filled] = (UCHAR)(Filled + 1);
    Posted = FALSE;
    return Page;
}

static void DisableCallbacks(struct virtqueue *Queue)
{
}

NTSTATUS virtio_device_initialize(VirtIODevice *Device, const VirtIOSystemOps *Ops, void *Context, bool MsixUsed)
{
    HOST_CHECK(!MsixUsed);
    return InitializeStatus;
}

u64 virtio_get_features(VirtIODevice *Device) { return ~0ULL; }

NTSTATUS virtio_set_features(VirtIODevice *Device, u64 Features)
{
    HOST_CHECK(Features == 1ULL << VIRTIO_F_VERSION_1);
    return FeatureStatus;
}

NTSTATUS virtio_find_queues(VirtIODevice *Device, unsigned Count, struct virtqueue *Queues[])
{
    HOST_CHECK(Count == 1);
    FakeQueue.add_buf = AddBuffer;
    FakeQueue.get_buf = GetBuffer;
    FakeQueue.disable_cb = DisableCallbacks;
    Queues[0] = &FakeQueue;
    return QueueStatus;
}

void virtio_device_ready(VirtIODevice *Device) { Event('R'); }
void virtqueue_kick(struct virtqueue *Queue) { HOST_CHECK(Posted); }
void virtio_device_reset(VirtIODevice *Device) { Event('r'); }
void virtio_delete_queues(VirtIODevice *Device) { Event('q'); }
void virtio_device_shutdown(VirtIODevice *Device) { Event('s'); }
int virtio_get_bar_index(PPCI_COMMON_HEADER Header, PHYSICAL_ADDRESS Base) { return -1; }

NTSTATUS NTAPI EntropyRegisterSource(ENTROPY_SOURCE_HANDLE *Source, ENTROPY_SOURCE_TYPE Type, PCWSTR Name) { return STATUS_NOT_SUPPORTED; }
NTSTATUS NTAPI EntropyUnregisterSource(ENTROPY_SOURCE_HANDLE Source) { return STATUS_SUCCESS; }
NTSTATUS NTAPI EntropyProvideData(ENTROPY_SOURCE_HANDLE Source, const UCHAR *Data, SIZE_T Size, ULONG Estimate) { return STATUS_NOT_SUPPORTED; }

static void Read(const unsigned *Script, NTSTATUS Expected, const char *ExpectedEvents)
{
    static VIRTRNG_EXTENSION Extension;
    UCHAR Seed[VIRTRNG_SEED_SIZE + 1];
    unsigned i;

    memset(Seed, 0xCC, sizeof(Seed));
    memset(Page, 0, sizeof(Page));
    Lengths = Script;
    Step = Filled = EventCount = 0;
    Posted = FALSE;
    Events[0] = 0;

    HOST_CHECK(VirtRngReadSeed(&Extension, Seed) == Expected);
    HOST_CHECK(!strcmp(Events, ExpectedEvents));
    for (i = 0; i < VIRTRNG_SEED_SIZE; i++)
        HOST_CHECK(Seed[i] == (NT_SUCCESS(Expected) ? (UCHAR)(i + 1) : 0xCC));
    HOST_CHECK(Seed[VIRTRNG_SEED_SIZE] == 0xCC);
}

int main(void)
{
    static const unsigned Whole[] = { 64 }, Short[] = { 1, 30, 32, 1 }, Empty[] = { 32, 0 }, Long[] = { 65 };
    static const unsigned LongTail[] = { 40, 25 }, Silent[] = { SILENT }, Stalls[] = { 32, SILENT };
    ULONGLONG Start;

    /* R: ready, r: reset, q: queues deleted, s: shut down, F: buffer freed */
    Read(Whole, STATUS_SUCCESS, "RrqsF");
    Read(Short, STATUS_SUCCESS, "RrqsF");
    DelayPolls = 200;
    Read(Short, STATUS_SUCCESS, "RrqsF");
    DelayPolls = 0;

    Read(Empty, STATUS_IO_DEVICE_ERROR, "RrqsF");
    Read(Long, STATUS_IO_DEVICE_ERROR, "RrqsF");
    Read(LongTail, STATUS_IO_DEVICE_ERROR, "RrqsF");

    Start = KeQueryInterruptTime();
    Read(Silent, STATUS_IO_TIMEOUT, "RrqsF");
    HOST_CHECK(KeQueryInterruptTime() - Start >= VIRTRNG_TIMEOUT_MS * 10000ULL);
    HOST_CHECK(KeQueryInterruptTime() - Start <= (VIRTRNG_TIMEOUT_MS + 20) * 10000ULL);
    Read(Stalls, STATUS_IO_TIMEOUT, "RrqsF");

    /* The limit covers the whole read, not each piece of it */
    DelayPolls = 400;
    Read(Short, STATUS_IO_TIMEOUT, "RrqsF");
    DelayPolls = 0;

    FailAdd = TRUE;
    Read(Whole, STATUS_IO_DEVICE_ERROR, "RrqsF");
    FailAdd = FALSE;
    QueueStatus = STATUS_INSUFFICIENT_RESOURCES;
    Read(Whole, STATUS_INSUFFICIENT_RESOURCES, "sF");
    QueueStatus = STATUS_SUCCESS;
    FeatureStatus = STATUS_INVALID_PARAMETER;
    Read(Whole, STATUS_INVALID_PARAMETER, "sF");
    FeatureStatus = STATUS_SUCCESS;
    InitializeStatus = STATUS_DEVICE_NOT_CONNECTED;
    Read(Whole, STATUS_DEVICE_NOT_CONNECTED, "F");
    InitializeStatus = STATUS_SUCCESS;
    FailAllocate = TRUE;
    Read(Whole, STATUS_INSUFFICIENT_RESOURCES, "");
    return HOST_CHECK_DONE();
}
