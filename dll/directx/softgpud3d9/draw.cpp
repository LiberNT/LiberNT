/*
 * PROJECT:     LiberNT software Direct3D 9 user-mode driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Draw calls: streams, indices, vertex fetch and primitive assembly
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sgd9.hpp"


static
SgDevice*
SgDeviceOf(
    _In_ HANDLE Handle)
{
    return static_cast<SgDevice*>(Handle);
}

HRESULT APIENTRY
SgSetStreamSource(
    HANDLE DeviceHandle,
    const D3DDDIARG_SETSTREAMSOURCE* Args)
{
    SgDevice* Device = SgDeviceOf(DeviceHandle);
    SgStream* Stream;

    if (Device == nullptr || Args == nullptr || Args->Stream >= SgMaxStreams)
        return E_INVALIDARG;
    Stream = &Device->Streams[Args->Stream];
    Stream->Buffer = static_cast<const SgResource*>(Args->hVertexBuffer);
    Stream->User = nullptr;
    Stream->Offset = Args->Offset;
    Stream->Stride = Args->Stride;
    return S_OK;
}

HRESULT APIENTRY
SgSetStreamSourceUm(
    HANDLE DeviceHandle,
    const D3DDDIARG_SETSTREAMSOURCEUM* Args,
    const VOID* Data)
{
    SgDevice* Device = SgDeviceOf(DeviceHandle);
    SgStream* Stream;

    if (Device == nullptr || Args == nullptr || Args->Stream >= SgMaxStreams)
        return E_INVALIDARG;
    Stream = &Device->Streams[Args->Stream];
    Stream->Buffer = nullptr;
    Stream->User = static_cast<const BYTE*>(Data);
    Stream->Offset = 0;
    Stream->Stride = Args->Stride;
    return S_OK;
}

HRESULT APIENTRY
SgSetIndices(
    HANDLE DeviceHandle,
    const D3DDDIARG_SETINDICES* Args)
{
    SgDevice* Device = SgDeviceOf(DeviceHandle);

    if (Device == nullptr || Args == nullptr)
        return E_INVALIDARG;
    Device->IndexBuffer = static_cast<const SgResource*>(Args->hIndexBuffer);
    Device->IndexStride = Args->Stride;
    Device->UserIndices = nullptr;
    return S_OK;
}

HRESULT APIENTRY
SgSetIndicesUm(
    HANDLE DeviceHandle,
    UINT IndexSize,
    const VOID* Data)
{
    SgDevice* Device = SgDeviceOf(DeviceHandle);

    if (Device == nullptr)
        return E_INVALIDARG;
    Device->UserIndices = static_cast<const BYTE*>(Data);
    Device->UserIndexSize = IndexSize;
    return S_OK;
}

HRESULT APIENTRY
SgSetVertexShaderDecl(
    HANDLE DeviceHandle,
    HANDLE Declaration)
{
    SgDevice* Device = SgDeviceOf(DeviceHandle);

    if (Device == nullptr)
        return E_INVALIDARG;
    Device->Declaration = static_cast<const SgDeclaration*>(Declaration);
    return S_OK;
}

HRESULT APIENTRY
SgSetTexture(
    HANDLE DeviceHandle,
    UINT Stage,
    HANDLE Texture)
{
    SgDevice* Device = SgDeviceOf(DeviceHandle);

    if (Device == nullptr)
        return E_INVALIDARG;
    if (Stage < SgMaxTextureStages)
        Device->Textures[Stage] = static_cast<const SgResource*>(Texture);
    return S_OK;
}

HRESULT APIENTRY
SgSetPalette(
    HANDLE DeviceHandle,
    const D3DDDIARG_SETPALETTE* Args)
{
    UNREFERENCED_PARAMETER(DeviceHandle);
    if (Args == nullptr || Args->hResource == nullptr || Args->PaletteHandle >= SgPaletteCount)
        return E_INVALIDARG;
    static_cast<SgResource*>(Args->hResource)->Palette = Args->PaletteHandle;
    return S_OK;
}

HRESULT APIENTRY
SgUpdatePalette(
    HANDLE DeviceHandle,
    const D3DDDIARG_UPDATEPALETTE* Args,
    const PALETTEENTRY* Entries)
{
    SgDevice* Device = SgDeviceOf(DeviceHandle);
    PALETTEENTRY* Palette;

    if (Device == nullptr || Args == nullptr || Entries == nullptr || Args->PaletteHandle >= SgPaletteCount ||
        Args->StartIndex + Args->NumEntries > 256)
    {
        return E_INVALIDARG;
    }
    Palette = Device->Palettes[Args->PaletteHandle];
    if (Palette == nullptr)
    {
        Palette = new (std::nothrow) PALETTEENTRY[256]();
        if (Palette == nullptr)
            return E_OUTOFMEMORY;
        Device->Palettes[Args->PaletteHandle] = Palette;
    }
    CopyMemory(&Palette[Args->StartIndex], Entries, Args->NumEntries * sizeof(PALETTEENTRY));
    return S_OK;
}

static
FLOAT
SgHalfToFloat(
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
    if (Exponent == 31)
        Bits = (Sign << 31) | 0x7F800000 | (Mantissa << 13);
    else
        Bits = (Sign << 31) | ((Exponent + 112) << 23) | (Mantissa << 13);
    CopyMemory(&Value, &Bits, sizeof(Value));
    return Value;
}

static
VOID
SgReadElement(
    _In_ UCHAR Type,
    _In_ const BYTE* Data,
    _Out_writes_(4) FLOAT* Out)
{
    FLOAT Floats[4];
    SHORT Shorts[4];
    USHORT Halves[4];

    Out[0] = 0.0f;
    Out[1] = 0.0f;
    Out[2] = 0.0f;
    Out[3] = 1.0f;
    switch (Type)
    {
    case D3DDECLTYPE_FLOAT1:
    case D3DDECLTYPE_FLOAT2:
    case D3DDECLTYPE_FLOAT3:
    case D3DDECLTYPE_FLOAT4:
        CopyMemory(Floats, Data, (Type - D3DDECLTYPE_FLOAT1 + 1) * sizeof(FLOAT));
        for (UINT Index = 0; Index <= static_cast<UINT>(Type - D3DDECLTYPE_FLOAT1); Index++)
            Out[Index] = Floats[Index];
        return;
    case D3DDECLTYPE_D3DCOLOR:
        Out[0] = Data[2] / 255.0f;
        Out[1] = Data[1] / 255.0f;
        Out[2] = Data[0] / 255.0f;
        Out[3] = Data[3] / 255.0f;
        return;
    case D3DDECLTYPE_UBYTE4:
        for (UINT Index = 0; Index < 4; Index++)
            Out[Index] = Data[Index];
        return;
    case D3DDECLTYPE_UBYTE4N:
        for (UINT Index = 0; Index < 4; Index++)
            Out[Index] = Data[Index] / 255.0f;
        return;
    case D3DDECLTYPE_SHORT2:
    case D3DDECLTYPE_SHORT4:
        CopyMemory(Shorts, Data, (Type == D3DDECLTYPE_SHORT2 ? 2 : 4) * sizeof(SHORT));
        for (UINT Index = 0; Index < (Type == D3DDECLTYPE_SHORT2 ? 2U : 4U); Index++)
            Out[Index] = Shorts[Index];
        return;
    case D3DDECLTYPE_SHORT2N:
    case D3DDECLTYPE_SHORT4N:
        CopyMemory(Shorts, Data, (Type == D3DDECLTYPE_SHORT2N ? 2 : 4) * sizeof(SHORT));
        for (UINT Index = 0; Index < (Type == D3DDECLTYPE_SHORT2N ? 2U : 4U); Index++)
            Out[Index] = Shorts[Index] < -32767 ? -1.0f : Shorts[Index] / 32767.0f;
        return;
    case D3DDECLTYPE_USHORT2N:
    case D3DDECLTYPE_USHORT4N:
        CopyMemory(Halves, Data, (Type == D3DDECLTYPE_USHORT2N ? 2 : 4) * sizeof(USHORT));
        for (UINT Index = 0; Index < (Type == D3DDECLTYPE_USHORT2N ? 2U : 4U); Index++)
            Out[Index] = Halves[Index] / 65535.0f;
        return;
    case D3DDECLTYPE_FLOAT16_2:
    case D3DDECLTYPE_FLOAT16_4:
        CopyMemory(Halves, Data, (Type == D3DDECLTYPE_FLOAT16_2 ? 2 : 4) * sizeof(USHORT));
        for (UINT Index = 0; Index < (Type == D3DDECLTYPE_FLOAT16_2 ? 2U : 4U); Index++)
            Out[Index] = SgHalfToFloat(Halves[Index]);
        return;
    case D3DDECLTYPE_UDEC3:
    case D3DDECLTYPE_DEC3N:
    {
        UINT Packed;

        CopyMemory(&Packed, Data, sizeof(Packed));
        for (UINT Index = 0; Index < 3; Index++)
        {
            UINT Field = (Packed >> (10 * Index)) & 0x3FF;

            if (Type == D3DDECLTYPE_UDEC3)
            {
                Out[Index] = static_cast<FLOAT>(Field);
            }
            else
            {
                INT Signed = (Field & 0x200) != 0 ? static_cast<INT>(Field) - 1024 : static_cast<INT>(Field);

                Out[Index] = Signed < -511 ? -1.0f : Signed / 511.0f;
            }
        }
        return;
    }
    default:
        return;
    }
}

static
const BYTE*
SgStreamData(
    _In_ const SgStream* Stream)
{
    if (Stream->User != nullptr)
        return Stream->User;
    if (Stream->Buffer != nullptr && Stream->Buffer->Count != 0)
        return Stream->Buffer->Subresources[0].Data + Stream->Offset;
    return nullptr;
}

static
BOOLEAN
SgFetchVertex(
    _In_ SgDevice* Device,
    _In_ INT Index,
    _In_ INT64 StreamZeroOffset,
    _Out_ SgVertex* Vertex)
{
    const SgDeclaration* Declaration = Device->Declaration;
    BOOLEAN HavePosition = FALSE;

    ZeroMemory(Vertex, sizeof(*Vertex));
    for (UINT Channel = 0; Channel < 4; Channel++)
        Vertex->Diffuse[Channel] = 1.0f;
    for (UINT Set = 0; Set < SgMaxTexCoords; Set++)
        Vertex->Tex[Set][3] = 1.0f;
    if (Declaration == nullptr || Index < 0)
        return FALSE;

    const D9VmProgram* Program = Device->VertexProgram;
    /* An input the declaration does not feed reads zero, not what the last vertex left */
    if (Program != nullptr)
        ZeroMemory(Device->Machine.Registers.Inputs, sizeof(Device->Machine.Registers.Inputs));
    for (UINT Element = 0; Element < Declaration->Count && Program != nullptr; Element++)
    {
        if (Declaration->Elements[Element].Usage == D3DDECLUSAGE_POSITIONT &&
            Declaration->Elements[Element].Type != D3DDECLTYPE_UNUSED)
            Program = nullptr;
    }

    for (UINT Element = 0; Element < Declaration->Count; Element++)
    {
        const D3DDDIVERTEXELEMENT* Item = &Declaration->Elements[Element];
        const SgStream* Stream;
        const BYTE* Base;
        FLOAT Value[4];

        if (Item->Stream >= SgMaxStreams || Item->Type == D3DDECLTYPE_UNUSED)
            continue;
        Stream = &Device->Streams[Item->Stream];
        Base = SgStreamData(Stream);
        if (Base == nullptr)
            ZeroMemory(Value, sizeof(Value));
        else
        {
            /* DrawPrimitive2 and DrawIndexedPrimitive2 address stream zero in bytes even across stride changes. */
            INT64 Position = static_cast<INT64>(Index) * Stream->Stride;
            if (!Item->Stream)
                Position += StreamZeroOffset;
            if (Position < 0 || static_cast<UINT64>(Position) > SIZE_MAX - Item->Offset)
                return FALSE;
            SgReadElement(Item->Type, Base + static_cast<SIZE_T>(Position) + Item->Offset, Value);
        }

        if (Program != nullptr)
        {
            for (UINT Slot = 0; Slot < Program->InputCount; ++Slot)
            {
                const D9VmDeclared& Input = Program->Inputs[Slot];

                if (Input.Usage == Item->Usage && Input.Index == Item->UsageIndex && Input.Register < D9VmInputCount)
                    CopyMemory(Device->Machine.Registers.Inputs[Input.Register], Value, sizeof(Value));
            }
            continue;
        }

        switch (Item->Usage)
        {
        case D3DDECLUSAGE_POSITIONT:
        case D3DDECLUSAGE_POSITION:
            if (Item->UsageIndex == 0)
            {
                Vertex->X = Value[0];
                Vertex->Y = Value[1];
                Vertex->Z = Value[2];
                Vertex->Rhw = Value[3];
                HavePosition = TRUE;
            }
            break;
        case D3DDECLUSAGE_COLOR:
            if (Item->UsageIndex == 0)
                CopyMemory(Vertex->Diffuse, Value, sizeof(Value));
            else if (Item->UsageIndex == 1)
                CopyMemory(Vertex->Specular, Value, sizeof(Value));
            break;
        case D3DDECLUSAGE_TEXCOORD:
            if (Item->UsageIndex < SgMaxTexCoords)
                CopyMemory(Vertex->Tex[Item->UsageIndex], Value, sizeof(Value));
            break;
        default:
            break;
        }
    }
    if (!HavePosition && Program != nullptr)
    {
        const D9VmRegisters& Registers = Device->Machine.Registers;
        const auto& View = Device->Viewport;
        const auto& Range = Device->ZRange;

        if (FAILED(Device->Machine.Run(Program)) || !(Registers.Position[3].Float > 0.0f))
            return FALSE;
        Vertex->Rhw = 1.0f / Registers.Position[3].Float;
        Vertex->X = View.X + (1.0f + Registers.Position[0].Float * Vertex->Rhw) * (View.Width * 0.5f);
        Vertex->Y = View.Y + (1.0f - Registers.Position[1].Float * Vertex->Rhw) * (View.Height * 0.5f);
        Vertex->Z = Range.MinZ + Registers.Position[2].Float * Vertex->Rhw * (Range.MaxZ - Range.MinZ);
        Vertex->NdcZ = Registers.Position[2].Float * Vertex->Rhw;
        Vertex->ClipZ = TRUE;
        Vertex->ClipMask = Device->RenderStates[D3DRS_CLIPPLANEENABLE] & ((1u << SgMaxClipPlanes) - 1);
        for (UINT Plane = 0; Plane < SgMaxClipPlanes; ++Plane)
        {
            const FLOAT* Given = Device->ClipPlanes[Plane];

            if ((Vertex->ClipMask & (1u << Plane)) == 0)
                continue;
            Vertex->ClipDistance[Plane] = Given[0] * Registers.Position[0].Float + Given[1] * Registers.Position[1].Float +
                                          Given[2] * Registers.Position[2].Float + Given[3] * Registers.Position[3].Float;
        }
        auto Saturate = [](FLOAT Value) { return Value < 0.0f ? 0.0f : Value > 1.0f ? 1.0f : Value; };
        for (UINT Channel = 0; Channel < 4; ++Channel)
        {
            if (Program->Written & D9VmWritesDiffuse)
                Vertex->Diffuse[Channel] = Saturate(Registers.Colors[0][Channel].Float);
            if (Program->Written & D9VmWritesSpecular)
                Vertex->Specular[Channel] = Saturate(Registers.Colors[1][Channel].Float);
        }
        if (Program->Written & D9VmWritesFog)
            Vertex->Specular[3] = Registers.Fog[0].Float;
        for (UINT Set = 0; Set < SgMaxTexCoords; ++Set)
            for (UINT Part = 0; Part < 4; ++Part)
                if (Program->CoordinateMasks[Set] & (1U << Part))
                    Vertex->Tex[Set][Part] = Registers.Outputs[Set][Part].Float;
        return TRUE;
    }
    return HavePosition;
}

static
BOOLEAN
SgSamplesTarget(
    _In_ const SgDevice* Device)
{
    if (Device->RenderTargets[0] != nullptr)
    {
        for (const SgResource* Texture : Device->Textures)
        {
            if (Texture == Device->RenderTargets[0])
                return TRUE;
        }
    }
    return FALSE;
}

template <typename IndexOf>
static
HRESULT
SgAssemble(
    _In_ SgDevice* Device,
    _In_ D3DPRIMITIVETYPE Type,
    _In_ UINT Primitives,
    _In_ IndexOf Index,
    _In_ INT64 StreamZeroOffset = 0)
{
    SgVertex V[3];
    DWORD Fill = Device->RenderStates[D3DRS_FILLMODE];

    /* All primitives in a feedback draw sample the image from before the draw. */
    if (Primitives && SgSamplesTarget(Device))
    {
        const SgResource* Target = Device->RenderTargets[0];
        UINT SubIndex = Device->RenderTargetSubresource[0];
        if (SubIndex >= Target->Count)
            return E_INVALIDARG;
        const SgSubresource& Sub = Target->Subresources[SubIndex];
        if (!Sub.Data || !Sub.SlicePitch || !Sub.Depth || Sub.Depth > SIZE_MAX / Sub.SlicePitch)
            return E_INVALIDARG;
        SIZE_T Bytes = static_cast<SIZE_T>(Sub.SlicePitch) * Sub.Depth;
        BYTE* Copy = new (std::nothrow) BYTE[Bytes];
        if (!Copy)
            return E_OUTOFMEMORY;
        CopyMemory(Copy, Sub.Data, Bytes);
        Device->SampledTarget = Copy;
    }

    auto Fetch = [&](UINT Number, SgVertex* Vertex)
    {
        return SgFetchVertex(Device, Index(Number), StreamZeroOffset, Vertex);
    };
    auto Triangle = [&](UINT A, UINT B, UINT C)
    {
        if (!Fetch(A, &V[0]) || !Fetch(B, &V[1]) || !Fetch(C, &V[2]))
        {
            return;
        }
        if (Fill == D3DFILL_POINT)
        {
            SgDrawPoint(Device, &V[0]);
            SgDrawPoint(Device, &V[1]);
            SgDrawPoint(Device, &V[2]);
        }
        else if (Fill == D3DFILL_WIREFRAME)
        {
            SgDrawLine(Device, &V[0], &V[1]);
            SgDrawLine(Device, &V[1], &V[2]);
            SgDrawLine(Device, &V[2], &V[0]);
        }
        else
        {
            SgDrawTriangle(Device, &V[0], &V[1], &V[2]);
        }
    };

    switch (Type)
    {
    case D3DPT_POINTLIST:
        for (UINT Prim = 0; Prim < Primitives; Prim++)
        {
            if (Fetch(Prim, &V[0]))
                SgDrawPoint(Device, &V[0]);
        }
        break;
    case D3DPT_LINELIST:
    case D3DPT_LINESTRIP:
        for (UINT Prim = 0; Prim < Primitives; Prim++)
        {
            UINT First = Type == D3DPT_LINELIST ? Prim * 2 : Prim;

            if (Fetch(First, &V[0]) && Fetch(First + 1, &V[1]))
                SgDrawLine(Device, &V[0], &V[1]);
        }
        break;
    case D3DPT_TRIANGLELIST:
        for (UINT Prim = 0; Prim < Primitives; Prim++)
            Triangle(Prim * 3, Prim * 3 + 1, Prim * 3 + 2);
        break;
    case D3DPT_TRIANGLESTRIP:
        for (UINT Prim = 0; Prim < Primitives; Prim++)
        {
            /* Odd triangles swap their last two vertices: the winding flips back, the first vertex stays first */
            if ((Prim & 1) == 0)
                Triangle(Prim, Prim + 1, Prim + 2);
            else
                Triangle(Prim, Prim + 2, Prim + 1);
        }
        break;
    case D3DPT_TRIANGLEFAN:
        /* A fan's triangles start at their second vertex, which flat shading takes its colour from */
        for (UINT Prim = 0; Prim < Primitives; Prim++)
            Triangle(Prim + 1, Prim + 2, 0);
        break;
    default:
        break;
    }
    delete[] Device->SampledTarget;
    Device->SampledTarget = nullptr;
    return S_OK;
}

static
UINT
SgReadIndex(
    _In_ const BYTE* Indices,
    _In_ UINT Size,
    _In_ UINT Position)
{
    if (Size == 4)
    {
        UINT Value;

        CopyMemory(&Value, Indices + static_cast<SIZE_T>(Position) * 4, 4);
        return Value;
    }
    USHORT Value;

    CopyMemory(&Value, Indices + static_cast<SIZE_T>(Position) * 2, 2);
    return Value;
}

VOID
SgFlushPending(
    SgDevice* Device)
{
    D3DDDIARG_DRAWPRIMITIVE Draw;

    EnterCriticalSection(&Device->Lock);
    if (Device->DrawPending)
    {
        Device->DrawPending = FALSE;
        Draw = Device->PendingDraw;
        SgAssemble(Device, Draw.PrimitiveType, Draw.PrimitiveCount,
                   [&](UINT Vertex) { return static_cast<INT>(Draw.VStart + Vertex); });
    }
    LeaveCriticalSection(&Device->Lock);
}

static
BOOLEAN
SgDrawsFromBuffers(
    _In_ const SgDevice* Device)
{
    const SgDeclaration* Declaration = Device->Declaration;

    if (Declaration == nullptr)
        return FALSE;
    for (UINT Element = 0; Element < Declaration->Count; Element++)
    {
        UINT Stream = Declaration->Elements[Element].Stream;

        if (Stream < SgMaxStreams && Device->Streams[Stream].User != nullptr)
            return FALSE;
    }
    return TRUE;
}

HRESULT APIENTRY
SgDrawPrimitive(
    HANDLE DeviceHandle,
    const D3DDDIARG_DRAWPRIMITIVE* Args,
    const UINT* Flags)
{
    SgDevice* Device = SgDeviceOf(DeviceHandle);

    UNREFERENCED_PARAMETER(Flags);
    if (Device == nullptr || Args == nullptr)
        return E_INVALIDARG;
    EnterCriticalSection(&Device->Lock);
    SgFlushPending(Device);
    HRESULT hr = S_OK;
    if (SgDrawsFromBuffers(Device) && !SgSamplesTarget(Device))
    {
        Device->PendingDraw = *Args;
        Device->DrawPending = TRUE;
    }
    else
    {
        hr = SgAssemble(Device, Args->PrimitiveType, Args->PrimitiveCount,
                   [&](UINT Vertex) { return static_cast<INT>(Args->VStart + Vertex); });
    }
    LeaveCriticalSection(&Device->Lock);
    return hr;
}

HRESULT APIENTRY
SgDrawPrimitive2(
    HANDLE DeviceHandle,
    const D3DDDIARG_DRAWPRIMITIVE2* Args)
{
    SgDevice* Device = SgDeviceOf(DeviceHandle);

    if (Device == nullptr || Args == nullptr)
        return E_INVALIDARG;
    EnterCriticalSection(&Device->Lock);
    HRESULT hr = SgAssemble(Device, Args->PrimitiveType, Args->PrimitiveCount,
               [](UINT Vertex) { return static_cast<INT>(Vertex); }, Args->FirstVertexOffset);
    LeaveCriticalSection(&Device->Lock);
    return hr;
}

HRESULT APIENTRY
SgDrawIndexedPrimitive(
    HANDLE DeviceHandle,
    const D3DDDIARG_DRAWINDEXEDPRIMITIVE* Args)
{
    SgDevice* Device = SgDeviceOf(DeviceHandle);
    const BYTE* Indices;
    UINT Size;

    if (Device == nullptr || Args == nullptr)
        return E_INVALIDARG;
    EnterCriticalSection(&Device->Lock);
    if (Device->UserIndices != nullptr)
    {
        Indices = Device->UserIndices;
        Size = Device->UserIndexSize;
    }
    else if (Device->IndexBuffer != nullptr && Device->IndexBuffer->Count != 0)
    {
        Indices = Device->IndexBuffer->Subresources[0].Data;
        Size = Device->IndexStride;
    }
    else
    {
        LeaveCriticalSection(&Device->Lock);
        return E_INVALIDARG;
    }
    HRESULT hr = SgAssemble(Device, Args->PrimitiveType, Args->PrimitiveCount,
               [&](UINT Vertex)
               {
                   return Args->BaseVertexIndex + static_cast<INT>(SgReadIndex(Indices, Size, Args->StartIndex + Vertex));
               });
    LeaveCriticalSection(&Device->Lock);
    return hr;
}

HRESULT APIENTRY
SgDrawIndexedPrimitive2(
    HANDLE DeviceHandle,
    const D3DDDIARG_DRAWINDEXEDPRIMITIVE2* Args,
    UINT IndexSize,
    const VOID* Indices,
    const UINT* Flags)
{
    SgDevice* Device = SgDeviceOf(DeviceHandle);
    const BYTE* First;

    UNREFERENCED_PARAMETER(Flags);
    if (Device == nullptr || Args == nullptr || Indices == nullptr || (IndexSize != 2 && IndexSize != 4))
        return E_INVALIDARG;
    EnterCriticalSection(&Device->Lock);
    First = static_cast<const BYTE*>(Indices) + Args->StartIndexOffset;
    HRESULT hr = SgAssemble(Device, Args->PrimitiveType, Args->PrimitiveCount,
               [&](UINT Vertex) { return static_cast<INT>(SgReadIndex(First, IndexSize, Vertex)); },
               Args->BaseVertexOffset);
    LeaveCriticalSection(&Device->Lock);
    return hr;
}
