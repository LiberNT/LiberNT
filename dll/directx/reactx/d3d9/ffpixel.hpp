/*
 * PROJECT:     ReactX Direct3D 9
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     Pixel shaders standing in for the fixed function texture stages
 * COPYRIGHT:   Copyright 2026 Justin Miller <justinmiller100@gmail.com>
 */

#pragma once

#include <windows.h>
#include <d3d9types.h>

static constexpr UINT D9FixedStages = 8;

static constexpr UINT D9FixedPixelTokenLimit = 2048;

typedef struct _D9_FIXED_PIXEL_STAGE
{
    DWORD Blend;
    DWORD Inputs;
} D9_FIXED_PIXEL_STAGE;

typedef struct _D9_FIXED_PIXEL_KEY
{
    DWORD Size;
    DWORD Flags;
    D9_FIXED_PIXEL_STAGE Stages[D9FixedStages];
} D9_FIXED_PIXEL_KEY;

static constexpr DWORD D9FixedSpecularAdd = 0x01000000;
static constexpr DWORD D9FixedPointSprite = 0x02000000;
static constexpr DWORD D9FixedHasDiffuse = 0x04000000;
static constexpr DWORD D9FixedHasSpecular = 0x08000000;
static constexpr DWORD D9FixedNeverMatches = 0x20000000;

static constexpr DWORD D9FixedTexNone = 0;
static constexpr DWORD D9FixedTex2D = 1;
static constexpr DWORD D9FixedTexCube = 2;
static constexpr DWORD D9FixedTexVolume = 3;

/* The alpha op kept when the application set the largest value */
static constexpr DWORD D9FixedAlphaUnset = 27;

static constexpr UINT D9FixedConstFactor = 2;
static constexpr UINT D9FixedConstStage = 3;
static constexpr UINT D9FixedConstLuminance = 11;
static constexpr UINT D9FixedConstBump = 15;
static constexpr UINT D9FixedConstCount = 31;

static constexpr UINT D9FixedCacheLimit = 1001;

typedef struct _D9_FIXED_PIXEL_ENTRY
{
    D9_FIXED_PIXEL_KEY Key;
    HANDLE Shader;
} D9_FIXED_PIXEL_ENTRY;

class D9PixelConverter
{
public:
    ~D9PixelConverter()
    {
        delete[] Cache;
    }

    VOID
    Start(
        _In_reads_(D9FixedStages * 33) const DWORD* Stages,
        _In_ DWORD Factor);

    BOOLEAN
    SetStage(
        _In_ UINT Stage,
        _In_ UINT Type,
        _In_ DWORD Value);

    VOID
    SetFactor(
        _In_ DWORD Color);

    VOID
    SetSpecular(
        _In_ BOOLEAN Enable);

    VOID
    SetPointSprite(
        _In_ BOOLEAN Enable);

    VOID
    SetFvf(
        _In_ DWORD Fvf);

    VOID
    SetElements(
        _In_ const D3DVERTEXELEMENT9* Elements);

    VOID
    SetTexture(
        _In_ UINT Stage,
        _In_ DWORD Kind,
        _In_ DWORD Format);

    UINT
    ActiveStages(VOID) const
    {
        return StageCount;
    }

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

    D9_FIXED_PIXEL_KEY Key = {};
    BOOLEAN Dirty = TRUE;
    BOOLEAN StageZeroTextured = FALSE;

    FLOAT Constants[D9FixedConstCount][4] = {};
    UINT ConstantMark = 0;

    D9_FIXED_PIXEL_KEY UsedKey = {};
    HANDLE UsedShader = NULL;

private:
    VOID
    KeepConstant(
        _In_ UINT Register);

    UINT StageCount = 0;
    DWORD Fvf = 0;
    DWORD TextureKinds[D9FixedStages] = {};
    DWORD TextureFormats[D9FixedStages] = {};
    D9_FIXED_PIXEL_ENTRY* Cache = nullptr;
    UINT CacheFirst = 0;
    UINT CacheCount = 0;
};

BOOLEAN
D9BuildFixedPixelShader(
    _In_ const D9_FIXED_PIXEL_KEY* Key,
    _In_ BOOLEAN StageZeroTextured,
    _Out_writes_(D9FixedPixelTokenLimit) DWORD* Tokens,
    _Out_ UINT* Count);
