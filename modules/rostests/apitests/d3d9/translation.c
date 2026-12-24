/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Direct3D 9 behavior that games rely on and that translation layers get wrong
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <windows.h>
#include <d3d9.h>
#include <wine/test.h>

#define TARGET_SIZE 64
#define VERTEX_FVF (D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_SPECULAR | D3DFVF_TEX1)
#define LIT_FVF (D3DFVF_XYZ | D3DFVF_NORMAL)

typedef struct
{
    float X, Y, Z, Rhw;
    DWORD Diffuse, Specular;
    float U, V;
} VERTEX;

typedef struct
{
    float X, Y, Z, Nx, Ny, Nz;
} LIT_VERTEX;

static IDirect3D9 *D3D;
static IDirect3DDevice9 *Device;
static IDirect3DSurface9 *Target, *Readback;
static D3DPRESENT_PARAMETERS Parameters;
static D3DCAPS9 Caps;

static BOOL
Near(DWORD Value, DWORD Expected)
{
    int Shift;

    for (Shift = 0; Shift < 24; Shift += 8)
    {
        if (abs((int)((Value >> Shift) & 0xFF) - (int)((Expected >> Shift) & 0xFF)) > 2)
            return FALSE;
    }
    return TRUE;
}

static DWORD
Pixel(int X, int Y)
{
    D3DLOCKED_RECT Locked;
    DWORD Value = 0xDEADBEEF;

    if (FAILED(IDirect3DDevice9_GetRenderTargetData(Device, Target, Readback)))
        return Value;
    if (SUCCEEDED(IDirect3DSurface9_LockRect(Readback, &Locked, NULL, D3DLOCK_READONLY)))
    {
        Value = ((DWORD *)((BYTE *)Locked.pBits + Y * Locked.Pitch))[X] & 0xFFFFFF;
        IDirect3DSurface9_UnlockRect(Readback);
    }
    return Value;
}

static void
State(D3DRENDERSTATETYPE Type, DWORD Value)
{
    HRESULT Result = IDirect3DDevice9_SetRenderState(Device, Type, Value);

    ok(Result == D3D_OK, "SetRenderState(%u, %#lx): %#lx\n", Type, Value, Result);
}

static void
Stage(DWORD Index, D3DTEXTURESTAGESTATETYPE Type, DWORD Value)
{
    HRESULT Result = IDirect3DDevice9_SetTextureStageState(Device, Index, Type, Value);

    ok(Result == D3D_OK, "SetTextureStageState(%lu, %u, %#lx): %#lx\n", Index, Type, Value, Result);
}

static DWORD
DrawTriangle(const VERTEX *Vertices)
{
    HRESULT Result;

    IDirect3DDevice9_Clear(Device, 0, NULL, D3DCLEAR_TARGET, 0xFF123456, 1.0f, 0);
    IDirect3DDevice9_SetFVF(Device, VERTEX_FVF);
    IDirect3DDevice9_BeginScene(Device);
    Result = IDirect3DDevice9_DrawPrimitiveUP(Device, D3DPT_TRIANGLELIST, 1, Vertices, sizeof(*Vertices));
    ok(Result == D3D_OK, "DrawPrimitiveUP: %#lx\n", Result);
    IDirect3DDevice9_EndScene(Device);
    return Pixel(8, 8);
}

static void
FillTriangle(VERTEX *Vertices, float Z, float Rhw, DWORD Diffuse, DWORD Specular)
{
    static const float Corners[3][2] = {{0, 0}, {4 * TARGET_SIZE, 0}, {0, 4 * TARGET_SIZE}};
    int Index;

    ZeroMemory(Vertices, 3 * sizeof(*Vertices));
    for (Index = 0; Index < 3; Index++)
    {
        Vertices[Index].X = Corners[Index][0];
        Vertices[Index].Y = Corners[Index][1];
        Vertices[Index].Z = Z;
        Vertices[Index].Rhw = Rhw;
        Vertices[Index].Diffuse = Diffuse;
        Vertices[Index].Specular = Specular;
    }
}

static void
TestShading(void)
{
    VERTEX Vertices[3];
    DWORD Color;

    FillTriangle(Vertices, 0.5f, 1.0f, 0xFF0000FF, 0);
    Vertices[0].Diffuse = 0xFFFF0000;
    State(D3DRS_SHADEMODE, D3DSHADE_FLAT);
    Color = DrawTriangle(Vertices);
    ok(Near(Color, 0xFF0000), "Flat shading takes the first vertex: %#lx\n", Color);
    State(D3DRS_SHADEMODE, D3DSHADE_GOURAUD);

    FillTriangle(Vertices, 0.5f, 1.0f, 0xFF400000, 0xFF004000);
    Color = DrawTriangle(Vertices);
    ok(Near(Color, 0x400000), "The specular color is off by default: %#lx\n", Color);
    State(D3DRS_SPECULARENABLE, TRUE);
    Color = DrawTriangle(Vertices);
    ok(Near(Color, 0x404000), "The specular color is added: %#lx\n", Color);
    State(D3DRS_SPECULARENABLE, FALSE);
}

static void
TestStages(void)
{
    static const struct { D3DTEXTUREOP Operation; DWORD First, Second, Expected; } Cases[] =
    {
        {D3DTOP_SELECTARG1, 0xFF204060, 0xFF806040, 0x204060},
        {D3DTOP_SELECTARG2, 0xFF204060, 0xFF806040, 0x806040},
        {D3DTOP_MODULATE, 0xFF204060, 0xFF806040, 0x101818},
        {D3DTOP_MODULATE2X, 0xFF204060, 0xFF806040, 0x203030},
        {D3DTOP_MODULATE4X, 0xFF204060, 0xFF806040, 0x406060},
        {D3DTOP_ADD, 0xFF204060, 0xFF806040, 0xA0A0A0},
        {D3DTOP_ADD, 0xFFC0C0C0, 0xFF808080, 0xFFFFFF},
        {D3DTOP_ADDSIGNED, 0xFF204060, 0xFF806040, 0x202020},
        {D3DTOP_ADDSIGNED2X, 0xFF404060, 0xFF806060, 0x804080},
        {D3DTOP_SUBTRACT, 0xFF806040, 0xFF204060, 0x602000},
        {D3DTOP_ADDSMOOTH, 0xFF204060, 0xFF806040, 0x908888},
        {D3DTOP_DOTPRODUCT3, 0xFFFF8080, 0xFFFF8080, 0xFFFFFF},
        {D3DTOP_DOTPRODUCT3, 0xFFFF8080, 0xFF008080, 0x000000},
    };
    IDirect3DTexture9 *Texture = NULL;
    D3DLOCKED_RECT Locked;
    VERTEX Vertices[3];
    HRESULT Result;
    DWORD Color, Index;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        FillTriangle(Vertices, 0.5f, 1.0f, Cases[Index].First, 0);
        State(D3DRS_TEXTUREFACTOR, Cases[Index].Second);
        Stage(0, D3DTSS_COLOROP, Cases[Index].Operation);
        Stage(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
        Stage(0, D3DTSS_COLORARG2, D3DTA_TFACTOR);
        Color = DrawTriangle(Vertices);
        ok(Near(Color, Cases[Index].Expected), "Operation %u, case %lu: %#lx, not %#lx\n",
           Cases[Index].Operation, Index, Color, Cases[Index].Expected);
    }

    FillTriangle(Vertices, 0.5f, 1.0f, 0xFF204060, 0);
    Stage(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
    Stage(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    Stage(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
    Color = DrawTriangle(Vertices);
    ok(Near(Color, 0x204060), "A modulated missing texture: %#lx\n", Color);

    Result = IDirect3DDevice9_CreateTexture(Device, 1, 1, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &Texture, NULL);
    ok(Result == D3D_OK, "CreateTexture: %#lx\n", Result);
    if (SUCCEEDED(Result))
    {
        Result = IDirect3DTexture9_LockRect(Texture, 0, &Locked, NULL, 0);
        ok(Result == D3D_OK, "LockRect: %#lx\n", Result);
        *(DWORD *)Locked.pBits = 0x80FF8000;
        IDirect3DTexture9_UnlockRect(Texture, 0);
        IDirect3DDevice9_SetTexture(Device, 0, (IDirect3DBaseTexture9 *)Texture);
        Stage(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
        Color = DrawTriangle(Vertices);
        ok(Near(Color, 0xFF8000), "A texture: %#lx\n", Color);
        Stage(0, D3DTSS_COLORARG1, D3DTA_TEXTURE | D3DTA_COMPLEMENT);
        Color = DrawTriangle(Vertices);
        ok(Near(Color, 0x007FFF), "The complement of a texture: %#lx\n", Color);
        Stage(0, D3DTSS_COLORARG1, D3DTA_TEXTURE | D3DTA_ALPHAREPLICATE);
        Color = DrawTriangle(Vertices);
        ok(Near(Color, 0x808080), "The alpha of a texture: %#lx\n", Color);
        Stage(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
        Stage(0, D3DTSS_COLOROP, D3DTOP_BLENDTEXTUREALPHA);
        Color = DrawTriangle(Vertices);
        ok(Near(Color, 0x906030), "A blend by the texture alpha: %#lx\n", Color);
        IDirect3DDevice9_SetTexture(Device, 0, NULL);
        ok(IDirect3DTexture9_Release(Texture) == 0, "The texture is still referenced\n");
    }
    Stage(0, D3DTSS_COLOROP, D3DTOP_SELECTARG2);
}

static void
TestFog(void)
{
    static const struct { DWORD Mode; float Start, End, Density, Z; DWORD Expected; } Cases[] =
    {
        {D3DFOG_LINEAR, 0.0f, 1.0f, 0.0f, 0.5f, 0x800080},
        {D3DFOG_LINEAR, 0.0f, 1.0f, 0.0f, 0.0f, 0xFF0000},
        {D3DFOG_LINEAR, 0.0f, 0.5f, 0.0f, 0.75f, 0x0000FF},
        {D3DFOG_LINEAR, 0.75f, 1.0f, 0.0f, 0.5f, 0xFF0000},
        {D3DFOG_EXP, 0.0f, 0.0f, 1.0f, 0.5f, 0x9B0064},
        {D3DFOG_EXP2, 0.0f, 0.0f, 1.0f, 0.5f, 0xC70038},
    };
    VERTEX Vertices[3];
    DWORD Color, Index;

    State(D3DRS_FOGENABLE, TRUE);
    State(D3DRS_FOGCOLOR, 0xFF0000FF);

    FillTriangle(Vertices, 0.5f, 1.0f, 0xFFFF0000, 0x40000000);
    Color = DrawTriangle(Vertices);
    ok(Near(Color, 0x4000BF), "Fog from the specular alpha: %#lx\n", Color);

    if (Caps.RasterCaps & D3DPRASTERCAPS_FOGTABLE)
    {
        for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
        {
            FillTriangle(Vertices, Cases[Index].Z, 1.0f, 0xFFFF0000, 0xFF000000);
            State(D3DRS_FOGTABLEMODE, Cases[Index].Mode);
            State(D3DRS_FOGSTART, *(const DWORD *)&Cases[Index].Start);
            State(D3DRS_FOGEND, *(const DWORD *)&Cases[Index].End);
            State(D3DRS_FOGDENSITY, *(const DWORD *)&Cases[Index].Density);
            Color = DrawTriangle(Vertices);
            ok(Near(Color, Cases[Index].Expected), "Fog case %lu: %#lx, not %#lx\n",
               Index, Color, Cases[Index].Expected);
        }
        State(D3DRS_FOGTABLEMODE, D3DFOG_NONE);
    }
    State(D3DRS_FOGENABLE, FALSE);
}

static void
TestLights(void)
{
    static const LIT_VERTEX Vertices[3] = {{-1, 1, 0.5f, 0, 0, -1}, {7, 1, 0.5f, 0, 0, -1}, {-1, -7, 0.5f, 0, 0, -1}};
    D3DMATERIAL9 Material;
    D3DLIGHT9 Light;
    HRESULT Result;
    BOOL Enabled;
    DWORD Color;

    Result = IDirect3DDevice9_GetLight(Device, 5, &Light);
    ok(Result == D3DERR_INVALIDCALL, "GetLight of an unset light: %#lx\n", Result);
    Result = IDirect3DDevice9_GetLightEnable(Device, 5, &Enabled);
    ok(Result == D3DERR_INVALIDCALL, "GetLightEnable of an unset light: %#lx\n", Result);

    Result = IDirect3DDevice9_LightEnable(Device, 5, TRUE);
    ok(Result == D3D_OK, "LightEnable: %#lx\n", Result);
    Result = IDirect3DDevice9_GetLightEnable(Device, 5, &Enabled);
    ok(Result == D3D_OK && Enabled == 128, "GetLightEnable: %#lx, %d\n", Result, Enabled);
    ZeroMemory(&Light, sizeof(Light));
    Result = IDirect3DDevice9_GetLight(Device, 5, &Light);
    ok(Result == D3D_OK, "GetLight: %#lx\n", Result);
    ok(Light.Type == D3DLIGHT_DIRECTIONAL, "The default light has type %u\n", Light.Type);
    ok(Light.Diffuse.r == 1.0f && Light.Diffuse.a == 0.0f, "Its color is %f, alpha %f\n", Light.Diffuse.r, Light.Diffuse.a);
    ok(Light.Direction.z == 1.0f, "It shines along %f\n", Light.Direction.z);

    ZeroMemory(&Material, sizeof(Material));
    Material.Diffuse.r = 1.0f;
    IDirect3DDevice9_SetMaterial(Device, &Material);
    State(D3DRS_LIGHTING, TRUE);
    IDirect3DDevice9_SetFVF(Device, LIT_FVF);
    IDirect3DDevice9_Clear(Device, 0, NULL, D3DCLEAR_TARGET, 0xFF123456, 1.0f, 0);
    IDirect3DDevice9_BeginScene(Device);
    Stage(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    Stage(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
    Result = IDirect3DDevice9_DrawPrimitiveUP(Device, D3DPT_TRIANGLELIST, 1, Vertices, sizeof(*Vertices));
    ok(Result == D3D_OK, "DrawPrimitiveUP: %#lx\n", Result);
    IDirect3DDevice9_EndScene(Device);
    Color = Pixel(8, 8);
    ok(Near(Color, 0xFF0000), "The default light: %#lx\n", Color);

    ZeroMemory(&Light, sizeof(Light));
    Result = IDirect3DDevice9_SetLight(Device, 6, &Light);
    ok(Result == D3D_OK, "SetLight without a type: %#lx\n", Result);
    Light.Type = D3DLIGHT_POINT;
    Light.Range = -1.0f;
    Result = IDirect3DDevice9_SetLight(Device, 6, &Light);
    ok(Result == D3D_OK, "SetLight with a negative range: %#lx\n", Result);

    IDirect3DDevice9_LightEnable(Device, 5, FALSE);
    State(D3DRS_LIGHTING, FALSE);
}

static void
TestCreation(void)
{
    static const struct { UINT Width, Height, Levels; DWORD Usage; D3DFORMAT Format; D3DPOOL Pool; HRESULT Expected; } Cases[] =
    {
        {0, 16, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, D3DERR_INVALIDCALL},
        {16, 0, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, D3DERR_INVALIDCALL},
        {16, 16, 6, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, D3DERR_INVALIDCALL},
        {16, 16, 5, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, D3D_OK},
        {16, 16, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, D3DERR_INVALIDCALL},
        {16, 16, 1, D3DUSAGE_DYNAMIC, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, D3DERR_INVALIDCALL},
        {16, 16, 1, D3DUSAGE_WRITEONLY, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, D3DERR_INVALIDCALL},
        {16, 16, 2, D3DUSAGE_AUTOGENMIPMAP, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, D3DERR_INVALIDCALL},
        {5, 5, 1, 0, D3DFMT_DXT1, D3DPOOL_DEFAULT, D3DERR_INVALIDCALL},
        {2, 2, 1, 0, D3DFMT_DXT1, D3DPOOL_DEFAULT, D3DERR_INVALIDCALL},
        {4, 4, 3, 0, D3DFMT_DXT1, D3DPOOL_DEFAULT, D3D_OK},
        {16, 16, 1, 0, D3DFMT_UNKNOWN, D3DPOOL_MANAGED, D3DERR_INVALIDCALL},
    };
    IDirect3DVolumeTexture9 *Volume;
    IDirect3DVertexBuffer9 *Vertices;
    IDirect3DTexture9 *Texture;
    IDirect3DSurface9 *Surface;
    HRESULT Result;
    DWORD Index;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        Texture = NULL;
        Result = IDirect3DDevice9_CreateTexture(Device, Cases[Index].Width, Cases[Index].Height, Cases[Index].Levels,
                                                Cases[Index].Usage, Cases[Index].Format, Cases[Index].Pool, &Texture, NULL);
        ok(Result == Cases[Index].Expected, "Texture %lu: %#lx, not %#lx\n", Index, Result, Cases[Index].Expected);
        if (SUCCEEDED(Result))
            IDirect3DTexture9_Release(Texture);
    }

    Texture = NULL;
    Result = IDirect3DDevice9_CreateTexture(Device, Caps.MaxTextureWidth + 1, 1, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &Texture, NULL);
    ok(Result == D3DERR_INVALIDCALL, "A texture wider than the limit: %#lx\n", Result);
    if (SUCCEEDED(Result))
        IDirect3DTexture9_Release(Texture);
    Volume = NULL;
    Result = IDirect3DDevice9_CreateVolumeTexture(Device, Caps.MaxVolumeExtent + 1, 1, 1, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &Volume, NULL);
    ok(Result == D3DERR_INVALIDCALL, "A volume wider than the limit: %#lx\n", Result);
    if (SUCCEEDED(Result))
        IDirect3DVolumeTexture9_Release(Volume);
    Vertices = NULL;
    Result = IDirect3DDevice9_CreateVertexBuffer(Device, 0, 0, 0, D3DPOOL_DEFAULT, &Vertices, NULL);
    ok(Result == D3DERR_INVALIDCALL, "An empty vertex buffer: %#lx\n", Result);
    Result = IDirect3DDevice9_CreateVertexBuffer(Device, 16, D3DUSAGE_DYNAMIC, 0, D3DPOOL_MANAGED, &Vertices, NULL);
    ok(Result == D3DERR_INVALIDCALL, "A dynamic managed vertex buffer: %#lx\n", Result);
    Surface = NULL;
    Result = IDirect3DDevice9_CreateOffscreenPlainSurface(Device, 16, 16, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &Surface, NULL);
    ok(Result == D3DERR_INVALIDCALL, "A managed plain surface: %#lx\n", Result);
}

static void
TestCopies(void)
{
    IDirect3DSurface9 *Multisampled = NULL, *Small = NULL, *Plain = NULL, *Other = NULL;
    static const RECT Outside = {0, 0, TARGET_SIZE + 1, 4}, Empty = {4, 4, 4, 8}, Quarter = {0, 0, 16, 16};
    HRESULT Result;
    DWORD Color;

    Result = IDirect3DDevice9_CreateOffscreenPlainSurface(Device, 16, 16, D3DFMT_X8R8G8B8, D3DPOOL_SYSTEMMEM, &Small, NULL);
    ok(Result == D3D_OK, "A small readback surface: %#lx\n", Result);
    Result = IDirect3DDevice9_CreateOffscreenPlainSurface(Device, 16, 16, D3DFMT_X8R8G8B8, D3DPOOL_DEFAULT, &Plain, NULL);
    ok(Result == D3D_OK, "A plain surface: %#lx\n", Result);
    Result = IDirect3DDevice9_CreateRenderTarget(Device, TARGET_SIZE, TARGET_SIZE, D3DFMT_X8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &Other, NULL);
    ok(Result == D3D_OK, "Another target: %#lx\n", Result);
    if (Small == NULL || Plain == NULL || Other == NULL)
        goto Cleanup;

    Result = IDirect3DDevice9_GetRenderTargetData(Device, Target, Small);
    ok(Result == D3DERR_INVALIDCALL, "Reading into a smaller surface: %#lx\n", Result);
    Result = IDirect3DDevice9_GetRenderTargetData(Device, Target, Plain);
    ok(Result == D3DERR_INVALIDCALL, "Reading into video memory: %#lx\n", Result);
    if (SUCCEEDED(IDirect3DDevice9_CreateRenderTarget(Device, TARGET_SIZE, TARGET_SIZE, D3DFMT_X8R8G8B8, D3DMULTISAMPLE_4_SAMPLES, 0, FALSE, &Multisampled, NULL)))
    {
        Result = IDirect3DDevice9_GetRenderTargetData(Device, Multisampled, Readback);
        ok(Result == D3DERR_INVALIDCALL, "Reading a multisampled target: %#lx\n", Result);
        Result = IDirect3DDevice9_ColorFill(Device, Multisampled, NULL, 0xFF00FF00);
        ok(Result == D3D_OK, "Filling a multisampled target: %#lx\n", Result);
        Result = IDirect3DDevice9_StretchRect(Device, Multisampled, NULL, Target, NULL, D3DTEXF_NONE);
        ok(Result == D3D_OK, "Resolving: %#lx\n", Result);
        Color = Pixel(8, 8);
        ok(Near(Color, 0x00FF00), "The resolved color: %#lx\n", Color);
    }

    Result = IDirect3DDevice9_ColorFill(Device, Other, NULL, 0xFFFF0000);
    ok(Result == D3D_OK, "ColorFill: %#lx\n", Result);
    Result = IDirect3DDevice9_ColorFill(Device, Other, &Quarter, 0xFF0000FF);
    ok(Result == D3D_OK, "ColorFill of a part: %#lx\n", Result);
    Result = IDirect3DDevice9_ColorFill(Device, Small, NULL, 0);
    ok(Result == D3DERR_INVALIDCALL, "ColorFill of system memory: %#lx\n", Result);
    Result = IDirect3DDevice9_StretchRect(Device, Other, NULL, Target, NULL, D3DTEXF_NONE);
    ok(Result == D3D_OK, "StretchRect: %#lx\n", Result);
    Color = Pixel(8, 8);
    ok(Near(Color, 0x0000FF), "The filled part: %#lx\n", Color);
    Color = Pixel(24, 24);
    ok(Near(Color, 0xFF0000), "The rest: %#lx\n", Color);
    Result = IDirect3DDevice9_StretchRect(Device, Other, &Quarter, Target, NULL, D3DTEXF_POINT);
    ok(Result == D3D_OK, "StretchRect that enlarges: %#lx\n", Result);
    Color = Pixel(60, 60);
    ok(Near(Color, 0x0000FF), "The enlarged part: %#lx\n", Color);
    Result = IDirect3DDevice9_StretchRect(Device, Other, &Outside, Target, NULL, D3DTEXF_NONE);
    ok(Result == D3DERR_INVALIDCALL, "StretchRect from outside the source: %#lx\n", Result);
    Result = IDirect3DDevice9_StretchRect(Device, Other, &Empty, Target, NULL, D3DTEXF_NONE);
    ok(Result == D3DERR_INVALIDCALL, "StretchRect of nothing: %#lx\n", Result);
    Result = IDirect3DDevice9_StretchRect(Device, Other, NULL, Other, NULL, D3DTEXF_NONE);
    ok(Result == D3DERR_INVALIDCALL, "StretchRect onto itself: %#lx\n", Result);
    Result = IDirect3DDevice9_StretchRect(Device, Target, NULL, Plain, NULL, D3DTEXF_NONE);
    ok(Result == D3DERR_INVALIDCALL, "StretchRect into a plain surface: %#lx\n", Result);
    Result = IDirect3DDevice9_UpdateSurface(Device, Readback, NULL, Small, NULL);
    ok(Result == D3DERR_INVALIDCALL, "UpdateSurface into system memory: %#lx\n", Result);

Cleanup:
    if (Multisampled) IDirect3DSurface9_Release(Multisampled);
    if (Other) IDirect3DSurface9_Release(Other);
    if (Plain) IDirect3DSurface9_Release(Plain);
    if (Small) IDirect3DSurface9_Release(Small);
}

static void
TestStateBlocks(void)
{
    IDirect3DStateBlock9 *Block = NULL;
    HRESULT Result;
    DWORD Value;

    State(D3DRS_ALPHAREF, 1);
    Result = IDirect3DDevice9_BeginStateBlock(Device);
    ok(Result == D3D_OK, "BeginStateBlock: %#lx\n", Result);
    Result = IDirect3DDevice9_BeginStateBlock(Device);
    ok(Result == D3DERR_INVALIDCALL, "BeginStateBlock twice: %#lx\n", Result);
    State(D3DRS_ALPHAREF, 2);
    IDirect3DDevice9_GetRenderState(Device, D3DRS_ALPHAREF, &Value);
    ok(Value == 1, "A recorded state reached the device: %lu\n", Value);
    Result = IDirect3DDevice9_EndStateBlock(Device, &Block);
    ok(Result == D3D_OK, "EndStateBlock: %#lx\n", Result);
    if (SUCCEEDED(Result))
    {
        IDirect3DStateBlock9_Apply(Block);
        IDirect3DDevice9_GetRenderState(Device, D3DRS_ALPHAREF, &Value);
        ok(Value == 2, "The applied state is %lu\n", Value);
        State(D3DRS_ALPHAREF, 3);
        IDirect3DStateBlock9_Capture(Block);
        State(D3DRS_ALPHAREF, 4);
        IDirect3DStateBlock9_Apply(Block);
        IDirect3DDevice9_GetRenderState(Device, D3DRS_ALPHAREF, &Value);
        ok(Value == 3, "The captured state is %lu\n", Value);
        IDirect3DStateBlock9_Release(Block);
    }
    Block = NULL;
    Result = IDirect3DDevice9_EndStateBlock(Device, &Block);
    ok(Result == D3DERR_INVALIDCALL, "EndStateBlock without a beginning: %#lx\n", Result);
}

static void
TestCalls(void)
{
    float Constants[8] = {0};
    IDirect3DQuery9 *Query = NULL;
    D3DVIEWPORT9 Viewport;
    HRESULT Result;
    UINT Frequency;
    DWORD Data;

    Result = IDirect3DDevice9_EndScene(Device);
    ok(Result == D3DERR_INVALIDCALL, "EndScene without a scene: %#lx\n", Result);
    IDirect3DDevice9_BeginScene(Device);
    Result = IDirect3DDevice9_BeginScene(Device);
    ok(Result == D3DERR_INVALIDCALL, "BeginScene twice: %#lx\n", Result);
    IDirect3DDevice9_EndScene(Device);

    Result = IDirect3DDevice9_SetRenderTarget(Device, 0, NULL);
    ok(Result == D3DERR_INVALIDCALL, "No first render target: %#lx\n", Result);
    Viewport.X = Viewport.Y = 4;
    Viewport.Width = Viewport.Height = 8;
    Viewport.MinZ = 0.0f;
    Viewport.MaxZ = 1.0f;
    IDirect3DDevice9_SetViewport(Device, &Viewport);
    IDirect3DDevice9_SetRenderTarget(Device, 0, Target);
    IDirect3DDevice9_GetViewport(Device, &Viewport);
    ok(Viewport.X == 0 && Viewport.Width == TARGET_SIZE, "A new target leaves the viewport at %lu, %lu wide\n", Viewport.X, Viewport.Width);

    Result = IDirect3DDevice9_SetStreamSourceFreq(Device, 0, D3DSTREAMSOURCE_INSTANCEDATA | 1);
    ok(Result == D3DERR_INVALIDCALL, "Instance data in the first stream: %#lx\n", Result);
    Result = IDirect3DDevice9_SetStreamSourceFreq(Device, 1, D3DSTREAMSOURCE_INSTANCEDATA | D3DSTREAMSOURCE_INDEXEDDATA | 1);
    ok(Result == D3DERR_INVALIDCALL, "Both kinds of data: %#lx\n", Result);
    Result = IDirect3DDevice9_SetStreamSourceFreq(Device, 1, 0);
    ok(Result == D3DERR_INVALIDCALL, "A frequency of zero: %#lx\n", Result);
    IDirect3DDevice9_GetStreamSourceFreq(Device, 1, &Frequency);
    ok(Frequency == 1, "The frequency is %#x\n", Frequency);

    Result = IDirect3DDevice9_SetPixelShaderConstantF(Device, 224, Constants, 1);
    ok(Result == D3DERR_INVALIDCALL, "A pixel constant past the end: %#lx\n", Result);
    Result = IDirect3DDevice9_SetVertexShaderConstantF(Device, Caps.MaxVertexShaderConst - 1, Constants, 2);
    ok(Result == D3DERR_INVALIDCALL, "Vertex constants across the end: %#lx\n", Result);
    Result = IDirect3DDevice9_SetVertexShaderConstantI(Device, 16, (int *)Constants, 1);
    ok(Result == D3D_OK, "An integer constant past the end: %#lx\n", Result);

    Result = IDirect3DDevice9_CreateQuery(Device, D3DQUERYTYPE_EVENT, &Query);
    ok(Result == D3D_OK, "CreateQuery: %#lx\n", Result);
    if (SUCCEEDED(Result))
    {
        ok(IDirect3DQuery9_GetDataSize(Query) == sizeof(BOOL), "An event has %lu bytes\n", IDirect3DQuery9_GetDataSize(Query));
        Result = IDirect3DQuery9_GetData(Query, &Data, sizeof(Data), 0);
        ok(Result == S_OK, "An event never issued: %#lx\n", Result);
        Result = IDirect3DQuery9_Issue(Query, D3DISSUE_BEGIN);
        ok(Result == D3D_OK, "An event that begins: %#lx\n", Result);
        IDirect3DQuery9_Release(Query);
    }
    Result = IDirect3DDevice9_CreateQuery(Device, (D3DQUERYTYPE)200, NULL);
    ok(Result == D3DERR_NOTAVAILABLE, "An unknown query: %#lx\n", Result);
}

static void
TestViewportAfterTarget(void)
{
    static const struct { float X, Y, Z; DWORD Diffuse; } Vertices[3] =
    {
        {-1.0f, 1.0f, 0.5f, 0xFF00FF00}, {3.0f, 1.0f, 0.5f, 0xFF00FF00}, {-1.0f, -3.0f, 0.5f, 0xFF00FF00},
    };
    D3DVIEWPORT9 Viewport = {4, 6, 4, 4, 0.0f, 1.0f};
    IDirect3DSurface9 *Other = NULL;
    HRESULT Result;
    DWORD Color;

    Result = IDirect3DDevice9_CreateRenderTarget(Device, TARGET_SIZE, TARGET_SIZE, D3DFMT_X8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &Other, NULL);
    ok(Result == D3D_OK, "CreateRenderTarget: %#lx\n", Result);
    if (FAILED(Result))
        return;
    IDirect3DDevice9_SetRenderTarget(Device, 0, Target);
    IDirect3DDevice9_Clear(Device, 0, NULL, D3DCLEAR_TARGET, 0xFF0000FF, 1.0f, 0);
    IDirect3DDevice9_SetRenderTarget(Device, 0, Other);
    IDirect3DDevice9_Clear(Device, 0, NULL, D3DCLEAR_TARGET, 0xFF0000FF, 1.0f, 0);

    IDirect3DDevice9_SetRenderTarget(Device, 0, Target);
    Result = IDirect3DDevice9_SetViewport(Device, &Viewport);
    ok(Result == D3D_OK, "SetViewport: %#lx\n", Result);
    IDirect3DDevice9_SetFVF(Device, D3DFVF_XYZ | D3DFVF_DIFFUSE);
    IDirect3DDevice9_BeginScene(Device);
    Result = IDirect3DDevice9_DrawPrimitiveUP(Device, D3DPT_TRIANGLELIST, 1, Vertices, sizeof(*Vertices));
    ok(Result == D3D_OK, "DrawPrimitiveUP: %#lx\n", Result);
    IDirect3DDevice9_EndScene(Device);
    Color = Pixel(1, 1);
    ok(Near(Color, 0x0000FF), "The corner of the target is %#lx\n", Color);
    Color = Pixel(5, 7);
    ok(Near(Color, 0x00FF00), "The first pixels of the viewport are %#lx\n", Color);
    Color = Pixel(7, 9);
    ok(Near(Color, 0x00FF00), "The last pixels of the viewport are %#lx\n", Color);
    Color = Pixel(9, 11);
    ok(Near(Color, 0x0000FF), "Past the viewport is %#lx\n", Color);

    Viewport.X = Viewport.Y = 0;
    Viewport.Width = Viewport.Height = TARGET_SIZE;
    IDirect3DDevice9_SetViewport(Device, &Viewport);
    IDirect3DSurface9_Release(Other);
}

static void
TestLocks(void)
{
    static const RECT Unaligned = {1, 1, 6, 6}, Block = {4, 4, 8, 8}, Outside = {0, 0, 20, 20}, Reversed = {8, 8, 4, 4};
    IDirect3DTexture9 *Texture = NULL;
    D3DLOCKED_RECT First, Second;
    HRESULT Result;

    Result = IDirect3DDevice9_CreateTexture(Device, 16, 16, 1, 0, D3DFMT_DXT1, D3DPOOL_MANAGED, &Texture, NULL);
    ok(Result == D3D_OK, "CreateTexture: %#lx\n", Result);
    if (FAILED(Result))
        return;
    Result = IDirect3DTexture9_LockRect(Texture, 0, &First, NULL, 0);
    ok(Result == D3D_OK && First.Pitch == 32, "LockRect: %#lx, pitch %d\n", Result, First.Pitch);
    Result = IDirect3DTexture9_LockRect(Texture, 0, &Second, NULL, 0);
    ok(Result == D3DERR_INVALIDCALL, "LockRect twice: %#lx\n", Result);
    IDirect3DTexture9_UnlockRect(Texture, 0);
    Result = IDirect3DTexture9_LockRect(Texture, 0, &Second, &Block, 0);
    ok(Result == D3D_OK, "LockRect of a block: %#lx\n", Result);
    ok((BYTE *)Second.pBits - (BYTE *)First.pBits == 32 + 8, "The block is at %d\n", (int)((BYTE *)Second.pBits - (BYTE *)First.pBits));
    IDirect3DTexture9_UnlockRect(Texture, 0);
    Result = IDirect3DTexture9_LockRect(Texture, 0, &Second, &Outside, 0);
    ok(Result == D3D_OK, "LockRect outside: %#lx\n", Result);
    if (SUCCEEDED(Result)) IDirect3DTexture9_UnlockRect(Texture, 0);
    Result = IDirect3DTexture9_LockRect(Texture, 0, &Second, &Reversed, 0);
    ok(Result == D3D_OK, "LockRect of a reversed rectangle: %#lx\n", Result);
    if (SUCCEEDED(Result)) IDirect3DTexture9_UnlockRect(Texture, 0);
    Result = IDirect3DTexture9_LockRect(Texture, 0, &Second, &Unaligned, 0);
    ok(Result == D3D_OK, "LockRect between blocks: %#lx\n", Result);
    if (SUCCEEDED(Result)) IDirect3DTexture9_UnlockRect(Texture, 0);
    Result = IDirect3DTexture9_UnlockRect(Texture, 0);
    ok(Result == D3D_OK, "UnlockRect of an unlocked texture: %#lx\n", Result);
    IDirect3DTexture9_Release(Texture);
}

#define REFUSED(Call) \
    do { \
        HRESULT Refusal = (Call); \
        ok(Refusal == D3DERR_INVALIDCALL, "%s before a reset: %#lx\n", #Call, Refusal); \
    } while (0)

typedef struct
{
    IDirect3DTexture9 *Textures[3];
    IDirect3DCubeTexture9 *Cube;
    IDirect3DVolumeTexture9 *Volume;
    IDirect3DSurface9 *Plain, *Level;
    IDirect3DVertexBuffer9 *Vertices[2];
    IDirect3DIndexBuffer9 *Indices;
} KEPT_RESOURCES;

static void
CreateKept(KEPT_RESOURCES *Kept)
{
    static const D3DPOOL Pools[] = {D3DPOOL_MANAGED, D3DPOOL_SYSTEMMEM, D3DPOOL_SCRATCH};
    HRESULT Result;
    UINT Index;

    ZeroMemory(Kept, sizeof(*Kept));
    for (Index = 0; Index < ARRAYSIZE(Pools); ++Index)
    {
        Result = IDirect3DDevice9_CreateTexture(Device, 16, 16, 1, 0, D3DFMT_X8R8G8B8, Pools[Index], &Kept->Textures[Index], NULL);
        ok(Result == D3D_OK, "CreateTexture in pool %u: %#lx\n", Pools[Index], Result);
    }
    Result = IDirect3DDevice9_CreateCubeTexture(Device, 16, 1, 0, D3DFMT_X8R8G8B8, D3DPOOL_MANAGED, &Kept->Cube, NULL);
    ok(Result == D3D_OK, "CreateCubeTexture: %#lx\n", Result);
    Result = IDirect3DDevice9_CreateVolumeTexture(Device, 4, 4, 4, 1, 0, D3DFMT_X8R8G8B8, D3DPOOL_MANAGED, &Kept->Volume, NULL);
    ok(Result == D3D_OK, "CreateVolumeTexture: %#lx\n", Result);
    Result = IDirect3DDevice9_CreateOffscreenPlainSurface(Device, 16, 16, D3DFMT_X8R8G8B8, D3DPOOL_SYSTEMMEM, &Kept->Plain, NULL);
    ok(Result == D3D_OK, "CreateOffscreenPlainSurface: %#lx\n", Result);
    Result = IDirect3DTexture9_GetSurfaceLevel(Kept->Textures[0], 0, &Kept->Level);
    ok(Result == D3D_OK, "GetSurfaceLevel: %#lx\n", Result);
    for (Index = 0; Index < ARRAYSIZE(Kept->Vertices); ++Index)
    {
        Result = IDirect3DDevice9_CreateVertexBuffer(Device, 64, 0, 0, Pools[Index], &Kept->Vertices[Index], NULL);
        ok(Result == D3D_OK, "CreateVertexBuffer in pool %u: %#lx\n", Pools[Index], Result);
    }
    Result = IDirect3DDevice9_CreateIndexBuffer(Device, 64, 0, D3DFMT_INDEX16, D3DPOOL_MANAGED, &Kept->Indices, NULL);
    ok(Result == D3D_OK, "CreateIndexBuffer: %#lx\n", Result);
}

#define EXPECT_LOCK(Lock, Unlock) \
    do { \
        HRESULT Answer; \
        Locked.pBits = Box.pBits = Data = Untouched; \
        Answer = (Lock); \
        ok(Answer == Expected, "%s: %#lx, expected %#lx\n", #Lock, Answer, Expected); \
        if (SUCCEEDED(Answer)) \
            (void)(Unlock); \
        else \
            ok(Locked.pBits == Untouched && Box.pBits == Untouched && Data == Untouched, "%s wrote an answer\n", #Lock); \
    } while (0)

static void
TestKeptLocks(KEPT_RESOURCES *Kept, HRESULT Expected)
{
    void *Untouched = &Expected, *Data;
    D3DLOCKED_RECT Locked = {0};
    D3DLOCKED_BOX Box = {0};
    HRESULT Result;
    UINT Index;
    HDC Dc;

    for (Index = 0; Index < ARRAYSIZE(Kept->Textures); ++Index)
        EXPECT_LOCK(IDirect3DTexture9_LockRect(Kept->Textures[Index], 0, &Locked, NULL, 0),
                    IDirect3DTexture9_UnlockRect(Kept->Textures[Index], 0));
    EXPECT_LOCK(IDirect3DTexture9_LockRect(Kept->Textures[0], 0, &Locked, NULL, D3DLOCK_READONLY),
                IDirect3DTexture9_UnlockRect(Kept->Textures[0], 0));
    EXPECT_LOCK(IDirect3DCubeTexture9_LockRect(Kept->Cube, D3DCUBEMAP_FACE_POSITIVE_X, 0, &Locked, NULL, 0),
                IDirect3DCubeTexture9_UnlockRect(Kept->Cube, D3DCUBEMAP_FACE_POSITIVE_X, 0));
    EXPECT_LOCK(IDirect3DVolumeTexture9_LockBox(Kept->Volume, 0, &Box, NULL, 0), IDirect3DVolumeTexture9_UnlockBox(Kept->Volume, 0));
    EXPECT_LOCK(IDirect3DSurface9_LockRect(Kept->Plain, &Locked, NULL, 0), IDirect3DSurface9_UnlockRect(Kept->Plain));
    EXPECT_LOCK(IDirect3DSurface9_LockRect(Kept->Level, &Locked, NULL, 0), IDirect3DSurface9_UnlockRect(Kept->Level));
    for (Index = 0; Index < ARRAYSIZE(Kept->Vertices); ++Index)
        EXPECT_LOCK(IDirect3DVertexBuffer9_Lock(Kept->Vertices[Index], 0, 0, &Data, 0),
                    IDirect3DVertexBuffer9_Unlock(Kept->Vertices[Index]));
    EXPECT_LOCK(IDirect3DIndexBuffer9_Lock(Kept->Indices, 0, 0, &Data, 0), IDirect3DIndexBuffer9_Unlock(Kept->Indices));

    Result = IDirect3DSurface9_GetDC(Kept->Plain, &Dc);
    ok(Result == Expected, "GetDC: %#lx, expected %#lx\n", Result, Expected);
    if (SUCCEEDED(Result))
        IDirect3DSurface9_ReleaseDC(Kept->Plain, Dc);
    Result = IDirect3DTexture9_AddDirtyRect(Kept->Textures[0], NULL);
    ok(Result == Expected, "AddDirtyRect: %#lx, expected %#lx\n", Result, Expected);
    Result = IDirect3DTexture9_UnlockRect(Kept->Textures[0], 0);
    ok(Result == Expected, "UnlockRect without a lock: %#lx, expected %#lx\n", Result, Expected);
    Result = IDirect3DDevice9_EvictManagedResources(Device);
    ok(Result == Expected, "EvictManagedResources: %#lx, expected %#lx\n", Result, Expected);
}

static void
ReleaseKept(KEPT_RESOURCES *Kept)
{
    UINT Index;

    for (Index = 0; Index < ARRAYSIZE(Kept->Textures); ++Index)
        IDirect3DTexture9_Release(Kept->Textures[Index]);
    for (Index = 0; Index < ARRAYSIZE(Kept->Vertices); ++Index)
        IDirect3DVertexBuffer9_Release(Kept->Vertices[Index]);
    IDirect3DCubeTexture9_Release(Kept->Cube);
    IDirect3DVolumeTexture9_Release(Kept->Volume);
    IDirect3DSurface9_Release(Kept->Plain);
    IDirect3DSurface9_Release(Kept->Level);
    IDirect3DIndexBuffer9_Release(Kept->Indices);
}

static void
TestNotReset(IDirect3DStateBlock9 *Made)
{
    static const D3DVERTEXELEMENT9 Elements[] = {{0, 0, D3DDECLTYPE_FLOAT3, 0, D3DDECLUSAGE_POSITION, 0}, D3DDECL_END()};
    IDirect3DVertexDeclaration9 *Declaration = NULL;
    IDirect3DVolumeTexture9 *Volume = NULL;
    IDirect3DVertexBuffer9 *Vertices = NULL;
    IDirect3DIndexBuffer9 *Indices = NULL;
    IDirect3DCubeTexture9 *Cube = NULL;
    IDirect3DStateBlock9 *Block = NULL;
    IDirect3DTexture9 *Texture = NULL;
    IDirect3DSwapChain9 *Chain = NULL;
    D3DCLIPSTATUS9 Clip = {0};
    D3DRASTER_STATUS Raster;
    D3DDISPLAYMODE Mode;
    IDirect3DSurface9 *Surface = NULL;
    float Values[12] = {0};
    D3DMATERIAL9 Material;
    D3DVIEWPORT9 Viewport;
    D3DMATRIX Matrix;
    D3DLIGHT9 Light;
    D3DCAPS9 Answer;
    BOOL Flag = FALSE;
    DWORD Value;
    RECT Rect = {0, 0, 8, 8};

    ZeroMemory(&Material, sizeof(Material));
    ZeroMemory(&Matrix, sizeof(Matrix));
    ZeroMemory(&Light, sizeof(Light));
    Light.Type = D3DLIGHT_DIRECTIONAL;
    ZeroMemory(&Viewport, sizeof(Viewport));
    Viewport.Width = Viewport.Height = TARGET_SIZE;
    Viewport.MaxZ = 1.0f;
    REFUSED(IDirect3DDevice9_SetRenderState(Device, D3DRS_ALPHAREF, 99));
    REFUSED(IDirect3DDevice9_GetRenderState(Device, D3DRS_ALPHAREF, &Value));
    REFUSED(IDirect3DDevice9_SetTextureStageState(Device, 0, D3DTSS_COLOROP, D3DTOP_ADD));
    REFUSED(IDirect3DDevice9_GetTextureStageState(Device, 0, D3DTSS_COLOROP, &Value));
    REFUSED(IDirect3DDevice9_SetSamplerState(Device, 0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR));
    REFUSED(IDirect3DDevice9_SetTexture(Device, 0, NULL));
    REFUSED(IDirect3DDevice9_SetTransform(Device, D3DTS_VIEW, &Matrix));
    REFUSED(IDirect3DDevice9_MultiplyTransform(Device, D3DTS_VIEW, &Matrix));
    REFUSED(IDirect3DDevice9_GetTransform(Device, D3DTS_VIEW, &Matrix));
    REFUSED(IDirect3DDevice9_SetViewport(Device, &Viewport));
    REFUSED(IDirect3DDevice9_GetViewport(Device, &Viewport));
    REFUSED(IDirect3DDevice9_SetScissorRect(Device, &Rect));
    REFUSED(IDirect3DDevice9_SetLight(Device, 0, &Light));
    REFUSED(IDirect3DDevice9_LightEnable(Device, 0, TRUE));
    REFUSED(IDirect3DDevice9_SetMaterial(Device, &Material));
    REFUSED(IDirect3DDevice9_SetClipPlane(Device, 0, Values));
    REFUSED(IDirect3DDevice9_SetFVF(Device, D3DFVF_XYZ));
    REFUSED(IDirect3DDevice9_SetStreamSource(Device, 0, NULL, 0, 0));
    REFUSED(IDirect3DDevice9_SetStreamSourceFreq(Device, 0, 1));
    REFUSED(IDirect3DDevice9_SetIndices(Device, NULL));
    REFUSED(IDirect3DDevice9_SetVertexShader(Device, NULL));
    REFUSED(IDirect3DDevice9_SetPixelShader(Device, NULL));
    REFUSED(IDirect3DDevice9_SetVertexShaderConstantF(Device, 0, Values, 1));
    REFUSED(IDirect3DDevice9_SetPixelShaderConstantF(Device, 0, Values, 1));
    REFUSED(IDirect3DDevice9_SetVertexShaderConstantB(Device, 0, &Flag, 1));
    REFUSED(IDirect3DDevice9_SetNPatchMode(Device, 0.0f));
    REFUSED(IDirect3DDevice9_SetSoftwareVertexProcessing(Device, TRUE));
    REFUSED(IDirect3DDevice9_Clear(Device, 0, NULL, D3DCLEAR_TARGET, 0, 1.0f, 0));
    REFUSED(IDirect3DDevice9_BeginScene(Device));
    REFUSED(IDirect3DDevice9_DrawPrimitiveUP(Device, D3DPT_TRIANGLELIST, 1, Values, 3 * sizeof(float)));
    REFUSED(IDirect3DDevice9_Present(Device, NULL, NULL, NULL, NULL));
    REFUSED(IDirect3DDevice9_CreateStateBlock(Device, D3DSBT_ALL, &Block));
    REFUSED(IDirect3DDevice9_BeginStateBlock(Device));
    REFUSED(IDirect3DDevice9_EndStateBlock(Device, &Block));
    REFUSED(IDirect3DDevice9_CreateTexture(Device, 16, 16, 1, 0, D3DFMT_X8R8G8B8, D3DPOOL_MANAGED, &Texture, NULL));
    REFUSED(IDirect3DDevice9_CreateVertexBuffer(Device, 64, 0, 0, D3DPOOL_MANAGED, &Vertices, NULL));
    REFUSED(IDirect3DDevice9_CreateVertexDeclaration(Device, Elements, &Declaration));
    REFUSED(IDirect3DDevice9_GetBackBuffer(Device, 0, 0, D3DBACKBUFFER_TYPE_MONO, &Surface));
    REFUSED(IDirect3DDevice9_GetRenderTarget(Device, 0, &Surface));
    REFUSED(IDirect3DDevice9_GetDeviceCaps(Device, &Answer));
    REFUSED(IDirect3DDevice9_ValidateDevice(Device, &Value));
    REFUSED(IDirect3DDevice9_EvictManagedResources(Device));
    REFUSED(IDirect3DDevice9_GetDisplayMode(Device, 0, &Mode));
    REFUSED(IDirect3DDevice9_GetSwapChain(Device, 0, &Chain));
    REFUSED(IDirect3DDevice9_GetRasterStatus(Device, 0, &Raster));
    REFUSED(IDirect3DDevice9_GetDepthStencilSurface(Device, &Surface));
    REFUSED(IDirect3DDevice9_CreateRenderTarget(Device, 16, 16, D3DFMT_X8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &Surface, NULL));
    REFUSED(IDirect3DDevice9_CreateDepthStencilSurface(Device, 16, 16, D3DFMT_D16, D3DMULTISAMPLE_NONE, 0, FALSE, &Surface, NULL));
    REFUSED(IDirect3DDevice9_CreateOffscreenPlainSurface(Device, 16, 16, D3DFMT_X8R8G8B8, D3DPOOL_SYSTEMMEM, &Surface, NULL));
    REFUSED(IDirect3DDevice9_CreateIndexBuffer(Device, 64, 0, D3DFMT_INDEX16, D3DPOOL_MANAGED, &Indices, NULL));
    REFUSED(IDirect3DDevice9_CreateCubeTexture(Device, 16, 1, 0, D3DFMT_X8R8G8B8, D3DPOOL_MANAGED, &Cube, NULL));
    REFUSED(IDirect3DDevice9_CreateVolumeTexture(Device, 4, 4, 4, 1, 0, D3DFMT_X8R8G8B8, D3DPOOL_MANAGED, &Volume, NULL));
    REFUSED(IDirect3DDevice9_DrawPrimitive(Device, D3DPT_TRIANGLELIST, 0, 1));
    REFUSED(IDirect3DDevice9_DrawIndexedPrimitive(Device, D3DPT_TRIANGLELIST, 0, 0, 3, 0, 1));
    REFUSED(IDirect3DDevice9_SetClipStatus(Device, &Clip));
    REFUSED(IDirect3DDevice9_GetClipStatus(Device, &Clip));
    REFUSED(IDirect3DDevice9_CreateQuery(Device, D3DQUERYTYPE_EVENT, NULL));
    REFUSED(IDirect3DStateBlock9_Apply(Made));
    REFUSED(IDirect3DStateBlock9_Capture(Made));
}

static void
TestReset(void)
{
    IDirect3DTexture9 *Texture = NULL;
    IDirect3DStateBlock9 *Block = NULL;
    D3DPRESENT_PARAMETERS Request;
    KEPT_RESOURCES Kept;
    HRESULT Result;
    DWORD Value;

    IDirect3DSurface9_Release(Target);
    Target = NULL;
    CreateKept(&Kept);
    TestKeptLocks(&Kept, D3D_OK);
    Result = IDirect3DDevice9_CreateTexture(Device, 16, 16, 1, 0, D3DFMT_X8R8G8B8, D3DPOOL_DEFAULT, &Texture, NULL);
    ok(Result == D3D_OK, "CreateTexture: %#lx\n", Result);
    Result = IDirect3DDevice9_CreateStateBlock(Device, D3DSBT_PIXELSTATE, &Block);
    ok(Result == D3D_OK, "CreateStateBlock: %#lx\n", Result);
    Request = Parameters;
    Result = IDirect3DDevice9_Reset(Device, &Request);
    ok(Result == D3DERR_INVALIDCALL, "Reset with a texture in video memory: %#lx\n", Result);
    Result = IDirect3DDevice9_TestCooperativeLevel(Device);
    ok(Result == D3DERR_DEVICENOTRESET, "TestCooperativeLevel: %#lx\n", Result);
    if (Texture)
        IDirect3DTexture9_Release(Texture);
    if (Block != NULL)
    {
        TestNotReset(Block);
        TestKeptLocks(&Kept, D3DERR_INVALIDCALL);
        IDirect3DStateBlock9_Release(Block);
    }
    Request = Parameters;
    Result = IDirect3DDevice9_Reset(Device, &Request);
    ok(Result == D3D_OK, "Reset: %#lx\n", Result);
    Result = IDirect3DDevice9_TestCooperativeLevel(Device);
    ok(Result == D3D_OK, "TestCooperativeLevel: %#lx\n", Result);
    IDirect3DDevice9_GetRenderState(Device, D3DRS_ALPHAREF, &Value);
    ok(Value == 0, "Reset kept the alpha reference %lu\n", Value);
    TestKeptLocks(&Kept, D3D_OK);
    ReleaseKept(&Kept);
}

START_TEST(translation)
{
    HRESULT Result;
    HWND Window;

    D3D = Direct3DCreate9(D3D_SDK_VERSION);
    ok(D3D != NULL, "Direct3DCreate9 failed\n");
    if (D3D == NULL)
        return;
    Window = CreateWindowA("static", "d3d9 translation", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 200, 200, NULL, NULL, NULL, NULL);
    ZeroMemory(&Parameters, sizeof(Parameters));
    Parameters.Windowed = TRUE;
    Parameters.SwapEffect = D3DSWAPEFFECT_DISCARD;
    Parameters.BackBufferWidth = Parameters.BackBufferHeight = TARGET_SIZE;
    Parameters.BackBufferFormat = D3DFMT_X8R8G8B8;
    Parameters.hDeviceWindow = Window;
    Result = IDirect3D9_CreateDevice(D3D, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, Window, D3DCREATE_SOFTWARE_VERTEXPROCESSING, &Parameters, &Device);
    if (FAILED(Result))
    {
        skip("No device: %#lx\n", Result);
        goto Cleanup;
    }
    IDirect3DDevice9_GetDeviceCaps(Device, &Caps);
    Result = IDirect3DDevice9_GetRenderTarget(Device, 0, &Target);
    ok(Result == D3D_OK, "GetRenderTarget: %#lx\n", Result);
    Result = IDirect3DDevice9_CreateOffscreenPlainSurface(Device, TARGET_SIZE, TARGET_SIZE, D3DFMT_X8R8G8B8, D3DPOOL_SYSTEMMEM, &Readback, NULL);
    ok(Result == D3D_OK, "CreateOffscreenPlainSurface: %#lx\n", Result);
    if (Target != NULL && Readback != NULL)
    {
        State(D3DRS_LIGHTING, FALSE);
        State(D3DRS_CULLMODE, D3DCULL_NONE);
        State(D3DRS_ZENABLE, FALSE);
        TestShading();
        TestStages();
        TestFog();
        TestLights();
        TestCreation();
        TestCopies();
        TestStateBlocks();
        TestCalls();
        TestViewportAfterTarget();
        TestLocks();
        TestReset();
    }
    if (Readback) IDirect3DSurface9_Release(Readback);
    if (Target) IDirect3DSurface9_Release(Target);
    Result = IDirect3DDevice9_Release(Device);
    ok(Result == 0, "The device has %lu references left\n", Result);

Cleanup:
    IDirect3D9_Release(D3D);
    DestroyWindow(Window);
}
