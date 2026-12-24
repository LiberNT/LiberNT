/*
 * PROJECT:     LiberNT software Direct3D 9 user-mode driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shader handles and constant banks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sgd9.hpp"
#include "pixel.hpp"

static HRESULT APIENTRY
SgCreatePixel(HANDLE Handle, D3DDDIARG_CREATEPIXELSHADER* Args, const UINT* Code)
{
    if (!Handle || !Args || !Code || Args->CodeSize % sizeof(DWORD) || Args->CodeSize < sizeof(DWORD))
        return E_INVALIDARG;
    auto* Shader = new (std::nothrow) SgPixelShader{};
    if (!Shader)
        return E_OUTOFMEMORY;
    const DWORD* Tokens = reinterpret_cast<const DWORD*>(Code);
    UINT Count = Args->CodeSize / sizeof(DWORD);
    BOOLEAN Compiled;
    if (Tokens[0] >= D3DPS_VERSION(2, 0))
    {
        Shader->Wide = new (std::nothrow) D9VmProgram();
        Compiled = Shader->Wide && SUCCEEDED(Shader->Wide->Compile(Tokens, Count));
    }
    else
    {
        Shader->Narrow = new (std::nothrow) SgPixelProgram{};
        Compiled = Shader->Narrow && Shader->Narrow->Compile(Tokens, Count);
    }
    if (!Compiled)
    {
        delete Shader->Narrow;
        delete Shader->Wide;
        delete Shader;
        return E_INVALIDARG;
    }
    Args->ShaderHandle = Shader;
    return S_OK;
}

static HRESULT APIENTRY
SgCreateVertex(HANDLE Handle, D3DDDIARG_CREATEVERTEXSHADERFUNC* Args, const UINT* Code)
{
    if (!Handle || !Args || !Code || Args->Size % sizeof(DWORD))
        return E_INVALIDARG;
    auto* Program = new (std::nothrow) D9VmProgram();
    if (!Program)
        return E_OUTOFMEMORY;
    HRESULT hr = Program->Compile(reinterpret_cast<const DWORD*>(Code), Args->Size / sizeof(DWORD));
    if (FAILED(hr))
    {
        delete Program;
        return hr;
    }
    Args->ShaderHandle = Program;
    return S_OK;
}

// Keep the application's values separate so changing shaders removes local DEFs.
static VOID
SgApplyProgramDefinitions(D9VertexMachine& Machine, const D9VmProgram* Program)
{
    if (!Program)
        return;
    for (UINT I = 0; I < Program->DefinitionCount; ++I)
    {
        const DWORD* Def = Program->Code + Program->Definitions[I];
        UINT Index = Def[1] & D3DSP_REGNUM_MASK;
        if (LOWORD(Def[0]) == D3DSIO_DEF && Index < Machine.FloatCount)
            CopyMemory(Machine.FloatConstants[Index], Def + 2, sizeof(D9VmVector));
        else if (LOWORD(Def[0]) == D3DSIO_DEFI && Index < Machine.IntCount)
            CopyMemory(Machine.IntConstants[Index], Def + 2, sizeof(D9VmVector));
        else if (LOWORD(Def[0]) == D3DSIO_DEFB && Index < Machine.BoolCount)
            Machine.BoolConstants[Index].Bits = Def[2];
    }
}

static VOID
SgApplyDefinitions(SgDevice* Device)
{
    SgApplyProgramDefinitions(Device->Machine, Device->VertexProgram);
}

static const D9VmProgram*
SgWidePixel(const SgDevice* Device)
{
    return Device->PixelProgram ? Device->PixelProgram->Wide : nullptr;
}

static VOID
SgLoadPixelMachine(SgDevice* Device)
{
    CopyMemory(Device->PixelMachine.FloatConstants, Device->PixelConstants, sizeof(Device->PixelConstants));
    CopyMemory(Device->PixelMachine.IntConstants, Device->PixelInts, sizeof(Device->PixelInts));
    CopyMemory(Device->PixelMachine.BoolConstants, Device->PixelBools, sizeof(Device->PixelBools));
    SgApplyProgramDefinitions(Device->PixelMachine, SgWidePixel(Device));
}

static HRESULT APIENTRY
SgBindVertex(HANDLE Handle, HANDLE Shader)
{
    auto* Device = static_cast<SgDevice*>(Handle);
    Device->VertexProgram = static_cast<D9VmProgram*>(Shader);
    if (Shader)
    {
        CopyMemory(Device->Machine.FloatConstants, Device->VertexFloats, sizeof(Device->VertexFloats));
        CopyMemory(Device->Machine.IntConstants, Device->VertexInts, sizeof(Device->VertexInts));
        CopyMemory(Device->Machine.BoolConstants, Device->VertexBools, sizeof(Device->VertexBools));
        SgApplyDefinitions(Device);
    }
    return S_OK;
}

static HRESULT APIENTRY
SgBindPixel(HANDLE Handle, HANDLE Shader)
{
    auto* Device = static_cast<SgDevice*>(Handle);
    Device->PixelProgram = static_cast<SgPixelShader*>(Shader);
    if (SgWidePixel(Device))
        SgLoadPixelMachine(Device);
    return S_OK;
}

static HRESULT APIENTRY
SgDeletePixel(HANDLE Handle, HANDLE Shader)
{
    auto* Device = static_cast<SgDevice*>(Handle);
    auto* Pixel = static_cast<SgPixelShader*>(Shader);
    if (Device->PixelProgram == Pixel)
        Device->PixelProgram = nullptr;
    if (Pixel)
    {
        delete Pixel->Narrow;
        delete Pixel->Wide;
        delete Pixel;
    }
    return S_OK;
}

static HRESULT APIENTRY
SgDeleteVertex(HANDLE Handle, HANDLE Shader)
{
    auto* Device = static_cast<SgDevice*>(Handle);
    if (Device->VertexProgram == Shader)
        Device->VertexProgram = nullptr;
    delete static_cast<D9VmProgram*>(Shader);
    return S_OK;
}

template<typename T, SIZE_T N>
static HRESULT
SgSetConstants(SgDevice* Device, T (&Bank)[N], T* Active, UINT Start, UINT Count, const VOID* Data)
{
    if (Start > N || Count > N - Start || (Count && !Data))
        return E_INVALIDARG;
    if (Count)
    {
        CopyMemory(Bank + Start, Data, Count * sizeof(T));
        if (Active)
        {
            CopyMemory(Active + Start, Data, Count * sizeof(T));
            SgApplyDefinitions(Device);
        }
    }
    return S_OK;
}

static HRESULT APIENTRY
SgSetFloats(HANDLE Handle, const D3DDDIARG_SETVERTEXSHADERCONST* Args, const VOID* Data)
{
    auto* D = static_cast<SgDevice*>(Handle);
    return SgSetConstants(D, D->VertexFloats, D->Machine.FloatConstants, Args->Register, Args->Count, Data);
}

static HRESULT APIENTRY
SgSetInts(HANDLE Handle, const D3DDDIARG_SETVERTEXSHADERCONSTI* Args, const INT* Data)
{
    auto* D = static_cast<SgDevice*>(Handle);
    return SgSetConstants(D, D->VertexInts, D->Machine.IntConstants, Args->Register, Args->Count, Data);
}

static HRESULT APIENTRY
SgSetBools(HANDLE Handle, const D3DDDIARG_SETVERTEXSHADERCONSTB* Args, const BOOL* Data)
{
    auto* D = static_cast<SgDevice*>(Handle);
    return SgSetConstants(D, D->VertexBools, D->Machine.BoolConstants, Args->Register, Args->Count, Data);
}

static HRESULT APIENTRY
SgSetPixelConstants(HANDLE Handle, const D3DDDIARG_SETPIXELSHADERCONST* Args, const FLOAT* Data)
{
    auto* D = static_cast<SgDevice*>(Handle);
    HRESULT hr = SgSetConstants<FLOAT[4]>(D, D->PixelConstants, nullptr, Args->Register, Args->Count, Data);
    if (SUCCEEDED(hr) && SgWidePixel(D))
        SgLoadPixelMachine(D);
    return hr;
}

static HRESULT APIENTRY
SgSetPixelInts(HANDLE Handle, const D3DDDIARG_SETPIXELSHADERCONSTI* Args, const INT* Data)
{
    auto* D = static_cast<SgDevice*>(Handle);
    HRESULT hr = SgSetConstants<INT[4]>(D, D->PixelInts, nullptr, Args->Register, Args->Count, Data);
    if (SUCCEEDED(hr) && SgWidePixel(D))
        SgLoadPixelMachine(D);
    return hr;
}

static HRESULT APIENTRY
SgSetPixelBools(HANDLE Handle, const D3DDDIARG_SETPIXELSHADERCONSTB* Args, const BOOL* Data)
{
    auto* D = static_cast<SgDevice*>(Handle);
    HRESULT hr = SgSetConstants<BOOL>(D, D->PixelBools, nullptr, Args->Register, Args->Count, Data);
    if (SUCCEEDED(hr) && SgWidePixel(D))
        SgLoadPixelMachine(D);
    return hr;
}

BOOLEAN
SgRunPixelShader(const SgDevice* Device, const SgFragment* Fragment, FLOAT* Color, FLOAT* Depth)
{
    if (Device->PixelProgram->Narrow)
        return Device->PixelProgram->Narrow->Run(Device, Fragment, Color, Depth);

    struct SgPixelSampling
    {
        const SgDevice* Device;
        const SgFragment* Fragment;
    } Sampling{ Device, Fragment };
    D9VertexMachine& Machine = Device->PixelMachine;
    D9VmRegisters& Registers = Machine.Registers;

    for (UINT K = 0; K < 4; ++K)
    {
        Registers.Inputs[0][K].Float = Fragment->Diffuse[K];
        Registers.Inputs[1][K].Float = Fragment->Specular[K];
        for (UINT Set = 0; Set < SgMaxTexCoords; ++Set)
            Registers.Inputs[D9VmPixelCoordinates + Set][K].Float = Fragment->Tex[Set][K];
        Registers.Outputs[0][K].Float = 0.0f;
    }
    Registers.Depth[0].Float = *Depth;
    Machine.SampleContext = &Sampling;
    Machine.PixelSample = [](VOID* Context, UINT Sampler, const FLOAT* Coordinates, FLOAT Bias, D9VmValue* Texel)
    {
        auto* State = static_cast<const SgPixelSampling*>(Context);
        FLOAT Out[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
        UNREFERENCED_PARAMETER(Bias);
        // A sampler without a texture reads opaque black.
        if (Sampler < SgMaxTextureStages && State->Device->Textures[Sampler] && State->Device->Textures[Sampler]->Count)
            SgSampleStage(State->Device, State->Fragment, Sampler, Coordinates, Out);
        for (UINT K = 0; K < 4; ++K)
            Texel[K].Float = Out[K];
    };
    if (FAILED(Machine.Run(Device->PixelProgram->Wide)) || Machine.Killed)
        return FALSE;
    for (UINT K = 0; K < 4; ++K)
        Color[K] = Registers.Outputs[0][K].Float;
    *Depth = Registers.Depth[0].Float;
    return TRUE;
}

VOID
SgShaderFunctions(D3DDDI_DEVICEFUNCS* Functions)
{
    SG_FLUSHING(pfnCreateVertexShaderFunc, SgCreateVertex);
    SG_FLUSHING(pfnDeleteVertexShaderFunc, SgDeleteVertex);
    SG_FLUSHING(pfnSetVertexShaderFunc, SgBindVertex);
    SG_FLUSHING(pfnSetVertexShaderConst, SgSetFloats);
    SG_FLUSHING(pfnSetVertexShaderConstI, SgSetInts);
    SG_FLUSHING(pfnSetVertexShaderConstB, SgSetBools);
    SG_FLUSHING(pfnCreatePixelShader, SgCreatePixel);
    SG_FLUSHING(pfnDeletePixelShader, SgDeletePixel);
    SG_FLUSHING(pfnSetPixelShader, SgBindPixel);
    SG_FLUSHING(pfnSetPixelShaderConst, SgSetPixelConstants);
    SG_FLUSHING(pfnSetPixelShaderConstI, SgSetPixelInts);
    SG_FLUSHING(pfnSetPixelShaderConstB, SgSetPixelBools);
}
