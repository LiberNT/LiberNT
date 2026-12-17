/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The WaveRT pin checks the size of a new format, reads the caller's buffers once and under exception
 *              handling, frees a refused format and answers event requests with their own status
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/wdm/audio/backpln/portcls/private.hpp"
#define private public
#define protected public
#include "drivers/wdm/audio/backpln/portcls/pin_wavert.cpp"
#undef private
#undef protected
#include <hostrt.h>
#include <sys/mman.h>
#include <unistd.h>

#define REUSED_REQUEST ((NTSTATUS)0x7EEDF00D)

static int Formats, Completions;
static NTSTATUS EventStatus, FormatStatus;

/* A completed request belongs to the I/O manager, which may have reused it when the driver reads it again */
extern "C" VOID FASTCALL IofCompleteRequest(PIRP Irp, CCHAR PriorityBoost)
{
    Completions++;
    Irp->IoStatus.Status = REUSED_REQUEST;
}

PVOID AllocateItem(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag)
{
    Formats++;
    return calloc(1, NumberOfBytes);
}

VOID FreeItem(PVOID Item, ULONG Tag)
{
    Formats--;
    free(Item);
}

NTSTATUS NTAPI PcHandleEnableEventWithTable(PIRP Irp, PSUBDEVICE_DESCRIPTOR Descriptor)
{
    return EventStatus;
}

NTSTATUS NTAPI PcHandleDisableEventWithTable(PIRP Irp, PSUBDEVICE_DESCRIPTOR Descriptor)
{
    return EventStatus;
}

class Miniport : public IMiniportWaveRTStream
{
public:
    STDMETHODIMP QueryInterface(REFIID InterfaceId, PVOID *Interface) { return STATUS_UNSUCCESSFUL; }
    STDMETHODIMP_(ULONG) AddRef() { return 1; }
    STDMETHODIMP_(ULONG) Release() { return 1; }
    IMP_IMiniportWaveRTStream;
};

STDMETHODIMP_(NTSTATUS) Miniport::SetFormat(PKSDATAFORMAT DataFormat) { return FormatStatus; }
STDMETHODIMP_(NTSTATUS) Miniport::SetState(KSSTATE State) { return STATUS_SUCCESS; }
STDMETHODIMP_(NTSTATUS) Miniport::GetPosition(PKSAUDIO_POSITION Position) { return STATUS_SUCCESS; }
STDMETHODIMP_(NTSTATUS) Miniport::AllocateAudioBuffer(ULONG RequestedSize, PMDL *AudioBufferMdl, ULONG *ActualSize,
                                                      ULONG *OffsetFromFirstPage, MEMORY_CACHING_TYPE *CacheType)
{
    return STATUS_UNSUCCESSFUL;
}
STDMETHODIMP_(VOID) Miniport::FreeAudioBuffer(PMDL AudioBufferMdl, ULONG BufferSize) {}
STDMETHODIMP_(VOID) Miniport::GetHWLatency(KSRTAUDIO_HWLATENCY *hwLatency) {}
STDMETHODIMP_(NTSTATUS) Miniport::GetPositionRegister(KSRTAUDIO_HWREGISTER *Register) { return STATUS_UNSUCCESSFUL; }
STDMETHODIMP_(NTSTATUS) Miniport::GetClockRegister(KSRTAUDIO_HWREGISTER *Register) { return STATUS_UNSUCCESSFUL; }

static CPortPinWaveRT *Pin;

static NTSTATUS Request(ULONG Code, PKSPROPERTY Property, PVOID Buffer, ULONG Length, KPROCESSOR_MODE Mode = KernelMode)
{
    PIRP Irp = IoAllocateIrp(1, FALSE);
    PIO_STACK_LOCATION Stack;
    NTSTATUS Status;

    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->Parameters.DeviceIoControl.IoControlCode = Code;
    Stack->Parameters.DeviceIoControl.InputBufferLength = Property ? sizeof(*Property) : 0;
    Stack->Parameters.DeviceIoControl.OutputBufferLength = Length;
    Stack->Parameters.DeviceIoControl.Type3InputBuffer = Property;
    Irp->UserBuffer = Buffer;
    Irp->RequestorMode = Mode;
    Completions = 0;
    Status = Pin->DeviceIoControl(NULL, Irp);
    IoFreeIrp(Irp);
    return Status;
}

static NTSTATUS SetFormat(PMINIPORTWAVERTSTREAM Stream, NTSTATUS Result)
{
    KSPROPERTY Property = {};
    KSDATAFORMAT Format = {};

    Property.Set = KSPROPSETID_Connection;
    Property.Id = KSPROPERTY_CONNECTION_DATAFORMAT;
    Property.Flags = KSPROPERTY_TYPE_SET;
    Format.FormatSize = sizeof(Format);
    Format.SampleSize = 4;
    Pin->m_Stream = Stream;
    FormatStatus = Result;
    return Request(IOCTL_KS_PROPERTY, &Property, &Format, sizeof(Format));
}

struct WAVE_FORMAT
{
    KSDATAFORMAT DataFormat;
    UCHAR WaveFormatEx[18];
};

static NTSTATUS Connection(ULONG Id, ULONG Flags, PVOID Buffer, ULONG Length, KPROCESSOR_MODE Mode = KernelMode)
{
    KSPROPERTY Property = {};

    Property.Set = KSPROPSETID_Connection;
    Property.Id = Id;
    Property.Flags = Flags;
    return Request(IOCTL_KS_PROPERTY, &Property, Buffer, Length, Mode);
}

/* A buffer of the caller that ends where nothing can be read */
static PUCHAR CallerBuffer(size_t Length)
{
    const size_t Page = getpagesize();
    PUCHAR Pages = static_cast<PUCHAR>(mmap(NULL, 2 * Page, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0));

    mprotect(Pages + Page, Page, PROT_NONE);
    return Pages + Page - Length;
}

static VOID TestFormatSizes()
{
    static const struct
    {
        ULONG Length, Claimed;
        PCSTR Name;
    } Cases[] = {
        { sizeof(ULONG), sizeof(WAVE_FORMAT), "a buffer shorter than KSDATAFORMAT" },
        { sizeof(KSDATAFORMAT), sizeof(WAVE_FORMAT), "a format longer than its buffer" },
        { sizeof(WAVE_FORMAT), sizeof(ULONG), "a format shorter than KSDATAFORMAT" },
    };
    WAVE_FORMAT Wave = {};
    PKSDATAFORMAT Before;
    NTSTATUS Status;

    for (const auto &Case : Cases)
    {
        PKSDATAFORMAT Format = reinterpret_cast<PKSDATAFORMAT>(CallerBuffer(Case.Length));

        Format->FormatSize = Case.Claimed;
        Before = Pin->m_Format;
        Status = Connection(KSPROPERTY_CONNECTION_DATAFORMAT, KSPROPERTY_TYPE_SET, Format, Case.Length);
        HOST_CHECK_MSG(!NT_SUCCESS(Status) && Status != STATUS_ACCESS_VIOLATION, "%s gave 0x%08X", Case.Name, (unsigned)Status);
        HOST_CHECK_MSG(Pin->m_Format == Before && Formats == 1 && Completions == 1, "%s changed the pin's format", Case.Name);
    }

    Wave.DataFormat.FormatSize = sizeof(Wave);
    Wave.DataFormat.SampleSize = 4;
    Status = Connection(KSPROPERTY_CONNECTION_DATAFORMAT, KSPROPERTY_TYPE_SET, &Wave, sizeof(Wave));
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Pin->m_Format->FormatSize == sizeof(Wave) && Formats == 1,
                   "a format of another size was not applied");
    Before = Pin->m_Format;
    Status = Connection(KSPROPERTY_CONNECTION_DATAFORMAT, KSPROPERTY_TYPE_SET, &Wave, sizeof(Wave));
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Pin->m_Format == Before && Formats == 1, "the format the pin already has was set again");
    Wave.DataFormat.SampleSize = 8;
    Status = Connection(KSPROPERTY_CONNECTION_DATAFORMAT, KSPROPERTY_TYPE_SET, &Wave, sizeof(Wave));
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Pin->m_Format->SampleSize == 8, "a format of the same size was not applied");
}

/* The caller takes its buffers away after the I/O manager has probed them */
static VOID TestUnmappedBuffers()
{
    const PVOID Gone = CallerBuffer(0);
    const PKSDATAFORMAT Before = Pin->m_Format;
    UCHAR Buffer[256] = {};

    static const struct
    {
        ULONG Id, Flags;
        PCSTR Name;
    } Cases[] = {
        { KSPROPERTY_CONNECTION_DATAFORMAT, KSPROPERTY_TYPE_SET, "setting a format" },
        { KSPROPERTY_CONNECTION_DATAFORMAT, KSPROPERTY_TYPE_GET, "reading the format" },
        { KSPROPERTY_CONNECTION_STATE, KSPROPERTY_TYPE_SET, "setting a state" },
        { KSPROPERTY_CONNECTION_STATE, KSPROPERTY_TYPE_GET, "reading the state" },
    };
    NTSTATUS Status;

    Status = Request(IOCTL_KS_PROPERTY, static_cast<PKSPROPERTY>(Gone), Buffer, sizeof(Buffer), UserMode);
    HOST_CHECK_MSG(Status == STATUS_ACCESS_VIOLATION && Completions == 1, "a property that is gone gave 0x%08X, %d completions",
                   (unsigned)Status, Completions);
    for (const auto &Case : Cases)
    {
        Status = Connection(Case.Id, Case.Flags, Gone, sizeof(Buffer), UserMode);
        HOST_CHECK_MSG(Status == STATUS_ACCESS_VIOLATION && Completions == 1, "%s with a buffer that is gone gave 0x%08X, %d completions",
                       Case.Name, (unsigned)Status, Completions);
    }
    HOST_CHECK(Pin->m_Format == Before && Formats == 1);
}

int main()
{
    static Miniport Stream;
    alignas(16) static UCHAR PinStorage[sizeof(CPortPinWaveRT)];
    static SUBDEVICE_DESCRIPTOR Descriptor;
    NTSTATUS Status;

    Pin = ::new (static_cast<void *>(PinStorage)) CPortPinWaveRT(NULL);
    Pin->m_Descriptor = &Descriptor;
    Pin->m_Format = static_cast<PKSDATAFORMAT>(AllocateItem(NonPagedPool, sizeof(KSDATAFORMAT), 0));
    Pin->m_Format->FormatSize = sizeof(KSDATAFORMAT);
    Pin->m_Format->SampleSize = 2;

    EventStatus = STATUS_NOT_FOUND;
    Status = Request(IOCTL_KS_ENABLE_EVENT, NULL, NULL, 0);
    HOST_CHECK_MSG(Status == STATUS_NOT_FOUND, "enabling an event returned 0x%08X", (unsigned)Status);
    EventStatus = STATUS_SUCCESS;
    Status = Request(IOCTL_KS_DISABLE_EVENT, NULL, NULL, 0);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "disabling an event returned 0x%08X", (unsigned)Status);

    Status = SetFormat(&Stream, STATUS_UNSUCCESSFUL);
    HOST_CHECK_MSG(Status == STATUS_UNSUCCESSFUL && Formats == 1, "a format the miniport refused left %d formats allocated",
                   Formats);
    Formats = 1;
    Status = SetFormat(NULL, STATUS_SUCCESS);
    HOST_CHECK_MSG(Status == STATUS_UNSUCCESSFUL && Formats == 1, "a format set without a stream left %d formats allocated",
                   Formats);
    Formats = 1;
    Status = SetFormat(&Stream, STATUS_SUCCESS);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Formats == 1 && Pin->m_Format->SampleSize == 4,
                   "an accepted format did not replace the pin's format");
    TestFormatSizes();
    TestUnmappedBuffers();
    return HOST_CHECK_DONE();
}
