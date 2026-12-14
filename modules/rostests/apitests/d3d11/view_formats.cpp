/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests which formats a view may give to the texels of a texture
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <d3d11_1.h>
#include <d3dcompiler.h>
#include <wine/test.h>

#define DROP(p) do { if (p) { (p)->Release(); (p) = NULL; } } while (0)
#define LAST_FORMAT (DXGI_FORMAT_A4B4G4R4_UNORM + 1)
#define SAMPLED (D3D11_FORMAT_SUPPORT_SHADER_LOAD | D3D11_FORMAT_SUPPORT_SHADER_SAMPLE)

enum { SHADER, TARGET, DEPTH, ACCESS, KINDS };
static const char *const Names[KINDS] = { "shader", "target", "depth", "access" };
static const UINT Binds[KINDS] = { D3D11_BIND_SHADER_RESOURCE, D3D11_BIND_RENDER_TARGET, D3D11_BIND_DEPTH_STENCIL, D3D11_BIND_UNORDERED_ACCESS };
static const UINT Needs[KINDS] = { SAMPLED, D3D11_FORMAT_SUPPORT_RENDER_TARGET, D3D11_FORMAT_SUPPORT_DEPTH_STENCIL,
                                   D3D11_FORMAT_SUPPORT_TYPED_UNORDERED_ACCESS_VIEW };
static UINT Support[LAST_FORMAT + 1];

/* A typeless format, the formats that its texels may take and whether a texel has 32 bits for an unordered access view. */
static const struct
{
    UINT Typeless, First, Last;
    BOOL Packed;
} Families[] =
{
    { 1, 2, 4 }, { 5, 6, 8 }, { 9, 10, 14 }, { 15, 16, 18 }, { 19, 20, 22 }, { 23, 24, 25, TRUE }, { 27, 28, 32, TRUE }, { 33, 34, 38, TRUE },
    { 39, 40, 43 }, { 44, 45, 47 }, { 48, 49, 52 }, { 53, 54, 59 }, { 60, 61, 64 }, { 70, 71, 72 }, { 73, 74, 75 }, { 76, 77, 78 }, { 79, 80, 81 },
    { 82, 83, 84 }, { 90, 87, 87, TRUE }, { 90, 91, 91, TRUE }, { 92, 88, 88, TRUE }, { 92, 93, 93, TRUE }, { 94, 95, 96 }, { 97, 98, 99 },
};

/* Formats for video have no views of their own. */
static const struct
{
    UINT Format;
    UINT Views[5];
} Video[] =
{
    { DXGI_FORMAT_AYUV, { 28, 30 } }, { DXGI_FORMAT_Y410, { 24, 25 } }, { DXGI_FORMAT_Y416, { 11, 12 } }, { DXGI_FORMAT_NV12, { 49, 50, 61, 62 } },
    { DXGI_FORMAT_P010, { 35, 36, 56, 57 } }, { DXGI_FORMAT_P016, { 35, 36, 56, 57 } }, { DXGI_FORMAT_YUY2, { 28, 30, 68 } },
    { DXGI_FORMAT_Y210, { 11, 12 } }, { DXGI_FORMAT_Y216, { 11, 12 } }, { DXGI_FORMAT_NV11, { 49, 50, 61, 62 } },
};

static BOOL IsWord(UINT View)
{
    return View == DXGI_FORMAT_R32_FLOAT || View == DXGI_FORMAT_R32_UINT || View == DXGI_FORMAT_R32_SINT;
}

static BOOL IsTypeless(UINT Format)
{
    for (UINT Index = 0; Index < ARRAYSIZE(Families); Index++)
        if (Families[Index].Typeless == Format)
            return TRUE;
    return FALSE;
}

static BOOL ModelView(UINT Format, UINT View, UINT Kind)
{
    for (UINT Index = 0; Index < ARRAYSIZE(Video); Index++)
    {
        if (Video[Index].Format != Format)
            continue;
        if (Kind == ACCESS && View == DXGI_FORMAT_R32_UINT)
            return Format == DXGI_FORMAT_AYUV || Format == DXGI_FORMAT_Y410 || Format == DXGI_FORMAT_YUY2 || Format == DXGI_FORMAT_P010 || Format == DXGI_FORMAT_P016;
        for (UINT Entry = 0; Entry < 5 && View; Entry++)
            if (Video[Index].Views[Entry] == View)
                return !!(Support[View] & Needs[Kind]);
        return FALSE;
    }
    if (!View)
        View = Format;
    if (IsTypeless(View) || View > LAST_FORMAT)
        return FALSE;
    if (View == Format)
        return !!(Support[View] & Needs[Kind]);
    for (UINT Index = 0; Index < ARRAYSIZE(Families); Index++)
    {
        if (Families[Index].Typeless != Format)
            continue;
        if (Kind == ACCESS && Families[Index].Packed && IsWord(View))
            return TRUE;
        if (View >= Families[Index].First && View <= Families[Index].Last)
            return !!(Support[View] & Needs[Kind]);
    }
    return FALSE;
}

static BOOL ModelTexture(UINT Format, UINT Kind)
{
    const BOOL Depth = !!(Support[Format] & D3D11_FORMAT_SUPPORT_DEPTH_STENCIL), Typeless = IsTypeless(Format);
    UINT Family = Format;

    if (!Format || !Support[Format])
        return FALSE;
    if (Format == DXGI_FORMAT_R10G10B10_XR_BIAS_A2_UNORM)
        return Kind != DEPTH;
    if (Support[Format] & Needs[Kind])
        return TRUE;
    if (Depth || (Kind == DEPTH && !Typeless))
        return FALSE;
    for (UINT Index = 0; Index < ARRAYSIZE(Families) && Kind == ACCESS && !Typeless; Index++)
        if (Format >= Families[Index].First && Format <= Families[Index].Last)
            Family = Families[Index].Typeless;
    for (UINT Index = 0; Index < ARRAYSIZE(Families); Index++)
    {
        if (Families[Index].Typeless != Family)
            continue;
        if (Typeless && Kind == ACCESS && Families[Index].Packed)
            return TRUE;
        for (UINT View = Families[Index].First; View <= Families[Index].Last; View++)
            if (Support[View] & Needs[Kind])
                return TRUE;
    }
    return FALSE;
}

static HRESULT MakeView(ID3D11Device *Device, ID3D11Texture2D *Texture, UINT Kind, UINT Format, ID3D11View **View)
{
    *View = NULL;
    if (Kind == SHADER)
    {
        D3D11_SHADER_RESOURCE_VIEW_DESC Desc = { (DXGI_FORMAT)Format, D3D11_SRV_DIMENSION_TEXTURE2D };
        Desc.Texture2D.MipLevels = 1;
        return Device->CreateShaderResourceView(Texture, &Desc, (ID3D11ShaderResourceView **)View);
    }
    if (Kind == TARGET)
    {
        const D3D11_RENDER_TARGET_VIEW_DESC Desc = { (DXGI_FORMAT)Format, D3D11_RTV_DIMENSION_TEXTURE2D };
        return Device->CreateRenderTargetView(Texture, &Desc, (ID3D11RenderTargetView **)View);
    }
    if (Kind == DEPTH)
    {
        const D3D11_DEPTH_STENCIL_VIEW_DESC Desc = { (DXGI_FORMAT)Format, D3D11_DSV_DIMENSION_TEXTURE2D };
        return Device->CreateDepthStencilView(Texture, &Desc, (ID3D11DepthStencilView **)View);
    }
    const D3D11_UNORDERED_ACCESS_VIEW_DESC Desc = { (DXGI_FORMAT)Format, D3D11_UAV_DIMENSION_TEXTURE2D };
    return Device->CreateUnorderedAccessView(Texture, &Desc, (ID3D11UnorderedAccessView **)View);
}

static void CheckFormat(ID3D11Device *Device, UINT Format, UINT Kind)
{
    const D3D11_TEXTURE2D_DESC Desc = { 16, 16, 1, 1, (DXGI_FORMAT)Format, { 1, 0 }, D3D11_USAGE_DEFAULT, Binds[Kind] };
    const BOOL Fits = ModelTexture(Format, Kind);
    ID3D11Texture2D *Texture = NULL;
    HRESULT Hr;

    Hr = Device->CreateTexture2D(&Desc, NULL, &Texture);
    ok(Hr == (Fits ? S_OK : E_INVALIDARG), "format %u for %s: %#lx\n", Format, Names[Kind], Hr);
    if (!Texture)
        return;
    for (UINT View = 0; View <= LAST_FORMAT; View++)
    {
        ID3D11View *Object;

        /* Windows' software adapter crashes when it sees a typeless BC6H or BC7 texture as its second format. */
        if ((Format == DXGI_FORMAT_BC6H_TYPELESS && View == DXGI_FORMAT_BC6H_SF16)
                || (Format == DXGI_FORMAT_BC7_TYPELESS && View == DXGI_FORMAT_BC7_UNORM_SRGB))
            continue;
        Hr = MakeView(Device, Texture, Kind, View, &Object);
        ok(Hr == (ModelView(Format, View, Kind) ? S_OK : E_INVALIDARG), "format %u, %s view %u: %#lx\n", Format, Names[Kind], View, Hr);
        DROP(Object);
    }
    Texture->Release();
}

/* A compute shader edits texels of four components in place, as one word each. */
static void CheckWords(ID3D11Device *Device, ID3D11DeviceContext *Context)
{
    static const char Source[] =
        "RWTexture2D<uint> t : register(u0);\n"
        "[numthreads(8, 4, 1)] void main(uint2 p : SV_DispatchThreadID) { t[p] = (t[p] ^ 0x80402010) + p.x * 256 + p.y; }\n";
    static const UINT Formats[] = { DXGI_FORMAT_R10G10B10A2_TYPELESS, DXGI_FORMAT_R8G8B8A8_TYPELESS, DXGI_FORMAT_R16G16_TYPELESS, DXGI_FORMAT_R32_TYPELESS,
                                    DXGI_FORMAT_B8G8R8A8_TYPELESS, DXGI_FORMAT_B8G8R8X8_TYPELESS };
    static const UINT Clear[4] = { 0x12345678, 1, 2, 3 };
    ID3D11ComputeShader *Shader = NULL;
    ID3DBlob *Code = NULL;
    HRESULT Hr;

    Hr = D3DCompile(Source, sizeof(Source) - 1, NULL, NULL, NULL, "main", "cs_5_0", 0, 0, &Code, NULL);
    ok(Hr == S_OK, "compile: %#lx\n", Hr);
    if (Hr != S_OK)
        return;
    Hr = Device->CreateComputeShader(Code->GetBufferPointer(), Code->GetBufferSize(), NULL, &Shader);
    ok(Hr == S_OK, "shader: %#lx\n", Hr);
    Code->Release();
    for (UINT Index = 0; Index < ARRAYSIZE(Formats) && Shader; Index++)
    {
        D3D11_TEXTURE2D_DESC Desc = { 8, 4, 1, 1, (DXGI_FORMAT)Formats[Index], { 1, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS };
        ID3D11UnorderedAccessView *Access = NULL, *NoAccess = NULL;
        ID3D11Texture2D *Texture = NULL, *Copy = NULL;
        D3D11_MAPPED_SUBRESOURCE Mapped;
        UINT Wrong = 0;

        Hr = Device->CreateTexture2D(&Desc, NULL, &Texture);
        ok(Hr == S_OK, "format %u: texture %#lx\n", Formats[Index], Hr);
        Desc.Usage = D3D11_USAGE_STAGING;
        Desc.BindFlags = 0;
        Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        Hr = Device->CreateTexture2D(&Desc, NULL, &Copy);
        ok(Hr == S_OK, "format %u: copy %#lx\n", Formats[Index], Hr);
        if (Texture && Copy)
        {
            Hr = MakeView(Device, Texture, ACCESS, DXGI_FORMAT_R32_UINT, (ID3D11View **)&Access);
            ok(Hr == S_OK, "format %u: view %#lx\n", Formats[Index], Hr);
        }
        if (Access)
        {
            Context->ClearUnorderedAccessViewUint(Access, Clear);
            Context->CSSetShader(Shader, NULL, 0);
            Context->CSSetUnorderedAccessViews(0, 1, &Access, NULL);
            Context->Dispatch(1, 1, 1);
            Context->CSSetUnorderedAccessViews(0, 1, &NoAccess, NULL);
            Context->CopyResource(Copy, Texture);
            Hr = Context->Map(Copy, 0, D3D11_MAP_READ, 0, &Mapped);
            ok(Hr == S_OK, "format %u: map %#lx\n", Formats[Index], Hr);
            for (UINT y = 0; y < 4 && Hr == S_OK; y++)
                for (UINT x = 0; x < 8; x++)
                    Wrong += reinterpret_cast<const UINT *>(static_cast<const BYTE *>(Mapped.pData) + y * Mapped.RowPitch)[x]
                          != (Clear[0] ^ 0x80402010) + x * 256 + y;
            ok(!Wrong, "format %u: %u texels wrong, first %#x, expected %#x\n", Formats[Index], Wrong, Hr == S_OK ? *static_cast<const UINT *>(Mapped.pData) : 0,
               Clear[0] ^ 0x80402010);
            if (Hr == S_OK)
                Context->Unmap(Copy, 0);
        }
        DROP(Access);
        DROP(Copy);
        DROP(Texture);
    }
    DROP(Shader);
}

/* A clear writes the bits of its values, whatever they mean in other formats of the family. */
static void CheckClears(ID3D11Device *Device, ID3D11DeviceContext *Context)
{
    static const struct
    {
        UINT Texture, View, Bits, Count;
        BOOL Unorm;
    } Cases[] =
    {
        { 1, 3, 32, 4 }, { 9, 12, 16, 4 }, { 15, 17, 32, 2 }, { 27, 30, 8, 4 }, { 33, 36, 16, 2 }, { 39, 42, 32, 1 }, { 48, 50, 8, 2 }, { 53, 57, 16, 1 },
        { 60, 62, 8, 1 }, { 23, 42, 32, 1 }, { 27, 42, 32, 1 }, { 33, 42, 32, 1 }, { 90, 42, 32, 1 }, { 92, 42, 32, 1 },
        { 1, 4, 32, 4 }, { 9, 14, 16, 4 }, { 15, 18, 32, 2 }, { 27, 32, 8, 4 }, { 33, 38, 16, 2 }, { 39, 43, 32, 1 }, { 48, 52, 8, 2 }, { 53, 59, 16, 1 },
        { 60, 64, 8, 1 },
        { 9, 11, 16, 4, TRUE }, { 27, 28, 8, 4, TRUE }, { 33, 35, 16, 2, TRUE }, { 48, 49, 8, 2, TRUE }, { 53, 56, 16, 1, TRUE }, { 60, 61, 8, 1, TRUE },
        { 90, 87, 8, 4, TRUE },
    };
    static const UINT Values[][4] =
    {
        { ~0u, ~0u, ~0u, ~0u }, { 0x7f800001, 0xff800001, 0x7f807c01, 0xff80fc01 }, { 0x7c01, 0xfc01, 0x7e55, 0xfeaa }, { 0x7c017c01, 0xfc02, 0x80000000, 1 },
        { 0x12345678, 0x9abcdef0, 0x0f1e2d3c, 0x4b5a6978 },
    };
    static const FLOAT Ones[4] = { 1.0f, 1.0f, 1.0f, 1.0f };

    for (UINT Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        const UINT Mask = Cases[Index].Bits == 32 ? ~0u : (1u << Cases[Index].Bits) - 1, Bytes = Cases[Index].Bits / 8;
        D3D11_TEXTURE2D_DESC Desc = { 4, 4, 1, 1, (DXGI_FORMAT)Cases[Index].Texture, { 1, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS };
        ID3D11Texture2D *Texture = NULL, *Copy = NULL;
        ID3D11View *Access = NULL;
        HRESULT Hr;

        Hr = Device->CreateTexture2D(&Desc, NULL, &Texture);
        ok(Hr == S_OK, "format %u: texture %#lx\n", Cases[Index].Texture, Hr);
        Desc.Usage = D3D11_USAGE_STAGING;
        Desc.BindFlags = 0;
        Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        Hr = Device->CreateTexture2D(&Desc, NULL, &Copy);
        ok(Hr == S_OK, "format %u: copy %#lx\n", Cases[Index].Texture, Hr);
        if (Texture && Copy)
        {
            Hr = MakeView(Device, Texture, ACCESS, Cases[Index].View, &Access);
            ok(Hr == S_OK, "format %u, view %u: %#lx\n", Cases[Index].Texture, Cases[Index].View, Hr);
        }
        for (UINT Value = 0; Access && Value < (Cases[Index].Unorm ? 1 : ARRAYSIZE(Values)); Value++)
        {
            D3D11_MAPPED_SUBRESOURCE Mapped;

            if (Cases[Index].Unorm)
                Context->ClearUnorderedAccessViewFloat((ID3D11UnorderedAccessView *)Access, Ones);
            else
                Context->ClearUnorderedAccessViewUint((ID3D11UnorderedAccessView *)Access, Values[Value]);
            Context->CopyResource(Copy, Texture);
            Hr = Context->Map(Copy, 0, D3D11_MAP_READ, 0, &Mapped);
            ok(Hr == S_OK, "format %u: map %#lx\n", Cases[Index].Texture, Hr);
            if (Hr != S_OK)
                break;
            for (UINT Component = 0; Component < Cases[Index].Count; Component++)
            {
                UINT Got = 0;

                memcpy(&Got, static_cast<const BYTE *>(Mapped.pData) + 3 * Mapped.RowPitch + (3 * Cases[Index].Count + Component) * Bytes, Bytes);
                ok(Got == (Values[Value][Component] & Mask), "format %u, view %u, component %u: %#x, expected %#x\n", Cases[Index].Texture, Cases[Index].View,
                   Component, Got, Values[Value][Component] & Mask);
            }
            Context->Unmap(Copy, 0);
        }
        DROP(Access);
        DROP(Copy);
        DROP(Texture);
    }
}

START_TEST(view_formats)
{
    static const D3D_FEATURE_LEVEL Levels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };
    ID3D11DeviceContext *Context = NULL;
    ID3D11Device *Device = NULL;
    HRESULT Hr;

    Hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, Levels, 2, D3D11_SDK_VERSION, &Device, NULL, &Context);
    ok(Hr == S_OK, "device: %#lx\n", Hr);
    if (FAILED(Hr))
        return;
    for (UINT Format = 0; Format <= LAST_FORMAT; Format++)
        if (FAILED(Device->CheckFormatSupport((DXGI_FORMAT)Format, &Support[Format])))
            Support[Format] = 0;
    for (UINT Format = 0; Format <= LAST_FORMAT; Format++)
        for (UINT Kind = 0; Kind < KINDS; Kind++)
            CheckFormat(Device, Format, Kind);
    CheckWords(Device, Context);
    CheckClears(Device, Context);
    DROP(Context);
    DROP(Device);
}
