/*
 * PROJECT:     LiberNT software Direct3D 9 user-mode driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Texel formats, render target packing and texture sampling
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sgd9.hpp"

#include <math.h>

static
FLOAT
SgHalf(
    _In_ USHORT Half)
{
    UINT Sign = (Half >> 15) & 1;
    UINT Exponent = (Half >> 10) & 31;
    UINT Mantissa = Half & 1023;
    UINT Bits;
    FLOAT Value;

    if (Exponent == 0)
    {
        Value = static_cast<FLOAT>(Mantissa) / 16777216.0f;
        return Sign ? -Value : Value;
    }
    Bits = (Sign << 31) | (Exponent == 31 ? 0x7F800000 : (Exponent + 112) << 23) | (Mantissa << 13);
    CopyMemory(&Value, &Bits, sizeof(Value));
    return Value;
}

static
USHORT
SgToHalf(
    _In_ FLOAT Value)
{
    UINT Bits;
    UINT Sign;
    INT Exponent;
    UINT Mantissa;

    CopyMemory(&Bits, &Value, sizeof(Bits));
    Sign = (Bits >> 16) & 0x8000;
    Exponent = static_cast<INT>((Bits >> 23) & 0xFF) - 127 + 15;
    Mantissa = Bits & 0x7FFFFF;
    if (Exponent <= 0)
        return static_cast<USHORT>(Sign);
    if (Exponent >= 31)
        return static_cast<USHORT>(Sign | 0x7C00);
    return static_cast<USHORT>(Sign | (Exponent << 10) | ((Mantissa + 0x1000) >> 13));
}

static
UINT
SgQuantize(
    _In_ FLOAT Value,
    _In_ UINT Bits)
{
    UINT Max = (1U << Bits) - 1;
    if (!(Value > 0.0f))
        return 0;
    if (Value >= 1.0f)
        return Max;

    FLOAT Scaled = Value * Max;
    UINT Whole = static_cast<UINT>(Scaled);
    FLOAT Fraction = Scaled - Whole;
    return Whole + (Fraction > 0.5f || (Fraction == 0.5f && (Whole & 1)));
}

static
BOOLEAN
SgDecodePixel(
    _In_ D3DDDIFORMAT Format,
    _In_ const BYTE* Data,
    _In_opt_ const PALETTEENTRY* Palette,
    _Out_writes_(4) FLOAT* C)
{
    UINT V = 0;
    USHORT H[4];
    FLOAT F[4];

    C[0] = C[1] = C[2] = C[3] = 1.0f;
    switch (Format)
    {
    case D3DDDIFMT_A8R8G8B8:
    case D3DDDIFMT_X8R8G8B8:
        CopyMemory(&V, Data, 4);
        C[0] = ((V >> 16) & 0xFF) / 255.0f;
        C[1] = ((V >> 8) & 0xFF) / 255.0f;
        C[2] = (V & 0xFF) / 255.0f;
        if (Format == D3DDDIFMT_A8R8G8B8)
            C[3] = (V >> 24) / 255.0f;
        return TRUE;
    case D3DDDIFMT_A8B8G8R8:
    case D3DDDIFMT_X8B8G8R8:
        CopyMemory(&V, Data, 4);
        C[0] = (V & 0xFF) / 255.0f;
        C[1] = ((V >> 8) & 0xFF) / 255.0f;
        C[2] = ((V >> 16) & 0xFF) / 255.0f;
        if (Format == D3DDDIFMT_A8B8G8R8)
            C[3] = (V >> 24) / 255.0f;
        return TRUE;
    case D3DDDIFMT_R8G8B8:
        C[0] = Data[2] / 255.0f;
        C[1] = Data[1] / 255.0f;
        C[2] = Data[0] / 255.0f;
        return TRUE;
    case D3DDDIFMT_R5G6B5:
        CopyMemory(&V, Data, 2);
        C[0] = ((V >> 11) & 31) / 31.0f;
        C[1] = ((V >> 5) & 63) / 63.0f;
        C[2] = (V & 31) / 31.0f;
        return TRUE;
    case D3DDDIFMT_X1R5G5B5:
    case D3DDDIFMT_A1R5G5B5:
        CopyMemory(&V, Data, 2);
        C[0] = ((V >> 10) & 31) / 31.0f;
        C[1] = ((V >> 5) & 31) / 31.0f;
        C[2] = (V & 31) / 31.0f;
        if (Format == D3DDDIFMT_A1R5G5B5)
            C[3] = (V >> 15) & 1 ? 1.0f : 0.0f;
        return TRUE;
    case D3DDDIFMT_A4R4G4B4:
    case D3DDDIFMT_X4R4G4B4:
        CopyMemory(&V, Data, 2);
        C[0] = ((V >> 8) & 15) / 15.0f;
        C[1] = ((V >> 4) & 15) / 15.0f;
        C[2] = (V & 15) / 15.0f;
        if (Format == D3DDDIFMT_A4R4G4B4)
            C[3] = ((V >> 12) & 15) / 15.0f;
        return TRUE;
    case D3DDDIFMT_R3G3B2:
    case D3DDDIFMT_A8R3G3B2:
        CopyMemory(&V, Data, Format == D3DDDIFMT_R3G3B2 ? 1 : 2);
        C[0] = ((V >> 5) & 7) / 7.0f;
        C[1] = ((V >> 2) & 7) / 7.0f;
        C[2] = (V & 3) / 3.0f;
        if (Format == D3DDDIFMT_A8R3G3B2)
            C[3] = ((V >> 8) & 0xFF) / 255.0f;
        return TRUE;
    case D3DDDIFMT_A8:
        C[0] = C[1] = C[2] = 0.0f;
        C[3] = Data[0] / 255.0f;
        return TRUE;
    case D3DDDIFMT_L8:
        C[0] = C[1] = C[2] = Data[0] / 255.0f;
        return TRUE;
    case D3DDDIFMT_A8L8:
        C[0] = C[1] = C[2] = Data[0] / 255.0f;
        C[3] = Data[1] / 255.0f;
        return TRUE;
    case D3DDDIFMT_A4L4:
        C[0] = C[1] = C[2] = (Data[0] & 15) / 15.0f;
        C[3] = (Data[0] >> 4) / 15.0f;
        return TRUE;
    case D3DDDIFMT_V8U8:
    case D3DDDIFMT_X8L8V8U8:
        for (UINT I = 0; I < 2; ++I)
        {
            int Delta = static_cast<int>(Data[I] ^ 128) - 128;
            C[I] = Delta == -128 ? -1.0f : Delta / 127.0f;
        }
        if (Format == D3DDDIFMT_X8L8V8U8)
            C[2] = Data[2] / 255.0f;
        return TRUE;
    case D3DDDIFMT_L6V5U5:
        CopyMemory(&V, Data, 2);
        for (UINT I = 0; I < 2; ++I)
        {
            int Delta = static_cast<int>(((V >> (5 * I)) & 31) ^ 16) - 16;
            C[I] = Delta == -16 ? -1.0f : Delta / 15.0f;
        }
        C[2] = (V >> 10) / 63.0f;
        return TRUE;
    case D3DDDIFMT_L16:
        CopyMemory(&V, Data, 2);
        C[0] = C[1] = C[2] = V / 65535.0f;
        return TRUE;
    case D3DDDIFMT_P8:
    case D3DDDIFMT_A8P8:
        if (Palette == nullptr)
            return FALSE;
        C[0] = Palette[Data[0]].peRed / 255.0f;
        C[1] = Palette[Data[0]].peGreen / 255.0f;
        C[2] = Palette[Data[0]].peBlue / 255.0f;
        C[3] = Format == D3DDDIFMT_A8P8 ? Data[1] / 255.0f : Palette[Data[0]].peFlags / 255.0f;
        return TRUE;
    case D3DDDIFMT_A2R10G10B10:
        CopyMemory(&V, Data, 4);
        C[0] = ((V >> 20) & 1023) / 1023.0f;
        C[1] = ((V >> 10) & 1023) / 1023.0f;
        C[2] = (V & 1023) / 1023.0f;
        C[3] = (V >> 30) / 3.0f;
        return TRUE;
    case D3DDDIFMT_A2B10G10R10:
        CopyMemory(&V, Data, 4);
        C[0] = (V & 1023) / 1023.0f;
        C[1] = ((V >> 10) & 1023) / 1023.0f;
        C[2] = ((V >> 20) & 1023) / 1023.0f;
        C[3] = (V >> 30) / 3.0f;
        return TRUE;
    case D3DDDIFMT_G16R16:
        CopyMemory(H, Data, 4);
        C[0] = H[0] / 65535.0f;
        C[1] = H[1] / 65535.0f;
        return TRUE;
    case D3DDDIFMT_A16B16G16R16:
        CopyMemory(H, Data, 8);
        for (UINT Channel = 0; Channel < 4; Channel++)
            C[Channel] = H[Channel] / 65535.0f;
        return TRUE;
    case D3DDDIFMT_R16F:
        CopyMemory(H, Data, 2);
        C[0] = SgHalf(H[0]);
        return TRUE;
    case D3DDDIFMT_G16R16F:
        CopyMemory(H, Data, 4);
        C[0] = SgHalf(H[0]);
        C[1] = SgHalf(H[1]);
        return TRUE;
    case D3DDDIFMT_A16B16G16R16F:
        CopyMemory(H, Data, 8);
        for (UINT Channel = 0; Channel < 4; Channel++)
            C[Channel] = SgHalf(H[Channel]);
        return TRUE;
    case D3DDDIFMT_R32F:
        CopyMemory(F, Data, 4);
        C[0] = F[0];
        return TRUE;
    case D3DDDIFMT_G32R32F:
        CopyMemory(F, Data, 8);
        C[0] = F[0];
        C[1] = F[1];
        return TRUE;
    case D3DDDIFMT_A32B32G32R32F:
        CopyMemory(C, Data, 16);
        return TRUE;
    default:
        return FALSE;
    }
}

BOOLEAN
SgUnpackTarget(
    _In_ D3DDDIFORMAT Format,
    _In_ const BYTE* Pixel,
    _Out_writes_(4) FLOAT* Color)
{
    return SgDecodePixel(Format, Pixel, nullptr, Color);
}

BOOLEAN
SgPackTarget(
    _In_ D3DDDIFORMAT Format,
    _In_reads_(4) const FLOAT* C,
    _Out_writes_bytes_(16) BYTE* Pixel)
{
    UINT V;
    USHORT H[4];

    switch (Format)
    {
    case D3DDDIFMT_A8R8G8B8:
    case D3DDDIFMT_X8R8G8B8:
        V = (SgQuantize(C[3], 8) << 24) | (SgQuantize(C[0], 8) << 16) | (SgQuantize(C[1], 8) << 8) | SgQuantize(C[2], 8);
        if (Format == D3DDDIFMT_X8R8G8B8)
            V |= 0xFF000000;
        CopyMemory(Pixel, &V, 4);
        return TRUE;
    case D3DDDIFMT_A8B8G8R8:
    case D3DDDIFMT_X8B8G8R8:
        V = (SgQuantize(C[3], 8) << 24) | (SgQuantize(C[2], 8) << 16) | (SgQuantize(C[1], 8) << 8) | SgQuantize(C[0], 8);
        if (Format == D3DDDIFMT_X8B8G8R8)
            V |= 0xFF000000;
        CopyMemory(Pixel, &V, 4);
        return TRUE;
    case D3DDDIFMT_R8G8B8:
        Pixel[0] = static_cast<BYTE>(SgQuantize(C[2], 8));
        Pixel[1] = static_cast<BYTE>(SgQuantize(C[1], 8));
        Pixel[2] = static_cast<BYTE>(SgQuantize(C[0], 8));
        return TRUE;
    case D3DDDIFMT_R5G6B5:
        V = (SgQuantize(C[0], 5) << 11) | (SgQuantize(C[1], 6) << 5) | SgQuantize(C[2], 5);
        CopyMemory(Pixel, &V, 2);
        return TRUE;
    case D3DDDIFMT_X1R5G5B5:
    case D3DDDIFMT_A1R5G5B5:
        V = (SgQuantize(C[0], 5) << 10) | (SgQuantize(C[1], 5) << 5) | SgQuantize(C[2], 5);
        if (Format == D3DDDIFMT_X1R5G5B5 || C[3] >= 0.5f)
            V |= 0x8000;
        CopyMemory(Pixel, &V, 2);
        return TRUE;
    case D3DDDIFMT_A4R4G4B4:
    case D3DDDIFMT_X4R4G4B4:
        V = (SgQuantize(Format == D3DDDIFMT_X4R4G4B4 ? 1.0f : C[3], 4) << 12) | (SgQuantize(C[0], 4) << 8) |
            (SgQuantize(C[1], 4) << 4) | SgQuantize(C[2], 4);
        CopyMemory(Pixel, &V, 2);
        return TRUE;
    case D3DDDIFMT_R3G3B2:
        Pixel[0] = static_cast<BYTE>((SgQuantize(C[0], 3) << 5) | (SgQuantize(C[1], 3) << 2) | SgQuantize(C[2], 2));
        return TRUE;
    case D3DDDIFMT_A8:
        Pixel[0] = static_cast<BYTE>(SgQuantize(C[3], 8));
        return TRUE;
    case D3DDDIFMT_L8:
        Pixel[0] = static_cast<BYTE>(SgQuantize(C[0], 8));
        return TRUE;
    case D3DDDIFMT_A8L8:
        Pixel[0] = static_cast<BYTE>(SgQuantize(C[0], 8));
        Pixel[1] = static_cast<BYTE>(SgQuantize(C[3], 8));
        return TRUE;
    case D3DDDIFMT_A2R10G10B10:
        V = (SgQuantize(C[3], 2) << 30) | (SgQuantize(C[0], 10) << 20) | (SgQuantize(C[1], 10) << 10) |
            SgQuantize(C[2], 10);
        CopyMemory(Pixel, &V, 4);
        return TRUE;
    case D3DDDIFMT_A2B10G10R10:
        V = (SgQuantize(C[3], 2) << 30) | (SgQuantize(C[2], 10) << 20) | (SgQuantize(C[1], 10) << 10) |
            SgQuantize(C[0], 10);
        CopyMemory(Pixel, &V, 4);
        return TRUE;
    case D3DDDIFMT_G16R16:
        H[0] = static_cast<USHORT>(SgQuantize(C[0], 16));
        H[1] = static_cast<USHORT>(SgQuantize(C[1], 16));
        CopyMemory(Pixel, H, 4);
        return TRUE;
    case D3DDDIFMT_A16B16G16R16:
        for (UINT Channel = 0; Channel < 4; Channel++)
            H[Channel] = static_cast<USHORT>(SgQuantize(C[Channel], 16));
        CopyMemory(Pixel, H, 8);
        return TRUE;
    case D3DDDIFMT_R16F:
        H[0] = SgToHalf(C[0]);
        CopyMemory(Pixel, H, 2);
        return TRUE;
    case D3DDDIFMT_G16R16F:
        H[0] = SgToHalf(C[0]);
        H[1] = SgToHalf(C[1]);
        CopyMemory(Pixel, H, 4);
        return TRUE;
    case D3DDDIFMT_A16B16G16R16F:
        for (UINT Channel = 0; Channel < 4; Channel++)
            H[Channel] = SgToHalf(C[Channel]);
        CopyMemory(Pixel, H, 8);
        return TRUE;
    case D3DDDIFMT_R32F:
        CopyMemory(Pixel, &C[0], 4);
        return TRUE;
    case D3DDDIFMT_G32R32F:
        CopyMemory(Pixel, C, 8);
        return TRUE;
    case D3DDDIFMT_A32B32G32R32F:
        CopyMemory(Pixel, C, 16);
        return TRUE;
    default:
        return FALSE;
    }
}

static
VOID
SgRgb565(
    _In_ USHORT Value,
    _Out_writes_(3) FLOAT* Rgb)
{
    Rgb[0] = ((Value >> 11) & 31) / 31.0f;
    Rgb[1] = ((Value >> 5) & 63) / 63.0f;
    Rgb[2] = (Value & 31) / 31.0f;
}

/* One texel of a DXT block; DXT1 alone has the three colour mode with transparent black */
static
VOID
SgDecodeDxt(
    _In_ D3DDDIFORMAT Format,
    _In_ const BYTE* Block,
    _In_ UINT X,
    _In_ UINT Y,
    _Out_writes_(4) FLOAT* C)
{
    const BYTE* ColorBlock = Format == D3DDDIFMT_DXT1 ? Block : Block + 8;
    USHORT Color0;
    USHORT Color1;
    UINT Bits;
    UINT Code;
    FLOAT Rgb0[3];
    FLOAT Rgb1[3];
    UINT Texel = Y * 4 + X;

    CopyMemory(&Color0, ColorBlock, 2);
    CopyMemory(&Color1, ColorBlock + 2, 2);
    CopyMemory(&Bits, ColorBlock + 4, 4);
    Code = (Bits >> (2 * Texel)) & 3;
    SgRgb565(Color0, Rgb0);
    SgRgb565(Color1, Rgb1);
    C[3] = 1.0f;

    for (UINT Channel = 0; Channel < 3; Channel++)
    {
        if (Code == 0)
            C[Channel] = Rgb0[Channel];
        else if (Code == 1)
            C[Channel] = Rgb1[Channel];
        else if (Format != D3DDDIFMT_DXT1 || Color0 > Color1)
            C[Channel] = Code == 2 ? (2.0f * Rgb0[Channel] + Rgb1[Channel]) / 3.0f :
                                     (Rgb0[Channel] + 2.0f * Rgb1[Channel]) / 3.0f;
        else
            C[Channel] = Code == 2 ? (Rgb0[Channel] + Rgb1[Channel]) / 2.0f : 0.0f;
    }
    if (Format == D3DDDIFMT_DXT1 && Color0 <= Color1 && Code == 3)
        C[3] = 0.0f;

    if (Format == D3DDDIFMT_DXT2 || Format == D3DDDIFMT_DXT3)
    {
        ULONGLONG Alpha;

        CopyMemory(&Alpha, Block, 8);
        C[3] = ((Alpha >> (4 * Texel)) & 15) / 15.0f;
    }
    else if (Format == D3DDDIFMT_DXT4 || Format == D3DDDIFMT_DXT5)
    {
        UINT A0 = Block[0];
        UINT A1 = Block[1];
        ULONGLONG Indices = 0;
        UINT Index;

        CopyMemory(&Indices, Block + 2, 6);
        Index = static_cast<UINT>((Indices >> (3 * Texel)) & 7);
        if (Index == 0)
            C[3] = A0 / 255.0f;
        else if (Index == 1)
            C[3] = A1 / 255.0f;
        else if (A0 > A1)
            C[3] = ((8 - Index) * A0 + (Index - 1) * A1) / (7.0f * 255.0f);
        else if (Index == 6)
            C[3] = 0.0f;
        else if (Index == 7)
            C[3] = 1.0f;
        else
            C[3] = ((6 - Index) * A0 + (Index - 1) * A1) / (5.0f * 255.0f);
    }
}

BOOLEAN
SgReadTexel(
    _In_ const SgDevice* Device,
    _In_ UINT Stage,
    _In_ const SgResource* Resource,
    _In_ UINT Subresource,
    _In_ UINT X,
    _In_ UINT Y,
    _In_ UINT Z,
    _Out_writes_(4) FLOAT* Color)
{
    const SgSubresource* Sub;
    UINT BlockWidth;
    UINT BlockHeight;
    UINT BlockBytes;
    const BYTE* Data;

    UNREFERENCED_PARAMETER(Stage);
    if (Subresource >= Resource->Count)
        return FALSE;
    Sub = &Resource->Subresources[Subresource];
    if (X >= Sub->Width || Y >= Sub->Height || Z >= Sub->Depth || Sub->Data == nullptr)
        return FALSE;
    SgFormatLayout(Resource->Format, &BlockWidth, &BlockHeight, &BlockBytes);
    Data = Sub->Data;
    if (Device->SampledTarget && Resource == Device->RenderTargets[0] &&
        Subresource == Device->RenderTargetSubresource[0])
        Data = Device->SampledTarget;
    Data += static_cast<SIZE_T>(Z) * Sub->SlicePitch + static_cast<SIZE_T>(Y / BlockHeight) * Sub->Pitch +
            (X / BlockWidth) * BlockBytes;
    if (BlockWidth == 4)
    {
        SgDecodeDxt(Resource->Format, Data, X % 4, Y % 4, Color);
        return TRUE;
    }
    return SgDecodePixel(Resource->Format, Data, Device->Palettes[Resource->Palette], Color);
}

static
LONG
SgAddress(
    _In_ LONG Coord,
    _In_ LONG Size,
    _In_ DWORD Mode)
{
    LONG Period;
    LONG Mirrored;

    switch (Mode)
    {
    case D3DTADDRESS_MIRROR:
        Period = 2 * Size;
        Mirrored = ((Coord % Period) + Period) % Period;
        return Mirrored < Size ? Mirrored : Period - 1 - Mirrored;
    case D3DTADDRESS_CLAMP:
        return Coord < 0 ? 0 : (Coord >= Size ? Size - 1 : Coord);
    case D3DTADDRESS_BORDER:
        return (Coord < 0 || Coord >= Size) ? -1 : Coord;
    case D3DTADDRESS_MIRRORONCE:
        Mirrored = Coord < 0 ? -Coord - 1 : Coord;
        return Mirrored >= Size ? Size - 1 : Mirrored;
    default:
        return ((Coord % Size) + Size) % Size;
    }
}

struct SgLevel
{
    UINT Subresource;
    LONG Width;
    LONG Height;
    LONG Depth;
};

static
VOID
SgFetch(
    _In_ const SgDevice* Device,
    _In_ UINT Stage,
    _In_ const SgResource* Resource,
    _In_ const SgLevel* Level,
    _In_ LONG X,
    _In_ LONG Y,
    _In_ LONG Z,
    _Out_writes_(4) FLOAT* Color)
{
    const DWORD* State = Device->StageStates[Stage];
    BOOLEAN Cube = Resource->Flags.CubeMap;
    LONG U = SgAddress(X, Level->Width, Cube ? D3DTADDRESS_CLAMP : State[D3DDDITSS_ADDRESSU]);
    LONG V = SgAddress(Y, Level->Height, Cube ? D3DTADDRESS_CLAMP : State[D3DDDITSS_ADDRESSV]);
    LONG W = SgAddress(Z, Level->Depth, State[D3DDDITSS_ADDRESSW]);

    if (U < 0 || V < 0 || W < 0 ||
        !SgReadTexel(Device, Stage, Resource, Level->Subresource, static_cast<UINT>(U), static_cast<UINT>(V),
                     static_cast<UINT>(W), Color))
    {
        DWORD Border = State[D3DDDITSS_BORDERCOLOR];

        Color[0] = ((Border >> 16) & 0xFF) / 255.0f;
        Color[1] = ((Border >> 8) & 0xFF) / 255.0f;
        Color[2] = (Border & 0xFF) / 255.0f;
        Color[3] = ((Border >> 24) & 0xFF) / 255.0f;
    }
}

static
VOID
SgFilterLevel(
    _In_ const SgDevice* Device,
    _In_ UINT Stage,
    _In_ const SgResource* Resource,
    _In_ const SgLevel* Level,
    _In_ FLOAT U,
    _In_ FLOAT V,
    _In_ FLOAT W,
    _In_ BOOLEAN Linear,
    _Out_writes_(4) FLOAT* Color)
{
    FLOAT X = U * Level->Width;
    FLOAT Y = V * Level->Height;
    LONG Z = static_cast<LONG>(floorf(W * Level->Depth));
    FLOAT Texels[4][4];
    LONG X0;
    LONG Y0;
    FLOAT Fx;
    FLOAT Fy;

    if (!Linear)
    {
        SgFetch(Device, Stage, Resource, Level, static_cast<LONG>(floorf(X)), static_cast<LONG>(floorf(Y)), Z, Color);
        return;
    }
    X -= 0.5f;
    Y -= 0.5f;
    X0 = static_cast<LONG>(floorf(X));
    Y0 = static_cast<LONG>(floorf(Y));
    Fx = X - X0;
    Fy = Y - Y0;
    SgFetch(Device, Stage, Resource, Level, X0, Y0, Z, Texels[0]);
    SgFetch(Device, Stage, Resource, Level, X0 + 1, Y0, Z, Texels[1]);
    SgFetch(Device, Stage, Resource, Level, X0, Y0 + 1, Z, Texels[2]);
    SgFetch(Device, Stage, Resource, Level, X0 + 1, Y0 + 1, Z, Texels[3]);
    for (UINT Channel = 0; Channel < 4; Channel++)
    {
        FLOAT Top = Texels[0][Channel] + (Texels[1][Channel] - Texels[0][Channel]) * Fx;
        FLOAT Bottom = Texels[2][Channel] + (Texels[3][Channel] - Texels[2][Channel]) * Fx;

        Color[Channel] = Top + (Bottom - Top) * Fy;
    }
}

static
UINT
SgCubeFace(
    _In_ const FLOAT* Direction,
    _Out_ FLOAT* U,
    _Out_ FLOAT* V)
{
    FLOAT Rx = Direction[0];
    FLOAT Ry = Direction[1];
    FLOAT Rz = Direction[2];
    FLOAT Ax = fabsf(Rx);
    FLOAT Ay = fabsf(Ry);
    FLOAT Az = fabsf(Rz);
    FLOAT Sc;
    FLOAT Tc;
    FLOAT Ma;
    UINT Face;

    if (Ax >= Ay && Ax >= Az)
    {
        Face = Rx >= 0.0f ? 0 : 1;
        Sc = Rx >= 0.0f ? -Rz : Rz;
        Tc = -Ry;
        Ma = Ax;
    }
    else if (Ay >= Az)
    {
        Face = Ry >= 0.0f ? 2 : 3;
        Sc = Rx;
        Tc = Ry >= 0.0f ? Rz : -Rz;
        Ma = Ay;
    }
    else
    {
        Face = Rz >= 0.0f ? 4 : 5;
        Sc = Rz >= 0.0f ? Rx : -Rx;
        Tc = -Ry;
        Ma = Az;
    }
    if (Ma == 0.0f)
        Ma = 1.0f;
    *U = (Sc / Ma + 1.0f) * 0.5f;
    *V = (Tc / Ma + 1.0f) * 0.5f;
    return Face;
}

VOID
SgSampleTexture(
    _In_ const SgDevice* Device,
    _In_ UINT Stage,
    _In_ const FLOAT* Coords,
    _In_ FLOAT Lod,
    _Out_writes_(4) FLOAT* Color)
{
    const SgResource* Resource = Device->Textures[Stage];
    const DWORD* State = Device->StageStates[Stage];
    UINT Faces = Resource->Flags.CubeMap ? 6 : 1;
    UINT Levels = Resource->Count / Faces;
    UINT Face = 0;
    UINT Base = State[D3DDDITSS_MAXMIPLEVEL];
    FLOAT Bias;
    FLOAT U = Coords[0];
    FLOAT V = Coords[1];
    FLOAT W = Coords[2];
    BOOLEAN Linear;
    DWORD MipFilter = State[D3DDDITSS_MIPFILTER];
    FLOAT Level;

    if (Levels == 0)
    {
        Color[0] = Color[1] = Color[2] = Color[3] = 1.0f;
        return;
    }
    if (Faces == 6)
        Face = SgCubeFace(Coords, &U, &V);
    if (Base >= Levels)
        Base = Levels - 1;
    CopyMemory(&Bias, &State[D3DDDITSS_MIPMAPLODBIAS], sizeof(Bias));
    Lod += Bias;

    auto Sample = [&](UINT Mip, BOOLEAN Filter, FLOAT* Out)
    {
        SgLevel Item;
        const SgSubresource* Sub = &Resource->Subresources[Face * Levels + Mip];

        Item.Subresource = Face * Levels + Mip;
        Item.Width = static_cast<LONG>(Sub->Width);
        Item.Height = static_cast<LONG>(Sub->Height);
        Item.Depth = static_cast<LONG>(Sub->Depth);
        SgFilterLevel(Device, Stage, Resource, &Item, U, V, W, Filter, Out);
    };

    if (Lod <= 0.0f || MipFilter == D3DTEXF_NONE || Levels == 1)
    {
        Linear = (Lod <= 0.0f ? State[D3DDDITSS_MAGFILTER] : State[D3DDDITSS_MINFILTER]) >= D3DTEXF_LINEAR;
        Sample(MipFilter == D3DTEXF_NONE ? 0 : Base, Linear, Color);
        return;
    }

    Linear = State[D3DDDITSS_MINFILTER] >= D3DTEXF_LINEAR;
    Level = Base + Lod;
    if (Level > static_cast<FLOAT>(Levels - 1))
        Level = static_cast<FLOAT>(Levels - 1);
    if (MipFilter == D3DTEXF_POINT)
    {
        Sample(static_cast<UINT>(floorf(Level + 0.5f)), Linear, Color);
        return;
    }

    {
        UINT Low = static_cast<UINT>(floorf(Level));
        UINT High = Low + 1 < Levels ? Low + 1 : Low;
        FLOAT Fraction = Level - Low;
        FLOAT First[4];
        FLOAT Second[4];

        Sample(Low, Linear, First);
        Sample(High, Linear, Second);
        for (UINT Channel = 0; Channel < 4; Channel++)
            Color[Channel] = First[Channel] + (Second[Channel] - First[Channel]) * Fraction;
    }
}
