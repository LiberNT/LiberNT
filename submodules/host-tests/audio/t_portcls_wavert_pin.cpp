/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The WaveRT pin frees a refused format and answers event requests with their own status
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/wdm/audio/backpln/portcls/private.hpp"
#define private public
#define protected public
#include "drivers/wdm/audio/backpln/portcls/pin_wavert.cpp"
#undef private
#undef protected
#include <hostrt.h>

#define REUSED_REQUEST ((NTSTATUS)0x7EEDF00D)

static int Formats;
static NTSTATUS EventStatus, FormatStatus;

/* A completed request belongs to the I/O manager, which may have reused it when the driver reads it again */
extern "C" VOID FASTCALL IofCompleteRequest(PIRP Irp, CCHAR PriorityBoost)
{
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

static NTSTATUS Request(ULONG Code, PKSPROPERTY Property, PKSDATAFORMAT Format)
{
    PIRP Irp = IoAllocateIrp(1, FALSE);
    PIO_STACK_LOCATION Stack;
    NTSTATUS Status;

    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->Parameters.DeviceIoControl.IoControlCode = Code;
    Stack->Parameters.DeviceIoControl.InputBufferLength = Property ? sizeof(*Property) : 0;
    Stack->Parameters.DeviceIoControl.OutputBufferLength = Format ? Format->FormatSize : 0;
    Stack->Parameters.DeviceIoControl.Type3InputBuffer = Property;
    Irp->UserBuffer = Format;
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
    return Request(IOCTL_KS_PROPERTY, &Property, &Format);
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
    Status = Request(IOCTL_KS_ENABLE_EVENT, NULL, NULL);
    HOST_CHECK_MSG(Status == STATUS_NOT_FOUND, "enabling an event returned 0x%08X", (unsigned)Status);
    EventStatus = STATUS_SUCCESS;
    Status = Request(IOCTL_KS_DISABLE_EVENT, NULL, NULL);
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
    return HOST_CHECK_DONE();
}
