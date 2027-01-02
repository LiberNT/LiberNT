/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     CHdaWaveRTStream::SetFormat reconfigures stopped unbuffered engines and exposes HW position/clock registers
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include <errno.h>
#define private public
#define protected public
#include "drivers/wdm/audio/drivers/hdaudio/wavert.cpp"
#include "drivers/wdm/audio/drivers/hdaudio/adapter.cpp"
#undef private
#undef protected
#include <hostrt.h>

static ULONG ChangeBwCalls;
static HDAUDIO_STREAM_FORMAT LastStreamFormat;
static NTSTATUS ChangeBwStatus;
static ULONG WallClockReg = 0x12345678;
static PULONG WallClockToReturn;
static ULONG PositionReg = 0x40;
static MDL DummyMdl;

static NTSTATUS NTAPI FakeChangeBandwidthAllocation(
    PVOID Context,
    HANDLE Handle,
    PHDAUDIO_STREAM_FORMAT StreamFormat,
    PHDAUDIO_CONVERTER_FORMAT ConverterFormat)
{
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(Handle);
    ChangeBwCalls++;
    LastStreamFormat = *StreamFormat;
    if (ConverterFormat != NULL)
        RtlZeroMemory(ConverterFormat, sizeof(*ConverterFormat));
    return ChangeBwStatus;
}

static VOID NTAPI FakeGetWallClockRegister(PVOID Context, PULONG *WallClock)
{
    UNREFERENCED_PARAMETER(Context);
    *WallClock = WallClockToReturn;
}

struct PortStream : IPortWaveRTStream
{
    STDMETHODIMP QueryInterface(REFIID, PVOID *) override { return STATUS_NOT_IMPLEMENTED; }
    STDMETHODIMP_(ULONG) AddRef() override { return 1; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP_(PMDL) AllocatePagesForMdl(PHYSICAL_ADDRESS, SIZE_T) override { return NULL; }
    STDMETHODIMP_(PMDL) AllocateContiguousPagesForMdl(PHYSICAL_ADDRESS, PHYSICAL_ADDRESS, SIZE_T) override { return NULL; }
    STDMETHODIMP_(PVOID) MapAllocatedPages(PMDL, MEMORY_CACHING_TYPE) override { return NULL; }
    STDMETHODIMP_(VOID) UnmapAllocatedPages(PVOID, PMDL) override {}
    STDMETHODIMP_(VOID) FreePagesFromMdl(PMDL) override {}
    STDMETHODIMP_(ULONG) GetPhysicalPagesCount(PMDL) override { return 0; }
    STDMETHODIMP_(PHYSICAL_ADDRESS *) GetPhysicalPageAddress(PHYSICAL_ADDRESS *Result, PMDL, ULONG) override { Result->QuadPart = 0; return Result; }
};

static KSDATAFORMAT_WAVEFORMATEX MakePcmFormat(ULONG Rate, USHORT Channels, USHORT Bits)
{
    KSDATAFORMAT_WAVEFORMATEX Fmt = {};
    Fmt.DataFormat.FormatSize = sizeof(Fmt);
    Fmt.DataFormat.MajorFormat = KSDATAFORMAT_TYPE_AUDIO;
    Fmt.DataFormat.SubFormat = KSDATAFORMAT_SUBTYPE_PCM;
    Fmt.DataFormat.Specifier = KSDATAFORMAT_SPECIFIER_WAVEFORMATEX;
    Fmt.WaveFormatEx.wFormatTag = WAVE_FORMAT_PCM;
    Fmt.WaveFormatEx.nChannels = Channels;
    Fmt.WaveFormatEx.nSamplesPerSec = Rate;
    Fmt.WaveFormatEx.wBitsPerSample = Bits;
    Fmt.WaveFormatEx.nBlockAlign = (USHORT)(Channels * (Bits / 8));
    Fmt.WaveFormatEx.nAvgBytesPerSec = Rate * Fmt.WaveFormatEx.nBlockAlign;
    Fmt.WaveFormatEx.cbSize = 0;
    return Fmt;
}

static KSDATAFORMAT_WAVEFORMATEXTENSIBLE MakeExtensibleFormat(ULONG Rate, USHORT Channels, USHORT ContainerBits, USHORT ValidBits)
{
    KSDATAFORMAT_WAVEFORMATEXTENSIBLE Fmt = {};
    Fmt.DataFormat.FormatSize = sizeof(Fmt);
    Fmt.DataFormat.MajorFormat = KSDATAFORMAT_TYPE_AUDIO;
    Fmt.DataFormat.SubFormat = KSDATAFORMAT_SUBTYPE_PCM;
    Fmt.DataFormat.Specifier = KSDATAFORMAT_SPECIFIER_WAVEFORMATEX;
    Fmt.WaveFormatExt.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    Fmt.WaveFormatExt.Format.nChannels = Channels;
    Fmt.WaveFormatExt.Format.nSamplesPerSec = Rate;
    Fmt.WaveFormatExt.Format.wBitsPerSample = ContainerBits;
    Fmt.WaveFormatExt.Format.nBlockAlign = (USHORT)(Channels * (ContainerBits / 8));
    Fmt.WaveFormatExt.Format.nAvgBytesPerSec = Rate * Fmt.WaveFormatExt.Format.nBlockAlign;
    Fmt.WaveFormatExt.Format.cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
    Fmt.WaveFormatExt.Samples.wValidBitsPerSample = ValidBits;
    Fmt.WaveFormatExt.dwChannelMask = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
    Fmt.WaveFormatExt.SubFormat = KSDATAFORMAT_SUBTYPE_PCM;
    return Fmt;
}

int main()
{
    alignas(16) static UCHAR AdapterStorage[sizeof(CHdaAdapter)];
    alignas(16) static UCHAR StreamStorage[sizeof(CHdaWaveRTStream)];
    static PortStream Port;
    CHdaAdapter *Adapter;
    CHdaWaveRTStream *Stream;
    KSRTAUDIO_HWREGISTER Reg;
    KSDATAFORMAT_WAVEFORMATEX Pcm48 = MakePcmFormat(48000, 2, 16);
    KSDATAFORMAT_WAVEFORMATEX Pcm44 = MakePcmFormat(44100, 2, 16);
    KSDATAFORMAT_WAVEFORMATEX PcmBad = MakePcmFormat(96000, 2, 16);
    KSDATAFORMAT_WAVEFORMATEXTENSIBLE Ext24 = MakeExtensibleFormat(48000, 2, 32, 24);

    Adapter = ::new (static_cast<void *>(AdapterStorage)) CHdaAdapter(NULL);
    Adapter->m_EndpointCount = 1;
    RtlZeroMemory(&Adapter->m_Endpoints[0], sizeof(Adapter->m_Endpoints[0]));
    Adapter->m_Endpoints[0].Info.MaxChannels = 2;
    Adapter->m_Endpoints[0].Info.Supports16Bit = 1;
    Adapter->m_Endpoints[0].Info.ContainerBits32ValidBits = 24;
    Adapter->m_Endpoints[0].Info.RateCount = 2;
    Adapter->m_Endpoints[0].Info.Rates[0] = 44100;
    Adapter->m_Endpoints[0].Info.Rates[1] = 48000;
    Adapter->m_Bus.ChangeBandwidthAllocation = FakeChangeBandwidthAllocation;
    Adapter->m_Bus.GetWallClockRegister = FakeGetWallClockRegister;

    Stream = ::new (static_cast<void *>(StreamStorage)) CHdaWaveRTStream(Adapter, 0, FALSE, &Port);
    Stream->m_Engine = (HANDLE)(ULONG_PTR)0x1234;
    Stream->m_Position = &PositionReg;
    Stream->m_FifoSize = 128;
    Stream->m_State = KSSTATE_STOP;
    Stream->m_Mdl = NULL;
    RtlZeroMemory(&Stream->m_Format, sizeof(Stream->m_Format));
    Stream->m_Format.Ex = Pcm48.WaveFormatEx;

    ChangeBwCalls = 0;
    ChangeBwStatus = STATUS_SUCCESS;
    HOST_CHECK(Stream->SetFormat(&Pcm48.DataFormat) == STATUS_SUCCESS);
    HOST_CHECK(ChangeBwCalls == 0);

    HOST_CHECK(Stream->SetFormat(&PcmBad.DataFormat) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(ChangeBwCalls == 0);

    HOST_CHECK(Stream->SetFormat(&Pcm44.DataFormat) == STATUS_SUCCESS);
    HOST_CHECK(ChangeBwCalls == 1);
    HOST_CHECK(LastStreamFormat.SampleRate == 44100 && LastStreamFormat.ContainerSize == 16 &&
               LastStreamFormat.ValidBitsPerSample == 16 && LastStreamFormat.NumberOfChannels == 2);
    HOST_CHECK(Stream->m_Format.Ex.nSamplesPerSec == 44100);

    HOST_CHECK(Stream->SetFormat(&Ext24.DataFormat) == STATUS_SUCCESS);
    HOST_CHECK(ChangeBwCalls == 2);
    HOST_CHECK(LastStreamFormat.SampleRate == 48000 && LastStreamFormat.ContainerSize == 32 &&
               LastStreamFormat.ValidBitsPerSample == 24 && LastStreamFormat.NumberOfChannels == 2);
    HOST_CHECK(Stream->m_Format.Extensible.Samples.wValidBitsPerSample == 24);

    ChangeBwStatus = STATUS_INSUFFICIENT_RESOURCES;
    HOST_CHECK(Stream->SetFormat(&Pcm44.DataFormat) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(Stream->m_Format.Extensible.Format.nSamplesPerSec == 48000);
    ChangeBwStatus = STATUS_SUCCESS;

    Stream->m_State = KSSTATE_PAUSE;
    HOST_CHECK(Stream->SetFormat(&Pcm44.DataFormat) == STATUS_INVALID_DEVICE_STATE);
    Stream->m_State = KSSTATE_STOP;

    Stream->m_Mdl = &DummyMdl;
    HOST_CHECK(Stream->SetFormat(&Pcm44.DataFormat) == STATUS_INVALID_DEVICE_STATE);
    Stream->m_Mdl = NULL;

    Stream->m_Engine = NULL;
    HOST_CHECK(Stream->SetFormat(&Pcm44.DataFormat) == STATUS_INVALID_DEVICE_STATE);
    Stream->m_Engine = (HANDLE)(ULONG_PTR)0x1234;

    HOST_CHECK(Stream->GetPositionRegister(NULL) == STATUS_INVALID_PARAMETER);
    Stream->m_Position = NULL;
    HOST_CHECK(Stream->GetPositionRegister(&Reg) == STATUS_NOT_SUPPORTED);
    Stream->m_Position = &PositionReg;
    RtlZeroMemory(&Reg, sizeof(Reg));
    HOST_CHECK(Stream->GetPositionRegister(&Reg) == STATUS_SUCCESS);
    HOST_CHECK(Reg.Register == &PositionReg && Reg.Width == 32 &&
               Reg.Numerator == 0 && Reg.Denominator == 0 && Reg.Accuracy == 128);

    HOST_CHECK(Stream->GetClockRegister(NULL) == STATUS_INVALID_PARAMETER);
    WallClockToReturn = NULL;
    HOST_CHECK(Stream->GetClockRegister(&Reg) == STATUS_NOT_SUPPORTED);
    WallClockToReturn = &WallClockReg;
    RtlZeroMemory(&Reg, sizeof(Reg));
    HOST_CHECK(Stream->GetClockRegister(&Reg) == STATUS_SUCCESS);
    HOST_CHECK(Reg.Register == &WallClockReg && Reg.Width == 32 &&
               Reg.Numerator == 24000000 && Reg.Denominator == 1 && Reg.Accuracy == 1);

    return HOST_CHECK_DONE();
}
