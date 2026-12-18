/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Every way through the states of an HD Audio stream keeps to the transitions its DMA engine allows
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * The bus follows the Microsoft Learn page "PSET_DMA_ENGINE_STATE (hdaudio.h)": a running engine has to be paused or
 * stopped before it is reset and a reset one before it runs, and an engine without a buffer takes only the reset state.
 * By the pages of AllocateDmaBuffer and FreeDmaBuffer the buffer comes and goes only in the reset state.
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
static ULONG Refused, FailAfter;
static MDL BufferMdl;

/* Fails the step that FailAfter counts down to, once */
static BOOLEAN FailStep(VOID)
{
    return FailAfter != 0 && --FailAfter == 0;
}

static NTSTATUS NTAPI SetEngineState(PVOID Context, HDAUDIO_STREAM_STATE State, ULONG Count, PHANDLE Handles)
{
    if ((!Buffer && State != ResetState) || (Engine == RunState && State == ResetState) || (Engine == ResetState && State == RunState))
    {
        Refused++;
        return STATUS_INVALID_DEVICE_REQUEST;
    }
    if (FailStep())
        return STATUS_IO_DEVICE_ERROR;
    Engine = State;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI AllocateBuffer(PVOID Context, HANDLE Handle, ULONG Count, SIZE_T Requested, PMDL *Mdl, PSIZE_T Size,
                                     PSIZE_T Offset, PUCHAR StreamId, PULONG FifoSize)
{
    if (Buffer || Engine != ResetState)
    {
        Refused++;
        return STATUS_INVALID_DEVICE_REQUEST;
    }
    Buffer = TRUE;
    *Mdl = &BufferMdl;
    *Size = BUFFER_SIZE;
    *Offset = 0;
    *StreamId = 1;
    *FifoSize = 0;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI FreeBuffer(PVOID Context, HANDLE Handle, PMDL Mdl, SIZE_T Size)
{
    if (!Buffer || Engine != ResetState)
    {
        Refused++;
        return STATUS_INVALID_DEVICE_REQUEST;
    }
    Buffer = FALSE;
    return STATUS_SUCCESS;
}

extern "C" int HdaCodecStreamStart(HDACODEC *Codec, unsigned Index, unsigned StreamId, uint32_t Rate, unsigned ContainerBits,
                                   unsigned Channels, int LowFrequency)
{
    if (FailStep())
        return EIO;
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
#ifdef _MSC_VER
    STDMETHODIMP_(PHYSICAL_ADDRESS) GetPhysicalPageAddress(PMDL Mdl, ULONG Index) { PHYSICAL_ADDRESS Address = {}; return Address; }
#else
    STDMETHODIMP_(PHYSICAL_ADDRESS *) GetPhysicalPageAddress(PHYSICAL_ADDRESS *Result, PMDL Mdl, ULONG Index) { Result->QuadPart = 0; return Result; }
#endif
};

static VOID CheckAgrees(CHdaWaveRTStream *Stream, const char *When, ULONG Path, ULONG Fail)
{
    KSSTATE State = Stream->m_State;

    HOST_CHECK_MSG((State == KSSTATE_RUN) == (Engine == RunState), "%s, path %u step %u: state %d, engine %d", When, (unsigned)Path,
                   (unsigned)Fail, State, Engine);
    HOST_CHECK_MSG(State != KSSTATE_RUN || CodecRuns, "%s, path %u step %u: runs with the codec off", When, (unsigned)Path, (unsigned)Fail);
    HOST_CHECK_MSG(State != KSSTATE_STOP || (Engine == ResetState && !CodecRuns), "%s, path %u step %u: stopped, engine %d codec %d", When,
                   (unsigned)Path, (unsigned)Fail, Engine, CodecRuns);
}

/* Every path of three states, with each step of the engine and the codec failing once */
static VOID TestFailures(CHdaWaveRTStream *Stream)
{
    MEMORY_CACHING_TYPE Type;
    ULONG Path, Fail, Step, Size, Offset;
    PMDL Mdl;

    for (Path = 0; Path < 1 << 6; Path++)
    {
        for (Fail = 1; HostCheckFailures == 0; Fail++)
        {
            BOOLEAN Failed = FALSE;

            FailAfter = Fail;
            for (Step = 0; Step < 3; Step++)
            {
                KSSTATE To = (KSSTATE)(Path >> (2 * Step) & 3);
                ULONG Left = FailAfter;
                NTSTATUS Status = Stream->SetState(To);

                if (Left != 0 && FailAfter == 0)
                {
                    Failed = TRUE;
                    HOST_CHECK_MSG(!NT_SUCCESS(Status), "path %u step %u: the failure is lost", (unsigned)Path, (unsigned)Fail);
                    CheckAgrees(Stream, "failed", Path, Fail);
                    Status = Stream->SetState(To);
                }
                HOST_CHECK_MSG(Status == STATUS_SUCCESS && Stream->m_State == To, "path %u step %u: to %d returned 0x%08X", (unsigned)Path,
                               (unsigned)Fail, To, (unsigned)Status);
                CheckAgrees(Stream, "done", Path, Fail);
            }
            FailAfter = 0;
            HOST_CHECK(Stream->SetState(KSSTATE_STOP) == STATUS_SUCCESS);
            CheckAgrees(Stream, "stopped", Path, Fail);
            Stream->FreeBufferWithNotification(&BufferMdl, BUFFER_SIZE);
            HOST_CHECK(Stream->AllocateBufferWithNotification(2, BUFFER_SIZE, &Mdl, &Size, &Offset, &Type) == STATUS_SUCCESS);
            HOST_CHECK_MSG(Refused == 0, "path %u step %u: the bus refused %u", (unsigned)Path, (unsigned)Fail, (unsigned)Refused);
            if (!Failed)
                break;
        }
    }
}

/* A stop whose reset fails leaves a paused stream, which runs again */
static VOID TestRunAfterFailedReset(CHdaWaveRTStream *Stream)
{
    HOST_CHECK(Stream->SetState(KSSTATE_RUN) == STATUS_SUCCESS);
    FailAfter = 2;
    HOST_CHECK(Stream->SetState(KSSTATE_STOP) == STATUS_IO_DEVICE_ERROR);
    HOST_CHECK(Engine == PauseState);
    HOST_CHECK(Stream->m_State == KSSTATE_PAUSE);
    HOST_CHECK(Stream->SetState(KSSTATE_RUN) == STATUS_SUCCESS);
    HOST_CHECK(Engine == RunState);
    HOST_CHECK(CodecRuns);

    /* The buffer of a stream that did not stop still goes back to the bus */
    FailAfter = 2;
    HOST_CHECK(Stream->SetState(KSSTATE_STOP) == STATUS_IO_DEVICE_ERROR);
    Stream->FreeBufferWithNotification(&BufferMdl, BUFFER_SIZE);
    HOST_CHECK(!Buffer);
    HOST_CHECK(Refused == 0);
}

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
    Adapter->m_Bus.FreeDmaBufferWithNotification = FreeBuffer;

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
    if (!Broken)
        TestFailures(Stream);
    if (HostCheckFailures == 0)
        TestRunAfterFailedReset(Stream);
    return HOST_CHECK_DONE();
}
