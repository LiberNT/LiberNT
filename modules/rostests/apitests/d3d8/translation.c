/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Direct3D 8 behavior that games rely on and that translation layers get wrong
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <windows.h>
#include <d3d8.h>
#include <wine/test.h>

#define TARGET_SIZE 64
#define EXPECT(Call, Expected) \
    do { \
        HRESULT Answer = (Call); \
        ok(Answer == (HRESULT)(Expected), "%s: %#lx, expected %#lx\n", #Call, Answer, (HRESULT)(Expected)); \
    } while (0)

typedef struct
{
    float X, Y, Z, Rhw;
    DWORD Diffuse;
} VERTEX;

static IDirect3D8 *D3D;
static IDirect3DDevice8 *Device;
static D3DPRESENT_PARAMETERS Parameters;

static DWORD
Pixel(int X, int Y)
{
    IDirect3DSurface8 *Target, *Copy;
    D3DLOCKED_RECT Locked;
    DWORD Value = 0xDEADBEEF;

    EXPECT(IDirect3DDevice8_GetRenderTarget(Device, &Target), D3D_OK);
    EXPECT(IDirect3DDevice8_CreateImageSurface(Device, TARGET_SIZE, TARGET_SIZE, D3DFMT_X8R8G8B8, &Copy), D3D_OK);
    EXPECT(IDirect3DDevice8_CopyRects(Device, Target, NULL, 0, Copy, NULL), D3D_OK);
    if (SUCCEEDED(IDirect3DSurface8_LockRect(Copy, &Locked, NULL, D3DLOCK_READONLY)))
    {
        Value = ((DWORD *)((BYTE *)Locked.pBits + Y * Locked.Pitch))[X] & 0xFFFFFF;
        IDirect3DSurface8_UnlockRect(Copy);
    }
    IDirect3DSurface8_Release(Copy);
    IDirect3DSurface8_Release(Target);
    return Value;
}

static void
TestShaderHandles(void)
{
    static const DWORD Declaration[] = {D3DVSD_STREAM(0), D3DVSD_REG(D3DVSDE_POSITION, D3DVSDT_FLOAT3), D3DVSD_END()};
    static const DWORD Code[] = {0xFFFE0101, 0x00000001, 0xC00F0000, 0x90E40000, 0x0000FFFF};
    static const DWORD PixelCode[] = {0xFFFF0101, 0x00000001, 0x800F0000, 0x90E40000, 0x0000FFFF};
    DWORD Fixed = 0, Programmed = 0, Shader = 0, Current = 0xDEAD, Size;
    DWORD Buffer[16];

    EXPECT(IDirect3DDevice8_CreateVertexShader(Device, Declaration, NULL, &Fixed, 0), D3D_OK);
    ok((Fixed & 1) != 0 && (Fixed & D3DFVF_RESERVED0) != 0, "A fixed-function handle is %#lx\n", Fixed);
    EXPECT(IDirect3DDevice8_CreateVertexShader(Device, Declaration, Code, &Programmed, 0), D3D_OK);
    ok((Programmed & 1) != 0 && Programmed != Fixed, "The handles are %#lx and %#lx\n", Fixed, Programmed);

    EXPECT(IDirect3DDevice8_SetVertexShader(Device, Programmed), D3D_OK);
    EXPECT(IDirect3DDevice8_GetVertexShader(Device, &Current), D3D_OK);
    ok(Current == Programmed, "The shader is %#lx, expected %#lx\n", Current, Programmed);
    EXPECT(IDirect3DDevice8_SetVertexShader(Device, 0), D3D_OK);
    EXPECT(IDirect3DDevice8_GetVertexShader(Device, &Current), D3D_OK);
    ok(Current == 0, "The shader is %#lx, expected none\n", Current);
    EXPECT(IDirect3DDevice8_SetVertexShader(Device, Programmed), D3D_OK);

    Size = 0;
    EXPECT(IDirect3DDevice8_GetVertexShaderFunction(Device, Programmed, NULL, &Size), D3D_OK);
    ok(Size == sizeof(Code), "The function takes %lu bytes\n", Size);
    Size = 1;
    EXPECT(IDirect3DDevice8_GetVertexShaderFunction(Device, Programmed, Buffer, &Size), D3DERR_INVALIDCALL);
    Size = sizeof(Buffer);
    EXPECT(IDirect3DDevice8_GetVertexShaderDeclaration(Device, Programmed, Buffer, &Size), D3D_OK);
    ok(Size == sizeof(Declaration) && !memcmp(Buffer, Declaration, sizeof(Declaration)), "The declaration takes %lu bytes\n", Size);

    EXPECT(IDirect3DDevice8_DeleteVertexShader(Device, Programmed), D3D_OK);
    Current = 0xDEAD;
    EXPECT(IDirect3DDevice8_GetVertexShader(Device, &Current), D3D_OK);
    ok(Current == 0, "Deleting the current shader left %#lx\n", Current);
    EXPECT(IDirect3DDevice8_DeleteVertexShader(Device, Programmed), D3DERR_INVALIDCALL);
    EXPECT(IDirect3DDevice8_DeleteVertexShader(Device, Fixed), D3D_OK);

    EXPECT(IDirect3DDevice8_CreatePixelShader(Device, PixelCode, &Shader), D3D_OK);
    EXPECT(IDirect3DDevice8_SetPixelShader(Device, Shader), D3D_OK);
    EXPECT(IDirect3DDevice8_DeletePixelShader(Device, Shader), D3D_OK);
    Current = 0xDEAD;
    EXPECT(IDirect3DDevice8_GetPixelShader(Device, &Current), D3D_OK);
    ok(Current == 0, "Deleting the current pixel shader left %#lx\n", Current);
    EXPECT(IDirect3DDevice8_SetPixelShader(Device, 0), D3D_OK);
}

static void
TestStateBlocks(void)
{
    DWORD Token = 0, Recorded = 0, Value;

    EXPECT(IDirect3DDevice8_SetRenderState(Device, D3DRS_ALPHAREF, 5), D3D_OK);
    EXPECT(IDirect3DDevice8_SetRenderState(Device, D3DRS_SHADEMODE, D3DSHADE_FLAT), D3D_OK);
    EXPECT(IDirect3DDevice8_CreateStateBlock(Device, 0, &Token), D3D_OK);
    EXPECT(IDirect3DDevice8_SetRenderState(Device, D3DRS_ALPHAREF, 6), D3D_OK);
    EXPECT(IDirect3DDevice8_SetRenderState(Device, D3DRS_SHADEMODE, D3DSHADE_GOURAUD), D3D_OK);
    EXPECT(IDirect3DDevice8_ApplyStateBlock(Device, Token), D3D_OK);
    EXPECT(IDirect3DDevice8_GetRenderState(Device, D3DRS_ALPHAREF, &Value), D3D_OK);
    ok(Value == 6, "An empty block set the alpha reference to %lu\n", Value);
    EXPECT(IDirect3DDevice8_GetRenderState(Device, D3DRS_SHADEMODE, &Value), D3D_OK);
    ok(Value == D3DSHADE_GOURAUD, "An empty block set the shading to %lu\n", Value);
    EXPECT(IDirect3DDevice8_DeleteStateBlock(Device, Token), D3D_OK);
    Token = 0;
    EXPECT(IDirect3DDevice8_CreateStateBlock(Device, 4, &Token), D3DERR_INVALIDCALL);
    EXPECT(IDirect3DDevice8_EndStateBlock(Device, &Token), D3DERR_INVALIDCALL);
    EXPECT(IDirect3DDevice8_SetRenderState(Device, D3DRS_ALPHAREF, 5), D3D_OK);
    EXPECT(IDirect3DDevice8_CreateStateBlock(Device, D3DSBT_ALL, &Token), D3D_OK);

    EXPECT(IDirect3DDevice8_BeginStateBlock(Device), D3D_OK);
    EXPECT(IDirect3DDevice8_BeginStateBlock(Device), D3DERR_INVALIDCALL);
    EXPECT(IDirect3DDevice8_CreateStateBlock(Device, D3DSBT_ALL, &Recorded), D3DERR_INVALIDCALL);
    EXPECT(IDirect3DDevice8_ApplyStateBlock(Device, Token), D3DERR_INVALIDCALL);
    EXPECT(IDirect3DDevice8_CaptureStateBlock(Device, Token), D3DERR_INVALIDCALL);
    EXPECT(IDirect3DDevice8_DeleteStateBlock(Device, Token), D3DERR_INVALIDCALL);
    EXPECT(IDirect3DDevice8_SetRenderState(Device, D3DRS_ALPHAREF, 9), D3D_OK);
    EXPECT(IDirect3DDevice8_EndStateBlock(Device, &Recorded), D3D_OK);
    ok(Recorded != 0 && Recorded != Token, "The tokens are %#lx and %#lx\n", Token, Recorded);

    EXPECT(IDirect3DDevice8_GetRenderState(Device, D3DRS_ALPHAREF, &Value), D3D_OK);
    ok(Value == 5, "Recording set the alpha reference to %lu\n", Value);
    EXPECT(IDirect3DDevice8_ApplyStateBlock(Device, Recorded), D3D_OK);
    EXPECT(IDirect3DDevice8_GetRenderState(Device, D3DRS_ALPHAREF, &Value), D3D_OK);
    ok(Value == 9, "The recorded alpha reference is %lu\n", Value);
    EXPECT(IDirect3DDevice8_ApplyStateBlock(Device, Token), D3D_OK);
    EXPECT(IDirect3DDevice8_GetRenderState(Device, D3DRS_ALPHAREF, &Value), D3D_OK);
    ok(Value == 5, "The captured alpha reference is %lu\n", Value);
    EXPECT(IDirect3DDevice8_DeleteStateBlock(Device, Recorded), D3D_OK);
    EXPECT(IDirect3DDevice8_DeleteStateBlock(Device, Token), D3D_OK);
    EXPECT(IDirect3DDevice8_SetRenderState(Device, D3DRS_ALPHAREF, 0), D3D_OK);
}

static void
TestCopies(void)
{
    static const RECT Part = {0, 0, 8, 8}, Outside = {60, 60, 68, 68};
    static const POINT At = {4, 4}, Edge = {60, 60};
    IDirect3DSurface8 *First, *Second, *Other, *Depth, *Made;
    D3DLOCKED_RECT Locked;
    D3DSURFACE_DESC Description;

    EXPECT(IDirect3DDevice8_CreateImageSurface(Device, 64, 64, D3DFMT_X8R8G8B8, &First), D3D_OK);
    EXPECT(IDirect3DDevice8_CreateImageSurface(Device, 64, 64, D3DFMT_X8R8G8B8, &Second), D3D_OK);
    EXPECT(IDirect3DDevice8_CreateImageSurface(Device, 64, 64, D3DFMT_R5G6B5, &Other), D3D_OK);
    EXPECT(IDirect3DDevice8_GetDepthStencilSurface(Device, &Depth), D3D_OK);
    EXPECT(IDirect3DSurface8_GetDesc(First, &Description), D3D_OK);
    ok(Description.Pool == D3DPOOL_SYSTEMMEM && Description.Usage == 0 && Description.Size == 64 * 64 * 4,
       "An image surface: pool %u usage %#lx size %u\n", Description.Pool, Description.Usage, Description.Size);

    EXPECT(IDirect3DSurface8_LockRect(First, &Locked, NULL, 0), D3D_OK);
    memset(Locked.pBits, 0x55, 64 * Locked.Pitch);
    EXPECT(IDirect3DSurface8_UnlockRect(First), D3D_OK);
    EXPECT(IDirect3DSurface8_LockRect(Second, &Locked, NULL, 0), D3D_OK);
    memset(Locked.pBits, 0, 64 * Locked.Pitch);
    EXPECT(IDirect3DSurface8_UnlockRect(Second), D3D_OK);

    EXPECT(IDirect3DDevice8_CopyRects(Device, First, &Part, 1, Second, &At), D3D_OK);
    EXPECT(IDirect3DSurface8_LockRect(Second, &Locked, NULL, D3DLOCK_READONLY), D3D_OK);
    ok(((DWORD *)Locked.pBits)[0] == 0, "The copy started at the corner\n");
    ok(((DWORD *)((BYTE *)Locked.pBits + 4 * Locked.Pitch))[4] == 0x55555555, "The copy missed its place\n");
    ok(((DWORD *)((BYTE *)Locked.pBits + 12 * Locked.Pitch))[12] == 0, "The copy is too large\n");
    EXPECT(IDirect3DSurface8_UnlockRect(Second), D3D_OK);

    EXPECT(IDirect3DDevice8_CopyRects(Device, First, NULL, 0, First, NULL), D3DERR_INVALIDCALL);
    EXPECT(IDirect3DDevice8_CopyRects(Device, First, NULL, 0, Other, NULL), D3DERR_INVALIDCALL);
    EXPECT(IDirect3DDevice8_CopyRects(Device, First, &Outside, 1, Second, NULL), D3DERR_INVALIDCALL);
    EXPECT(IDirect3DDevice8_CopyRects(Device, First, &Part, 1, Second, &Edge), D3DERR_INVALIDCALL);
    EXPECT(IDirect3DDevice8_CopyRects(Device, Depth, NULL, 0, Second, NULL), D3DERR_INVALIDCALL);
    EXPECT(IDirect3DSurface8_LockRect(First, &Locked, NULL, 0), D3D_OK);
    EXPECT(IDirect3DDevice8_CopyRects(Device, First, NULL, 0, Second, NULL), D3DERR_INVALIDCALL);
    EXPECT(IDirect3DSurface8_UnlockRect(First), D3D_OK);

    Made = (IDirect3DSurface8 *)1;
    EXPECT(IDirect3DDevice8_CreateImageSurface(Device, 64, 64, D3DFMT_UNKNOWN, &Made), D3DERR_INVALIDCALL);
    ok(Made == NULL, "A refused image surface left %p\n", Made);
    EXPECT(IDirect3DDevice8_CreateRenderTarget(Device, 64, 64, D3DFMT_DXT1, 0, FALSE, &Made), D3DERR_INVALIDCALL);

    IDirect3DSurface8_Release(First);
    IDirect3DSurface8_Release(Second);
    IDirect3DSurface8_Release(Other);
    IDirect3DSurface8_Release(Depth);
}

static void
FillSurface(IDirect3DSurface8 *Surface, BYTE Value, UINT Rows)
{
    D3DLOCKED_RECT Locked;

    EXPECT(IDirect3DSurface8_LockRect(Surface, &Locked, NULL, 0), D3D_OK);
    memset(Locked.pBits, Value, Rows * Locked.Pitch);
    EXPECT(IDirect3DSurface8_UnlockRect(Surface), D3D_OK);
}

static void
TestCopyPools(void)
{
    static const struct { D3DFORMAT Format; UINT Rows; UINT Offset; } Formats[] =
    {
        {D3DFMT_A8R8G8B8, 64, 32}, {D3DFMT_X8R8G8B8, 64, 32}, {D3DFMT_R5G6B5, 64, 16},
        {D3DFMT_A4R4G4B4, 64, 16}, {D3DFMT_DXT1, 16, 16}, {D3DFMT_DXT5, 16, 32},
    };
    static const RECT Part = {4, 4, 20, 20};
    static const POINT At = {8, 8};
    IDirect3DSurface8 *Surfaces[6], *Seed, *Read;
    IDirect3DTexture8 *Texture;
    D3DLOCKED_RECT Locked;
    UINT Index, From, To, Row;

    for (Index = 0; Index < ARRAYSIZE(Formats); Index++)
    {
        D3DFORMAT Format = Formats[Index].Format;
        BOOL Blocks = Format == D3DFMT_DXT1 || Format == D3DFMT_DXT5;

        memset(Surfaces, 0, sizeof(Surfaces));
        EXPECT(IDirect3DDevice8_CreateImageSurface(Device, 64, 64, Format, &Seed), D3D_OK);
        EXPECT(IDirect3DDevice8_CreateImageSurface(Device, 64, 64, Format, &Read), D3D_OK);
        EXPECT(IDirect3DDevice8_CreateImageSurface(Device, 64, 64, Format, &Surfaces[0]), D3D_OK);
        for (To = 0; To < 3; To++)
        {
            EXPECT(IDirect3DDevice8_CreateTexture(Device, 64, 64, 1, 0, Format, To, &Texture), D3D_OK);
            EXPECT(IDirect3DTexture8_GetSurfaceLevel(Texture, 0, &Surfaces[1 + To]), D3D_OK);
            IDirect3DTexture8_Release(Texture);
        }
        if (!Blocks)
        {
            EXPECT(IDirect3DDevice8_CreateRenderTarget(Device, 64, 64, Format, 0, FALSE, &Surfaces[4]), D3D_OK);
            EXPECT(IDirect3DDevice8_CreateTexture(Device, 64, 64, 1, D3DUSAGE_RENDERTARGET, Format, D3DPOOL_DEFAULT, &Texture), D3D_OK);
            EXPECT(IDirect3DTexture8_GetSurfaceLevel(Texture, 0, &Surfaces[5]), D3D_OK);
            IDirect3DTexture8_Release(Texture);
        }

        for (From = 0; From < ARRAYSIZE(Surfaces); From++)
        {
            for (To = 0; To < ARRAYSIZE(Surfaces); To++)
            {
                if (From == To || Surfaces[From] == NULL || Surfaces[To] == NULL)
                    continue;
                FillSurface(Seed, 0xff, Formats[Index].Rows);
                EXPECT(IDirect3DDevice8_CopyRects(Device, Seed, NULL, 0, Surfaces[From], NULL), D3D_OK);
                FillSurface(Seed, 0, Formats[Index].Rows);
                EXPECT(IDirect3DDevice8_CopyRects(Device, Seed, NULL, 0, Surfaces[To], NULL), D3D_OK);
                EXPECT(IDirect3DDevice8_CopyRects(Device, Surfaces[From], &Part, 1, Surfaces[To], &At), D3D_OK);
                FillSurface(Read, 0x55, Formats[Index].Rows);
                EXPECT(IDirect3DDevice8_CopyRects(Device, Surfaces[To], NULL, 0, Read, NULL), D3D_OK);
                EXPECT(IDirect3DSurface8_LockRect(Read, &Locked, NULL, D3DLOCK_READONLY), D3D_OK);
                Row = Blocks ? 2 : 8;
                ok(((WORD *)((BYTE *)Locked.pBits + Row * Locked.Pitch))[Formats[Index].Offset / 2] == 0xffff,
                   "Format %#x %u to %u: the copy is missing\n", Format, From, To);
                ok(((WORD *)((BYTE *)Locked.pBits + (Row - 1) * Locked.Pitch))[Formats[Index].Offset / 2] == 0,
                   "Format %#x %u to %u: the copy starts early\n", Format, From, To);
                Row = Blocks ? 6 : 24;
                ok(((WORD *)((BYTE *)Locked.pBits + Row * Locked.Pitch))[Formats[Index].Offset / 2] == 0,
                   "Format %#x %u to %u: the copy ends late\n", Format, From, To);
                EXPECT(IDirect3DSurface8_UnlockRect(Read), D3D_OK);
            }
        }
        for (To = 0; To < ARRAYSIZE(Surfaces); To++)
            if (Surfaces[To] != NULL)
                IDirect3DSurface8_Release(Surfaces[To]);
        IDirect3DSurface8_Release(Seed);
        IDirect3DSurface8_Release(Read);
    }
}

static void
TestSizes(void)
{
    static const struct { D3DFORMAT Format; UINT Width, Height, Size; } Cases[] =
    {
        {D3DFMT_R5G6B5, 65, 33, 4356}, {D3DFMT_R5G6B5, 1, 1, 4}, {D3DFMT_A8, 65, 33, 2244}, {D3DFMT_A8, 2, 2, 8},
        {D3DFMT_L8, 1, 1, 4}, {D3DFMT_A8L8, 1, 1, 4}, {D3DFMT_A8R8G8B8, 65, 33, 8580}, {D3DFMT_DXT1, 64, 64, 2048},
        {(D3DFORMAT)32, 64, 64, 16384},
    };
    IDirect3DTexture8 *Texture;
    D3DSURFACE_DESC Description;
    UINT Index;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        if (FAILED(IDirect3DDevice8_CreateTexture(Device, Cases[Index].Width, Cases[Index].Height, 1, 0, Cases[Index].Format, D3DPOOL_SYSTEMMEM, &Texture)))
        {
            skip("No format %#x\n", Cases[Index].Format);
            continue;
        }
        EXPECT(IDirect3DTexture8_GetLevelDesc(Texture, 0, &Description), D3D_OK);
        ok(Description.Size == Cases[Index].Size, "Format %#x %ux%u: size %u, expected %u\n", Cases[Index].Format,
           Cases[Index].Width, Cases[Index].Height, Description.Size, Cases[Index].Size);
        IDirect3DTexture8_Release(Texture);
    }
}

static void
TestFormatChecks(void)
{
    static const D3DFORMAT Formats[] = {D3DFMT_A8R8G8B8, D3DFMT_X8R8G8B8, D3DFMT_R5G6B5, D3DFMT_A4R4G4B4};
    UINT Index;

#define CHECK_FORMAT(Usage, Type, Format, Expected) \
    EXPECT(IDirect3D8_CheckDeviceFormat(D3D, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, Usage, Type, Format), Expected)
    for (Index = 0; Index < ARRAYSIZE(Formats); Index++)
    {
        CHECK_FORMAT(0, D3DRTYPE_SURFACE, Formats[Index], D3DERR_INVALIDCALL);
        CHECK_FORMAT(D3DUSAGE_RENDERTARGET, D3DRTYPE_SURFACE, Formats[Index], D3D_OK);
        CHECK_FORMAT(0, D3DRTYPE_VOLUME, Formats[Index], D3D_OK);
        CHECK_FORMAT(D3DUSAGE_RENDERTARGET, D3DRTYPE_VOLUME, Formats[Index], D3D_OK);
        CHECK_FORMAT(D3DUSAGE_DEPTHSTENCIL, D3DRTYPE_VOLUME, Formats[Index], D3DERR_INVALIDCALL);
        CHECK_FORMAT(D3DUSAGE_DYNAMIC, D3DRTYPE_VOLUME, Formats[Index], D3D_OK);
        CHECK_FORMAT(D3DUSAGE_RENDERTARGET, D3DRTYPE_VOLUMETEXTURE, Formats[Index], D3D_OK);
        CHECK_FORMAT(D3DUSAGE_DEPTHSTENCIL, D3DRTYPE_VOLUMETEXTURE, Formats[Index], D3DERR_INVALIDCALL);
    }
    CHECK_FORMAT(0, D3DRTYPE_SURFACE, D3DFMT_D16, D3DERR_INVALIDCALL);
    CHECK_FORMAT(0, D3DRTYPE_VOLUME, D3DFMT_D16, D3D_OK);
    CHECK_FORMAT(D3DUSAGE_RENDERTARGET, D3DRTYPE_VOLUME, D3DFMT_D16, D3DERR_NOTAVAILABLE);
    CHECK_FORMAT(D3DUSAGE_DEPTHSTENCIL, D3DRTYPE_VOLUME, D3DFMT_D16, D3D_OK);
    CHECK_FORMAT(D3DUSAGE_RENDERTARGET, D3DRTYPE_VOLUME, D3DFMT_DXT1, D3DERR_NOTAVAILABLE);
    CHECK_FORMAT(D3DUSAGE_RENDERTARGET, D3DRTYPE_VOLUMETEXTURE, D3DFMT_DXT1, D3DERR_NOTAVAILABLE);
#undef CHECK_FORMAT
    EXPECT(IDirect3D8_CheckDeviceMultiSampleType(D3D, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, TRUE, D3DMULTISAMPLE_NONE), D3D_OK);
    EXPECT(IDirect3D8_CheckDeviceMultiSampleType(D3D, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, TRUE, (D3DMULTISAMPLE_TYPE)1), D3DERR_INVALIDCALL);
    EXPECT(IDirect3D8_CheckDeviceType(D3D, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, D3DFMT_UNKNOWN, D3DFMT_X8R8G8B8, TRUE), D3DERR_INVALIDCALL);
    EXPECT(IDirect3D8_CheckDeviceType(D3D, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, D3DFMT_UNKNOWN, D3DFMT_R5G6B5, FALSE), D3DERR_INVALIDCALL);
    EXPECT(IDirect3D8_CheckDeviceType(D3D, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, D3DFMT_UNKNOWN, TRUE), D3DERR_INVALIDCALL);
}

static void
TestOldStates(void)
{
    static const DWORD Old[] = {41, 44, 45, 46};
    DWORD Value, Index;

    EXPECT(IDirect3DDevice8_GetRenderState(Device, D3DRS_PATCHSEGMENTS, &Value), D3D_OK);
    ok(Value == 0x3f800000, "Patch segments start at %#lx\n", Value);
    for (Index = 0; Index < ARRAYSIZE(Old); Index++)
    {
        EXPECT(IDirect3DDevice8_SetRenderState(Device, (D3DRENDERSTATETYPE)Old[Index], TRUE), D3D_OK);
        EXPECT(IDirect3DDevice8_Clear(Device, 0, NULL, D3DCLEAR_TARGET, 0xff00ff00, 1.0f, 0), D3D_OK);
        EXPECT(IDirect3DDevice8_SetRenderState(Device, (D3DRENDERSTATETYPE)Old[Index], FALSE), D3D_OK);
    }
}

static void
TestTargets(void)
{
    static const D3DVIEWPORT8 Part = {8, 8, 16, 16, 0.0f, 1.0f}, TooLarge = {0, 0, 65, 64, 0.0f, 1.0f};
    IDirect3DSurface8 *Target, *Depth, *Small, *SmallDepth, *Bound;
    D3DVIEWPORT8 View;

    EXPECT(IDirect3DDevice8_GetRenderTarget(Device, &Target), D3D_OK);
    EXPECT(IDirect3DDevice8_GetDepthStencilSurface(Device, &Depth), D3D_OK);
    EXPECT(IDirect3DDevice8_CreateRenderTarget(Device, 32, 32, D3DFMT_X8R8G8B8, 0, FALSE, &Small), D3D_OK);
    EXPECT(IDirect3DDevice8_CreateDepthStencilSurface(Device, 32, 32, D3DFMT_D16, 0, &SmallDepth), D3D_OK);

    EXPECT(IDirect3DDevice8_SetViewport(Device, &TooLarge), D3DERR_INVALIDCALL);
    EXPECT(IDirect3DDevice8_SetViewport(Device, &Part), D3D_OK);
    EXPECT(IDirect3DDevice8_SetRenderTarget(Device, Target, Depth), D3D_OK);
    EXPECT(IDirect3DDevice8_GetViewport(Device, &View), D3D_OK);
    ok(View.X == 0 && View.Y == 0 && View.Width == 64 && View.Height == 64, "Setting the same target left viewport (%lu,%lu) %lux%lu\n",
       View.X, View.Y, View.Width, View.Height);

    EXPECT(IDirect3DDevice8_SetRenderTarget(Device, Target, SmallDepth), D3DERR_INVALIDCALL);
    EXPECT(IDirect3DDevice8_SetRenderTarget(Device, Small, SmallDepth), D3D_OK);
    EXPECT(IDirect3DDevice8_GetViewport(Device, &View), D3D_OK);
    ok(View.Width == 32 && View.Height == 32, "The smaller target has viewport %lux%lu\n", View.Width, View.Height);

    EXPECT(IDirect3DDevice8_SetRenderTarget(Device, NULL, NULL), D3D_OK);
    EXPECT(IDirect3DDevice8_GetRenderTarget(Device, &Bound), D3D_OK);
    ok(Bound == Small, "No target replaced the bound one\n");
    IDirect3DSurface8_Release(Bound);
    Bound = (IDirect3DSurface8 *)1;
    EXPECT(IDirect3DDevice8_GetDepthStencilSurface(Device, &Bound), D3DERR_NOTFOUND);
    ok(Bound == NULL, "The missing depth buffer is %p\n", Bound);

    EXPECT(IDirect3DDevice8_SetRenderTarget(Device, Target, Depth), D3D_OK);
    IDirect3DSurface8_Release(Small);
    IDirect3DSurface8_Release(SmallDepth);
    IDirect3DSurface8_Release(Target);
    IDirect3DSurface8_Release(Depth);
}

static void
TestDraws(void)
{
    static const VERTEX Vertices[6] =
    {
        {0, 0, 0, 1, 0xFFFF0000}, {256, 0, 0, 1, 0xFFFF0000}, {0, 256, 0, 1, 0xFFFF0000},
        {0, 0, 0, 1, 0xFF00FF00}, {256, 0, 0, 1, 0xFF00FF00}, {0, 256, 0, 1, 0xFF00FF00},
    };
    static const WORD Indices[3] = {0, 1, 2};
    IDirect3DVertexBuffer8 *Buffer, *Bound;
    IDirect3DIndexBuffer8 *IndexBuffer, *BoundIndices;
    BYTE *Data;
    UINT Stride, Base;
    DWORD Color;

    EXPECT(IDirect3DDevice8_CreateVertexBuffer(Device, sizeof(Vertices), 0, 0, D3DPOOL_MANAGED, &Buffer), D3D_OK);
    EXPECT(IDirect3DVertexBuffer8_Lock(Buffer, 0, 0, &Data, 0), D3D_OK);
    memcpy(Data, Vertices, sizeof(Vertices));
    EXPECT(IDirect3DVertexBuffer8_Unlock(Buffer), D3D_OK);
    EXPECT(IDirect3DDevice8_CreateIndexBuffer(Device, sizeof(Indices), 0, D3DFMT_INDEX16, D3DPOOL_MANAGED, &IndexBuffer), D3D_OK);
    EXPECT(IDirect3DIndexBuffer8_Lock(IndexBuffer, 0, 0, &Data, 0), D3D_OK);
    memcpy(Data, Indices, sizeof(Indices));
    EXPECT(IDirect3DIndexBuffer8_Unlock(IndexBuffer), D3D_OK);

    EXPECT(IDirect3DDevice8_SetRenderState(Device, D3DRS_LIGHTING, FALSE), D3D_OK);
    EXPECT(IDirect3DDevice8_SetRenderState(Device, D3DRS_ZENABLE, FALSE), D3D_OK);
    EXPECT(IDirect3DDevice8_SetVertexShader(Device, D3DFVF_XYZRHW | D3DFVF_DIFFUSE), D3D_OK);
    EXPECT(IDirect3DDevice8_SetStreamSource(Device, 0, Buffer, sizeof(VERTEX)), D3D_OK);
    for (Base = 0; Base <= 3; Base += 3)
    {
        EXPECT(IDirect3DDevice8_SetIndices(Device, IndexBuffer, Base), D3D_OK);
        EXPECT(IDirect3DDevice8_Clear(Device, 0, NULL, D3DCLEAR_TARGET, 0xFF0000FF, 1.0f, 0), D3D_OK);
        EXPECT(IDirect3DDevice8_BeginScene(Device), D3D_OK);
        EXPECT(IDirect3DDevice8_DrawIndexedPrimitive(Device, D3DPT_TRIANGLELIST, 0, 3, 0, 1), D3D_OK);
        EXPECT(IDirect3DDevice8_EndScene(Device), D3D_OK);
        Color = Pixel(8, 8);
        ok(Color == (Base ? 0x00FF00 : 0xFF0000), "Base vertex %u drew %#lx\n", Base, Color);
    }

    EXPECT(IDirect3DDevice8_SetStreamSource(Device, 0, NULL, 0), D3D_OK);
    EXPECT(IDirect3DDevice8_GetStreamSource(Device, 0, &Bound, &Stride), D3D_OK);
    ok(Bound == NULL, "The stream is still bound\n");
    ok(Stride == sizeof(VERTEX), "Unbinding the stream left stride %u\n", Stride);
    EXPECT(IDirect3DDevice8_SetStreamSource(Device, 0, Buffer, sizeof(VERTEX)), D3D_OK);

    EXPECT(IDirect3DDevice8_BeginScene(Device), D3D_OK);
    EXPECT(IDirect3DDevice8_DrawIndexedPrimitiveUP(Device, D3DPT_TRIANGLELIST, 0, 3, 1, Indices, D3DFMT_INDEX16, Vertices, sizeof(VERTEX)), D3D_OK);
    EXPECT(IDirect3DDevice8_EndScene(Device), D3D_OK);
    EXPECT(IDirect3DDevice8_GetStreamSource(Device, 0, &Bound, &Stride), D3D_OK);
    ok(Bound == NULL && Stride == 0, "Drawing from memory left stream %p stride %u\n", Bound, Stride);
    if (Bound != NULL)
        IDirect3DVertexBuffer8_Release(Bound);
    EXPECT(IDirect3DDevice8_GetIndices(Device, &BoundIndices, &Base), D3D_OK);
    ok(BoundIndices == NULL && Base == 0, "Drawing from memory left indices %p base %u\n", BoundIndices, Base);
    if (BoundIndices != NULL)
        IDirect3DIndexBuffer8_Release(BoundIndices);

    IDirect3DVertexBuffer8_Release(Buffer);
    IDirect3DIndexBuffer8_Release(IndexBuffer);
}

static void
TestOutputWrites(void)
{
    static const DWORD Declaration[] = {D3DVSD_STREAM(0), D3DVSD_REG(D3DVSDE_POSITION, D3DVSDT_FLOAT3), D3DVSD_END()};
    static const float Quad[] = {-1, -1, 0.5f, -1, 1, 0.5f, 1, -1, 0.5f, 1, 1, 0.5f};
    static const float Constants[7][4] =
    {
        {0, 1, 0, 0}, {1, 0, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}, {0.8f, 0.4f, 0.2f, 1}, {1, 1, 1, 1}, {-0.6f, -1.5f, 0.25f, 0}
    };
    static const struct
    {
        const char *Name;
        BOOL Fog;
        HRESULT Result;
        DWORD Color;
        DWORD Code[24];
    } Tests[] =
    {
        {"oFog.x takes c6.z", TRUE, D3D_OK, 0x404040,
         {0xFFFE0101, 0x00000001, 0xC0010001, 0xA0AA0006, 0x00000001, 0xC00F0000, 0x90E40000, 0x00000001,
          0xD00F0000, 0xA0E40005, 0x0000FFFF}},
        {"oFog takes the x result", TRUE, D3D_OK, 0x404040,
         {0xFFFE0101, 0x00000001, 0xC00F0001, 0xA0C60006, 0x00000001, 0xC00F0000, 0x90E40000, 0x00000001,
          0xD00F0000, 0xA0E40005, 0x0000FFFF}},
        {"oFog.x of mad", TRUE, D3D_OK, 0x858585,
         {0xFFFE0101, 0x00000001, 0x800F0000, 0xA0E40004, 0x00000004, 0xC0010001, 0x80550000, 0x80000000,
          0x80AA0000, 0x00000001, 0xC00F0000, 0x90E40000, 0x00000001, 0xD00F0000, 0xA0E40005, 0x0000FFFF}},
        {"oFog.x of dp3", TRUE, D3D_OK, 0x666666,
         {0xFFFE0101, 0x00000001, 0x800F0000, 0xA0E40004, 0x00000008, 0xC0010001, 0x80E40000, 0xA0E40000,
          0x00000001, 0xC00F0000, 0x90E40000, 0x00000001, 0xD00F0000, 0xA0E40005, 0x0000FFFF}},
        {"oFog.x of m4x4", TRUE, D3D_OK, 0x666666,
         {0xFFFE0101, 0x00000001, 0x800F0000, 0xA0E40004, 0x00000014, 0xC0010001, 0x80E40000, 0xA0E40000,
          0x00000001, 0xC00F0000, 0x90E40000, 0x00000001, 0xD00F0000, 0xA0E40005, 0x0000FFFF}},
        {"oFog.x of lit", TRUE, D3D_OK, 0xFFFFFF,
         {0xFFFE0101, 0x00000001, 0x800F0000, 0xA0E40004, 0x00000010, 0xC0010001, 0x80E40000, 0x00000001,
          0xC00F0000, 0x90E40000, 0x00000001, 0xD00F0000, 0xA0E40005, 0x0000FFFF}},
        {"oFog.x of dst", TRUE, D3D_OK, 0xFFFFFF,
         {0xFFFE0101, 0x00000001, 0x800F0000, 0xA0E40004, 0x00000011, 0xC0010001, 0x80E40000, 0x80E40000,
          0x00000001, 0xC00F0000, 0x90E40000, 0x00000001, 0xD00F0000, 0xA0E40005, 0x0000FFFF}},
        {"oFog.x of expp", TRUE, D3D_OK, 0x404040,
         {0xFFFE0101, 0x0000004E, 0xC0010001, 0xA0550006, 0x00000001, 0xC00F0000, 0x90E40000, 0x00000001,
          0xD00F0000, 0xA0E40005, 0x0000FFFF}},
        {"oFog.x of exp", TRUE, D3D_OK, 0x5A5A5A,
         {0xFFFE0101, 0x0000000E, 0xC0010001, 0xA0550006, 0x00000001, 0xC00F0000, 0x90E40000, 0x00000001,
          0xD00F0000, 0xA0E40005, 0x0000FFFF}},
        {"oFog.x negated", TRUE, D3D_OK, 0x999999,
         {0xFFFE0101, 0x00000001, 0xC0010001, 0xA1000006, 0x00000001, 0xC00F0000, 0x90E40000, 0x00000001,
          0xD00F0000, 0xA0E40005, 0x0000FFFF}},
        {"oFog.y after oFog.x", TRUE, D3D_OK, 0x404040,
         {0xFFFE0101, 0x00000001, 0xC0010001, 0xA0AA0006, 0x00000001, 0xC0020001, 0xA0E40005, 0x00000001,
          0xC00F0000, 0x90E40000, 0x00000001, 0xD00F0000, 0xA0E40005, 0x0000FFFF}},
        {"oPts.x", FALSE, D3D_OK, 0xFFFFFF,
         {0xFFFE0101, 0x00000001, 0xC0010002, 0xA0000005, 0x00000001, 0xC00F0000, 0x90E40000, 0x00000001,
          0xD00F0000, 0xA0E40005, 0x0000FFFF}},
        {"m4x4 onto its vector", FALSE, D3D_OK, 0x66CC33,
         {0xFFFE0101, 0x00000001, 0x800F0000, 0xA0E40004, 0x00000014, 0x800F0000, 0x80E40000, 0xA0E40000,
          0x00000001, 0xC00F0000, 0x90E40000, 0x00000001, 0xD00F0000, 0x80E40000, 0x0000FFFF}},
        {"m3x3 onto its vector", FALSE, D3D_OK, 0x66CC33,
         {0xFFFE0101, 0x00000001, 0x800F0000, 0xA0E40004, 0x00000017, 0x80070000, 0x80E40000, 0xA0E40000,
          0x00000001, 0xC00F0000, 0x90E40000, 0x00000001, 0xD00F0000, 0x80E40000, 0x0000FFFF}},
        {"m4x4 with two rows", FALSE, D3D_OK, 0x66FF33,
         {0xFFFE0101, 0x00000001, 0x800F0000, 0xA0E40004, 0x00000001, 0x800F0001, 0xA0E40005, 0x00000014,
          0x80050001, 0x80E40000, 0xA0E40000, 0x00000001, 0xC00F0000, 0x90E40000, 0x00000001, 0xD00F0000,
          0x80E40001, 0x0000FFFF}},
        {"m3x3 leaves w", FALSE, D3D_OK, 0xFFFFFF,
         {0xFFFE0101, 0x00000001, 0x800F0000, 0xA0E40004, 0x00000001, 0x800F0001, 0xA0E40005, 0x00000017,
          0x800F0001, 0x80E40000, 0xA0E40000, 0x00000001, 0xC00F0000, 0x90E40000, 0x00000001, 0xD00F0000,
          0x80FF0001, 0x0000FFFF}},
        {"oPos without w", FALSE, D3D_OK, 0xFFFFFF,
         {0xFFFE0101, 0x00000001, 0xC0070000, 0x90E40000, 0x00000001, 0xD00F0000, 0xA0E40005, 0x0000FFFF}},
        {"oPos without z and w", FALSE, D3D_OK, 0xFFFFFF,
         {0xFFFE0101, 0x00000001, 0xC0030000, 0x90E40000, 0x00000001, 0xD00F0000, 0xA0E40005, 0x0000FFFF}},
        {"oPos without y", FALSE, D3DERR_INVALIDCALL, 0x000000,
         {0xFFFE0101, 0x00000001, 0xC00D0000, 0x90E40000, 0x00000001, 0xD00F0000, 0xA0E40005, 0x0000FFFF}},
        {"oPos without x", FALSE, D3DERR_INVALIDCALL, 0x000000,
         {0xFFFE0101, 0x00000001, 0xC00E0000, 0x90E40000, 0x00000001, 0xD00F0000, 0xA0E40005, 0x0000FFFF}},
        {"no oPos", FALSE, D3DERR_INVALIDCALL, 0x000000,
         {0xFFFE0101, 0x00000001, 0xD00F0000, 0xA0E40005, 0x0000FFFF}},
        {"frc oFog.x", TRUE, D3DERR_INVALIDCALL, 0x000000,
         {0xFFFE0101, 0x00000001, 0x800F0000, 0xA0E40004, 0x00000013, 0xC0010001, 0x80E40000, 0x00000001,
          0xC00F0000, 0x90E40000, 0x00000001, 0xD00F0000, 0xA0E40005, 0x0000FFFF}},
        {"two constants", FALSE, D3DERR_INVALIDCALL, 0x000000,
         {0xFFFE0101, 0x00000001, 0xC00F0000, 0x90E40000, 0x00000002, 0xD00F0000, 0xA0E40000, 0xA0E40001,
          0x0000FFFF}},
    };
    unsigned int Index;

    EXPECT(IDirect3DDevice8_SetVertexShaderConstant(Device, 0, Constants, 7), D3D_OK);
    IDirect3DDevice8_SetRenderState(Device, D3DRS_CULLMODE, D3DCULL_NONE);
    IDirect3DDevice8_SetRenderState(Device, D3DRS_ZENABLE, FALSE);
    IDirect3DDevice8_SetRenderState(Device, D3DRS_FOGCOLOR, 0);
    IDirect3DDevice8_SetTexture(Device, 0, NULL);
    IDirect3DDevice8_SetTextureStageState(Device, 0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    IDirect3DDevice8_SetTextureStageState(Device, 0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
    for (Index = 0; Index < ARRAYSIZE(Tests); Index++)
    {
        DWORD Shader = 0, Color;
        HRESULT Result = IDirect3DDevice8_CreateVertexShader(Device, Declaration, Tests[Index].Code, &Shader, 0);

        ok(Result == Tests[Index].Result, "%s: %#lx, expected %#lx\n", Tests[Index].Name, Result, Tests[Index].Result);
        if (FAILED(Result))
            continue;
        IDirect3DDevice8_SetRenderState(Device, D3DRS_FOGENABLE, Tests[Index].Fog);
        EXPECT(IDirect3DDevice8_SetVertexShader(Device, Shader), D3D_OK);
        EXPECT(IDirect3DDevice8_Clear(Device, 0, NULL, D3DCLEAR_TARGET, 0x000000FF, 1.0f, 0), D3D_OK);
        EXPECT(IDirect3DDevice8_BeginScene(Device), D3D_OK);
        EXPECT(IDirect3DDevice8_DrawPrimitiveUP(Device, D3DPT_TRIANGLESTRIP, 2, Quad, 3 * sizeof(float)), D3D_OK);
        EXPECT(IDirect3DDevice8_EndScene(Device), D3D_OK);
        Color = Pixel(TARGET_SIZE / 2, TARGET_SIZE / 2);
        ok(Color == Tests[Index].Color, "%s: drew %06lx, expected %06lx\n", Tests[Index].Name, Color, Tests[Index].Color);
        IDirect3DDevice8_SetVertexShader(Device, D3DFVF_XYZ);
        EXPECT(IDirect3DDevice8_DeleteVertexShader(Device, Shader), D3D_OK);
    }
    IDirect3DDevice8_SetRenderState(Device, D3DRS_FOGENABLE, FALSE);
    IDirect3DDevice8_SetTextureStageState(Device, 0, D3DTSS_COLOROP, D3DTOP_MODULATE);
    IDirect3DDevice8_SetTextureStageState(Device, 0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
}

static void
TestReset(void)
{
    IDirect3DTexture8 *Managed, *Lost, *Made = NULL;
    IDirect3DVertexBuffer8 *Buffer;
    IDirect3DSurface8 *Image, *Back = NULL;
    D3DVIEWPORT8 View;
    D3DCAPS8 Caps;
    D3DPRESENT_PARAMETERS Again = Parameters;
    D3DLOCKED_RECT Locked;
    DWORD Value;
    BYTE *Data;

    EXPECT(IDirect3DDevice8_SetRenderState(Device, D3DRS_ALPHAREF, 7), D3D_OK);
    EXPECT(IDirect3DDevice8_CreateTexture(Device, 16, 16, 1, 0, D3DFMT_X8R8G8B8, D3DPOOL_MANAGED, &Managed), D3D_OK);
    EXPECT(IDirect3DDevice8_CreateTexture(Device, 16, 16, 1, D3DUSAGE_RENDERTARGET, D3DFMT_X8R8G8B8, D3DPOOL_DEFAULT, &Lost), D3D_OK);
    EXPECT(IDirect3DDevice8_CreateVertexBuffer(Device, 64, 0, 0, D3DPOOL_MANAGED, &Buffer), D3D_OK);
    EXPECT(IDirect3DDevice8_CreateImageSurface(Device, 16, 16, D3DFMT_X8R8G8B8, &Image), D3D_OK);

    EXPECT(IDirect3DDevice8_Reset(Device, &Again), D3DERR_DEVICELOST);
    EXPECT(IDirect3DDevice8_TestCooperativeLevel(Device), D3DERR_DEVICENOTRESET);
    EXPECT(IDirect3DTexture8_LockRect(Managed, 0, &Locked, NULL, 0), D3D_OK);
    IDirect3DTexture8_UnlockRect(Managed, 0);
    EXPECT(IDirect3DVertexBuffer8_Lock(Buffer, 0, 0, &Data, 0), D3D_OK);
    IDirect3DVertexBuffer8_Unlock(Buffer);
    EXPECT(IDirect3DSurface8_LockRect(Image, &Locked, NULL, 0), D3D_OK);
    IDirect3DSurface8_UnlockRect(Image);
    EXPECT(IDirect3DDevice8_SetTexture(Device, 0, (IDirect3DBaseTexture8 *)Managed), D3D_OK);
    EXPECT(IDirect3DDevice8_SetTexture(Device, 0, NULL), D3D_OK);
    EXPECT(IDirect3DDevice8_GetViewport(Device, &View), D3D_OK);
    EXPECT(IDirect3DDevice8_GetDeviceCaps(Device, &Caps), D3D_OK);
    EXPECT(IDirect3DDevice8_CreateTexture(Device, 16, 16, 1, 0, D3DFMT_X8R8G8B8, D3DPOOL_MANAGED, &Made), D3D_OK);
    if (Made != NULL)
        IDirect3DTexture8_Release(Made);
    EXPECT(IDirect3DDevice8_CreateImageSurface(Device, 16, 16, D3DFMT_X8R8G8B8, &Back), D3D_OK);
    if (Back != NULL)
        IDirect3DSurface8_Release(Back);
    EXPECT(IDirect3DDevice8_GetBackBuffer(Device, 0, D3DBACKBUFFER_TYPE_MONO, &Back), D3DERR_INVALIDCALL);
    EXPECT(IDirect3DDevice8_Present(Device, NULL, NULL, NULL, NULL), D3DERR_DEVICELOST);

    IDirect3DTexture8_Release(Lost);
    Again = Parameters;
    EXPECT(IDirect3DDevice8_Reset(Device, &Again), D3D_OK);
    EXPECT(IDirect3DDevice8_TestCooperativeLevel(Device), D3D_OK);
    EXPECT(IDirect3DDevice8_GetRenderState(Device, D3DRS_ALPHAREF, &Value), D3D_OK);
    ok(Value == 0, "Reset kept the alpha reference %lu\n", Value);
    EXPECT(IDirect3DTexture8_LockRect(Managed, 0, &Locked, NULL, 0), D3D_OK);
    IDirect3DTexture8_UnlockRect(Managed, 0);
    IDirect3DTexture8_Release(Managed);
    IDirect3DVertexBuffer8_Release(Buffer);
    IDirect3DSurface8_Release(Image);
}

static void
TestModeOrder(void)
{
    D3DDISPLAYMODE Mode = {0}, Desktop = {0};
    UINT Count = IDirect3D8_GetAdapterModeCount(D3D, D3DADAPTER_DEFAULT), Index;
    BOOL Low = FALSE;

    EXPECT(IDirect3D8_GetAdapterDisplayMode(D3D, D3DADAPTER_DEFAULT, &Desktop), D3D_OK);
    ok(Count != 0, "No display modes\n");
    for (Index = 0; Index < Count; Index++)
    {
        EXPECT(IDirect3D8_EnumAdapterModes(D3D, D3DADAPTER_DEFAULT, Index, &Mode), D3D_OK);
        if (Index == 0)
            ok(Mode.Format == Desktop.Format, "The first mode has format %d, the desktop %d\n", Mode.Format, Desktop.Format);
        Low |= Mode.Format != Desktop.Format;
        ok(Low == (Mode.Format != Desktop.Format), "Mode %u is in the desktop format after others\n", Index);
    }
    EXPECT(IDirect3D8_EnumAdapterModes(D3D, D3DADAPTER_DEFAULT, Count, &Mode), D3DERR_INVALIDCALL);
}

START_TEST(translation)
{
    HWND Window;
    HRESULT Result;
    ULONG References;

    Window = CreateWindowW(L"static", L"translation", WS_OVERLAPPEDWINDOW, 0, 0, 200, 200, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "No window\n");
    D3D = Direct3DCreate8(D3D_SDK_VERSION);
    ok(D3D != NULL, "Direct3DCreate8 failed\n");
    if (D3D == NULL)
        return;
    TestModeOrder();
    Parameters.Windowed = TRUE;
    Parameters.SwapEffect = D3DSWAPEFFECT_DISCARD;
    Parameters.BackBufferWidth = Parameters.BackBufferHeight = TARGET_SIZE;
    Parameters.BackBufferFormat = D3DFMT_X8R8G8B8;
    Parameters.EnableAutoDepthStencil = TRUE;
    Parameters.AutoDepthStencilFormat = D3DFMT_D16;
    Result = IDirect3D8_CreateDevice(D3D, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, Window, D3DCREATE_SOFTWARE_VERTEXPROCESSING, &Parameters, &Device);
    if (FAILED(Result))
    {
        skip("No Direct3D 8 device: %#lx\n", Result);
        IDirect3D8_Release(D3D);
        return;
    }
    TestShaderHandles();
    TestStateBlocks();
    TestCopies();
    TestCopyPools();
    TestSizes();
    TestFormatChecks();
    TestOldStates();
    TestTargets();
    TestDraws();
    TestOutputWrites();
    TestReset();
    References = IDirect3DDevice8_Release(Device);
    ok(References == 0, "The device has %lu references left\n", References);
    IDirect3D8_Release(D3D);
    DestroyWindow(Window);
}
