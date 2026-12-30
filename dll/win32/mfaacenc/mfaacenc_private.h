/*
 * PROJECT:     LiberNT Media Foundation AAC encoder
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Private declarations of the AAC-LC encoder and its transform
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <windef.h>
#include <winbase.h>

#define AAC_FRAME_LENGTH 1024
#define AAC_WINDOW_LENGTH (2 * AAC_FRAME_LENGTH)
#define AAC_MAX_CHANNELS 6
#define AAC_LONG_BANDS 49
#define AAC_SCALEFACTOR_CODES 121
#define AAC_SPECTRAL_CODEBOOKS 11
#define AAC_MAX_ELEMENT_BITS_PER_CHANNEL 6144
#define AAC_ADTS_HEADER_SIZE 7
#define AAC_OUTPUT_BUFFER_SIZE 0x600

#define AAC_PAYLOAD_RAW 0
#define AAC_PAYLOAD_ADTS 1

extern const UINT32 AacScalefactorCodes[AAC_SCALEFACTOR_CODES];
extern const BYTE AacScalefactorBits[AAC_SCALEFACTOR_CODES];
extern const USHORT *const AacSpectralCodes[AAC_SPECTRAL_CODEBOOKS];
extern const BYTE *const AacSpectralBits[AAC_SPECTRAL_CODEBOOKS];
extern const USHORT AacSwbOffsetLong[AAC_LONG_BANDS + 1];

typedef struct _AAC_CHANNEL_PLAN
{
    UINT32 MaxSfb;
    BYTE Codebook[AAC_LONG_BANDS];
    INT Quantized[AAC_FRAME_LENGTH];
} AAC_CHANNEL_PLAN;

typedef struct _AAC_FRAME_PLAN
{
    UINT32 GlobalGain;
    AAC_CHANNEL_PLAN Channel[AAC_MAX_CHANNELS];
} AAC_FRAME_PLAN;

typedef struct _AAC_ENCODER
{
    UINT32 SampleRate;
    UINT32 Channels;
    UINT32 BitRate;
    UINT32 PayloadType;
    UINT32 SampleRateIndex;
    UINT32 ChannelConfiguration;
    UINT32 CodedBands;
    UINT32 LfeCodedBands;
    UINT32 MaxFrameBits;
    ULONGLONG BitCredit;
    float Window[AAC_WINDOW_LENGTH];
    float PreCos[AAC_FRAME_LENGTH / 2];
    float PreSin[AAC_FRAME_LENGTH / 2];
    float PostCos[AAC_FRAME_LENGTH / 2];
    float PostSin[AAC_FRAME_LENGTH / 2];
    float FftCos[AAC_FRAME_LENGTH / 4];
    float FftSin[AAC_FRAME_LENGTH / 4];
    float Previous[AAC_MAX_CHANNELS][AAC_FRAME_LENGTH];
    float Spectrum[AAC_MAX_CHANNELS][AAC_FRAME_LENGTH];
    float Magnitude[AAC_MAX_CHANNELS][AAC_FRAME_LENGTH];
    AAC_FRAME_PLAN Plan;
} AAC_ENCODER;

BOOL
AacEncoderIsSupported(
    _In_ UINT32 SampleRate,
    _In_ UINT32 Channels);

VOID
AacEncoderInitialize(
    _Out_ AAC_ENCODER *Encoder,
    _In_ UINT32 SampleRate,
    _In_ UINT32 Channels,
    _In_ UINT32 BitRate,
    _In_ UINT32 PayloadType);

VOID
AacEncoderReset(
    _Inout_ AAC_ENCODER *Encoder);

UINT32
AacEncoderEncodeFrame(
    _Inout_ AAC_ENCODER *Encoder,
    _In_reads_(AAC_FRAME_LENGTH * Encoder->Channels) const SHORT *Pcm,
    _Out_writes_bytes_to_(OutputSize, return) BYTE *Output,
    _In_ UINT32 OutputSize);

VOID
AacGetAudioSpecificConfig(
    _In_ UINT32 SampleRate,
    _In_ UINT32 Channels,
    _Out_writes_(2) BYTE *Config);

HRESULT
AacEncoderCreate(
    _In_ REFIID Iid,
    _Outptr_ void **Object);
