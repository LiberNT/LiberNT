/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Every way through the states of an HD Audio stream keeps to the transitions its DMA engine allows
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * The bus follows the Microsoft Learn page "PSET_DMA_ENGINE_STATE (hdaudio.h)": a running engine has to be paused or
 * stopped before it is reset, and an engine without a buffer takes only the reset state.
 */

#include <errno.h>
#define private public
#define protected public
#include "drivers/wdm/audio/drivers/hdaudio/wavert.cpp"
#include "drivers/wdm/audio/drivers/hdaudio/adapter.cpp"
#undef private
#undef protected
#include <hostrt.h>

#define BUFFER_SIZE 3840
#define REGISTER_VALUE 96

static HDAUDIO_STREAM_STATE Engine;
static BOOLEAN Buffer, CodecRuns;
static ULONG Refused;
static MDL BufferMdl;

static NTSTATUS NTAPI SetEngineState(PVOID Context, HDAUDIO_STREAM_STATE State, ULONG Count, PHANDLE Handles)
{
    if ((!Buffer && State != ResetState) || (Engine == RunState && State == ResetState) || (Engine == ResetState && State == RunState))
    {
        Refused++;
        return STATUS_INVALID_DEVICE_REQUEST;
    }
    Engine = State;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI AllocateBuffer(PVOID Context, HANDLE Handle, ULONG Count, SIZE_T Requested, PMDL *Mdl, PSIZE_T Size,
                                     PSIZE_T Offset, PUCHAR StreamId, PULONG FifoSize)
{
    Buffer = TRUE;
    Engine = StopState;
    *Mdl = &BufferMdl;
    *Size = BUFFER_SIZE;
    *Offset = 0;
    *StreamId = 1;
    *FifoSize = 0;
    return STATUS_SUCCESS;
}

extern "C" int HdaCodecStreamStart(HDACODEC *Codec, unsigned Index, unsigned StreamId, uint32_t Rate, unsigned ContainerBits,
                                   unsigned Channels, int LowFrequency)
{
    CodecRuns = TRUE;
    return 0;
}

extern "C" void HdaCodecStreamStop(HDACODEC *Codec, unsigned Index)
{
    CodecRuns = FALSE;
}

class PortStream : public IPortWaveRTStream
{
public:
    STDMETHODIMP QueryInterface(REFIID InterfaceId, PVOID *Interface) { return STATUS_UNSUCCESSFUL; }
    STDMETHODIMP_(ULONG) AddRef() { return 1; }
    STDMETHODIMP_(ULONG) Release() { return 1; }
    STDMETHODIMP_(PMDL) AllocatePagesForMdl(PHYSICAL_ADDRESS High, SIZE_T Size) { return NULL; }
    STDMETHODIMP_(PMDL) AllocateContiguousPagesForMdl(PHYSICAL_ADDRESS Low, PHYSICAL_ADDRESS High, SIZE_T Size) { return NULL; }
    STDMETHODIMP_(PVOID) MapAllocatedPages(PMDL Mdl, MEMORY_CACHING_TYPE Type) { return NULL; }
    STDMETHODIMP_(VOID) UnmapAllocatedPages(PVOID Address, PMDL Mdl) { }
    STDMETHODIMP_(VOID) FreePagesFromMdl(PMDL Mdl) { }
    STDMETHODIMP_(ULONG) GetPhysicalPagesCount(PMDL Mdl) { return 0; }
    STDMETHODIMP_(PHYSICAL_ADDRESS) GetPhysicalPageAddress(PMDL Mdl, ULONG Index) { PHYSICAL_ADDRESS Address = {}; return Address; }
};

int main()
{
    alignas(16) static UCHAR AdapterStorage[sizeof(CHdaAdapter)], StreamStorage[sizeof(CHdaWaveRTStream)];
    static UCHAR Codec;
    static ULONG Register = REGISTER_VALUE;
    static PortStream Port;
    KSAUDIO_POSITION Position;
    MEMORY_CACHING_TYPE Type;
    CHdaWaveRTStream *Stream;
    CHdaAdapter *Adapter;
    ULONG Path, Step, Size, Offset;
    BOOLEAN Broken = FALSE;
    PMDL Mdl;

    Adapter = ::new (static_cast<void *>(AdapterStorage)) CHdaAdapter(NULL);
    Adapter->m_EndpointCount = 1;
    Adapter->m_Codec = reinterpret_cast<HDACODEC *>(&Codec);
    Adapter->m_Bus.SetDmaEngineState = SetEngineState;
    Adapter->m_Bus.AllocateDmaBufferWithNotification = AllocateBuffer;

    Stream = ::new (static_cast<void *>(StreamStorage)) CHdaWaveRTStream(Adapter, 0, FALSE, &Port);
    Stream->m_Position = &Register;
    Stream->m_Format.Ex.wFormatTag = WAVE_FORMAT_PCM;
    HOST_CHECK(Stream->SetState(KSSTATE_ACQUIRE) == STATUS_INVALID_DEVICE_STATE);
    HOST_CHECK(Stream->SetState(KSSTATE_PAUSE) == STATUS_INVALID_DEVICE_STATE);
    HOST_CHECK(Stream->SetState(KSSTATE_RUN) == STATUS_INVALID_DEVICE_STATE);
    HOST_CHECK(Stream->SetState(KSSTATE_STOP) == STATUS_SUCCESS);
    HOST_CHECK(Refused == 0);
    HOST_CHECK(Stream->AllocateBufferWithNotification(2, BUFFER_SIZE, &Mdl, &Size, &Offset, &Type) == STATUS_SUCCESS);

    /* Every path of five states from the stop state */
    for (Path = 0; Path < 1 << 10; Path++)
    {
        BOOLEAN Played = FALSE;

        for (Step = 0; Step < 5; Step++)
        {
            KSSTATE From = Stream->m_State, To = (KSSTATE)(Path >> (2 * Step) & 3);
            NTSTATUS Status = Stream->SetState(To);

            Played = To == KSSTATE_RUN || (Played && To != KSSTATE_STOP);
            if (Broken)
                continue;
            HOST_CHECK_MSG(Status == STATUS_SUCCESS && Refused == 0, "state %d to %d returned 0x%08X", From, To, (unsigned)Status);
            HOST_CHECK_MSG((Engine == RunState) == (To == KSSTATE_RUN), "state %d to %d leaves the engine in state %d", From, To, Engine);
            HOST_CHECK_MSG(CodecRuns == Played, "state %d to %d leaves the codec %s", From, To, CodecRuns ? "on" : "off");
            Status = Stream->GetPosition(&Position);
            HOST_CHECK_MSG(Status == STATUS_SUCCESS && Position.PlayOffset == (To == KSSTATE_RUN ? REGISTER_VALUE : 0),
                           "state %d to %d reports position %u", From, To, (unsigned)Position.PlayOffset);
            Broken = HostCheckFailures != 0;
        }
        Stream->SetState(KSSTATE_PAUSE);
        Stream->SetState(KSSTATE_STOP);
    }
    return HOST_CHECK_DONE();
}
