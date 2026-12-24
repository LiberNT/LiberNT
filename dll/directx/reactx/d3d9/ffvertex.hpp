/*
 * PROJECT:     ReactX Direct3D 9
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Vertex shaders standing in for the fixed function vertex pipeline
 * COPYRIGHT:   Copyright 2026 Justin Miller <justinmiller100@gmail.com>
 */

#pragma once

#include <windows.h>
#include <d3d9types.h>

static constexpr UINT D9VertexStages = 8;

static constexpr UINT D9FixedVertexTokenLimit = 4096;

static constexpr UINT D9VertexFixedRegisters = 105;
static constexpr UINT D9VertexRegisterLimit = 1024;

typedef struct _D9_FIXED_VERTEX_KEY
{
    DWORD Size;
    DWORD Inputs;
    DWORD Modes;
    BYTE Stages[D9VertexStages];
    DWORD Outputs;
    DWORD Needs;
} D9_FIXED_VERTEX_KEY;

static constexpr DWORD D9VertexNeedsPosition = 0x1;
static constexpr DWORD D9VertexNeedsNormal = 0x2;
static constexpr DWORD D9VertexNeedsBlend = 0x4;
static constexpr DWORD D9VertexNeedsIndices = 0x8;

typedef struct _D9_VERTEX_RANGE
{
    UINT First;
    UINT End;
} D9_VERTEX_RANGE;

typedef struct _D9_FIXED_VERTEX_ENTRY
{
    D9_FIXED_VERTEX_KEY Key;
    HANDLE Shader;
} D9_FIXED_VERTEX_ENTRY;

typedef struct _D9_VS_LIGHT
{
    DWORD Index;
    BOOLEAN Enabled;
    D3DLIGHT9 Light;
} D9_VS_LIGHT;

static constexpr UINT D9VertexLightCapacity = 256;

static constexpr UINT D9VertexCacheLimit = 1001;

class D9VertexConverter
{
public:
    ~D9VertexConverter()
    {
        delete[] Cache;
        delete[] Lights;
    }

    VOID
    Start(
        _In_ UINT Registers,
        _In_ BOOLEAN FlowControl,
        _In_ BOOLEAN Projected);

    BOOLEAN
    SetRenderState(
        _In_ UINT State,
        _In_ DWORD Value);

    VOID
    SetStage(
        _In_ UINT Stage,
        _In_ UINT Type,
        _In_ DWORD Value);

    VOID
    SetTransform(
        _In_ DWORD Type,
        _In_ const D3DMATRIX* Matrix);

    VOID
    SetFvf(
        _In_ DWORD Fvf);

    VOID
    SetElements(
        _In_ const D3DVERTEXELEMENT9* Elements);

    VOID
    SetPointList(
        _In_ BOOLEAN Points);

    VOID
    SetMaterial(
        _In_ const D3DMATERIAL9* Material);

    VOID
    SetViewportSize(
        _In_ DWORD Width,
        _In_ DWORD Height);

    VOID
    UsePixelStages(
        _In_ BOOLEAN Given,
        _In_ UINT Count);

    const D3DMATRIX*
    ClipInverse(VOID);

    BOOLEAN
    SetLight(
        _In_ DWORD Index,
        _In_ const D3DLIGHT9* Light);

    BOOLEAN
    EnableLight(
        _In_ DWORD Index,
        _In_ BOOLEAN Enable);

    BOOLEAN
    GatherLights(VOID);

    BOOLEAN
    RefreshKey(VOID);

    BOOLEAN
    Find(
        _Out_ HANDLE* Shader);

    BOOLEAN
    Keep(
        _In_ HANDLE Shader,
        _Out_ HANDLE* Evicted);

    BOOLEAN
    TakeOldest(
        _Out_ HANDLE* Shader);

    VOID
    UpdateRegisters(VOID);

    BOOLEAN
    TakeRange(
        _Out_ UINT* First,
        _Out_ UINT* Count);

    D9_FIXED_VERTEX_KEY Key = {};
    BOOLEAN Dirty = TRUE;
    BOOLEAN FlowControl = FALSE;
    BOOLEAN Projected = FALSE;

    FLOAT Registers[D9VertexRegisterLimit][4] = {};
    UINT Mark = 0;
    INT Loops[3][4] = {};

    D9_FIXED_VERTEX_KEY UsedKey = {};
    HANDLE UsedShader = NULL;

    DWORD Stale = 0xFFFFFFFF;
    DWORD Updated = 0;

private:
    VOID
    Touch(
        _In_ UINT Range,
        _In_ UINT First,
        _In_ UINT End);

    VOID
    WriteMatrix(
        _In_ UINT Register,
        _In_ const D3DMATRIX* Matrix);

    VOID
    ApplyMaterialSources(VOID);

    D9_VS_LIGHT*
    FindLight(
        _In_ DWORD Index);

    VOID
    WriteLight(
        _In_ UINT Slot,
        _In_ const D3DLIGHT9* Light);

    VOID
    TransformLights(VOID);

    VOID
    WriteBlendMatrix(
        _In_ UINT Register,
        _In_ const D3DMATRIX* Matrix);

    VOID
    UpdateBlendRegisters(
        _Inout_ DWORD* Flags,
        _In_ UINT Last);

    D9_VERTEX_RANGE Ranges[3] = {};
    UINT LightLimit = 0;
    UINT MatrixLimit = 0;
    UINT DisabledStages = 0xFF;
    BOOLEAN StagesGiven = FALSE;
    UINT GivenStages = 0;
    D3DMATRIX ViewProjectionInverse = {};
    BOOLEAN Lighting = FALSE;
    BOOLEAN ColorVertex = FALSE;
    DWORD Sources[4] = {};
    FLOAT FogStart = 0.0f;
    FLOAT FogEnd = 0.0f;
    D3DMATRIX View = {};
    D3DMATRIX Projection = {};
    D3DMATRIX Worlds[256] = {};
    D3DMATRIX WorldViews[4] = {};
    BOOLEAN WorldStale[256] = {};
    BOOLEAN InverseStale[256] = {};
    D9_VS_LIGHT* Lights = nullptr;
    UINT LightCount = 0;
    UINT Enabled[D9VertexLightCapacity] = {};
    UINT EnabledCount = 0;
    const D9_VS_LIGHT* Active[D9VertexLightCapacity] = {};
    UINT ActiveSlots[D9VertexLightCapacity] = {};
    UINT ActiveCount = 0;
    D9_FIXED_VERTEX_ENTRY* Cache = nullptr;
    UINT CacheFirst = 0;
    UINT CacheCount = 0;
};

BOOLEAN
D9BuildFixedVertexShader(
    _Inout_ D9_FIXED_VERTEX_KEY* Key,
    _In_ BOOLEAN FlowControl,
    _In_ BOOLEAN Projected,
    _Out_writes_(D9FixedVertexTokenLimit) DWORD* Tokens,
    _Out_ UINT* Count);
