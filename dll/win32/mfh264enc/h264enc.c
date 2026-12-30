/*
 * PROJECT:     LiberNT Media Foundation H.264 encoder
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Constrained Baseline H.264 encoder tuned for screen content
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "h264enc.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

#define NAL_SLICE 0x41
#define NAL_IDR 0x65
#define NAL_SPS 0x67
#define NAL_PPS 0x68

#define KIND_INTRA16 0
#define KIND_INTRA4 1
#define KIND_INTER 2

#define PRED_V 0
#define PRED_H 1
#define PRED_DC 2

#define STRIPE_WIDTH 128
#define HASH_SIZE 8192
#define FRAME_NUM_BITS 8

typedef struct _H264_MV
{
    SHORT X;
    SHORT Y;
} H264_MV;

typedef struct _H264_MB
{
    BYTE Kind;
    BYTE Quality;
    BYTE Mode[16];
    BYTE Luma[16];
    BYTE Chroma[2][4];
    H264_MV Mv;
} H264_MB;

typedef struct _H264_BITS
{
    BYTE *Data;
    UINT32 Size;
    UINT32 Used;
    UINT64 Cache;
    UINT32 Count;
} H264_BITS;

typedef struct _H264_PLANES
{
    BYTE *Y;
    BYTE *C[2];
} H264_PLANES;

typedef struct _H264_SLICE
{
    UINT32 FirstRow;
    UINT32 LastRow;
    BYTE *Buffer;
    UINT32 BufferSize;
    H264_BITS Bits;
    int Qp;
    int CodedQp;
    UINT32 SkipRun;
} H264_SLICE;

struct _H264_ENCODER
{
    H264_CONFIG Config;
    UINT32 MbWidth;
    UINT32 MbHeight;
    UINT32 StrideY;
    UINT32 StrideC;
    H264_PLANES Current;
    H264_PLANES Reference;
    H264_PLANES Source;
    H264_PLANES Previous;
    H264_MB *Mbs;
    H264_MB *LastMbs;
    H264_SLICE Slice[H264_MAX_SLICES];
    BYTE *Output;
    UINT32 OutputSize;
    SHORT *Scroll;
    USHORT *HashRow;
    UINT32 *HashValue;
    BOOL IsKey;
    UINT32 FrameNumber;
    UINT32 SinceKey;
    UINT32 KeyId;
    int FrameQp;
    int LastQp[2];
    double LastBits[2];
    double Credit;
    double TargetBits;
};

static const BYTE BlockX[16] = {0, 1, 0, 1, 2, 3, 2, 3, 0, 1, 0, 1, 2, 3, 2, 3};
static const BYTE BlockY[16] = {0, 0, 1, 1, 0, 0, 1, 1, 2, 2, 3, 3, 2, 2, 3, 3};
static const BYTE ZigZag[16] = {0, 1, 4, 8, 5, 2, 3, 6, 9, 12, 13, 10, 7, 11, 14, 15};
static const BYTE ChromaQp[52] =
{
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25,
    26, 27, 28, 29, 29, 30, 31, 32, 32, 33, 34, 34, 35, 35, 36, 36, 37, 37, 37, 38, 38, 38, 39, 39, 39, 39
};
static const USHORT QuantScale[6][3] =
{
    {13107, 5243, 8066}, {11916, 4660, 7490}, {10082, 4194, 6554},
    {9362, 3647, 5825}, {8192, 3355, 5243}, {7282, 2893, 4559}
};
static const BYTE DequantScale[6][3] = {{10, 16, 13}, {11, 18, 14}, {13, 20, 16}, {14, 23, 18}, {16, 25, 20}, {18, 29, 23}};
static const BYTE ScaleClass[16] = {0, 2, 0, 2, 2, 1, 2, 1, 0, 2, 0, 2, 2, 1, 2, 1};
static const BYTE IntraCbpCode[48] =
{
    3, 29, 30, 17, 31, 18, 37, 8, 32, 38, 19, 9, 20, 10, 11, 2, 16, 33, 34, 21, 35, 22, 39, 4,
    36, 40, 23, 5, 24, 6, 7, 1, 41, 42, 43, 25, 44, 26, 46, 12, 45, 47, 27, 13, 28, 14, 15, 0
};
static const BYTE InterCbpCode[48] =
{
    0, 2, 3, 7, 4, 8, 17, 13, 5, 18, 9, 14, 10, 15, 16, 11, 1, 32, 33, 36, 34, 37, 44, 40,
    35, 45, 38, 41, 39, 42, 43, 19, 6, 24, 25, 20, 26, 21, 46, 28, 27, 47, 22, 29, 23, 30, 31, 12
};

static inline int
Min32(int A, int B)
{
    return A < B ? A : B;
}

static inline int
Max32(int A, int B)
{
    return A > B ? A : B;
}

static inline int
Clamp32(int Value, int Low, int High)
{
    return Value < Low ? Low : Value > High ? High : Value;
}

static inline BYTE
ClipByte(int Value)
{
    return (BYTE)(Value & ~255 ? (Value < 0 ? 0 : 255) : Value);
}

static VOID
BitsBegin(H264_BITS *Bits, BYTE *Data, UINT32 Size)
{
    Bits->Data = Data;
    Bits->Size = Size;
    Bits->Used = 0;
    Bits->Cache = 0;
    Bits->Count = 0;
}

static VOID
PutBits(H264_BITS *Bits, UINT32 Value, UINT32 Count)
{
    assert(Count && Count <= 32);
    assert(Count == 32 || !(Value >> Count));
    Bits->Cache = Bits->Cache << Count | Value;
    Bits->Count += Count;
    while (Bits->Count >= 8)
    {
        assert(Bits->Used < Bits->Size);
        Bits->Count -= 8;
        Bits->Data[Bits->Used++] = (BYTE)(Bits->Cache >> Bits->Count);
    }
}

static VOID
PutUe(H264_BITS *Bits, UINT32 Value)
{
    UINT32 Length = 0;

    assert(Value < 0xffff);
    while ((Value + 1) >> (Length + 1))
        Length++;
    if (Length)
        PutBits(Bits, 0, Length);
    PutBits(Bits, Value + 1, Length + 1);
}

static VOID
PutSe(H264_BITS *Bits, int Value)
{
    PutUe(Bits, Value > 0 ? (UINT32)(2 * Value - 1) : (UINT32)(-2 * Value));
}

static VOID
PutCode(H264_BITS *Bits, USHORT Code)
{
    PutBits(Bits, Code & 0xfff, (Code >> 12) + 1);
}

static VOID
PutTrailing(H264_BITS *Bits)
{
    PutBits(Bits, 1, 1);
    if (Bits->Count)
        PutBits(Bits, 0, 8 - Bits->Count);
}

static UINT32
UeLength(UINT32 Value)
{
    UINT32 Length = 0;

    while ((Value + 1) >> (Length + 1))
        Length++;
    return 2 * Length + 1;
}

static UINT32
SeLength(int Value)
{
    return UeLength(Value > 0 ? (UINT32)(2 * Value - 1) : (UINT32)(-2 * Value));
}

static UINT32
WriteNal(BYTE *Output, BYTE Header, const BYTE *Payload, UINT32 Size)
{
    UINT32 Used = 0, Zeros = 0, i;

    Output[Used++] = 0;
    Output[Used++] = 0;
    Output[Used++] = 0;
    Output[Used++] = 1;
    Output[Used++] = Header;
    for (i = 0; i < Size; i++)
    {
        if (Zeros == 2 && Payload[i] <= 3)
        {
            Output[Used++] = 3;
            Zeros = 0;
        }
        Output[Used++] = Payload[i];
        Zeros = Payload[i] ? 0 : Zeros + 1;
    }
    return Used;
}

static UINT32
WriteResidual(H264_BITS *Bits, const int *Level, int Maximum, int Context)
{
    int Values[16], Runs[16];
    int Total = 0, Ones = 0, Zeros = 0, Run = 0, Suffix, i;
    BOOL Trailing = TRUE;

    for (i = Maximum - 1; i >= 0; i--)
    {
        if (!Level[i])
        {
            Run++;
            continue;
        }
        if (Total)
            Runs[Total - 1] = Run;
        else
            Zeros = 0;
        Run = 0;
        Values[Total++] = Level[i];
        if (Trailing && Ones < 3 && (Level[i] == 1 || Level[i] == -1))
            Ones++;
        else
            Trailing = FALSE;
    }
    if (Total)
        Runs[Total - 1] = Run;
    for (i = 0; i < Total; i++)
        Zeros += Runs[i];

    if (Context < 0)
        PutCode(Bits, H264ChromaDcToken[4 * Total + Ones]);
    else
        PutCode(Bits, H264CoeffToken[Context < 2 ? 0 : Context < 4 ? 1 : Context < 8 ? 2 : 3][4 * Total + Ones]);
    if (!Total)
        return 0;

    for (i = 0; i < Ones; i++)
        PutBits(Bits, Values[i] < 0, 1);
    Suffix = Total > 10 && Ones < 3;
    for (i = Ones; i < Total; i++)
    {
        int Magnitude = abs(Values[i]);
        int Code = Values[i] > 0 ? 2 * Values[i] - 2 : -2 * Values[i] - 1;

        if (i == Ones && Ones < 3)
            Code -= 2;
        if (!Suffix && Code < 14)
        {
            PutBits(Bits, 1, Code + 1);
        }
        else if (!Suffix && Code < 30)
        {
            PutBits(Bits, 1, 15);
            PutBits(Bits, Code - 14, 4);
        }
        else if (Suffix && Code < 15 << Suffix)
        {
            PutBits(Bits, 1, (Code >> Suffix) + 1);
            PutBits(Bits, Code & ((1 << Suffix) - 1), Suffix);
        }
        else
        {
            Code -= Suffix ? 15 << Suffix : 30;
            assert(Code < 4096);
            PutBits(Bits, 1, 16);
            PutBits(Bits, Code, 12);
        }
        if (!Suffix)
            Suffix = 1;
        if (Magnitude > 3 << (Suffix - 1) && Suffix < 6)
            Suffix++;
    }

    if (Total < Maximum)
        PutCode(Bits, Context < 0 ? H264ChromaDcZeros[Total - 1][Zeros] : H264TotalZeros[Total - 1][Zeros]);
    for (i = 0; i < Total - 1 && Zeros > 0; i++)
    {
        PutCode(Bits, H264RunBefore[Min32(Zeros, 7) - 1][Runs[i]]);
        Zeros -= Runs[i];
    }
    return Total;
}

static VOID
Forward4x4(const BYTE *Source, const BYTE *Predicted, UINT32 SourceStride, UINT32 PredictedStride, int *Out)
{
    int T[16], i;

    for (i = 0; i < 4; i++)
    {
        int A = Source[0] - Predicted[0], B = Source[1] - Predicted[1];
        int C = Source[2] - Predicted[2], D = Source[3] - Predicted[3];
        int S0 = A + D, S1 = B + C, D0 = A - D, D1 = B - C;
        T[4 * i] = S0 + S1;
        T[4 * i + 1] = 2 * D0 + D1;
        T[4 * i + 2] = S0 - S1;
        T[4 * i + 3] = D0 - 2 * D1;
        Source += SourceStride;
        Predicted += PredictedStride;
    }
    for (i = 0; i < 4; i++)
    {
        int S0 = T[i] + T[12 + i], S1 = T[4 + i] + T[8 + i], D0 = T[i] - T[12 + i], D1 = T[4 + i] - T[8 + i];
        Out[i] = S0 + S1;
        Out[4 + i] = 2 * D0 + D1;
        Out[8 + i] = S0 - S1;
        Out[12 + i] = D0 - 2 * D1;
    }
}

static VOID
Inverse4x4(const int *In, const BYTE *Predicted, UINT32 PredictedStride, BYTE *Out, UINT32 OutStride)
{
    int T[16], i;

    for (i = 0; i < 4; i++)
    {
        const int *R = In + 4 * i;
        int S0 = R[0] + R[2], D0 = R[0] - R[2], D1 = (R[1] >> 1) - R[3], S1 = R[1] + (R[3] >> 1);
        T[4 * i] = S0 + S1;
        T[4 * i + 1] = D0 + D1;
        T[4 * i + 2] = D0 - D1;
        T[4 * i + 3] = S0 - S1;
    }
    for (i = 0; i < 4; i++)
    {
        int S0 = T[i] + T[8 + i], D0 = T[i] - T[8 + i];
        int D1 = (T[4 + i] >> 1) - T[12 + i], S1 = T[4 + i] + (T[12 + i] >> 1);
        Out[i] = ClipByte(Predicted[i] + ((S0 + S1 + 32) >> 6));
        Out[OutStride + i] = ClipByte(Predicted[PredictedStride + i] + ((D0 + D1 + 32) >> 6));
        Out[2 * OutStride + i] = ClipByte(Predicted[2 * PredictedStride + i] + ((D0 - D1 + 32) >> 6));
        Out[3 * OutStride + i] = ClipByte(Predicted[3 * PredictedStride + i] + ((S0 - S1 + 32) >> 6));
    }
}

static inline int
QuantOne(int Value, int Scale, int Round, int Shift)
{
    int Level = (int)(((INT64)abs(Value) * Scale + Round) >> Shift);

    return Value < 0 ? -Level : Level;
}

static int
Quantize(int *Coefficients, int *Levels, int Qp, BOOL Intra, int First)
{
    int Shift = 15 + Qp / 6, Round = (1 << Shift) / (Intra ? 3 : 6), Any = 0, i;

    for (i = First; i < 16; i++)
    {
        int At = ZigZag[i], Class = ScaleClass[At];
        int Level = QuantOne(Coefficients[At], QuantScale[Qp % 6][Class], Round, Shift);
        Levels[i - First] = Level;
        Coefficients[At] = Level * (DequantScale[Qp % 6][Class] << (Qp / 6));
        Any |= Level;
    }
    return Any != 0;
}

static VOID
Hadamard4x4(const int *In, int *Out)
{
    int T[16], i;

    for (i = 0; i < 4; i++)
    {
        const int *R = In + 4 * i;
        int S0 = R[0] + R[3], S1 = R[1] + R[2], D0 = R[0] - R[3], D1 = R[1] - R[2];
        T[4 * i] = S0 + S1;
        T[4 * i + 1] = D0 + D1;
        T[4 * i + 2] = S0 - S1;
        T[4 * i + 3] = D0 - D1;
    }
    for (i = 0; i < 4; i++)
    {
        int S0 = T[i] + T[12 + i], S1 = T[4 + i] + T[8 + i], D0 = T[i] - T[12 + i], D1 = T[4 + i] - T[8 + i];
        Out[i] = S0 + S1;
        Out[4 + i] = D0 + D1;
        Out[8 + i] = S0 - S1;
        Out[12 + i] = D0 - D1;
    }
}

static UINT32
Sad(const BYTE *A, UINT32 StrideA, const BYTE *B, UINT32 StrideB, UINT32 Size)
{
    UINT32 Sum = 0, x, y;

    for (y = 0; y < Size; y++, A += StrideA, B += StrideB)
    {
        for (x = 0; x < Size; x++)
            Sum += abs(A[x] - B[x]);
    }
    return Sum;
}

static BOOL
SameBlock(const BYTE *A, const BYTE *B, UINT32 Stride, UINT32 Size)
{
    UINT32 y;

    for (y = 0; y < Size; y++, A += Stride, B += Stride)
    {
        if (memcmp(A, B, Size))
            return FALSE;
    }
    return TRUE;
}

static VOID
PredictDirection(const BYTE *At, UINT32 Stride, int Mode, BOOL Left, BOOL Top, UINT32 Size, BYTE *Out)
{
    UINT32 x, y, Sum = 0, Count = 0;

    if (Mode == PRED_V)
    {
        for (y = 0; y < Size; y++)
            memcpy(Out + 16 * y, At - Stride, Size);
        return;
    }
    if (Mode == PRED_H)
    {
        for (y = 0; y < Size; y++)
            memset(Out + 16 * y, At[(int)(y * Stride) - 1], Size);
        return;
    }
    for (x = 0; x < Size; x++)
    {
        Sum += Top ? At[(int)x - (int)Stride] : 0;
        Sum += Left ? At[(int)(x * Stride) - 1] : 0;
    }
    Count = Size * ((Top ? 1 : 0) + (Left ? 1 : 0));
    Sum = Count ? (Sum + Count / 2) / Count : 128;
    for (y = 0; y < Size; y++)
        memset(Out + 16 * y, (int)Sum, Size);
}

static VOID
PredictChromaDc(const BYTE *At, UINT32 Stride, BOOL Left, BOOL Top, BYTE *Out)
{
    int Block, i;

    for (Block = 0; Block < 4; Block++)
    {
        int X = 4 * (Block & 1), Y = 4 * (Block >> 1), SumTop = 0, SumLeft = 0, Value;
        BOOL UseTop = Top, UseLeft = Left;

        for (i = 0; i < 4; i++)
        {
            SumTop += Top ? At[X + i - (int)Stride] : 0;
            SumLeft += Left ? At[(Y + i) * (int)Stride - 1] : 0;
        }
        if (Block == 1 && Top)
            UseLeft = FALSE;
        if (Block == 2 && Left)
            UseTop = FALSE;
        Value = UseTop && UseLeft ? (SumTop + SumLeft + 4) >> 3 : UseTop ? (SumTop + 2) >> 2 :
                UseLeft ? (SumLeft + 2) >> 2 : 128;
        for (i = 0; i < 4; i++)
            memset(Out + 16 * (Y + i) + X, Value, 4);
    }
}

static VOID
PredictChromaInter(const BYTE *Plane, UINT32 Stride, int X, int Y, H264_MV Mv, BYTE *Out)
{
    int Fx = (Mv.X & 1) * 4, Fy = (Mv.Y & 1) * 4, x, y;
    const BYTE *At = Plane + (Y + (Mv.Y >> 1)) * (int)Stride + X + (Mv.X >> 1);
    const BYTE *Below = Fy ? At + Stride : At;
    int Right = Fx ? 1 : 0;

    for (y = 0; y < 8; y++, At += Stride, Below += Stride)
    {
        for (x = 0; x < 8; x++)
        {
            Out[16 * y + x] = (BYTE)(((8 - Fx) * (8 - Fy) * At[x] + Fx * (8 - Fy) * At[x + Right] +
                                      (8 - Fx) * Fy * Below[x] + Fx * Fy * Below[x + Right] + 32) >> 6);
        }
    }
}

typedef struct _H264_WORK
{
    H264_ENCODER *Encoder;
    H264_SLICE *Slice;
    H264_MB *Mb;
    UINT32 X;
    UINT32 Y;
    H264_MB *Left;
    H264_MB *Top;
    H264_MB *TopRight;
    H264_MB *TopLeft;
    const BYTE *SourceY;
    const BYTE *SourceC[2];
    BYTE *ReconY;
    BYTE *ReconC[2];
    int LumaDc[16];
    int LumaLevels[16][16];
    int ChromaDc[2][4];
    int ChromaLevels[2][4][16];
    BYTE LumaAny;
    BYTE ChromaKind;
} H264_WORK;

static H264_MV
PredictMv(const H264_WORK *Work)
{
    H264_MV Zero = {0, 0}, A, B, C, Result;
    const H264_MB *Third = Work->TopRight ? Work->TopRight : Work->TopLeft;
    BOOL HasA = Work->Left && Work->Left->Kind == KIND_INTER;
    BOOL HasB = Work->Top && Work->Top->Kind == KIND_INTER;
    BOOL HasC = Third && Third->Kind == KIND_INTER;

    A = HasA ? Work->Left->Mv : Zero;
    B = HasB ? Work->Top->Mv : Zero;
    C = HasC ? Third->Mv : Zero;
    if (!Work->Top && !Third)
        return A;
    if (HasA + HasB + HasC == 1)
        return HasA ? A : HasB ? B : C;
    Result.X = (SHORT)Max32(Min32(A.X, B.X), Min32(Max32(A.X, B.X), C.X));
    Result.Y = (SHORT)Max32(Min32(A.Y, B.Y), Min32(Max32(A.Y, B.Y), C.Y));
    return Result;
}

static H264_MV
PredictSkipMv(const H264_WORK *Work, H264_MV Predicted)
{
    H264_MV Zero = {0, 0};

    if (!Work->Left || !Work->Top)
        return Zero;
    if (Work->Left->Kind == KIND_INTER && !Work->Left->Mv.X && !Work->Left->Mv.Y)
        return Zero;
    if (Work->Top->Kind == KIND_INTER && !Work->Top->Mv.X && !Work->Top->Mv.Y)
        return Zero;
    return Predicted;
}

static UINT32
MotionCost(const H264_WORK *Work, int X, int Y, H264_MV Predicted, int Lambda)
{
    const H264_ENCODER *Encoder = Work->Encoder;
    int PelX = (int)Work->X * 16 + X, PelY = (int)Work->Y * 16 + Y;

    if (PelX < 0 || PelY < 0 || PelX + 16 > (int)Encoder->StrideY || PelY + 16 > (int)Encoder->MbHeight * 16 ||
        X < -500 || X > 500 || Y < -126 || Y > 126)
        return MAXDWORD;
    return Sad(Work->SourceY, Encoder->StrideY, Encoder->Reference.Y + (SIZE_T)PelY * Encoder->StrideY + PelX,
               Encoder->StrideY, 16) +
           Lambda * (SeLength(4 * (X - Predicted.X)) + SeLength(4 * (Y - Predicted.Y)));
}

static UINT32
SearchMotion(const H264_WORK *Work, H264_MV Predicted, int Lambda, H264_MV *Best)
{
    static const signed char Diamond[4][2] = {{0, -1}, {-1, 0}, {1, 0}, {0, 1}};
    const H264_ENCODER *Encoder = Work->Encoder;
    H264_MV Tries[7];
    UINT32 Count = 0, Cost, BestCost = MAXDWORD, i;
    int Step;

    memset(Tries, 0, sizeof(Tries));
    Count = 1;
    Tries[Count++] = Predicted;
    if (Work->Left)
        Tries[Count++] = Work->Left->Mv;
    if (Work->Top)
        Tries[Count++] = Work->Top->Mv;
    if (Work->TopRight)
        Tries[Count++] = Work->TopRight->Mv;
    Tries[Count++] = Encoder->LastMbs[Work->Y * Encoder->MbWidth + Work->X].Mv;
    Tries[Count++].Y = Encoder->Scroll[Work->X * 16 / STRIPE_WIDTH];
    for (i = 0; i < Count; i++)
    {
        Cost = MotionCost(Work, Tries[i].X, Tries[i].Y, Predicted, Lambda);
        if (Cost < BestCost)
        {
            BestCost = Cost;
            *Best = Tries[i];
        }
    }
    if (BestCost < 512)
        return BestCost;
    for (Step = 16; Step; Step >>= 1)
    {
        BOOL Moved = TRUE;
        int Round;

        for (Round = 0; Moved && Round < 8; Round++)
        {
            H264_MV Center = *Best;
            Moved = FALSE;
            for (i = 0; i < 4; i++)
            {
                int X = Center.X + Diamond[i][0] * Step, Y = Center.Y + Diamond[i][1] * Step;
                Cost = MotionCost(Work, X, Y, Predicted, Lambda);
                if (Cost < BestCost)
                {
                    BestCost = Cost;
                    Best->X = (SHORT)X;
                    Best->Y = (SHORT)Y;
                    Moved = TRUE;
                }
            }
        }
    }
    return BestCost;
}

static int
BestDirection(const BYTE *Source, UINT32 SourceStride, const BYTE *Around, UINT32 Stride, BOOL Left, BOOL Top,
              UINT32 Size, int Lambda, int Expected, UINT32 *BestCost, BYTE *BestPrediction)
{
    BYTE Try[256];
    int Mode, Best = PRED_DC;
    UINT32 Cost, y;

    *BestCost = MAXDWORD;
    for (Mode = PRED_V; Mode <= PRED_DC; Mode++)
    {
        if ((Mode == PRED_V && !Top) || (Mode == PRED_H && !Left))
            continue;
        PredictDirection(Around, Stride, Mode, Left, Top, Size, Try);
        Cost = Sad(Source, SourceStride, Try, 16, Size) + (Expected == Mode ? 0 : Lambda * 3);
        if (Cost < *BestCost)
        {
            *BestCost = Cost;
            Best = Mode;
            for (y = 0; y < Size; y++)
                memcpy(BestPrediction + 16 * y, Try + 16 * y, Size);
        }
    }
    return Best;
}

static UINT32
EstimateIntra4(const H264_WORK *Work, int Lambda)
{
    UINT32 Stride = Work->Encoder->StrideY, Sum = 0, Cost;
    BYTE Ignored[256];
    int i;

    for (i = 0; i < 16; i++)
    {
        const BYTE *At = Work->SourceY + 4 * BlockY[i] * Stride + 4 * BlockX[i];
        BestDirection(At, Stride, At, Stride, BlockX[i] || Work->Left, BlockY[i] || Work->Top, 4, Lambda, PRED_DC,
                      &Cost, Ignored);
        Sum += Cost;
    }
    return Sum + 12 * Lambda;
}

static VOID
CodeLumaBlock(H264_WORK *Work, int Block, const BYTE *Predicted, UINT32 PredictedStride, int Qp, BOOL Intra)
{
    UINT32 Stride = Work->Encoder->StrideY, Offset = 4 * BlockY[Block] * Stride + 4 * BlockX[Block], y;
    int Coefficients[16];

    Forward4x4(Work->SourceY + Offset, Predicted, Stride, PredictedStride, Coefficients);
    if (Quantize(Coefficients, Work->LumaLevels[Block], Qp, Intra, 0))
    {
        Work->LumaAny |= 1 << (Block >> 2);
        Inverse4x4(Coefficients, Predicted, PredictedStride, Work->ReconY + Offset, Stride);
        return;
    }
    for (y = 0; y < 4; y++)
        memcpy(Work->ReconY + Offset + y * Stride, Predicted + y * PredictedStride, 4);
}

static VOID
CodeIntra16(H264_WORK *Work, const BYTE *Predicted, int Qp)
{
    UINT32 Stride = Work->Encoder->StrideY;
    int Coefficients[16][16], Dc[16], Levels[16], Shift = 15 + Qp / 6, Scale = DequantScale[Qp % 6][0], i;

    for (i = 0; i < 16; i++)
    {
        UINT32 Offset = 4 * BlockY[i] * Stride + 4 * BlockX[i];
        Forward4x4(Work->SourceY + Offset, Predicted + 64 * BlockY[i] + 4 * BlockX[i], Stride, 16, Coefficients[i]);
        Dc[4 * BlockY[i] + BlockX[i]] = Coefficients[i][0];
        if (Quantize(Coefficients[i], Work->LumaLevels[i], Qp, TRUE, 1))
            Work->LumaAny = 15;
    }
    Hadamard4x4(Dc, Levels);
    for (i = 0; i < 16; i++)
        Dc[i] = QuantOne((Levels[i] + (Levels[i] >= 0)) >> 1, QuantScale[Qp % 6][0], 2 * ((1 << Shift) / 3), Shift + 1);
    for (i = 0; i < 16; i++)
        Work->LumaDc[i] = Dc[ZigZag[i]];
    Hadamard4x4(Dc, Levels);
    for (i = 0; i < 16; i++)
    {
        int Value = Levels[4 * BlockY[i] + BlockX[i]] * Scale;
        Coefficients[i][0] = Qp >= 12 ? Value * (1 << (Qp / 6 - 2)) : (Value + (1 << (1 - Qp / 6))) >> (2 - Qp / 6);
        Inverse4x4(Coefficients[i], Predicted + 64 * BlockY[i] + 4 * BlockX[i], 16,
                   Work->ReconY + 4 * BlockY[i] * Stride + 4 * BlockX[i], Stride);
    }
}

static VOID
CodeChroma(H264_WORK *Work, BYTE Predicted[2][256], int LumaQp, BOOL Intra)
{
    UINT32 Stride = Work->Encoder->StrideC;
    int Qp = ChromaQp[LumaQp], Shift = 15 + Qp / 6, Round = (1 << Shift) / (Intra ? 3 : 6), Plane, i;
    BOOL AnyDc = FALSE, AnyAc = FALSE;

    for (Plane = 0; Plane < 2; Plane++)
    {
        int Coefficients[4][16], Dc[4], *Level = Work->ChromaDc[Plane];

        for (i = 0; i < 4; i++)
        {
            UINT32 X = 4 * (i & 1), Y = 4 * (i >> 1);
            Forward4x4(Work->SourceC[Plane] + Y * Stride + X, Predicted[Plane] + 16 * Y + X, Stride, 16, Coefficients[i]);
            Dc[i] = Coefficients[i][0];
            if (Quantize(Coefficients[i], Work->ChromaLevels[Plane][i], Qp, Intra, 1))
                AnyAc = TRUE;
        }
        Level[0] = Dc[0] + Dc[1] + Dc[2] + Dc[3];
        Level[1] = Dc[0] - Dc[1] + Dc[2] - Dc[3];
        Level[2] = Dc[0] + Dc[1] - Dc[2] - Dc[3];
        Level[3] = Dc[0] - Dc[1] - Dc[2] + Dc[3];
        for (i = 0; i < 4; i++)
        {
            Level[i] = QuantOne(Level[i], QuantScale[Qp % 6][0], 2 * Round, Shift + 1);
            if (Level[i])
                AnyDc = TRUE;
        }
        Dc[0] = Level[0] + Level[1] + Level[2] + Level[3];
        Dc[1] = Level[0] - Level[1] + Level[2] - Level[3];
        Dc[2] = Level[0] + Level[1] - Level[2] - Level[3];
        Dc[3] = Level[0] - Level[1] - Level[2] + Level[3];
        for (i = 0; i < 4; i++)
        {
            UINT32 X = 4 * (i & 1), Y = 4 * (i >> 1);
            Coefficients[i][0] = (Dc[i] * (DequantScale[Qp % 6][0] << (Qp / 6))) >> 1;
            Inverse4x4(Coefficients[i], Predicted[Plane] + 16 * Y + X, 16, Work->ReconC[Plane] + Y * Stride + X, Stride);
        }
    }
    Work->ChromaKind = AnyAc ? 2 : AnyDc ? 1 : 0;
}

static int
CountContext(BOOL HasLeft, int Left, BOOL HasTop, int Top)
{
    return HasLeft && HasTop ? (Left + Top + 1) >> 1 : HasLeft ? Left : HasTop ? Top : 0;
}

static VOID
WriteCoefficients(H264_WORK *Work)
{
    H264_BITS *Bits = &Work->Slice->Bits;
    H264_MB *Mb = Work->Mb;
    int i, Plane;

#define LUMA_CONTEXT(X, Y) \
    CountContext((X) || Work->Left, (X) ? Mb->Luma[4 * (Y) + (X) - 1] : Work->Left ? Work->Left->Luma[4 * (Y) + 3] : 0, \
                 (Y) || Work->Top, (Y) ? Mb->Luma[4 * (Y) - 4 + (X)] : Work->Top ? Work->Top->Luma[12 + (X)] : 0)
    if (Mb->Kind == KIND_INTRA16)
        WriteResidual(Bits, Work->LumaDc, 16, LUMA_CONTEXT(0, 0));
    for (i = 0; i < 16; i++)
    {
        int X = BlockX[i], Y = BlockY[i];
        if (Work->LumaAny & 1 << (i >> 2))
            Mb->Luma[4 * Y + X] = (BYTE)WriteResidual(Bits, Work->LumaLevels[i], Mb->Kind == KIND_INTRA16 ? 15 : 16,
                                                      LUMA_CONTEXT(X, Y));
    }
    if (Work->ChromaKind)
    {
        WriteResidual(Bits, Work->ChromaDc[0], 4, -1);
        WriteResidual(Bits, Work->ChromaDc[1], 4, -1);
    }
    for (Plane = 0; Work->ChromaKind == 2 && Plane < 2; Plane++)
    {
        for (i = 0; i < 4; i++)
        {
            int X = i & 1, Y = i >> 1;
            int Left = X ? Mb->Chroma[Plane][2 * Y] : Work->Left ? Work->Left->Chroma[Plane][2 * Y + 1] : 0;
            int Top = Y ? Mb->Chroma[Plane][X] : Work->Top ? Work->Top->Chroma[Plane][2 + X] : 0;
            Mb->Chroma[Plane][i] = (BYTE)WriteResidual(Bits, Work->ChromaLevels[Plane][i], 15,
                                                       CountContext(X || Work->Left, Left, Y || Work->Top, Top));
        }
    }
#undef LUMA_CONTEXT
}

static VOID
WriteQp(H264_SLICE *Slice)
{
    int Delta = Slice->Qp - Slice->CodedQp;

    if (Delta > 25)
        Delta -= 52;
    if (Delta < -26)
        Delta += 52;
    PutSe(&Slice->Bits, Delta);
    Slice->CodedQp = Slice->Qp;
}

static VOID
FlushSkips(H264_WORK *Work)
{
    if (!Work->Encoder->IsKey)
    {
        PutUe(&Work->Slice->Bits, Work->Slice->SkipRun);
        Work->Slice->SkipRun = 0;
    }
}

static VOID
EncodeIntra(H264_WORK *Work, BOOL Use4, int Mode16, const BYTE *Predicted16, int Lambda)
{
    H264_ENCODER *Encoder = Work->Encoder;
    H264_BITS *Bits = &Work->Slice->Bits;
    H264_MB *Mb = Work->Mb;
    BYTE Chroma[2][256], ModeFlags[16], Predicted[256];
    int Base = Encoder->IsKey ? 0 : 5, Qp = Work->Slice->Qp, ChromaMode = 0, i;
    UINT32 Cost, Best = MAXDWORD;

    for (i = 0; i < 3; i++)
    {
        BYTE Try[2][256];
        if ((i == 1 && !Work->Left) || (i == 2 && !Work->Top))
            continue;
        for (int Plane = 0; Plane < 2; Plane++)
        {
            if (i)
                PredictDirection(Work->ReconC[Plane], Encoder->StrideC, i == 1 ? PRED_H : PRED_V, TRUE, TRUE, 8, Try[Plane]);
            else
                PredictChromaDc(Work->ReconC[Plane], Encoder->StrideC, Work->Left != NULL, Work->Top != NULL, Try[Plane]);
        }
        Cost = Sad(Work->SourceC[0], Encoder->StrideC, Try[0], 16, 8) + Sad(Work->SourceC[1], Encoder->StrideC, Try[1], 16, 8);
        if (Cost < Best)
        {
            Best = Cost;
            ChromaMode = i;
            memcpy(Chroma, Try, sizeof(Chroma));
        }
    }

    Mb->Kind = Use4 ? KIND_INTRA4 : KIND_INTRA16;
    memset(Mb->Mode, PRED_DC, sizeof(Mb->Mode));
    if (Use4)
    {
        for (i = 0; i < 16; i++)
        {
            int X = BlockX[i], Y = BlockY[i], Left, Top, Expected, Mode;
            BYTE *At = Work->ReconY + 4 * Y * Encoder->StrideY + 4 * X;
            Left = X ? Mb->Mode[4 * Y + X - 1] : Work->Left ? Work->Left->Mode[4 * Y + 3] : -1;
            Top = Y ? Mb->Mode[4 * Y - 4 + X] : Work->Top ? Work->Top->Mode[12 + X] : -1;
            Expected = Left < 0 || Top < 0 ? PRED_DC : Min32(Left, Top);
            Mode = BestDirection(Work->SourceY + 4 * Y * Encoder->StrideY + 4 * X, Encoder->StrideY, At, Encoder->StrideY,
                                 Left >= 0, Top >= 0, 4, Lambda, Expected, &Cost, Predicted);
            Mb->Mode[4 * Y + X] = (BYTE)Mode;
            ModeFlags[i] = (BYTE)(Mode == Expected ? 8 : Mode < Expected ? Mode : Mode - 1);
            CodeLumaBlock(Work, i, Predicted, 16, Qp, TRUE);
        }
    }
    else
    {
        CodeIntra16(Work, Predicted16, Qp);
    }
    CodeChroma(Work, Chroma, Qp, TRUE);

    FlushSkips(Work);
    if (Use4)
    {
        PutUe(Bits, Base);
        for (i = 0; i < 16; i++)
            PutBits(Bits, ModeFlags[i] == 8 ? 1 : ModeFlags[i], ModeFlags[i] == 8 ? 1 : 4);
    }
    else
    {
        PutUe(Bits, Base + 1 + Mode16 + 4 * Work->ChromaKind + (Work->LumaAny ? 12 : 0));
    }
    PutUe(Bits, ChromaMode);
    if (Use4)
        PutUe(Bits, IntraCbpCode[Work->LumaAny | Work->ChromaKind << 4]);
    if (!Use4 || Work->LumaAny || Work->ChromaKind)
        WriteQp(Work->Slice);
    WriteCoefficients(Work);
    Mb->Quality = (BYTE)Qp;
}

static VOID
EncodeInter(H264_WORK *Work, H264_MV Mv, H264_MV Predicted, BOOL Residual, BYTE Quality)
{
    H264_ENCODER *Encoder = Work->Encoder;
    H264_BITS *Bits = &Work->Slice->Bits;
    H264_MB *Mb = Work->Mb;
    H264_MV Skip = PredictSkipMv(Work, Predicted);
    const BYTE *Luma = Encoder->Reference.Y + ((int)Work->Y * 16 + Mv.Y) * (int)Encoder->StrideY + Work->X * 16 + Mv.X;
    BYTE Chroma[2][256];
    int Qp = Work->Slice->Qp, Plane, i;
    UINT32 y;

    for (Plane = 0; Plane < 2; Plane++)
        PredictChromaInter(Encoder->Reference.C[Plane], Encoder->StrideC, Work->X * 8, Work->Y * 8, Mv, Chroma[Plane]);
    Mb->Kind = KIND_INTER;
    Mb->Mv = Mv;
    memset(Mb->Mode, PRED_DC, sizeof(Mb->Mode));
    if (Residual)
    {
        for (i = 0; i < 16; i++)
            CodeLumaBlock(Work, i, Luma + 4 * BlockY[i] * Encoder->StrideY + 4 * BlockX[i], Encoder->StrideY, Qp, FALSE);
        CodeChroma(Work, Chroma, Qp, FALSE);
        Quality = Work->LumaAny || Work->ChromaKind ? (BYTE)Qp : (BYTE)Min32(Quality, Qp);
    }
    else
    {
        for (y = 0; y < 16; y++)
            memcpy(Work->ReconY + y * Encoder->StrideY, Luma + y * Encoder->StrideY, 16);
        for (Plane = 0; Plane < 2; Plane++)
        {
            for (y = 0; y < 8; y++)
                memcpy(Work->ReconC[Plane] + y * Encoder->StrideC, Chroma[Plane] + 16 * y, 8);
        }
    }
    Mb->Quality = Quality;
    if (!Work->LumaAny && !Work->ChromaKind && Mv.X == Skip.X && Mv.Y == Skip.Y)
    {
        Work->Slice->SkipRun++;
        return;
    }
    FlushSkips(Work);
    PutUe(Bits, 0);
    PutSe(Bits, 4 * (Mv.X - Predicted.X));
    PutSe(Bits, 4 * (Mv.Y - Predicted.Y));
    PutUe(Bits, InterCbpCode[Work->LumaAny | Work->ChromaKind << 4]);
    if (Work->LumaAny || Work->ChromaKind)
        WriteQp(Work->Slice);
    WriteCoefficients(Work);
}

static VOID
EncodeMacroblock(H264_WORK *Work)
{
    H264_ENCODER *Encoder = Work->Encoder;
    SIZE_T Index = (SIZE_T)Work->Y * Encoder->MbWidth + Work->X;
    SIZE_T OffsetY = (SIZE_T)Work->Y * 16 * Encoder->StrideY + Work->X * 16;
    SIZE_T OffsetC = (SIZE_T)Work->Y * 8 * Encoder->StrideC + Work->X * 8;
    BOOL HasTop = Work->Y > Work->Slice->FirstRow;
    const H264_MB *Last = &Encoder->LastMbs[Index];
    H264_MV Predicted = {0, 0}, Best = {0, 0};
    UINT32 InterCost = MAXDWORD, Cost16, Cost4;
    BYTE Predicted16[256];
    int Lambda = 1 << Max32(0, (Work->Slice->Qp - 12) / 6), Mode16;

    Work->Mb = &Encoder->Mbs[Index];
    memset(Work->Mb, 0, sizeof(*Work->Mb));
    Work->Left = Work->X ? Work->Mb - 1 : NULL;
    Work->Top = HasTop ? Work->Mb - Encoder->MbWidth : NULL;
    Work->TopLeft = HasTop && Work->X ? Work->Top - 1 : NULL;
    Work->TopRight = HasTop && Work->X + 1 < Encoder->MbWidth ? Work->Top + 1 : NULL;
    Work->SourceY = Encoder->Source.Y + OffsetY;
    Work->ReconY = Encoder->Current.Y + OffsetY;
    for (int Plane = 0; Plane < 2; Plane++)
    {
        Work->SourceC[Plane] = Encoder->Source.C[Plane] + OffsetC;
        Work->ReconC[Plane] = Encoder->Current.C[Plane] + OffsetC;
    }
    Work->LumaAny = 0;
    Work->ChromaKind = 0;

    if (!Encoder->IsKey)
    {
        Predicted = PredictMv(Work);
        if (Last->Quality <= Work->Slice->Qp + 2 &&
            SameBlock(Work->SourceY, Encoder->Previous.Y + OffsetY, Encoder->StrideY, 16) &&
            SameBlock(Work->SourceC[0], Encoder->Previous.C[0] + OffsetC, Encoder->StrideC, 8) &&
            SameBlock(Work->SourceC[1], Encoder->Previous.C[1] + OffsetC, Encoder->StrideC, 8))
        {
            EncodeInter(Work, Best, Predicted, FALSE, Last->Quality);
            return;
        }
        InterCost = SearchMotion(Work, Predicted, Lambda, &Best);
    }
    if (InterCost < 768)
    {
        EncodeInter(Work, Best, Predicted, TRUE, H264_MAX_QP);
        return;
    }
    Mode16 = BestDirection(Work->SourceY, Encoder->StrideY, Work->ReconY, Encoder->StrideY, Work->Left != NULL, HasTop, 16,
                           Lambda, PRED_DC, &Cost16, Predicted16);
    Cost4 = EstimateIntra4(Work, Lambda);
    if (InterCost <= Min32(Cost16, Cost4))
        EncodeInter(Work, Best, Predicted, TRUE, H264_MAX_QP);
    else
        EncodeIntra(Work, Cost4 < Cost16, Mode16, Predicted16, Lambda);
}

static VOID
WriteSliceHeader(H264_ENCODER *Encoder, H264_SLICE *Slice)
{
    H264_BITS *Bits = &Slice->Bits;

    PutUe(Bits, Slice->FirstRow * Encoder->MbWidth);
    PutUe(Bits, Encoder->IsKey ? 7 : 5);
    PutUe(Bits, 0);
    PutBits(Bits, Encoder->FrameNumber & ((1 << FRAME_NUM_BITS) - 1), FRAME_NUM_BITS);
    if (Encoder->IsKey)
        PutUe(Bits, Encoder->KeyId & 1);
    else
        PutBits(Bits, 0, 2);
    PutBits(Bits, 0, Encoder->IsKey ? 2 : 1);
    PutSe(Bits, Slice->Qp - 26);
    PutUe(Bits, 1);
}

static VOID
EncodeSlice(PVOID Context, UINT32 Index)
{
    H264_ENCODER *Encoder = Context;
    H264_SLICE *Slice = &Encoder->Slice[Index];
    double Budget = Encoder->TargetBits / Encoder->Config.Slices;
    UINT32 Rows = Slice->LastRow - Slice->FirstRow;
    H264_WORK Work;

    Work.Encoder = Encoder;
    Work.Slice = Slice;
    Slice->Qp = Slice->CodedQp = Encoder->FrameQp;
    Slice->SkipRun = 0;
    BitsBegin(&Slice->Bits, Slice->Buffer, Slice->BufferSize);
    WriteSliceHeader(Encoder, Slice);
    for (Work.Y = Slice->FirstRow; Work.Y < Slice->LastRow; Work.Y++)
    {
        double Used = 8.0 * Slice->Bits.Used, Allowed = Budget * (Work.Y - Slice->FirstRow + 2) / Rows;
        Slice->Qp = Clamp32(Encoder->FrameQp + (Used > 4 * Allowed ? 8 : Used > 2 * Allowed ? 4 : 0), H264_MIN_QP, H264_MAX_QP);
        for (Work.X = 0; Work.X < Encoder->MbWidth; Work.X++)
            EncodeMacroblock(&Work);
    }
    if (Slice->SkipRun)
        PutUe(&Slice->Bits, Slice->SkipRun);
    PutTrailing(&Slice->Bits);
}

static VOID
RunSerial(PVOID RunContext, H264_SLICE_ROUTINE Routine, PVOID Context, UINT32 Count)
{
    UINT32 i;

    for (i = 0; i < Count; i++)
        Routine(Context, i);
}

static UINT32
HashLine(const BYTE *Line, UINT32 Count)
{
    UINT32 Hash = 2166136261u, i, Value, First = 0, Varied = 0;

    memcpy(&First, Line, sizeof(First));
    for (i = 0; i + 4 <= Count; i += 4)
    {
        memcpy(&Value, Line + i, sizeof(Value));
        Varied |= Value ^ First;
        Hash = (Hash ^ Value) * 16777619u;
        Hash ^= Hash >> 15;
    }
    return Varied ? Hash | 1 : 0;
}

static VOID
FindScroll(H264_ENCODER *Encoder)
{
    UINT32 Stripes = (Encoder->StrideY + STRIPE_WIDTH - 1) / STRIPE_WIDTH, Height = Encoder->MbHeight * 16, Stripe, y;
    USHORT Votes[253];

    for (Stripe = 0; Stripe < Stripes; Stripe++)
    {
        UINT32 X = Stripe * STRIPE_WIDTH, Width = Min32(STRIPE_WIDTH, Encoder->StrideY - X), Best = 126, i;

        Encoder->Scroll[Stripe] = 0;
        for (y = 0; y < Height; y += 16)
        {
            if (memcmp(Encoder->Source.Y + (SIZE_T)y * Encoder->StrideY + X,
                       Encoder->Previous.Y + (SIZE_T)y * Encoder->StrideY + X, Width))
                break;
        }
        if (y >= Height)
            continue;
        memset(Encoder->HashValue, 0, HASH_SIZE * sizeof(*Encoder->HashValue));
        memset(Votes, 0, sizeof(Votes));
        for (y = 0; y < Height; y++)
        {
            UINT32 Hash = HashLine(Encoder->Previous.Y + (SIZE_T)y * Encoder->StrideY + X, Width);
            Encoder->HashValue[Hash % HASH_SIZE] = Hash;
            Encoder->HashRow[Hash % HASH_SIZE] = (USHORT)y;
        }
        for (y = 0; y < Height; y++)
        {
            UINT32 Hash = HashLine(Encoder->Source.Y + (SIZE_T)y * Encoder->StrideY + X, Width);
            int Distance = (int)Encoder->HashRow[Hash % HASH_SIZE] - (int)y;
            if (Hash && Encoder->HashValue[Hash % HASH_SIZE] == Hash && Distance >= -126 && Distance <= 126)
                Votes[Distance + 126]++;
        }
        for (i = 0; i < ARRAYSIZE(Votes); i++)
        {
            if (i != 126 && Votes[i] > 15 && (Best == 126 || Votes[i] > Votes[Best]))
                Best = i;
        }
        Encoder->Scroll[Stripe] = (SHORT)((int)Best - 126);
    }
}

static VOID
LoadPicture(H264_ENCODER *Encoder, const H264_PICTURE *Picture)
{
    UINT32 Width = Encoder->Config.Width, Height = Encoder->Config.Height, x, y;

    for (y = 0; y < Encoder->MbHeight * 16; y++)
    {
        const BYTE *From = Picture->Y + (LONG_PTR)Min32(y, Height - 1) * Picture->StrideY;
        BYTE *To = Encoder->Source.Y + (SIZE_T)y * Encoder->StrideY;
        memcpy(To, From, Width);
        memset(To + Width, To[Width - 1], Encoder->StrideY - Width);
    }
    for (y = 0; y < Encoder->MbHeight * 8; y++)
    {
        const BYTE *From = Picture->UV + (LONG_PTR)Min32(y, Height / 2 - 1) * Picture->StrideUV;
        BYTE *U = Encoder->Source.C[0] + (SIZE_T)y * Encoder->StrideC;
        BYTE *V = Encoder->Source.C[1] + (SIZE_T)y * Encoder->StrideC;
        for (x = 0; x < Width / 2; x++)
        {
            U[x] = From[2 * x];
            V[x] = From[2 * x + 1];
        }
        memset(U + Width / 2, U[Width / 2 - 1], Encoder->StrideC - Width / 2);
        memset(V + Width / 2, V[Width / 2 - 1], Encoder->StrideC - Width / 2);
    }
}

static VOID
SwapPlanes(H264_PLANES *A, H264_PLANES *B)
{
    H264_PLANES Kept = *A;

    *A = *B;
    *B = Kept;
}

static BOOL
CreatePlanes(const H264_ENCODER *Encoder, H264_PLANES *Planes)
{
    SIZE_T Luma = (SIZE_T)Encoder->StrideY * Encoder->MbHeight * 16;

    Planes->Y = calloc(1, Luma + Luma / 2);
    Planes->C[0] = Planes->Y ? Planes->Y + Luma : NULL;
    Planes->C[1] = Planes->Y ? Planes->C[0] + Luma / 4 : NULL;
    return Planes->Y != NULL;
}

VOID
H264SetBitRate(H264_ENCODER *Encoder, UINT32 BitRate)
{
    Encoder->Config.BitRate = Max32((int)Min32(BitRate, 240000000), 16000);
}

VOID
H264Reset(H264_ENCODER *Encoder)
{
    Encoder->SinceKey = 0;
    Encoder->FrameNumber = 0;
    Encoder->Credit = 0;
    Encoder->LastBits[0] = Encoder->LastBits[1] = 0;
}

H264_ENCODER *
H264Create(const H264_CONFIG *Config)
{
    H264_ENCODER *Encoder;
    SIZE_T Count, i;

    if (Config->Width < 16 || Config->Height < 16 || Config->Width > H264_MAX_DIMENSION ||
        Config->Height > H264_MAX_DIMENSION || Config->Width % 2 || Config->Height % 2 || !Config->RateNumerator ||
        !Config->RateDenominator)
        return NULL;
    Encoder = calloc(1, sizeof(*Encoder));
    if (!Encoder)
        return NULL;
    Encoder->Config = *Config;
    H264SetBitRate(Encoder, Config->BitRate);
    if (!Encoder->Config.Run)
        Encoder->Config.Run = RunSerial;
    if (!Encoder->Config.KeyInterval)
        Encoder->Config.KeyInterval = Max32(1, 2 * Config->RateNumerator / Config->RateDenominator);
    Encoder->MbWidth = (Config->Width + 15) / 16;
    Encoder->MbHeight = (Config->Height + 15) / 16;
    Encoder->StrideY = Encoder->MbWidth * 16;
    Encoder->StrideC = Encoder->MbWidth * 8;
    Encoder->Config.Slices = Clamp32(Config->Slices, 1, Min32(H264_MAX_SLICES, Encoder->MbHeight));
    Count = (SIZE_T)Encoder->MbWidth * Encoder->MbHeight;
    Encoder->Mbs = calloc(Count, sizeof(H264_MB));
    Encoder->LastMbs = calloc(Count, sizeof(H264_MB));
    Encoder->Scroll = calloc(Encoder->StrideY / STRIPE_WIDTH + 1, sizeof(SHORT));
    Encoder->HashRow = calloc(HASH_SIZE, sizeof(USHORT));
    Encoder->HashValue = calloc(HASH_SIZE, sizeof(UINT32));
    Encoder->OutputSize = (UINT32)(Count * H264_MB_BYTES * 3 / 2 + H264_MAX_SLICES * 256 + H264_HEADER_SIZE);
    Encoder->Output = malloc(Encoder->OutputSize);
    if (!Encoder->Mbs || !Encoder->LastMbs || !Encoder->Scroll || !Encoder->HashRow || !Encoder->HashValue ||
        !Encoder->Output || !CreatePlanes(Encoder, &Encoder->Current) || !CreatePlanes(Encoder, &Encoder->Reference) ||
        !CreatePlanes(Encoder, &Encoder->Source) || !CreatePlanes(Encoder, &Encoder->Previous))
    {
        H264Destroy(Encoder);
        return NULL;
    }
    for (i = 0; i < Encoder->Config.Slices; i++)
    {
        H264_SLICE *Slice = &Encoder->Slice[i];
        Slice->FirstRow = (UINT32)(i * Encoder->MbHeight / Encoder->Config.Slices);
        Slice->LastRow = (UINT32)((i + 1) * Encoder->MbHeight / Encoder->Config.Slices);
        Slice->BufferSize = (Slice->LastRow - Slice->FirstRow) * Encoder->MbWidth * H264_MB_BYTES + 64;
        Slice->Buffer = malloc(Slice->BufferSize);
        if (!Slice->Buffer)
        {
            H264Destroy(Encoder);
            return NULL;
        }
    }
    H264Reset(Encoder);
    return Encoder;
}

VOID
H264Destroy(H264_ENCODER *Encoder)
{
    UINT32 i;

    if (!Encoder)
        return;
    for (i = 0; i < H264_MAX_SLICES; i++)
        free(Encoder->Slice[i].Buffer);
    free(Encoder->Current.Y);
    free(Encoder->Reference.Y);
    free(Encoder->Source.Y);
    free(Encoder->Previous.Y);
    free(Encoder->Mbs);
    free(Encoder->LastMbs);
    free(Encoder->Scroll);
    free(Encoder->HashRow);
    free(Encoder->HashValue);
    free(Encoder->Output);
    free(Encoder);
}

static UINT32
ChooseLevel(const H264_ENCODER *Encoder)
{
    static const struct { BYTE Level; UINT32 Rate, Size, KiloBits; } Limits[] =
    {
        {10, 1485, 99, 64}, {11, 3000, 396, 192}, {12, 6000, 396, 384}, {13, 11880, 396, 768}, {20, 11880, 396, 2000},
        {21, 19800, 792, 4000}, {22, 20250, 1620, 4000}, {30, 40500, 1620, 10000}, {31, 108000, 3600, 14000},
        {32, 216000, 5120, 20000}, {40, 245760, 8192, 20000}, {42, 522240, 8704, 50000}, {50, 589824, 22080, 135000},
        {51, 983040, 36864, 240000}, {52, 2073600, 36864, 240000}
    };
    UINT32 Size = Encoder->MbWidth * Encoder->MbHeight, i;
    double Rate = (double)Size * Encoder->Config.RateNumerator / Encoder->Config.RateDenominator;

    for (i = 0; i + 1 < ARRAYSIZE(Limits); i++)
    {
        if (Size <= Limits[i].Size && Rate <= Limits[i].Rate && Encoder->Config.BitRate / 1000 <= Limits[i].KiloBits &&
            Encoder->MbWidth * Encoder->MbWidth <= 8 * Limits[i].Size &&
            Encoder->MbHeight * Encoder->MbHeight <= 8 * Limits[i].Size)
            break;
    }
    return Limits[i].Level;
}

UINT32
H264GetHeaders(const H264_ENCODER *Encoder, BYTE *Output)
{
    UINT32 CropX = (Encoder->StrideY - Encoder->Config.Width) / 2, Used;
    UINT32 CropY = (Encoder->MbHeight * 16 - Encoder->Config.Height) / 2;
    BYTE Payload[48];
    H264_BITS Bits;

    BitsBegin(&Bits, Payload, sizeof(Payload));
    PutBits(&Bits, 66, 8);
    PutBits(&Bits, 0xc0, 8);
    PutBits(&Bits, ChooseLevel(Encoder), 8);
    PutUe(&Bits, 0);
    PutUe(&Bits, FRAME_NUM_BITS - 4);
    PutUe(&Bits, 2);
    PutUe(&Bits, 1);
    PutBits(&Bits, 0, 1);
    PutUe(&Bits, Encoder->MbWidth - 1);
    PutUe(&Bits, Encoder->MbHeight - 1);
    PutBits(&Bits, 3, 2);
    PutBits(&Bits, CropX || CropY, 1);
    if (CropX || CropY)
    {
        PutUe(&Bits, 0);
        PutUe(&Bits, CropX);
        PutUe(&Bits, 0);
        PutUe(&Bits, CropY);
    }
    PutBits(&Bits, 1, 1);
    PutBits(&Bits, 0, 2);
    PutBits(&Bits, Encoder->Config.Matrix != 0, 1);
    if (Encoder->Config.Matrix)
    {
        PutBits(&Bits, 5, 3);
        PutBits(&Bits, 0, 1);
        PutBits(&Bits, 1, 1);
        PutBits(&Bits, Encoder->Config.Matrix, 8);
        PutBits(&Bits, Encoder->Config.Matrix, 8);
        PutBits(&Bits, Encoder->Config.Matrix, 8);
    }
    PutBits(&Bits, 0, 1);
    PutBits(&Bits, 0, 1);
    PutBits(&Bits, 0, 3);
    PutBits(&Bits, 1, 1);
    PutBits(&Bits, 1, 1);
    PutUe(&Bits, 0);
    PutUe(&Bits, 0);
    PutUe(&Bits, 13);
    PutUe(&Bits, 13);
    PutUe(&Bits, 0);
    PutUe(&Bits, 1);
    PutTrailing(&Bits);
    Used = WriteNal(Output, NAL_SPS, Payload, Bits.Used);

    BitsBegin(&Bits, Payload, sizeof(Payload));
    PutUe(&Bits, 0);
    PutUe(&Bits, 0);
    PutBits(&Bits, 0, 2);
    PutUe(&Bits, 0);
    PutUe(&Bits, 0);
    PutUe(&Bits, 0);
    PutBits(&Bits, 0, 3);
    PutSe(&Bits, 0);
    PutSe(&Bits, 0);
    PutSe(&Bits, 0);
    PutBits(&Bits, 4, 3);
    PutTrailing(&Bits);
    Used += WriteNal(Output + Used, NAL_PPS, Payload, Bits.Used);
    assert(Used <= H264_HEADER_SIZE);
    return Used;
}

static VOID
PlanFrame(H264_ENCODER *Encoder)
{
    double PerFrame = (double)Encoder->Config.BitRate * Encoder->Config.RateDenominator / Encoder->Config.RateNumerator;
    double Pixels = (double)Encoder->Config.Width * Encoder->Config.Height;
    int Key = Encoder->IsKey, Qp = Encoder->LastQp[Key];

    Encoder->TargetBits = PerFrame * (Key ? 8 : 2) + (Encoder->Credit > 0 ? Encoder->Credit / (Key ? 4 : 8) : 0);
    if (Encoder->Credit < 0)
        Encoder->TargetBits = PerFrame * (Key ? 4 : 0.75);
    if (!Encoder->LastBits[Key])
    {
        Qp = Key ? (Encoder->TargetBits / Pixels > 1 ? 20 : Encoder->TargetBits / Pixels > 0.3 ? 26 : 34) : Encoder->FrameQp;
    }
    else
    {
        int Last = Qp;
        double Expected = Encoder->LastBits[Key];
        while (Expected > Encoder->TargetBits && Qp < Last + 8)
            Expected /= 1.122462, Qp++;
        while (Expected * 1.122462 < Encoder->TargetBits && Qp > Last - 3)
            Expected *= 1.122462, Qp--;
    }
    Encoder->FrameQp = Clamp32(Qp, 20, H264_MAX_QP);
}

const BYTE *
H264Encode(H264_ENCODER *Encoder, const H264_PICTURE *Picture, BOOL ForceKey, BOOL *Key, UINT32 *Size)
{
    double PerFrame = (double)Encoder->Config.BitRate * Encoder->Config.RateDenominator / Encoder->Config.RateNumerator;
    H264_MB *Mbs;
    UINT32 Used, i;

    LoadPicture(Encoder, Picture);
    Encoder->IsKey = ForceKey || !Encoder->SinceKey || Encoder->SinceKey >= Encoder->Config.KeyInterval;
    if (Encoder->IsKey)
    {
        Encoder->FrameNumber = 0;
        Encoder->SinceKey = 0;
        Encoder->KeyId++;
    }
    else
    {
        FindScroll(Encoder);
    }
    PlanFrame(Encoder);
    for (;;)
    {
        Encoder->Config.Run(Encoder->Config.RunContext, EncodeSlice, Encoder, Encoder->Config.Slices);
        Used = Encoder->IsKey ? H264GetHeaders(Encoder, Encoder->Output) : 0;
        for (i = 0; i < Encoder->Config.Slices; i++)
            Used += WriteNal(Encoder->Output + Used, Encoder->IsKey ? NAL_IDR : NAL_SLICE, Encoder->Slice[i].Buffer,
                             Encoder->Slice[i].Bits.Used);
        assert(Used <= Encoder->OutputSize);
        if (!Encoder->Config.MaxFrameBytes || Used <= Encoder->Config.MaxFrameBytes || Encoder->FrameQp >= H264_MAX_QP)
            break;
        Encoder->FrameQp = Min32(Encoder->FrameQp + 6, H264_MAX_QP);
    }

    Encoder->LastQp[Encoder->IsKey] = Encoder->FrameQp;
    Encoder->LastBits[Encoder->IsKey] = 8.0 * Used;
    Encoder->Credit += PerFrame - 8.0 * Used;
    if (Encoder->Credit > PerFrame * 60)
        Encoder->Credit = PerFrame * 60;
    Encoder->FrameNumber++;
    Encoder->SinceKey++;
    SwapPlanes(&Encoder->Current, &Encoder->Reference);
    SwapPlanes(&Encoder->Source, &Encoder->Previous);
    Mbs = Encoder->Mbs;
    Encoder->Mbs = Encoder->LastMbs;
    Encoder->LastMbs = Mbs;
    *Key = Encoder->IsKey;
    *Size = Used;
    return Encoder->Output;
}
