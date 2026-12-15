/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests which views fit a resource and what their descriptions become
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <d3d11_1.h>
#include <d3dcompiler.h>
#include <wine/test.h>

#define DROP(p) do { if (p) { (p)->Release(); (p) = NULL; } } while (0)
#define ALL (~0u)
#define MIPS 3

enum { SHADER, TARGET, DEPTH, ACCESS, KINDS };
static const char *const Names[KINDS] = { "shader", "target", "depth", "access" };

static const struct
{
    const char *Name;
    UINT Dimension, Layers, Samples;
    BOOL Depth, Cube;
} Shapes[] =
{
    { "1D", 1, 1, 1 }, { "1D, 4 layers", 1, 4, 1 }, { "2D", 2, 1, 1 }, { "2D, 4 layers", 2, 4, 1 }, { "2D, 12 layers", 2, 12, 1 },
    { "cube", 2, 6, 1, FALSE, TRUE }, { "2 cubes", 2, 12, 1, FALSE, TRUE }, { "4 samples", 2, 1, 4 }, { "4 samples, 4 layers", 2, 4, 4 },
    { "3D", 3, 1, 1 },
    { "1D depth", 1, 1, 1, TRUE }, { "1D depth, 4 layers", 1, 4, 1, TRUE }, { "2D depth", 2, 1, 1, TRUE }, { "2D depth, 4 layers", 2, 4, 1, TRUE },
    { "2 depth cubes", 2, 12, 1, TRUE, TRUE }, { "4 depth samples", 2, 1, 4, TRUE }, { "4 depth samples, 4 layers", 2, 4, 4, TRUE },
};

/* What a view of one dimension has: m mip, l mip count, f first layer, c layer count, n cube count, u unused. */
static const struct
{
    UINT Dimension;
    BOOL Array, Samples, Cube;
    const char *Fields;
} Views[KINDS][12] =
{
    {
        { 0, FALSE, FALSE, FALSE, "" }, { 9, FALSE, FALSE, FALSE, "" }, { 1, FALSE, FALSE, FALSE, "ml" }, { 1, TRUE, FALSE, FALSE, "mlfc" },
        { 2, FALSE, FALSE, FALSE, "ml" }, { 2, TRUE, FALSE, FALSE, "mlfc" }, { 2, FALSE, TRUE, FALSE, "u" }, { 2, TRUE, TRUE, FALSE, "fc" },
        { 3, FALSE, FALSE, FALSE, "ml" }, { 2, FALSE, FALSE, TRUE, "ml" }, { 2, TRUE, FALSE, TRUE, "mlfn" }, { 9, FALSE, FALSE, FALSE, "" },
    },
    {
        { 0, FALSE, FALSE, FALSE, "" }, { 9, FALSE, FALSE, FALSE, "" }, { 1, FALSE, FALSE, FALSE, "m" }, { 1, TRUE, FALSE, FALSE, "mfc" },
        { 2, FALSE, FALSE, FALSE, "m" }, { 2, TRUE, FALSE, FALSE, "mfc" }, { 2, FALSE, TRUE, FALSE, "u" }, { 2, TRUE, TRUE, FALSE, "fc" },
        { 3, TRUE, FALSE, FALSE, "mfc" }, { 0, FALSE, FALSE, FALSE, "" },
    },
    {
        { 0, FALSE, FALSE, FALSE, "" }, { 1, FALSE, FALSE, FALSE, "m" }, { 1, TRUE, FALSE, FALSE, "mfc" }, { 2, FALSE, FALSE, FALSE, "m" },
        { 2, TRUE, FALSE, FALSE, "mfc" }, { 2, FALSE, TRUE, FALSE, "u" }, { 2, TRUE, TRUE, FALSE, "fc" }, { 0, FALSE, FALSE, FALSE, "" },
    },
    {
        { 0, FALSE, FALSE, FALSE, "" }, { 9, FALSE, FALSE, FALSE, "" }, { 1, FALSE, FALSE, FALSE, "m" }, { 1, TRUE, FALSE, FALSE, "mfc" },
        { 2, FALSE, FALSE, FALSE, "m" }, { 2, TRUE, FALSE, FALSE, "mfc" }, { 0, FALSE, FALSE, FALSE, "" }, { 0, FALSE, FALSE, FALSE, "" },
        { 3, TRUE, FALSE, FALSE, "mfc" }, { 0, FALSE, FALSE, FALSE, "" },
    },
};

struct ViewDesc
{
    UINT Dimension;
    UINT Values[4];
};

static UINT KindBind(UINT Kind)
{
    return Kind == SHADER ? D3D11_BIND_SHADER_RESOURCE : Kind == TARGET ? D3D11_BIND_RENDER_TARGET : Kind == DEPTH ? D3D11_BIND_DEPTH_STENCIL
         : D3D11_BIND_UNORDERED_ACCESS;
}

static DXGI_FORMAT KindFormat(UINT Shape, UINT Kind)
{
    return !Shapes[Shape].Depth ? DXGI_FORMAT_R8G8B8A8_UNORM : Kind == DEPTH ? DXGI_FORMAT_D32_FLOAT : DXGI_FORMAT_R32_FLOAT;
}

static ID3D11Resource *MakeResource(ID3D11Device *Device, UINT Shape, UINT Kind)
{
    const DXGI_FORMAT Format = Shapes[Shape].Depth ? DXGI_FORMAT_R32_TYPELESS : DXGI_FORMAT_R8G8B8A8_UNORM;
    const UINT Mips = Shapes[Shape].Samples > 1 ? 1 : MIPS, Bind = KindBind(Kind);
    ID3D11Resource *Resource = NULL;
    HRESULT Hr;

    if (Shapes[Shape].Dimension == 1)
    {
        const D3D11_TEXTURE1D_DESC Desc = { 16, Mips, Shapes[Shape].Layers, Format, D3D11_USAGE_DEFAULT, Bind, 0, 0 };
        Hr = Device->CreateTexture1D(&Desc, NULL, (ID3D11Texture1D **)&Resource);
    }
    else if (Shapes[Shape].Dimension == 3)
    {
        const D3D11_TEXTURE3D_DESC Desc = { 16, 16, 16, Mips, Format, D3D11_USAGE_DEFAULT, Bind, 0, 0 };
        Hr = Device->CreateTexture3D(&Desc, NULL, (ID3D11Texture3D **)&Resource);
    }
    else
    {
        const D3D11_TEXTURE2D_DESC Desc = { 16, 16, Mips, Shapes[Shape].Layers, Format, { Shapes[Shape].Samples, 0 }, D3D11_USAGE_DEFAULT, Bind, 0,
                                            Shapes[Shape].Cube ? D3D11_RESOURCE_MISC_TEXTURECUBE : 0u };
        Hr = Device->CreateTexture2D(&Desc, NULL, (ID3D11Texture2D **)&Resource);
    }
    ok(Hr == S_OK, "%s, %s: %#lx\n", Shapes[Shape].Name, Names[Kind], Hr);
    return Resource;
}

/* Creates one view and reads its description back. */
static HRESULT MakeView(ID3D11Device *Device, ID3D11Resource *Resource, UINT Kind, DXGI_FORMAT Format, const ViewDesc *Desc, ViewDesc *Got)
{
    ID3D11View *View = NULL;
    HRESULT Hr;

    memset(Got, 0xcc, sizeof(*Got));
    if (Kind == SHADER)
    {
        D3D11_SHADER_RESOURCE_VIEW_DESC Shader = {};

        if (Desc)
        {
            Shader.Format = Format;
            Shader.ViewDimension = (D3D11_SRV_DIMENSION)Desc->Dimension;
            memcpy(&Shader.Texture2DArray, Desc->Values, sizeof(Desc->Values));
        }
        Hr = Device->CreateShaderResourceView(Resource, Desc ? &Shader : NULL, (ID3D11ShaderResourceView **)&View);
        if (!View)
            return Hr;
        static_cast<ID3D11ShaderResourceView *>(View)->GetDesc(&Shader);
        Got->Dimension = Shader.ViewDimension;
        memcpy(Got->Values, &Shader.Texture2DArray, sizeof(Got->Values));
    }
    else if (Kind == TARGET)
    {
        D3D11_RENDER_TARGET_VIEW_DESC Target = {};

        if (Desc)
        {
            Target.Format = Format;
            Target.ViewDimension = (D3D11_RTV_DIMENSION)Desc->Dimension;
            memcpy(&Target.Texture2DArray, Desc->Values, sizeof(Target.Texture2DArray));
        }
        Hr = Device->CreateRenderTargetView(Resource, Desc ? &Target : NULL, (ID3D11RenderTargetView **)&View);
        if (!View)
            return Hr;
        static_cast<ID3D11RenderTargetView *>(View)->GetDesc(&Target);
        Got->Dimension = Target.ViewDimension;
        memcpy(Got->Values, &Target.Texture2DArray, sizeof(Target.Texture2DArray));
    }
    else if (Kind == DEPTH)
    {
        D3D11_DEPTH_STENCIL_VIEW_DESC Depth = {};

        if (Desc)
        {
            Depth.Format = Format;
            Depth.ViewDimension = (D3D11_DSV_DIMENSION)Desc->Dimension;
            memcpy(&Depth.Texture2DArray, Desc->Values, sizeof(Depth.Texture2DArray));
        }
        Hr = Device->CreateDepthStencilView(Resource, Desc ? &Depth : NULL, (ID3D11DepthStencilView **)&View);
        if (!View)
            return Hr;
        static_cast<ID3D11DepthStencilView *>(View)->GetDesc(&Depth);
        Got->Dimension = Depth.ViewDimension;
        memcpy(Got->Values, &Depth.Texture2DArray, sizeof(Depth.Texture2DArray));
    }
    else
    {
        D3D11_UNORDERED_ACCESS_VIEW_DESC Access = {};

        if (Desc)
        {
            Access.Format = Format;
            Access.ViewDimension = (D3D11_UAV_DIMENSION)Desc->Dimension;
            memcpy(&Access.Texture2DArray, Desc->Values, sizeof(Access.Texture2DArray));
        }
        Hr = Device->CreateUnorderedAccessView(Resource, Desc ? &Access : NULL, (ID3D11UnorderedAccessView **)&View);
        if (!View)
            return Hr;
        static_cast<ID3D11UnorderedAccessView *>(View)->GetDesc(&Access);
        Got->Dimension = Access.ViewDimension;
        memcpy(Got->Values, &Access.Texture2DArray, sizeof(Access.Texture2DArray));
    }
    View->Release();
    return Hr;
}

/* Says whether a view fits and resolves the counts that ask for the rest. One sample may be viewed as several. */
static BOOL ModelView(UINT Shape, UINT Kind, UINT Dimension, UINT *Values)
{
    const char *Fields = Views[Kind][Dimension].Fields;
    const UINT Mips = Shapes[Shape].Samples > 1 ? 1 : MIPS;
    UINT Mip = 0, First = 0, Layers = Shapes[Shape].Layers;

    if (Views[Kind][Dimension].Dimension != Shapes[Shape].Dimension || (Shapes[Shape].Samples > 1 && !Views[Kind][Dimension].Samples)
            || (Views[Kind][Dimension].Cube && !Shapes[Shape].Cube))
        return FALSE;
    for (UINT Index = 0; Fields[Index]; Index++)
    {
        UINT *Value = &Values[Index];

        switch (Fields[Index])
        {
            case 'm':
                Mip = *Value;
                if (Mip >= Mips)
                    return FALSE;
                if (Shapes[Shape].Dimension == 3)
                    Layers = 16 >> Mip;
                break;
            case 'l':
                if (*Value == ALL)
                    *Value = Mips - Mip;
                if (!*Value || *Value > Mips - Mip)
                    return FALSE;
                break;
            case 'f':
                First = *Value;
                if (First >= Layers)
                    return FALSE;
                break;
            case 'c':
                if (*Value == ALL)
                    *Value = Layers - First;
                if (!*Value || *Value > Layers - First)
                    return FALSE;
                break;
            case 'n':
                if (*Value == ALL)
                    *Value = (Layers - First) / 6;
                if (!*Value || *Value > (Layers - First) / 6)
                    return FALSE;
                break;
        }
    }
    return TRUE;
}

static void CheckRanges(ID3D11Device *Device, ID3D11Resource *Resource, UINT Shape, UINT Kind, UINT Dimension)
{
    static const UINT Mips[] = { 0, 1, 2, 3, ALL }, Levels[] = { 0, 1, 2, 3, 4, ALL };
    static const UINT Firsts[] = { 0, 1, 3, 4, 6, 7, 11, 12, 15, 16, ALL - 1, ALL }, Counts[] = { 0, 1, 2, 3, 4, 5, 6, 8, 11, 12, 13, 16, 17, 0x80000000, ALL };
    static const UINT Cubes[] = { 0, 1, 2, 3, 0x10000000, ALL }, Unused[] = { 0, 1, ALL };
    const char *Fields = Views[Kind][Dimension].Fields;
    const UINT FieldCount = strlen(Fields);
    const UINT *Lists[4] = { Unused, Unused, Unused, Unused };
    UINT Sizes[4] = { 1, 1, 1, 1 }, Wrong = 0, Tries = 1;
    char First[256] = "";

    for (UINT Index = 0; Index < FieldCount; Index++)
    {
        switch (Fields[Index])
        {
            case 'm': Lists[Index] = Mips; Sizes[Index] = ARRAYSIZE(Mips); break;
            case 'l': Lists[Index] = Levels; Sizes[Index] = ARRAYSIZE(Levels); break;
            case 'f': Lists[Index] = Firsts; Sizes[Index] = ARRAYSIZE(Firsts); break;
            case 'c': Lists[Index] = Counts; Sizes[Index] = ARRAYSIZE(Counts); break;
            case 'n': Lists[Index] = Cubes; Sizes[Index] = ARRAYSIZE(Cubes); break;
            case 'u': Sizes[Index] = ARRAYSIZE(Unused); break;
        }
        Tries *= Sizes[Index];
    }
    for (UINT Try = 0; Try < Tries; Try++)
    {
        ViewDesc Desc = { Dimension }, Wanted, Got;
        UINT Rest = Try;
        BOOL Fits, Same;
        HRESULT Hr;

        for (UINT Index = 0; Index < 4; Index++)
        {
            Desc.Values[Index] = Lists[Index][Rest % Sizes[Index]];
            Rest /= Sizes[Index];
        }
        Wanted = Desc;
        Fits = ModelView(Shape, Kind, Dimension, Wanted.Values);
        Hr = MakeView(Device, Resource, Kind, KindFormat(Shape, Kind), &Desc, &Got);
        Same = !Fits || (Got.Dimension == Dimension && !memcmp(Got.Values, Wanted.Values, (Fields[0] == 'u' ? 0 : FieldCount) * sizeof(UINT)));
        if (Hr == (Fits ? S_OK : E_INVALIDARG) && Same)
            continue;
        if (!Wrong++)
            sprintf(First, "{ %u, %u, %u, %u } gave %#lx { %u, %u, %u, %u }, expected %s { %u, %u, %u, %u }", Desc.Values[0], Desc.Values[1],
                    Desc.Values[2], Desc.Values[3], Hr, Got.Values[0], Got.Values[1], Got.Values[2], Got.Values[3], Fits ? "a view" : "none",
                    Wanted.Values[0], Wanted.Values[1], Wanted.Values[2], Wanted.Values[3]);
    }
    ok(!Wrong, "%s, %s view %u: %u of %u wrong, %s\n", Shapes[Shape].Name, Names[Kind], Dimension, Wrong, Tries, First);
}

/* A view without a description is one of everything. */
static void CheckWhole(ID3D11Device *Device, ID3D11Resource *Resource, UINT Shape, UINT Kind)
{
    const BOOL Array = Shapes[Shape].Layers > 1 || (Shapes[Shape].Dimension == 3 && Kind != SHADER);
    const UINT Dimensions = Kind == DEPTH ? 8 : Kind == SHADER ? 12 : 10;
    ViewDesc Wanted = {}, Got;
    UINT Dimension;
    HRESULT Hr;

    for (Dimension = 0; Dimension < Dimensions; Dimension++)
    {
        if (Views[Kind][Dimension].Dimension == Shapes[Shape].Dimension && Views[Kind][Dimension].Samples == (Shapes[Shape].Samples > 1)
                && Views[Kind][Dimension].Cube == (Kind == SHADER && Shapes[Shape].Cube)
                && Views[Kind][Dimension].Array == (Kind == SHADER && Shapes[Shape].Cube ? Shapes[Shape].Layers > 6 : Array))
            break;
    }
    Hr = MakeView(Device, Resource, Kind, DXGI_FORMAT_UNKNOWN, NULL, &Got);
    if (Dimension == Dimensions || Shapes[Shape].Depth)
    {
        ok(Hr == E_INVALIDARG, "%s, whole %s view: %#lx\n", Shapes[Shape].Name, Names[Kind], Hr);
        return;
    }
    for (UINT Index = 0; Views[Kind][Dimension].Fields[Index]; Index++)
        Wanted.Values[Index] = strchr("mfu", Views[Kind][Dimension].Fields[Index]) ? 0 : ALL;
    ModelView(Shape, Kind, Dimension, Wanted.Values);
    ok(Hr == S_OK, "%s, whole %s view: %#lx\n", Shapes[Shape].Name, Names[Kind], Hr);
    ok(Got.Dimension == Dimension && !memcmp(Got.Values, Wanted.Values, strspn(Views[Kind][Dimension].Fields, "mlfcn") * sizeof(UINT)),
       "%s, whole %s view: %u { %u, %u, %u, %u }, expected %u { %u, %u, %u, %u }\n", Shapes[Shape].Name, Names[Kind], Got.Dimension, Got.Values[0],
       Got.Values[1], Got.Values[2], Got.Values[3], Dimension, Wanted.Values[0], Wanted.Values[1], Wanted.Values[2], Wanted.Values[3]);
}

/* A view that is no array of a texture that is one reaches the first layer and nothing else. */
static void CheckFirstLayer(ID3D11Device *Device, ID3D11DeviceContext *Context, UINT Dimension, BOOL Depth)
{
    const DXGI_FORMAT Format = Depth ? DXGI_FORMAT_D32_FLOAT : DXGI_FORMAT_R32_UINT;
    const UINT Bind = Depth ? D3D11_BIND_DEPTH_STENCIL : D3D11_BIND_UNORDERED_ACCESS, Layers = 3;
    ID3D11Resource *Resource = NULL, *Copy = NULL;
    ID3D11View *Views[2][MIPS] = {};
    HRESULT Hr = S_OK;

    for (UINT Pass = 0; Pass < 2 && Hr == S_OK; Pass++)
    {
        const D3D11_USAGE Usage = Pass ? D3D11_USAGE_STAGING : D3D11_USAGE_DEFAULT;
        ID3D11Resource **Out = Pass ? &Copy : &Resource;

        if (Dimension == 1)
        {
            const D3D11_TEXTURE1D_DESC Desc = { 16, MIPS, Layers, Format, Usage, Pass ? 0 : Bind, Pass ? D3D11_CPU_ACCESS_READ : 0u, 0 };
            Hr = Device->CreateTexture1D(&Desc, NULL, (ID3D11Texture1D **)Out);
        }
        else
        {
            const D3D11_TEXTURE2D_DESC Desc = { 16, 16, MIPS, Layers, Format, { 1, 0 }, Usage, Pass ? 0 : Bind, Pass ? D3D11_CPU_ACCESS_READ : 0u, 0 };
            Hr = Device->CreateTexture2D(&Desc, NULL, (ID3D11Texture2D **)Out);
        }
    }
    ok(Hr == S_OK, "%uD, depth %d: textures %#lx\n", Dimension, Depth, Hr);
    for (UINT Array = 2; Array-- > 0 && Hr == S_OK;)
        for (UINT Mip = 0; Mip < MIPS; Mip++)
        {
            static const UINT One[4] = { 7, 7, 7, 7 }, Other[4] = { 9, 9, 9, 9 };
            HRESULT ViewHr;

            if (Depth)
            {
                D3D11_DEPTH_STENCIL_VIEW_DESC Desc = {};

                Desc.Format = Format;
                Desc.ViewDimension = (D3D11_DSV_DIMENSION)((Dimension == 1 ? D3D11_DSV_DIMENSION_TEXTURE1D : D3D11_DSV_DIMENSION_TEXTURE2D) + Array);
                Desc.Texture2DArray.MipSlice = Mip;
                Desc.Texture2DArray.ArraySize = Array ? Layers : 0;
                ViewHr = Device->CreateDepthStencilView(Resource, &Desc, (ID3D11DepthStencilView **)&Views[Array][Mip]);
                if (Views[Array][Mip])
                    Context->ClearDepthStencilView((ID3D11DepthStencilView *)Views[Array][Mip], D3D11_CLEAR_DEPTH, Array ? 0.25f : 0.5f, 0);
            }
            else
            {
                D3D11_UNORDERED_ACCESS_VIEW_DESC Desc = {};

                Desc.Format = Format;
                Desc.ViewDimension = (D3D11_UAV_DIMENSION)((Dimension == 1 ? D3D11_UAV_DIMENSION_TEXTURE1D : D3D11_UAV_DIMENSION_TEXTURE2D) + Array);
                Desc.Texture2DArray.MipSlice = Mip;
                Desc.Texture2DArray.ArraySize = Array ? Layers : 0;
                ViewHr = Device->CreateUnorderedAccessView(Resource, &Desc, (ID3D11UnorderedAccessView **)&Views[Array][Mip]);
                if (Views[Array][Mip])
                    Context->ClearUnorderedAccessViewUint((ID3D11UnorderedAccessView *)Views[Array][Mip], Array ? One : Other);
            }
            ok(ViewHr == S_OK, "%uD, depth %d, array %u, mip %u: view %#lx\n", Dimension, Depth, Array, Mip, ViewHr);
        }
    if (Hr == S_OK)
        Context->CopyResource(Copy, Resource);
    for (UINT Layer = 0; Layer < Layers && Hr == S_OK; Layer++)
        for (UINT Mip = 0; Mip < MIPS; Mip++)
        {
            const UINT Wanted = Depth ? (Layer ? 0x3e800000 : 0x3f000000) : Layer ? 7 : 9, Size = 16 >> Mip;
            D3D11_MAPPED_SUBRESOURCE Mapped;
            UINT Wrong = 0;

            Hr = Context->Map(Copy, D3D11CalcSubresource(Mip, Layer, MIPS), D3D11_MAP_READ, 0, &Mapped);
            ok(Hr == S_OK, "map: %#lx\n", Hr);
            if (Hr != S_OK)
                break;
            for (UINT y = 0; y < (Dimension == 1 ? 1 : Size); y++)
                for (UINT x = 0; x < Size; x++)
                    Wrong += reinterpret_cast<const UINT *>(static_cast<const BYTE *>(Mapped.pData) + y * Mapped.RowPitch)[x] != Wanted;
            ok(!Wrong, "%uD, depth %d, layer %u, mip %u: %u wrong, first %#x\n", Dimension, Depth, Layer, Mip, Wrong, *static_cast<const UINT *>(Mapped.pData));
            Context->Unmap(Copy, D3D11CalcSubresource(Mip, Layer, MIPS));
        }
    for (UINT Array = 0; Array < 2; Array++)
        for (UINT Mip = 0; Mip < MIPS; Mip++)
            DROP(Views[Array][Mip]);
    DROP(Copy);
    DROP(Resource);
}

static const struct
{
    const char *Name;
    UINT Size, Misc, Stride;
} Buffers[] =
{
    { "1024 bytes", 1024, 0, 0 }, { "1020 bytes", 1020, 0, 0 }, { "8 bytes", 8, 0, 0 }, { "1021 bytes", 1021, 0, 0 },
    { "raw", 1024, D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS, 0 }, { "structured", 1024, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, 64 },
    { "structured, 12 bytes", 1020, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, 12 },
};

/* Bytes of one element, or 0 when the buffer has no such view. */
static UINT ModelElement(ID3D11Device *Device, UINT Buffer, UINT Kind, BOOL Extended, DXGI_FORMAT Format, UINT Flags)
{
    UINT Support = 0;
    const UINT Raw = Kind == SHADER ? (UINT)D3D11_BUFFEREX_SRV_FLAG_RAW : (UINT)D3D11_BUFFER_UAV_FLAG_RAW;

    if (Kind == SHADER)
        Flags = Extended ? Flags & Raw : 0;
    if (Flags & ~(Raw | D3D11_BUFFER_UAV_FLAG_APPEND | D3D11_BUFFER_UAV_FLAG_COUNTER))
        return 0;
    if (Buffers[Buffer].Stride)
    {
        if (Kind == TARGET || Format != DXGI_FORMAT_UNKNOWN || (Flags & Raw) || Flags == (D3D11_BUFFER_UAV_FLAG_APPEND | D3D11_BUFFER_UAV_FLAG_COUNTER))
            return 0;
        return Buffers[Buffer].Stride;
    }
    if (Flags)
        return Flags == Raw && Format == DXGI_FORMAT_R32_TYPELESS && (Buffers[Buffer].Misc & D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS) ? 4 : 0;
    switch (Format)
    {
        case DXGI_FORMAT_R8_UNORM:
            return 1;
        case DXGI_FORMAT_R32_UINT:
            return 4;
        case DXGI_FORMAT_R32G32B32A32_FLOAT:
            return 16;
        case DXGI_FORMAT_R32G32B32_FLOAT:
            Device->CheckFormatSupport(Format, &Support);
            return Kind == SHADER || (Kind == TARGET && (Support & D3D11_FORMAT_SUPPORT_RENDER_TARGET)) ? 12 : 0;
        default:
            return 0;
    }
}

static void CheckBuffers(ID3D11Device *Device, UINT Buffer, UINT Kind)
{
    static const DXGI_FORMAT Formats[] = { DXGI_FORMAT_UNKNOWN, DXGI_FORMAT_R8_UNORM, DXGI_FORMAT_R32_UINT, DXGI_FORMAT_R32G32B32A32_FLOAT,
                                           DXGI_FORMAT_R32G32B32_FLOAT, DXGI_FORMAT_R32_TYPELESS, DXGI_FORMAT_BC1_UNORM, DXGI_FORMAT_D32_FLOAT };
    static const UINT Firsts[] = { 0, 1, 2, 4, 15, 16, 63, 64, 84, 255, 256, 1019, 1023, 1024, 0x200000, ALL };
    static const UINT Counts[] = { 0, 1, 2, 16, 63, 64, 84, 85, 255, 256, 1020, 1024, 1025, 0x200001, ALL };
    const D3D11_BUFFER_DESC BufferDesc = { Buffers[Buffer].Size, D3D11_USAGE_DEFAULT, KindBind(Kind), 0, Buffers[Buffer].Misc, Buffers[Buffer].Stride };
    ID3D11Buffer *Resource = NULL;
    ViewDesc Got;
    HRESULT Hr;

    Hr = Device->CreateBuffer(&BufferDesc, NULL, &Resource);
    if (Kind == TARGET && Buffers[Buffer].Misc)
    {
        ok(Hr == E_INVALIDARG, "%s, target: %#lx\n", Buffers[Buffer].Name, Hr);
        return;
    }
    ok(Hr == S_OK, "%s, %s: %#lx\n", Buffers[Buffer].Name, Names[Kind], Hr);
    if (!Resource)
        return;
    for (UINT Dimension = 0; Dimension < (Kind == SHADER ? 12u : 10u); Dimension++)
        for (UINT Format = 0; Format < ARRAYSIZE(Formats); Format++)
            for (UINT Flags = 0; Flags < (Kind == TARGET ? 1u : 9u); Flags++)
            {
                const BOOL Extended = Kind == SHADER && Dimension == D3D11_SRV_DIMENSION_BUFFEREX;
                const UINT Element = Dimension == D3D11_SRV_DIMENSION_BUFFER || Extended ? ModelElement(Device, Buffer, Kind, Extended, Formats[Format], Flags) : 0;
                char Text[128] = "";
                UINT Wrong = 0;

                for (UINT Try = 0; Try < ARRAYSIZE(Firsts) * ARRAYSIZE(Counts); Try++)
                {
                    const ViewDesc Desc = { Dimension, { Firsts[Try / ARRAYSIZE(Counts)], Counts[Try % ARRAYSIZE(Counts)], Flags, 0 } };
                    const UINT Elements = Element ? Buffers[Buffer].Size / Element : 0;
                    /* A raw view starts at a multiple of 16 bytes. */
                    const BOOL Fits = Desc.Values[0] < Elements && Desc.Values[1] && Desc.Values[1] <= Elements - Desc.Values[0]
                                   && (Formats[Format] != DXGI_FORMAT_R32_TYPELESS || !(Desc.Values[0] % 4));

                    Hr = MakeView(Device, Resource, Kind, Formats[Format], &Desc, &Got);
                    if (Hr == (Fits ? S_OK : E_INVALIDARG) && (!Fits || (Got.Dimension == Dimension && !memcmp(Got.Values, Desc.Values, (Extended || Kind == ACCESS ? 3 : 2) * sizeof(UINT)))))
                        continue;
                    if (!Wrong++)
                        sprintf(Text, "{ %u, %u } gave %#lx { %u, %u, %#x }", Desc.Values[0], Desc.Values[1], Hr, Got.Values[0], Got.Values[1], Got.Values[2]);
                }
                ok(!Wrong, "%s, %s view %u, format %u, flags %#x: %u wrong, %s\n", Buffers[Buffer].Name, Names[Kind], Dimension, Formats[Format], Flags,
                   Wrong, Text);
            }
    Hr = MakeView(Device, Resource, Kind, DXGI_FORMAT_UNKNOWN, NULL, &Got);
    if (Buffers[Buffer].Stride)
        ok(Hr == S_OK && Got.Dimension == 1 && !Got.Values[0] && Got.Values[1] == Buffers[Buffer].Size / Buffers[Buffer].Stride,
           "%s, whole %s view: %#lx, %u { %u, %u }\n", Buffers[Buffer].Name, Names[Kind], Hr, Got.Dimension, Got.Values[0], Got.Values[1]);
    else
        ok(Hr == E_INVALIDARG, "%s, whole %s view: %#lx\n", Buffers[Buffer].Name, Names[Kind], Hr);
    DROP(Resource);
}

/* Both kinds of buffer view show a shader the same values and sizes. */
static void CheckBufferReads(ID3D11Device *Device, ID3D11DeviceContext *Context)
{
    static const char Source[] =
        "struct S { uint a; float b; uint c[2]; };\n"
        "StructuredBuffer<S> s : register(t0);\n"
        "Buffer<float4> f : register(t1);\n"
        "Buffer<uint> u : register(t2);\n"
        "ByteAddressBuffer r : register(t3);\n"
        "RWBuffer<uint> o : register(u0);\n"
        "[numthreads(1, 1, 1)] void main()\n"
        "{\n"
        "    uint n, m;\n"
        "    s.GetDimensions(n, m); o[0] = n; o[1] = m; o[2] = s[0].a; o[3] = asuint(s[1].b); o[4] = s[2].c[1]; o[5] = s[3].a;\n"
        "    f.GetDimensions(n); o[6] = n; o[7] = uint(f[0].w * 255 + 0.5); o[8] = uint(f[0].x * 255 + 0.5); o[9] = uint(f[4].x * 255 + 0.5);\n"
        "    u.GetDimensions(n); o[10] = n; o[11] = u[0]; o[12] = u[6]; o[13] = u[7];\n"
        "    r.GetDimensions(n); o[14] = n; o[15] = r.Load(0); o[16] = r.Load(12); o[17] = r.Load(16);\n"
        "}\n";
    static const struct
    {
        UINT Misc, Stride, First, Count;
        DXGI_FORMAT Format;
    } Inputs[4] =
    {
        { D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, 16, 5, 3, DXGI_FORMAT_UNKNOWN },
        { 0, 0, 9, 4, DXGI_FORMAT_R8_UNORM },
        { 0, 0, 11, 7, DXGI_FORMAT_R32_UINT },
        { D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS, 0, 8, 4, DXGI_FORMAT_R32_TYPELESS },
    };
    static const UINT Wanted[18] = { 3, 16, 0x50515253, 0x64656667, 0x7c7d7e7f, 0, 4, 255, 10, 0, 7, 0x2c2d2e2f, 0x44454647, 0, 16, 0x20212223, 0x2c2d2e2f, 0 };
    ID3D11UnorderedAccessView *Access = NULL, *NoAccess = NULL;
    ID3D11Buffer *Output = NULL, *Copy = NULL;
    ID3D11ComputeShader *Shader = NULL;
    D3D11_MAPPED_SUBRESOURCE Mapped;
    ID3DBlob *Code = NULL;
    UINT Values[64];
    HRESULT Hr;

    for (UINT Index = 0; Index < ARRAYSIZE(Values); Index++)
        Values[Index] = Index * 0x04040404 + 0x00010203;
    Hr = D3DCompile(Source, sizeof(Source) - 1, NULL, NULL, NULL, "main", "cs_5_0", 0, 0, &Code, NULL);
    ok(Hr == S_OK, "compile: %#lx\n", Hr);
    if (Hr != S_OK)
        return;
    Hr = Device->CreateComputeShader(Code->GetBufferPointer(), Code->GetBufferSize(), NULL, &Shader);
    ok(Hr == S_OK, "shader: %#lx\n", Hr);
    Code->Release();
    D3D11_BUFFER_DESC Desc = { 128, D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS };
    Hr = Device->CreateBuffer(&Desc, NULL, &Output);
    ok(Hr == S_OK, "output: %#lx\n", Hr);
    D3D11_UNORDERED_ACCESS_VIEW_DESC AccessDesc = { DXGI_FORMAT_R32_UINT, D3D11_UAV_DIMENSION_BUFFER };
    AccessDesc.Buffer.NumElements = 32;
    Hr = Device->CreateUnorderedAccessView(Output, &AccessDesc, &Access);
    ok(Hr == S_OK, "output view: %#lx\n", Hr);
    Desc = { 128, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ };
    Hr = Device->CreateBuffer(&Desc, NULL, &Copy);
    ok(Hr == S_OK, "copy: %#lx\n", Hr);
    for (UINT Extended = 0; Extended < 2 && Shader && Access && Copy; Extended++)
    {
        ID3D11ShaderResourceView *Views[4] = {}, *NoViews[4] = {};

        for (UINT Index = 0; Index < 4; Index++)
        {
            const D3D11_SUBRESOURCE_DATA Data = { Values };
            D3D11_SHADER_RESOURCE_VIEW_DESC View = { Inputs[Index].Format, D3D11_SRV_DIMENSION_BUFFER };
            ID3D11Buffer *Buffer = NULL;

            Desc = { sizeof(Values), D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, Inputs[Index].Misc, Inputs[Index].Stride };
            Hr = Device->CreateBuffer(&Desc, &Data, &Buffer);
            ok(Hr == S_OK, "input %u: %#lx\n", Index, Hr);
            if (!Buffer)
                continue;
            if (Extended || Inputs[Index].Format == DXGI_FORMAT_R32_TYPELESS)
            {
                View.ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX;
                View.BufferEx.Flags = Inputs[Index].Format == DXGI_FORMAT_R32_TYPELESS ? D3D11_BUFFEREX_SRV_FLAG_RAW : 0;
            }
            View.Buffer.FirstElement = Inputs[Index].First;
            View.Buffer.NumElements = Inputs[Index].Count;
            Hr = Device->CreateShaderResourceView(Buffer, &View, &Views[Index]);
            ok(Hr == S_OK, "extended %u, input %u: view %#lx\n", Extended, Index, Hr);
            Buffer->Release();
        }
        Context->CSSetShader(Shader, NULL, 0);
        Context->CSSetShaderResources(0, 4, Views);
        Context->CSSetUnorderedAccessViews(0, 1, &Access, NULL);
        Context->Dispatch(1, 1, 1);
        Context->CSSetUnorderedAccessViews(0, 1, &NoAccess, NULL);
        Context->CSSetShaderResources(0, 4, NoViews);
        Context->CopyResource(Copy, Output);
        Hr = Context->Map(Copy, 0, D3D11_MAP_READ, 0, &Mapped);
        ok(Hr == S_OK, "map: %#lx\n", Hr);
        for (UINT Index = 0; Hr == S_OK && Index < ARRAYSIZE(Wanted); Index++)
            ok(static_cast<const UINT *>(Mapped.pData)[Index] == Wanted[Index], "extended %u, value %u: %#x, expected %#x\n", Extended, Index,
               static_cast<const UINT *>(Mapped.pData)[Index], Wanted[Index]);
        if (Hr == S_OK)
            Context->Unmap(Copy, 0);
        for (UINT Index = 0; Index < 4; Index++)
            DROP(Views[Index]);
    }
    DROP(Copy);
    DROP(Access);
    DROP(Output);
    DROP(Shader);
}

START_TEST(view_rules)
{
    static const D3D_FEATURE_LEVEL Level = D3D_FEATURE_LEVEL_11_0;
    ID3D11DeviceContext *Context = NULL;
    ID3D11Device *Device = NULL;
    HRESULT Hr;

    Hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Device, NULL, &Context);
    ok(Hr == S_OK, "device: %#lx\n", Hr);
    if (FAILED(Hr))
        return;
    for (UINT Shape = 0; Shape < ARRAYSIZE(Shapes); Shape++)
        for (UINT Kind = 0; Kind < KINDS; Kind++)
        {
            ID3D11Resource *Resource;

            if (Shapes[Shape].Depth ? Kind == TARGET || Kind == ACCESS : Kind == DEPTH)
                continue;
            if (Kind == ACCESS && Shapes[Shape].Samples > 1)
                continue;
            Resource = MakeResource(Device, Shape, Kind);
            if (!Resource)
                continue;
            /* Windows' software adapter runs out of memory when it views a single-sample depth cube as several samples. */
            for (UINT Dimension = 0; Dimension < (Kind == DEPTH ? 8u : Kind == SHADER ? 12u : 10u); Dimension++)
                if (Kind != DEPTH || !Shapes[Shape].Cube || !Views[Kind][Dimension].Samples)
                    CheckRanges(Device, Resource, Shape, Kind, Dimension);
            CheckWhole(Device, Resource, Shape, Kind);
            DROP(Resource);
        }
    for (UINT Dimension = 1; Dimension <= 2; Dimension++)
        for (UINT Depth = 0; Depth < 2; Depth++)
            CheckFirstLayer(Device, Context, Dimension, Depth);
    for (UINT Buffer = 0; Buffer < ARRAYSIZE(Buffers); Buffer++)
    {
        CheckBuffers(Device, Buffer, SHADER);
        CheckBuffers(Device, Buffer, TARGET);
        CheckBuffers(Device, Buffer, ACCESS);
    }
    CheckBufferReads(Device, Context);
    DROP(Context);
    DROP(Device);
}
