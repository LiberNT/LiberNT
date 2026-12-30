/*
 * PROJECT:     LiberNT Media Foundation H.264 encoder
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Constrained Baseline H.264 encoder
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <windef.h>

#define H264_MAX_DIMENSION 4096
#define H264_MAX_SLICES 16
#define H264_MIN_QP 12
#define H264_MAX_QP 48
#define H264_MB_BYTES 1408
#define H264_HEADER_SIZE 64

extern const USHORT H264CoeffToken[4][68];
extern const USHORT H264ChromaDcToken[20];
extern const USHORT H264TotalZeros[15][16];
extern const USHORT H264ChromaDcZeros[3][4];
extern const USHORT H264RunBefore[7][16];

typedef VOID (*H264_SLICE_ROUTINE)(PVOID Context, UINT32 Slice);
typedef VOID (*H264_RUN_ROUTINE)(PVOID RunContext, H264_SLICE_ROUTINE Routine, PVOID Context, UINT32 Count);

typedef struct _H264_CONFIG
{
    UINT32 Width;
    UINT32 Height;
    UINT32 RateNumerator;
    UINT32 RateDenominator;
    UINT32 BitRate;
    UINT32 KeyInterval;
    UINT32 Slices;
    UINT32 Matrix;
    UINT32 MaxFrameBytes;
    H264_RUN_ROUTINE Run;
    PVOID RunContext;
} H264_CONFIG;

typedef struct _H264_PICTURE
{
    const BYTE *Y;
    const BYTE *UV;
    LONG StrideY;
    LONG StrideUV;
} H264_PICTURE;

typedef struct _H264_ENCODER H264_ENCODER;

H264_ENCODER *
H264Create(
    _In_ const H264_CONFIG *Config);

VOID
H264Destroy(
    _In_opt_ H264_ENCODER *Encoder);

VOID
H264Reset(
    _Inout_ H264_ENCODER *Encoder);

VOID
H264SetBitRate(
    _Inout_ H264_ENCODER *Encoder,
    _In_ UINT32 BitRate);

UINT32
H264GetHeaders(
    _In_ const H264_ENCODER *Encoder,
    _Out_writes_bytes_to_(H264_HEADER_SIZE, return) BYTE *Output);

const BYTE *
H264Encode(
    _Inout_ H264_ENCODER *Encoder,
    _In_ const H264_PICTURE *Picture,
    _In_ BOOL ForceKey,
    _Out_ BOOL *Key,
    _Out_ UINT32 *Size);
