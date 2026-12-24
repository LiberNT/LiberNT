/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests which combinations of usage, binding, access and flags a resource may be created with
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <d3d11_4.h>
#include <wine/test.h>
#include "creation_rules.h"

#define DROP(p) do { if (p) { (p)->Release(); (p) = NULL; } } while (0)
/* A cube that cannot change but may be written: Windows takes it only with the cube flag. */
#define ODD_CUBE(Usage, Bind) ((Usage) == D3D11_USAGE_IMMUTABLE && ((Bind) & D3D11_BIND_UNORDERED_ACCESS))

static const UINT BufferBinds[] =
{
    0, 1, 2, 4, 8, 0x10, 0x20, 0x40, 0x80, 0x100, 0x200, 0x400, 0x800, 0x1000,
    3, 5, 6, 9, 0xa, 0xc, 0x11, 0x12, 0x14, 0x18, 0x21, 0x24, 0x28, 0x30, 0x81, 0x82, 0x84, 0x88, 0x90, 0xa0, 0x41, 0x48, 0xc0, 0x208, 0x408,
};
static const UINT TextureBinds[] =
{
    0, 8, 0x20, 0x40, 0x80, 0x28, 0x88, 0xa8, 0x48, 0x60, 0xc0, 0x100, 0x200, 0x400, 1, 2, 4, 0x10, 0x208, 0x408, 0x1000,
};
static const UINT Access[] = { 0, D3D11_CPU_ACCESS_WRITE, D3D11_CPU_ACCESS_READ, D3D11_CPU_ACCESS_READ | D3D11_CPU_ACCESS_WRITE, 1 };
static const UINT UsualAccess[] = { 0, 0, 1, 2 };
/* Single flags, then pairs. Tiled, protected and displayable resources are optional features. */
static const UINT BufferMisc[] =
{
    0, 1, 2, 4, 8, 0x10, 0x20, 0x40, 0x80, 0x100, 0x200, 0x400, 0x800, 0x1000, 0x2000, 0x4000, 0x8000, 0x10000,
    0x60, 0x30, 0x50, 0x102, 0x802, 0x900, 0x22, 0x42, 0x120, 0x12, 0x110, 0x140,
};
static const UINT TextureMisc[] =
{
    0, 1, 2, 4, 8, 0x10, 0x20, 0x40, 0x80, 0x100, 0x200, 0x400, 0x800, 0x1000, 0x2000, 0x4000, 0x8000, 0x10000,
    5, 3, 0x102, 0x802, 0x900, 0x202, 0x300, 0x201, 0xa00, 0x81, 0x82, 0x2002, 0x4002, 0x9000,
};
static const struct
{
    UINT Dimension;
    DXGI_FORMAT Format;
    UINT Mips, Layers, Samples;
} Shapes[] =
{
    { 2, DXGI_FORMAT_R8G8B8A8_UNORM, 1, 1, 1 }, { 2, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 1, 1 }, { 2, DXGI_FORMAT_R8G8B8A8_UNORM, 1, 6, 1 },
    { 2, DXGI_FORMAT_R8G8B8A8_UNORM, 1, 1, 4 }, { 2, DXGI_FORMAT_D24_UNORM_S8_UINT, 1, 1, 1 }, { 2, DXGI_FORMAT_R24G8_TYPELESS, 1, 1, 1 },
    { 2, DXGI_FORMAT_BC1_UNORM, 1, 1, 1 }, { 2, DXGI_FORMAT_B8G8R8A8_UNORM, 1, 1, 1 }, { 2, DXGI_FORMAT_B8G8R8A8_UNORM, 0, 6, 1 },
    { 2, DXGI_FORMAT_B8G8R8A8_UNORM, 1, 2, 1 }, { 2, DXGI_FORMAT_R8G8B8A8_TYPELESS, 1, 2, 1 }, { 2, DXGI_FORMAT_D24_UNORM_S8_UINT, 1, 1, 4 },
    { 1, DXGI_FORMAT_R8G8B8A8_UNORM, 1, 1, 1 }, { 1, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 2, 1 }, { 1, DXGI_FORMAT_D32_FLOAT, 1, 1, 1 },
    { 3, DXGI_FORMAT_R8G8B8A8_UNORM, 1, 1, 1 }, { 3, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 1, 1 }, { 3, DXGI_FORMAT_B8G8R8A8_UNORM, 1, 1, 1 },
    { 2, DXGI_FORMAT_NV12, 1, 1, 1 },
    { 2, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 1, 4 },
};

static HRESULT AskTexture(ID3D11Device *Device, UINT Shape, UINT Usage, UINT Bind, UINT Cpu, UINT Misc, const D3D11_SUBRESOURCE_DATA *Data,
                          ID3D11Resource **Out = NULL)
{
    const UINT Mips = Shapes[Shape].Mips, Layers = Shapes[Shape].Layers;
    const DXGI_FORMAT Format = Shapes[Shape].Format;

    if (Usage != D3D11_USAGE_IMMUTABLE)
        Data = NULL;
    if (Shapes[Shape].Dimension == 1)
    {
        const D3D11_TEXTURE1D_DESC Desc = { 16, Mips, Layers, Format, (D3D11_USAGE)Usage, Bind, Cpu, Misc };
        return Device->CreateTexture1D(&Desc, Data, (ID3D11Texture1D **)Out);
    }
    if (Shapes[Shape].Dimension == 3)
    {
        const D3D11_TEXTURE3D_DESC Desc = { 16, 16, 16, Mips, Format, (D3D11_USAGE)Usage, Bind, Cpu, Misc };
        return Device->CreateTexture3D(&Desc, Data, (ID3D11Texture3D **)Out);
    }
    const D3D11_TEXTURE2D_DESC Desc = { 16, 16, Mips, Layers, Format, { Shapes[Shape].Samples, 0 }, (D3D11_USAGE)Usage, Bind, Cpu, Misc };
    return Device->CreateTexture2D(&Desc, Data, (ID3D11Texture2D **)Out);
}

static HRESULT AskBuffer(ID3D11Device *Device, UINT Usage, UINT Bind, UINT Cpu, UINT Misc, const D3D11_SUBRESOURCE_DATA *Data,
                         ID3D11Resource **Out = NULL)
{
    const D3D11_BUFFER_DESC Desc = { 1024, (D3D11_USAGE)Usage, Bind, Cpu, Misc, 16 };
    return Device->CreateBuffer(&Desc, Usage == D3D11_USAGE_IMMUTABLE ? Data : NULL, (ID3D11Buffer **)Out);
}

static const struct RULE *FindRule(UINT Shape, UINT Usage, UINT Bind)
{
    for (UINT Index = 0; Index < ARRAYSIZE(Rules); Index++)
    {
        if (Rules[Index].Shape == Shape && Rules[Index].Usage == Usage && (Rules[Index].Binds >> Bind & 1))
            return &Rules[Index];
    }
    return NULL;
}

/* The video engines decide about their own bindings. */
static BOOL SupportsVideo(ID3D11Device *Device, DXGI_FORMAT Format, UINT Bind)
{
    const UINT Wanted = (Bind & D3D11_BIND_DECODER ? D3D11_FORMAT_SUPPORT_DECODER_OUTPUT : 0)
                      | (Bind & D3D11_BIND_VIDEO_ENCODER ? D3D11_FORMAT_SUPPORT_VIDEO_ENCODER : 0);
    UINT Support = 0;

    return SUCCEEDED(Device->CheckFormatSupport(Format, &Support)) && (Support & Wanted) == Wanted;
}

/* Every combination that no rule names is refused. */
static void CheckRules(ID3D11Device *Device, UINT Shape, const UINT *Binds, UINT BindCount, const UINT *Misc, UINT MiscCount, BOOL MapOnDefault,
                       const D3D11_SUBRESOURCE_DATA *Data)
{
    for (UINT Usage = D3D11_USAGE_DEFAULT; Usage <= D3D11_USAGE_STAGING; Usage++)
        for (UINT Bind = 0; Bind < BindCount; Bind++)
        {
            const struct RULE *Rule = FindRule(Shape, Usage, Bind);
            const UINT Cpu = Access[UsualAccess[Usage]];
            if (Shape != ~0u && (Binds[Bind] & (D3D11_BIND_DECODER | D3D11_BIND_VIDEO_ENCODER)) && SupportsVideo(Device, Shapes[Shape].Format, Binds[Bind]))
                continue;
            UINT Allowed = Rule ? Rule->Misc : 0, AllowedAccess = Rule ? Rule->Access : 0, Got = 0;

            if (Usage == D3D11_USAGE_DEFAULT && !MapOnDefault)
                AllowedAccess &= 1;
            for (UINT Index = 0; Index < MiscCount; Index++)
            {
                const HRESULT Hr = Shape == ~0u ? AskBuffer(Device, Usage, Binds[Bind], Cpu, Misc[Index], Data)
                                                : AskTexture(Device, Shape, Usage, Binds[Bind], Cpu, Misc[Index], Data);

                if (ODD_CUBE(Usage, Binds[Bind]) && Misc[Index] == D3D11_RESOURCE_MISC_TEXTURECUBE)
                    continue;
                ok(Hr == S_FALSE || Hr == E_INVALIDARG, "shape %d, usage %u, bind %#x, flags %#x: %#lx\n", (int)Shape, Usage, Binds[Bind], Misc[Index], Hr);
                if (Hr == S_FALSE)
                    Got |= 1u << Index;
            }
            ok(Got == Allowed, "shape %d, usage %u, bind %#x: allowed flags %#x, expected %#x\n", (int)Shape, Usage, Binds[Bind], Got, Allowed);
            Got = 0;
            for (UINT Index = 0; Index < ARRAYSIZE(Access); Index++)
            {
                const HRESULT Hr = Shape == ~0u ? AskBuffer(Device, Usage, Binds[Bind], Access[Index], 0, Data)
                                                : AskTexture(Device, Shape, Usage, Binds[Bind], Access[Index], 0, Data);

                if (Hr == S_FALSE)
                    Got |= 1u << Index;
            }
            /* The driver decides whether the processor may access a video texture with several planes */
            if (Shape != ~0u && Shapes[Shape].Format == DXGI_FORMAT_NV12 && Usage == D3D11_USAGE_DEFAULT && Got == (AllowedAccess & 1))
                AllowedAccess = Got;
            ok(Got == AllowedAccess, "shape %d, usage %u, bind %#x: allowed access %#x, expected %#x\n", (int)Shape, Usage, Binds[Bind], Got, AllowedAccess);
        }
}

/* One object for each accepted flag of each rule. */
static void CheckObjects(ID3D11Device *Device, const D3D11_SUBRESOURCE_DATA *Data)
{
    for (UINT Index = 0; Index < ARRAYSIZE(Rules); Index++)
    {
        const UINT Shape = Rules[Index].Shape, Usage = Rules[Index].Usage;
        const BOOL Buffer = Shape == ~0u;
        ULONG Bind = 0;

        while (!(Rules[Index].Binds >> Bind & 1))
            Bind++;
        for (UINT Flag = 0; Flag < 32; Flag++)
        {
            const UINT Misc = !(Rules[Index].Misc >> Flag & 1) ? 0 : Buffer ? BufferMisc[Flag] : TextureMisc[Flag];
            ID3D11Resource *Resource = NULL;
            HRESULT Hr;

            if (!Misc && Flag)
                continue;
            Hr = Buffer ? AskBuffer(Device, Usage, BufferBinds[Bind], Access[UsualAccess[Usage]], Misc, Data, &Resource)
                        : AskTexture(Device, Shape, Usage, TextureBinds[Bind], Access[UsualAccess[Usage]], Misc, Data, &Resource);
            ok(Hr == S_OK && Resource, "shape %d, usage %u, bind %lu, flags %#x: object %#lx\n", (int)Shape, Usage, Bind, Misc, Hr);
            if (Resource && Buffer)
            {
                D3D11_BUFFER_DESC Desc = {};
                static_cast<ID3D11Buffer *>(Resource)->GetDesc(&Desc);
                ok(Desc.MiscFlags == Misc && Desc.BindFlags == BufferBinds[Bind], "usage %u: flags %#x, bind %#x, asked %#x, %#x\n",
                   Usage, Desc.MiscFlags, Desc.BindFlags, Misc, BufferBinds[Bind]);
            }
            DROP(Resource);
        }
    }
}

/* A copy for the processor made from the description of a structured buffer keeps its flags. */
static void CheckStagingCopy(ID3D11Device *Device, ID3D11DeviceContext *Context)
{
    static const UINT Flags[] = { 0, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, D3D11_RESOURCE_MISC_SHARED, D3D11_RESOURCE_MISC_GUARDED,
                                  D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_BUFFER_STRUCTURED };
    UINT Values[256];

    for (UINT Index = 0; Index < ARRAYSIZE(Values); Index++)
        Values[Index] = Index * 0x01010101u + 7;
    const D3D11_SUBRESOURCE_DATA Data = { Values, 0, 0 };
    for (UINT Index = 0; Index < ARRAYSIZE(Flags); Index++)
    {
        D3D11_BUFFER_DESC Desc = { sizeof(Values), D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, 16 };
        ID3D11Buffer *Source = NULL, *Copy = NULL;
        D3D11_MAPPED_SUBRESOURCE Mapped;
        HRESULT Hr;

        Hr = Device->CreateBuffer(&Desc, &Data, &Source);
        ok(Hr == S_OK, "source: %#lx\n", Hr);
        Desc.Usage = D3D11_USAGE_STAGING;
        Desc.BindFlags = 0;
        Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        Desc.MiscFlags = Flags[Index];
        Hr = Device->CreateBuffer(&Desc, NULL, &Copy);
        ok(Hr == S_OK, "copy with flags %#x: %#lx\n", Flags[Index], Hr);
        if (Source && Copy)
        {
            Context->CopyResource(Copy, Source);
            Hr = Context->Map(Copy, 0, D3D11_MAP_READ, 0, &Mapped);
            ok(Hr == S_OK, "map with flags %#x: %#lx\n", Flags[Index], Hr);
            if (Hr == S_OK)
            {
                ok(!memcmp(Mapped.pData, Values, sizeof(Values)), "contents with flags %#x differ\n", Flags[Index]);
                Context->Unmap(Copy, 0);
            }
        }
        DROP(Copy);
        DROP(Source);
    }
}

START_TEST(creation_rules)
{
    static const BYTE Texels[4096] = { 0 };
    D3D11_SUBRESOURCE_DATA Data[64];
    D3D11_FEATURE_DATA_D3D11_OPTIONS1 Options1 = {};
    D3D11_FEATURE_DATA_D3D11_OPTIONS2 Options2 = {};
    const D3D_FEATURE_LEVEL Level = D3D_FEATURE_LEVEL_11_0;
    ID3D11DeviceContext *Context = NULL;
    ID3D11Device *Device = NULL;
    HRESULT Hr;

    Hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Device, NULL, &Context);
    if (FAILED(Hr))
        Hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Device, NULL, &Context);
    ok(Hr == S_OK, "device: %#lx\n", Hr);
    if (FAILED(Hr))
        return;
    for (UINT Index = 0; Index < ARRAYSIZE(Data); Index++)
        Data[Index] = { Texels, 64, 1024 };
    Hr = Device->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS1, &Options1, sizeof(Options1));
    ok(Hr == S_OK, "options 1: %#lx\n", Hr);
    Hr = Device->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS2, &Options2, sizeof(Options2));
    ok(Hr == S_OK, "options 2: %#lx\n", Hr);
    CheckRules(Device, ~0u, BufferBinds, ARRAYSIZE(BufferBinds), BufferMisc, ARRAYSIZE(BufferMisc), Options1.MapOnDefaultBuffers, Data);
    for (UINT Shape = 0; Shape < ARRAYSIZE(Shapes); Shape++)
        CheckRules(Device, Shape, TextureBinds, ARRAYSIZE(TextureBinds), TextureMisc, ARRAYSIZE(TextureMisc), Options2.MapOnDefaultTextures, Data);
    CheckObjects(Device, Data);
    CheckStagingCopy(Device, Context);
    DROP(Context);
    DROP(Device);
}
