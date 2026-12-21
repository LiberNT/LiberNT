/*
 * PROJECT:     LiberNT Media Foundation AAC encoder
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     AAC-LC long-window encoder core
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "mfaacenc_private.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define NDEBUG
#include <debug.h>

#define AAC_PI 3.14159265358979323846
#define AAC_ZERO_CODEBOOK 0
#define AAC_ESCAPE_CODEBOOK 11
#define AAC_ESCAPE_FLAG 16
#define AAC_MAX_QUANTIZED 8191
#define AAC_SCALEFACTOR_OFFSET 100
#define AAC_SCALEFACTOR_ZERO_DELTA 60
#define AAC_MAX_GLOBAL_GAIN 255
#define AAC_SECTION_ESCAPE 31
#define AAC_ROUNDING 0.4054f
#define AAC_LFE_CUTOFF 240
#define AAC_MIN_CUTOFF 4000

#define AAC_ID_SCE 0
#define AAC_ID_CPE 1
#define AAC_ID_LFE 3
#define AAC_ID_FIL 6
#define AAC_ID_END 7
#define AAC_FILL_ESCAPE 15
#define AAC_MAX_FILL_BYTES (AAC_FILL_ESCAPE + 255 - 1)
#define AAC_FILL_BYTE 0xa5

typedef struct _AAC_BIT_WRITER
{
    BYTE *Data;
    UINT32 Size;
    UINT32 Position;
} AAC_BIT_WRITER;

typedef struct _AAC_ELEMENT
{
    BYTE Id;
    BYTE Tag;
    BYTE FirstChannel;
} AAC_ELEMENT;

typedef struct _AAC_LAYOUT
{
    UINT32 Channels;
    UINT32 ElementCount;
    AAC_ELEMENT Elements[4];
    BYTE InputChannel[AAC_MAX_CHANNELS];
} AAC_LAYOUT;

static const AAC_LAYOUT AacLayouts[] =
{
    {1, 1, {{AAC_ID_SCE, 0, 0}}, {0}},
    {2, 1, {{AAC_ID_CPE, 0, 0}}, {0, 1}},
    {6, 4, {{AAC_ID_SCE, 0, 0}, {AAC_ID_CPE, 0, 1}, {AAC_ID_CPE, 1, 3}, {AAC_ID_LFE, 0, 5}}, {2, 0, 1, 4, 5, 3}},
};

static const BYTE CodebookDimension[AAC_SPECTRAL_CODEBOOKS + 1] = {0, 4, 4, 4, 4, 2, 2, 2, 2, 2, 2, 2};
static const BYTE CodebookUnsigned[AAC_SPECTRAL_CODEBOOKS + 1] = {0, 0, 0, 1, 1, 0, 0, 1, 1, 1, 1, 1};
static const BYTE CodebookLargest[AAC_SPECTRAL_CODEBOOKS + 1] = {0, 1, 1, 2, 2, 4, 4, 7, 7, 12, 12, AAC_ESCAPE_FLAG};
static const BYTE CodebookModulus[AAC_SPECTRAL_CODEBOOKS + 1] = {0, 3, 3, 3, 3, 9, 9, 8, 8, 13, 13, 17};

static const AAC_LAYOUT *
AacGetLayout(
    _In_ UINT32 Channels)
{
    UINT32 Index;

    for (Index = 0; Index < ARRAYSIZE(AacLayouts); Index++)
    {
        if (AacLayouts[Index].Channels == Channels)
            return &AacLayouts[Index];
    }
    return NULL;
}

BOOL
AacEncoderIsSupported(
    _In_ UINT32 SampleRate,
    _In_ UINT32 Channels)
{
    return (SampleRate == 44100 || SampleRate == 48000) && AacGetLayout(Channels) != NULL;
}

static UINT32
AacBandsBelow(
    _In_ UINT32 SampleRate,
    _In_ UINT32 Cutoff)
{
    UINT32 Line = (UINT32)((ULONGLONG)Cutoff * AAC_WINDOW_LENGTH / SampleRate);
    UINT32 Bands = 0;

    while (Bands < AAC_LONG_BANDS && AacSwbOffsetLong[Bands] < Line)
        Bands++;
    ASSERT(Bands <= AAC_LONG_BANDS);
    return Bands;
}

VOID
AacGetAudioSpecificConfig(
    _In_ UINT32 SampleRate,
    _In_ UINT32 Channels,
    _Out_writes_(2) BYTE *Config)
{
    UINT32 RateIndex = (SampleRate == 48000) ? 3 : 4;

    ASSERT(AacEncoderIsSupported(SampleRate, Channels));
    Config[0] = (BYTE)((2 << 3) | (RateIndex >> 1));
    Config[1] = (BYTE)(((RateIndex & 1) << 7) | (Channels << 3));
}

VOID
AacEncoderReset(
    _Inout_ AAC_ENCODER *Encoder)
{
    memset(Encoder->Previous, 0, sizeof(Encoder->Previous));
    Encoder->BitCredit = 0;
}

VOID
AacEncoderInitialize(
    _Out_ AAC_ENCODER *Encoder,
    _In_ UINT32 SampleRate,
    _In_ UINT32 Channels,
    _In_ UINT32 BitRate,
    _In_ UINT32 PayloadType)
{
    UINT32 Index, FullBandChannels, Cutoff;

    ASSERT(AacEncoderIsSupported(SampleRate, Channels));
    ASSERT(BitRate != 0);
    ASSERT(PayloadType == AAC_PAYLOAD_RAW || PayloadType == AAC_PAYLOAD_ADTS);

    memset(Encoder, 0, sizeof(*Encoder));
    Encoder->SampleRate = SampleRate;
    Encoder->Channels = Channels;
    Encoder->BitRate = BitRate;
    Encoder->PayloadType = PayloadType;
    Encoder->SampleRateIndex = (SampleRate == 48000) ? 3 : 4;
    Encoder->ChannelConfiguration = Channels;

    FullBandChannels = (Channels == 6) ? 5 : Channels;
    Cutoff = BitRate / FullBandChannels * 3 / 10;
    Cutoff = max(Cutoff, AAC_MIN_CUTOFF);
    Cutoff = min(Cutoff, SampleRate / 2);
    Encoder->CodedBands = AacBandsBelow(SampleRate, Cutoff);
    Encoder->LfeCodedBands = AacBandsBelow(SampleRate, AAC_LFE_CUTOFF);
    Encoder->MaxFrameBits = min(AAC_MAX_ELEMENT_BITS_PER_CHANNEL * Channels, (AAC_OUTPUT_BUFFER_SIZE - AAC_ADTS_HEADER_SIZE) * 8);

    for (Index = 0; Index < AAC_WINDOW_LENGTH; Index++)
        Encoder->Window[Index] = (float)sin(AAC_PI / AAC_WINDOW_LENGTH * (Index + 0.5));
    for (Index = 0; Index < AAC_FRAME_LENGTH / 2; Index++)
    {
        Encoder->PreCos[Index] = (float)cos(AAC_PI * (Index + 0.25) / AAC_FRAME_LENGTH);
        Encoder->PreSin[Index] = (float)sin(AAC_PI * (Index + 0.25) / AAC_FRAME_LENGTH);
        Encoder->PostCos[Index] = (float)cos(AAC_PI * Index / AAC_FRAME_LENGTH);
        Encoder->PostSin[Index] = (float)sin(AAC_PI * Index / AAC_FRAME_LENGTH);
    }
    for (Index = 0; Index < AAC_FRAME_LENGTH / 4; Index++)
    {
        Encoder->FftCos[Index] = (float)cos(2.0 * AAC_PI * Index / (AAC_FRAME_LENGTH / 2));
        Encoder->FftSin[Index] = (float)sin(2.0 * AAC_PI * Index / (AAC_FRAME_LENGTH / 2));
    }
}

static VOID
AacFft(
    _In_ const AAC_ENCODER *Encoder,
    _Inout_updates_(AAC_FRAME_LENGTH / 2) float *Real,
    _Inout_updates_(AAC_FRAME_LENGTH / 2) float *Imaginary)
{
    const UINT32 Size = AAC_FRAME_LENGTH / 2;
    UINT32 Index, Reverse = 0, Bit, Length, Start, Step, Offset;
    float Swap;

    for (Index = 1; Index < Size; Index++)
    {
        for (Bit = Size >> 1; Reverse & Bit; Bit >>= 1)
            Reverse ^= Bit;
        Reverse ^= Bit;
        if (Index < Reverse)
        {
            Swap = Real[Index];
            Real[Index] = Real[Reverse];
            Real[Reverse] = Swap;
            Swap = Imaginary[Index];
            Imaginary[Index] = Imaginary[Reverse];
            Imaginary[Reverse] = Swap;
        }
    }

    for (Length = 2; Length <= Size; Length <<= 1)
    {
        Step = Size / Length;
        for (Start = 0; Start < Size; Start += Length)
        {
            for (Offset = 0; Offset < Length / 2; Offset++)
            {
                UINT32 Top = Start + Offset, Bottom = Top + Length / 2;
                float Cos = Encoder->FftCos[Offset * Step], Sin = Encoder->FftSin[Offset * Step];
                float TempReal = Real[Bottom] * Cos + Imaginary[Bottom] * Sin;
                float TempImaginary = Imaginary[Bottom] * Cos - Real[Bottom] * Sin;

                Real[Bottom] = Real[Top] - TempReal;
                Imaginary[Bottom] = Imaginary[Top] - TempImaginary;
                Real[Top] += TempReal;
                Imaginary[Top] += TempImaginary;
            }
        }
    }
}

static VOID
AacMdct(
    _In_ const AAC_ENCODER *Encoder,
    _In_reads_(AAC_WINDOW_LENGTH) const float *Input,
    _Out_writes_(AAC_FRAME_LENGTH) float *Output)
{
    const UINT32 Quarter = AAC_FRAME_LENGTH / 2;
    float Folded[AAC_FRAME_LENGTH], Real[AAC_FRAME_LENGTH / 2], Imaginary[AAC_FRAME_LENGTH / 2];
    UINT32 Index;

    for (Index = 0; Index < Quarter; Index++)
    {
        Folded[Index] = -Input[3 * Quarter - 1 - Index] - Input[3 * Quarter + Index];
        Folded[Quarter + Index] = Input[Index] - Input[2 * Quarter - 1 - Index];
    }

    for (Index = 0; Index < AAC_FRAME_LENGTH / 2; Index++)
    {
        float Even = Folded[2 * Index], Odd = Folded[AAC_FRAME_LENGTH - 1 - 2 * Index];

        Real[Index] = Even * Encoder->PreCos[Index] + Odd * Encoder->PreSin[Index];
        Imaginary[Index] = Odd * Encoder->PreCos[Index] - Even * Encoder->PreSin[Index];
    }

    AacFft(Encoder, Real, Imaginary);

    for (Index = 0; Index < AAC_FRAME_LENGTH / 2; Index++)
    {
        float RotatedReal = Real[Index] * Encoder->PostCos[Index] + Imaginary[Index] * Encoder->PostSin[Index];
        float RotatedImaginary = Imaginary[Index] * Encoder->PostCos[Index] - Real[Index] * Encoder->PostSin[Index];

        Output[2 * Index] = 2.0f * RotatedReal;
        Output[AAC_FRAME_LENGTH - 1 - 2 * Index] = -2.0f * RotatedImaginary;
    }
}

static VOID
AacPutBits(
    _Inout_ AAC_BIT_WRITER *Writer,
    _In_ UINT32 Value,
    _In_ UINT32 Count)
{
    UINT32 Index;

    ASSERT(Count <= 32);
    if (!Writer->Data)
    {
        Writer->Position += Count;
        return;
    }
    for (Index = Count; Index > 0; Index--)
    {
        UINT32 Byte = Writer->Position >> 3;

        if (Byte < Writer->Size && ((Value >> (Index - 1)) & 1))
            Writer->Data[Byte] |= (BYTE)(0x80 >> (Writer->Position & 7));
        Writer->Position++;
    }
}

static VOID
AacPutEscape(
    _Inout_ AAC_BIT_WRITER *Writer,
    _In_ UINT32 Value)
{
    UINT32 Exponent = 4;

    ASSERT(Value >= AAC_ESCAPE_FLAG && Value <= AAC_MAX_QUANTIZED);
    while ((Value >> (Exponent + 1)) != 0)
        Exponent++;
    AacPutBits(Writer, ((1u << (Exponent - 4)) - 1) << 1, Exponent - 3);
    AacPutBits(Writer, Value - (1u << Exponent), Exponent);
}

static VOID
AacCodeBand(
    _Inout_ AAC_BIT_WRITER *Writer,
    _In_ UINT32 Codebook,
    _In_reads_(Count) const INT *Values,
    _In_ UINT32 Count)
{
    const USHORT *Codes = AacSpectralCodes[Codebook - 1];
    const BYTE *Bits = AacSpectralBits[Codebook - 1];
    UINT32 Dimension = CodebookDimension[Codebook], Modulus = CodebookModulus[Codebook];
    BOOL Unsigned = CodebookUnsigned[Codebook];
    INT Offset = Unsigned ? 0 : CodebookLargest[Codebook];
    UINT32 Index, Item;

    ASSERT(Codebook >= 1 && Codebook <= AAC_ESCAPE_CODEBOOK);
    ASSERT(Count % Dimension == 0);

    for (Index = 0; Index < Count; Index += Dimension)
    {
        UINT32 Entry = 0;

        for (Item = 0; Item < Dimension; Item++)
        {
            INT Value = Values[Index + Item];

            if (Unsigned)
                Value = min(abs(Value), (INT)CodebookLargest[Codebook]);
            ASSERT(Value + Offset >= 0 && (UINT32)(Value + Offset) < Modulus);
            Entry = Entry * Modulus + (UINT32)(Value + Offset);
        }
        AacPutBits(Writer, Codes[Entry], Bits[Entry]);

        if (!Unsigned)
            continue;
        for (Item = 0; Item < Dimension; Item++)
        {
            if (Values[Index + Item] != 0)
                AacPutBits(Writer, Values[Index + Item] < 0, 1);
        }
        if (Codebook != AAC_ESCAPE_CODEBOOK)
            continue;
        for (Item = 0; Item < Dimension; Item++)
        {
            if (abs(Values[Index + Item]) >= AAC_ESCAPE_FLAG)
                AacPutEscape(Writer, (UINT32)abs(Values[Index + Item]));
        }
    }
}

static BYTE
AacChooseCodebook(
    _In_reads_(Count) const INT *Values,
    _In_ UINT32 Count,
    _In_ INT Largest)
{
    UINT32 Codebook, Best = AAC_ESCAPE_CODEBOOK, BestBits = MAXUINT32;

    ASSERT(Largest > 0 && Largest <= AAC_MAX_QUANTIZED);
    for (Codebook = 1; Codebook <= AAC_ESCAPE_CODEBOOK; Codebook++)
    {
        AAC_BIT_WRITER Counter = {NULL, 0, 0};

        if (Codebook != AAC_ESCAPE_CODEBOOK && Largest > CodebookLargest[Codebook])
            continue;
        AacCodeBand(&Counter, Codebook, Values, Count);
        if (Counter.Position < BestBits)
        {
            BestBits = Counter.Position;
            Best = Codebook;
        }
    }
    return (BYTE)Best;
}

static VOID
AacQuantizeChannel(
    _In_ const AAC_ENCODER *Encoder,
    _In_ UINT32 Channel,
    _In_ UINT32 Bands,
    _In_ UINT32 GlobalGain,
    _Out_ AAC_CHANNEL_PLAN *Plan)
{
    float Scale = (float)pow(2.0, -0.1875 * ((INT)GlobalGain - AAC_SCALEFACTOR_OFFSET));
    UINT32 Band, Line;

    ASSERT(Bands <= AAC_LONG_BANDS);
    Plan->MaxSfb = 0;
    for (Band = 0; Band < Bands; Band++)
    {
        UINT32 Start = AacSwbOffsetLong[Band], End = AacSwbOffsetLong[Band + 1];
        INT Largest = 0;

        for (Line = Start; Line < End; Line++)
        {
            float Value = Encoder->Magnitude[Channel][Line] * Scale + AAC_ROUNDING;
            INT Quantized = (Value >= (float)AAC_MAX_QUANTIZED) ? AAC_MAX_QUANTIZED : (INT)Value;

            Largest = max(Largest, Quantized);
            Plan->Quantized[Line] = (Encoder->Spectrum[Channel][Line] < 0.0f) ? -Quantized : Quantized;
        }
        if (Largest)
        {
            Plan->Codebook[Band] = AacChooseCodebook(&Plan->Quantized[Start], End - Start, Largest);
            Plan->MaxSfb = Band + 1;
        }
        else
        {
            Plan->Codebook[Band] = AAC_ZERO_CODEBOOK;
        }
    }
}

static VOID
AacWriteChannelStream(
    _Inout_ AAC_BIT_WRITER *Writer,
    _In_ const AAC_CHANNEL_PLAN *Plan,
    _In_ UINT32 GlobalGain)
{
    UINT32 Band, Run, Length;

    ASSERT(GlobalGain <= AAC_MAX_GLOBAL_GAIN);
    ASSERT(Plan->MaxSfb <= AAC_LONG_BANDS);

    AacPutBits(Writer, GlobalGain, 8);
    AacPutBits(Writer, 0, 1);
    AacPutBits(Writer, 0, 2);
    AacPutBits(Writer, 0, 1);
    AacPutBits(Writer, Plan->MaxSfb, 6);
    AacPutBits(Writer, 0, 1);

    for (Band = 0; Band < Plan->MaxSfb; Band += Run)
    {
        for (Run = 1; Band + Run < Plan->MaxSfb && Plan->Codebook[Band + Run] == Plan->Codebook[Band]; Run++)
            ;
        AacPutBits(Writer, Plan->Codebook[Band], 4);
        for (Length = Run; Length >= AAC_SECTION_ESCAPE; Length -= AAC_SECTION_ESCAPE)
            AacPutBits(Writer, AAC_SECTION_ESCAPE, 5);
        AacPutBits(Writer, Length, 5);
    }

    for (Band = 0; Band < Plan->MaxSfb; Band++)
    {
        if (Plan->Codebook[Band] != AAC_ZERO_CODEBOOK)
            AacPutBits(Writer, AacScalefactorCodes[AAC_SCALEFACTOR_ZERO_DELTA], AacScalefactorBits[AAC_SCALEFACTOR_ZERO_DELTA]);
    }

    AacPutBits(Writer, 0, 1);
    AacPutBits(Writer, 0, 1);
    AacPutBits(Writer, 0, 1);

    for (Band = 0; Band < Plan->MaxSfb; Band++)
    {
        UINT32 Start = AacSwbOffsetLong[Band], End = AacSwbOffsetLong[Band + 1];

        if (Plan->Codebook[Band] != AAC_ZERO_CODEBOOK)
            AacCodeBand(Writer, Plan->Codebook[Band], &Plan->Quantized[Start], End - Start);
    }
}

static VOID
AacWriteFill(
    _Inout_ AAC_BIT_WRITER *Writer,
    _In_ UINT32 FillBits)
{
    UINT32 Count, Index;

    while (FillBits >= 3 + 4 + 8)
    {
        Count = (FillBits - 3 - 4) / 8;
        if (Count >= AAC_FILL_ESCAPE)
            Count = min((FillBits - 3 - 4 - 8) / 8, (UINT32)AAC_MAX_FILL_BYTES);
        ASSERT(Count >= 1);
        AacPutBits(Writer, AAC_ID_FIL, 3);
        if (Count >= AAC_FILL_ESCAPE)
        {
            AacPutBits(Writer, AAC_FILL_ESCAPE, 4);
            AacPutBits(Writer, Count - AAC_FILL_ESCAPE + 1, 8);
            FillBits -= 3 + 4 + 8;
        }
        else
        {
            AacPutBits(Writer, Count, 4);
            FillBits -= 3 + 4;
        }
        AacPutBits(Writer, 0, 8);
        for (Index = 1; Index < Count; Index++)
            AacPutBits(Writer, AAC_FILL_BYTE, 8);
        FillBits -= 8 * Count;
    }
}

static VOID
AacWriteRawBlock(
    _Inout_ AAC_BIT_WRITER *Writer,
    _In_ const AAC_LAYOUT *Layout,
    _In_ const AAC_FRAME_PLAN *Plan,
    _In_ UINT32 FillBits)
{
    UINT32 Index;

    for (Index = 0; Index < Layout->ElementCount; Index++)
    {
        const AAC_ELEMENT *Element = &Layout->Elements[Index];

        AacPutBits(Writer, Element->Id, 3);
        AacPutBits(Writer, Element->Tag, 4);
        if (Element->Id == AAC_ID_CPE)
        {
            AacPutBits(Writer, 0, 1);
            AacWriteChannelStream(Writer, &Plan->Channel[Element->FirstChannel], Plan->GlobalGain);
            AacWriteChannelStream(Writer, &Plan->Channel[Element->FirstChannel + 1], Plan->GlobalGain);
        }
        else
        {
            AacWriteChannelStream(Writer, &Plan->Channel[Element->FirstChannel], Plan->GlobalGain);
        }
    }
    AacWriteFill(Writer, FillBits);
    AacPutBits(Writer, AAC_ID_END, 3);
    AacPutBits(Writer, 0, (8 - (Writer->Position & 7)) & 7);
}

static UINT32
AacPlanFrame(
    _In_ const AAC_ENCODER *Encoder,
    _In_ const AAC_LAYOUT *Layout,
    _In_ UINT32 GlobalGain,
    _Out_ AAC_FRAME_PLAN *Plan)
{
    AAC_BIT_WRITER Counter = {NULL, 0, 0};
    UINT32 Channel;

    Plan->GlobalGain = GlobalGain;
    for (Channel = 0; Channel < Encoder->Channels; Channel++)
    {
        BOOL Lfe = (Encoder->Channels == 6 && Channel == 5);

        AacQuantizeChannel(Encoder, Channel, Lfe ? Encoder->LfeCodedBands : Encoder->CodedBands, GlobalGain, &Plan->Channel[Channel]);
    }
    AacWriteRawBlock(&Counter, Layout, Plan, 0);
    return Counter.Position;
}

static VOID
AacAnalyze(
    _Inout_ AAC_ENCODER *Encoder,
    _In_ const AAC_LAYOUT *Layout,
    _In_reads_(AAC_FRAME_LENGTH * Encoder->Channels) const SHORT *Pcm)
{
    float Windowed[AAC_WINDOW_LENGTH];
    UINT32 Channel, Index;

    for (Channel = 0; Channel < Encoder->Channels; Channel++)
    {
        UINT32 Input = Layout->InputChannel[Channel];

        ASSERT(Input < Encoder->Channels);
        for (Index = 0; Index < AAC_FRAME_LENGTH; Index++)
        {
            float Current = Pcm[Index * Encoder->Channels + Input];

            Windowed[Index] = Encoder->Previous[Channel][Index] * Encoder->Window[Index];
            Windowed[AAC_FRAME_LENGTH + Index] = Current * Encoder->Window[AAC_FRAME_LENGTH + Index];
            Encoder->Previous[Channel][Index] = Current;
        }
        AacMdct(Encoder, Windowed, Encoder->Spectrum[Channel]);
        for (Index = 0; Index < AAC_FRAME_LENGTH; Index++)
            Encoder->Magnitude[Channel][Index] = (float)pow(fabs(Encoder->Spectrum[Channel][Index]), 0.75);
    }
}

static UINT32
AacLowestGlobalGain(
    _In_ const AAC_ENCODER *Encoder)
{
    const float Limit = (float)pow(AAC_MAX_QUANTIZED - AAC_ROUNDING, 4.0 / 3.0);
    float Largest = 0.0f;
    UINT32 Channel, Line;
    INT Gain;

    for (Channel = 0; Channel < Encoder->Channels; Channel++)
    {
        for (Line = 0; Line < AAC_FRAME_LENGTH; Line++)
            Largest = max(Largest, (float)fabs(Encoder->Spectrum[Channel][Line]));
    }
    if (Largest <= Limit)
        return 0;
    Gain = AAC_SCALEFACTOR_OFFSET + (INT)ceil(4.0 * log((double)Largest / Limit) / log(2.0));
    return (UINT32)min(max(Gain, 0), AAC_MAX_GLOBAL_GAIN);
}

static VOID
AacWriteAdtsHeader(
    _In_ const AAC_ENCODER *Encoder,
    _Out_writes_(AAC_ADTS_HEADER_SIZE) BYTE *Header,
    _In_ UINT32 FrameLength)
{
    AAC_BIT_WRITER Writer = {Header, AAC_ADTS_HEADER_SIZE, 0};

    ASSERT(FrameLength < (1u << 13));
    memset(Header, 0, AAC_ADTS_HEADER_SIZE);
    AacPutBits(&Writer, 0xfff, 12);
    AacPutBits(&Writer, 0, 1);
    AacPutBits(&Writer, 0, 2);
    AacPutBits(&Writer, 1, 1);
    AacPutBits(&Writer, 1, 2);
    AacPutBits(&Writer, Encoder->SampleRateIndex, 4);
    AacPutBits(&Writer, 0, 1);
    AacPutBits(&Writer, Encoder->ChannelConfiguration, 3);
    AacPutBits(&Writer, 0, 4);
    AacPutBits(&Writer, FrameLength, 13);
    AacPutBits(&Writer, 0x7ff, 11);
    AacPutBits(&Writer, 0, 2);
    ASSERT(Writer.Position == AAC_ADTS_HEADER_SIZE * 8);
}

UINT32
AacEncoderEncodeFrame(
    _Inout_ AAC_ENCODER *Encoder,
    _In_reads_(AAC_FRAME_LENGTH * Encoder->Channels) const SHORT *Pcm,
    _Out_writes_bytes_to_(OutputSize, return) BYTE *Output,
    _In_ UINT32 OutputSize)
{
    const AAC_LAYOUT *Layout = AacGetLayout(Encoder->Channels);
    const ULONGLONG FrameCredit = (ULONGLONG)Encoder->BitRate * AAC_FRAME_LENGTH;
    const ULONGLONG BufferCredit = (ULONGLONG)AAC_MAX_ELEMENT_BITS_PER_CHANNEL * Encoder->Channels * Encoder->SampleRate;
    const ULONGLONG MaxCredit = max(BufferCredit > FrameCredit ? BufferCredit - FrameCredit : 0, FrameCredit);
    UINT32 Header = (Encoder->PayloadType == AAC_PAYLOAD_ADTS) ? AAC_ADTS_HEADER_SIZE : 0;
    UINT32 Budget, Bits, Low = 0, High = AAC_MAX_GLOBAL_GAIN, Channel, FillBits = 0;
    AAC_FRAME_PLAN *Plan = &Encoder->Plan;
    ULONGLONG Spent, Excess;
    AAC_BIT_WRITER Writer;

    ASSERT(Layout != NULL);
    ASSERT(OutputSize >= Header + (Encoder->MaxFrameBits + 7) / 8);
    if (!Layout || OutputSize < Header + (Encoder->MaxFrameBits + 7) / 8)
        return 0;

    AacAnalyze(Encoder, Layout, Pcm);
    Low = AacLowestGlobalGain(Encoder);

    Encoder->BitCredit += FrameCredit;
    Budget = (UINT32)min(Encoder->BitCredit / Encoder->SampleRate, (ULONGLONG)Encoder->MaxFrameBits);

    while (Low < High)
    {
        UINT32 Middle = (Low + High) / 2;

        if (AacPlanFrame(Encoder, Layout, Middle, Plan) <= Budget)
            High = Middle;
        else
            Low = Middle + 1;
    }
    Bits = AacPlanFrame(Encoder, Layout, Low, Plan);
    if (Bits > Encoder->MaxFrameBits)
    {
        for (Channel = 0; Channel < Encoder->Channels; Channel++)
            Plan->Channel[Channel].MaxSfb = 0;
    }
    else
    {
        Spent = (ULONGLONG)Bits * Encoder->SampleRate;
        Excess = (Encoder->BitCredit > Spent + MaxCredit) ? Encoder->BitCredit - Spent - MaxCredit : 0;
        FillBits = (UINT32)min((Excess + Encoder->SampleRate - 1) / Encoder->SampleRate, (ULONGLONG)(Encoder->MaxFrameBits - Bits));
    }

    memset(Output, 0, OutputSize);
    Writer.Data = Output + Header;
    Writer.Size = OutputSize - Header;
    Writer.Position = 0;
    AacWriteRawBlock(&Writer, Layout, Plan, FillBits);

    ASSERT((Writer.Position & 7) == 0);
    ASSERT(Writer.Position <= Encoder->MaxFrameBits);
    ASSERT(Writer.Position / 8 <= Writer.Size);

    Spent = (ULONGLONG)Writer.Position * Encoder->SampleRate;
    Encoder->BitCredit = (Spent >= Encoder->BitCredit) ? 0 : min(Encoder->BitCredit - Spent, MaxCredit);

    if (Header)
        AacWriteAdtsHeader(Encoder, Output, Header + Writer.Position / 8);
    return Header + Writer.Position / 8;
}
