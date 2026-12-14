/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which plane of a planar texture a Direct3D 11 view selects, and that planes bind independently
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define WIDL_EXPLICIT_AGGREGATE_RETURNS
#include <apitest.h>
#include <initguid.h>
#include <d3d11_4.h>

#define check_hr(Result, Wanted, ...) do { HRESULT HrGot = (Result); char Text[128]; \
    sprintf(Text, __VA_ARGS__); ok(HrGot == (HRESULT)(Wanted), "%s returned %#lx, expected %#lx\n", Text, HrGot, (HRESULT)(Wanted)); } while (0)
#define DROP(Object) do { if (Object) { (Object)->Release(); (Object) = NULL; } } while (0)

static const UINT Size = 64;
static const UINT AllBinds = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET | D3D11_BIND_UNORDERED_ACCESS;

static ID3D11Texture2D *MakeTexture(ID3D11Device3 *Device, DXGI_FORMAT Format, UINT Bind, UINT Layers)
{
    D3D11_TEXTURE2D_DESC Desc = {};
    ID3D11Texture2D *Texture = NULL;

    Desc.Width = Desc.Height = Size;
    Desc.MipLevels = 1;
    Desc.ArraySize = Layers;
    Desc.Format = Format;
    Desc.SampleDesc.Count = 1;
    Desc.BindFlags = Bind;
    check_hr(Device->CreateTexture2D(&Desc, NULL, &Texture), S_OK, "CreateTexture2D(%d, %#x)", Format, Bind);
    return Texture;
}

static void CheckShaderView(ID3D11Device3 *Device, ID3D11Texture2D *Texture, DXGI_FORMAT Format, UINT Plane, BOOL Array, HRESULT Wanted)
{
    D3D11_SHADER_RESOURCE_VIEW_DESC1 Desc = {}, Got = {};
    ID3D11ShaderResourceView1 *View = NULL;

    Desc.Format = Format;
    if (Array)
    {
        Desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
        Desc.Texture2DArray.MipLevels = Desc.Texture2DArray.ArraySize = 1;
        Desc.Texture2DArray.PlaneSlice = Plane;
    }
    else
    {
        Desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        Desc.Texture2D.MipLevels = 1;
        Desc.Texture2D.PlaneSlice = Plane;
    }
    check_hr(Device->CreateShaderResourceView1(Texture, &Desc, &View), Wanted, "Shader view format %d plane %u array %d", Format, Plane, Array);
    if (View)
    {
        View->GetDesc1(&Got);
        ok((Array ? Got.Texture2DArray.PlaneSlice : Got.Texture2D.PlaneSlice) == Plane, "Shader view format %d: wrong plane\n", Format);
    }
    DROP(View);
}

static void CheckTargetView(ID3D11Device3 *Device, ID3D11Texture2D *Texture, DXGI_FORMAT Format, UINT Plane, BOOL Array, HRESULT Wanted)
{
    D3D11_RENDER_TARGET_VIEW_DESC1 Desc = {}, Got = {};
    ID3D11RenderTargetView1 *View = NULL;

    Desc.Format = Format;
    if (Array)
    {
        Desc.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2DARRAY;
        Desc.Texture2DArray.ArraySize = 1;
        Desc.Texture2DArray.PlaneSlice = Plane;
    }
    else
    {
        Desc.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
        Desc.Texture2D.PlaneSlice = Plane;
    }
    check_hr(Device->CreateRenderTargetView1(Texture, &Desc, &View), Wanted, "Target view format %d plane %u array %d", Format, Plane, Array);
    if (View)
    {
        View->GetDesc1(&Got);
        ok((Array ? Got.Texture2DArray.PlaneSlice : Got.Texture2D.PlaneSlice) == Plane, "Target view format %d: wrong plane\n", Format);
    }
    DROP(View);
}

static void CheckAccessView(ID3D11Device3 *Device, ID3D11Texture2D *Texture, DXGI_FORMAT Format, UINT Plane, HRESULT Wanted)
{
    D3D11_UNORDERED_ACCESS_VIEW_DESC1 Desc = {}, Got = {};
    ID3D11UnorderedAccessView1 *View = NULL;

    Desc.Format = Format;
    Desc.ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D;
    Desc.Texture2D.PlaneSlice = Plane;
    check_hr(Device->CreateUnorderedAccessView1(Texture, &Desc, &View), Wanted, "Access view format %d plane %u", Format, Plane);
    if (View)
    {
        View->GetDesc1(&Got);
        ok(Got.Texture2D.PlaneSlice == Plane, "Access view format %d: wrong plane\n", Format);
    }
    DROP(View);
}

static ID3D11ShaderResourceView *PlainShaderView(ID3D11Device3 *Device, ID3D11Texture2D *Texture, DXGI_FORMAT Format, UINT Plane)
{
    D3D11_SHADER_RESOURCE_VIEW_DESC Desc = {};
    D3D11_SHADER_RESOURCE_VIEW_DESC1 Got = {};
    ID3D11ShaderResourceView *View = NULL;
    ID3D11ShaderResourceView1 *View1 = NULL;

    Desc.Format = Format;
    Desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    Desc.Texture2D.MipLevels = 1;
    check_hr(Device->CreateShaderResourceView(Texture, &Desc, &View), S_OK, "CreateShaderResourceView(%d)", Format);
    if (View && SUCCEEDED(View->QueryInterface(IID_PPV_ARGS(&View1))))
    {
        View1->GetDesc1(&Got);
        ok(Got.Texture2D.PlaneSlice == Plane, "Plain shader view format %d is of plane %u, expected %u\n", Format, Got.Texture2D.PlaneSlice, Plane);
        View1->Release();
    }
    return View;
}

static ID3D11RenderTargetView *PlainTargetView(ID3D11Device3 *Device, ID3D11Texture2D *Texture, DXGI_FORMAT Format, UINT Plane)
{
    D3D11_RENDER_TARGET_VIEW_DESC Desc = {};
    D3D11_RENDER_TARGET_VIEW_DESC1 Got = {};
    ID3D11RenderTargetView *View = NULL;
    ID3D11RenderTargetView1 *View1 = NULL;

    Desc.Format = Format;
    Desc.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
    check_hr(Device->CreateRenderTargetView(Texture, &Desc, &View), S_OK, "CreateRenderTargetView(%d)", Format);
    if (View && SUCCEEDED(View->QueryInterface(IID_PPV_ARGS(&View1))))
    {
        View1->GetDesc1(&Got);
        ok(Got.Texture2D.PlaneSlice == Plane, "Plain target view format %d is of plane %u, expected %u\n", Format, Got.Texture2D.PlaneSlice, Plane);
        View1->Release();
    }
    return View;
}

static ID3D11UnorderedAccessView *PlainAccessView(ID3D11Device3 *Device, ID3D11Texture2D *Texture, DXGI_FORMAT Format, UINT Plane)
{
    D3D11_UNORDERED_ACCESS_VIEW_DESC Desc = {};
    D3D11_UNORDERED_ACCESS_VIEW_DESC1 Got = {};
    ID3D11UnorderedAccessView *View = NULL;
    ID3D11UnorderedAccessView1 *View1 = NULL;

    Desc.Format = Format;
    Desc.ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D;
    check_hr(Device->CreateUnorderedAccessView(Texture, &Desc, &View), S_OK, "CreateUnorderedAccessView(%d)", Format);
    if (View && SUCCEEDED(View->QueryInterface(IID_PPV_ARGS(&View1))))
    {
        View1->GetDesc1(&Got);
        ok(Got.Texture2D.PlaneSlice == Plane, "Plain access view format %d is of plane %u, expected %u\n", Format, Got.Texture2D.PlaneSlice, Plane);
        View1->Release();
    }
    return View;
}

static void CheckBoundShaderViews(ID3D11DeviceContext *Context, ID3D11ShaderResourceView *First, ID3D11ShaderResourceView *Second, const char *Text)
{
    ID3D11ShaderResourceView *Got[2] = {};

    Context->PSGetShaderResources(0, 2, Got);
    ok(Got[0] == First, "%s: the luma shader view is %p, expected %p\n", Text, Got[0], First);
    ok(Got[1] == Second, "%s: the chroma shader view is %p, expected %p\n", Text, Got[1], Second);
    DROP(Got[0]);
    DROP(Got[1]);
}

static void TestSinglePlane(ID3D11Device3 *Device)
{
    ID3D11Texture2D *Texture = MakeTexture(Device, DXGI_FORMAT_R8G8B8A8_UNORM, AllBinds, 1);

    if (Texture)
    {
        for (UINT Plane = 0; Plane < 2; ++Plane)
        {
            HRESULT Wanted = Plane ? E_INVALIDARG : S_OK;

            CheckShaderView(Device, Texture, DXGI_FORMAT_R8G8B8A8_UNORM, Plane, FALSE, Wanted);
            CheckShaderView(Device, Texture, DXGI_FORMAT_R8G8B8A8_UNORM, Plane, TRUE, Wanted);
            CheckTargetView(Device, Texture, DXGI_FORMAT_R8G8B8A8_UNORM, Plane, FALSE, Wanted);
            CheckAccessView(Device, Texture, DXGI_FORMAT_R8G8B8A8_UNORM, Plane, Wanted);
        }
    }
    DROP(Texture);

    Texture = MakeTexture(Device, DXGI_FORMAT_R24G8_TYPELESS, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_DEPTH_STENCIL, 1);
    if (Texture)
    {
        CheckShaderView(Device, Texture, DXGI_FORMAT_R24_UNORM_X8_TYPELESS, 0, FALSE, S_OK);
        CheckShaderView(Device, Texture, DXGI_FORMAT_R24_UNORM_X8_TYPELESS, 1, FALSE, E_INVALIDARG);
        CheckShaderView(Device, Texture, DXGI_FORMAT_X24_TYPELESS_G8_UINT, 0, FALSE, S_OK);
        CheckShaderView(Device, Texture, DXGI_FORMAT_X24_TYPELESS_G8_UINT, 1, FALSE, E_INVALIDARG);
    }
    DROP(Texture);
}

static void TestTwoPlanes(ID3D11Device3 *Device, DXGI_FORMAT Format, const DXGI_FORMAT (&Luma)[2], const DXGI_FORMAT (&Chroma)[2])
{
    ID3D11Texture2D *Texture = MakeTexture(Device, Format, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, 1);

    if (Texture)
    {
        for (UINT i = 0; i < 2; ++i)
        {
            for (UINT Plane = 0; Plane < 3; ++Plane)
            {
                for (UINT Array = 0; Array < 2; ++Array)
                {
                    CheckShaderView(Device, Texture, Luma[i], Plane, Array, Plane == 0 ? S_OK : E_INVALIDARG);
                    CheckShaderView(Device, Texture, Chroma[i], Plane, Array, Plane == 1 ? S_OK : E_INVALIDARG);
                    CheckTargetView(Device, Texture, Luma[i], Plane, Array, Plane == 0 ? S_OK : E_INVALIDARG);
                    CheckTargetView(Device, Texture, Chroma[i], Plane, Array, Plane == 1 ? S_OK : E_INVALIDARG);
                }
            }
        }
        CheckShaderView(Device, Texture, Format, 0, FALSE, E_INVALIDARG);
        CheckShaderView(Device, Texture, DXGI_FORMAT_UNKNOWN, 0, FALSE, E_INVALIDARG);
        CheckShaderView(Device, Texture, DXGI_FORMAT_UNKNOWN, 1, FALSE, E_INVALIDARG);
    }
    DROP(Texture);
}

static void TestShaderAndTarget(ID3D11Device3 *Device, ID3D11DeviceContext *Context)
{
    ID3D11Texture2D *Texture = MakeTexture(Device, DXGI_FORMAT_NV12, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, 1);
    ID3D11ShaderResourceView *Views[2] = {};
    ID3D11RenderTargetView *Targets[2] = {}, *None = NULL, *Bound[2] = {};

    if (!Texture)
        return;
    Views[0] = PlainShaderView(Device, Texture, DXGI_FORMAT_R8_UNORM, 0);
    Views[1] = PlainShaderView(Device, Texture, DXGI_FORMAT_R8G8_UNORM, 1);
    Targets[0] = PlainTargetView(Device, Texture, DXGI_FORMAT_R8_UNORM, 0);
    Targets[1] = PlainTargetView(Device, Texture, DXGI_FORMAT_R8G8_UNORM, 1);
    if (Views[0] && Views[1] && Targets[0] && Targets[1])
    {
        Context->PSSetShaderResources(0, 2, Views);
        CheckBoundShaderViews(Context, Views[0], Views[1], "No target");
        Context->OMSetRenderTargets(1, &Targets[1], NULL);
        CheckBoundShaderViews(Context, Views[0], NULL, "Chroma target");
        Context->PSSetShaderResources(0, 2, Views);
        CheckBoundShaderViews(Context, Views[0], NULL, "Views set under a chroma target");
        Context->OMSetRenderTargets(1, &Targets[0], NULL);
        CheckBoundShaderViews(Context, NULL, NULL, "Luma target");
        Context->PSSetShaderResources(0, 2, Views);
        CheckBoundShaderViews(Context, NULL, Views[1], "Views set under a luma target");
        Context->OMSetRenderTargets(1, &None, NULL);

        Context->OMSetRenderTargets(1, &Targets[0], NULL);
        Context->OMGetRenderTargets(1, Bound, NULL);
        ok(Bound[0] == Targets[0], "The luma target is %p, expected %p\n", Bound[0], Targets[0]);
        DROP(Bound[0]);
    }
    Context->ClearState();
    for (UINT i = 0; i < 2; ++i)
    {
        DROP(Targets[i]);
        DROP(Views[i]);
    }
    DROP(Texture);
}

static void TestAccess(ID3D11Device3 *Device, ID3D11DeviceContext *Context)
{
    D3D11_FEATURE_DATA_FORMAT_SUPPORT2 Support = { DXGI_FORMAT_NV12, 0 };
    D3D11_TEXTURE2D_DESC Desc = {};
    ID3D11Texture2D *Texture, *Staging = NULL;
    ID3D11UnorderedAccessView *Views[2] = {}, *Got[2] = {}, *Pair[2];
    D3D11_MAPPED_SUBRESOURCE Map;
    const UINT Values[2][4] = { { 0x55, 0, 0, 0 }, { 0x11, 0x22, 0, 0 } };

    Device->CheckFeatureSupport(D3D11_FEATURE_FORMAT_SUPPORT2, &Support, sizeof(Support));
    if (!(Support.OutFormatSupport2 & D3D11_FORMAT_SUPPORT2_UAV_TYPED_STORE))
    {
        skip("The adapter has no unordered access to NV12\n");
        return;
    }
    Texture = MakeTexture(Device, DXGI_FORMAT_NV12, AllBinds, 1);
    if (!Texture)
        return;
    for (UINT Plane = 0; Plane < 3; ++Plane)
    {
        CheckAccessView(Device, Texture, DXGI_FORMAT_R8_UINT, Plane, Plane == 0 ? S_OK : E_INVALIDARG);
        CheckAccessView(Device, Texture, DXGI_FORMAT_R8G8_UINT, Plane, Plane == 1 ? S_OK : E_INVALIDARG);
    }
    Views[0] = PlainAccessView(Device, Texture, DXGI_FORMAT_R8_UINT, 0);
    Views[1] = PlainAccessView(Device, Texture, DXGI_FORMAT_R8G8_UINT, 1);
    if (Views[0] && Views[1])
    {
        Context->CSSetUnorderedAccessViews(0, 2, Views, NULL);
        Context->CSGetUnorderedAccessViews(0, 2, Got);
        ok(Got[0] == Views[0], "Slot 0 holds %p, expected the luma plane %p\n", Got[0], Views[0]);
        ok(Got[1] == Views[1], "Slot 1 holds %p, expected the chroma plane %p\n", Got[1], Views[1]);
        DROP(Got[0]);
        DROP(Got[1]);
        Context->ClearState();

        Pair[0] = Pair[1] = Views[0];
        Context->CSSetUnorderedAccessViews(0, 1, &Views[1], NULL);
        Context->CSSetUnorderedAccessViews(1, 1, &Pair[1], NULL);
        Context->CSGetUnorderedAccessViews(0, 2, Got);
        ok(Got[0] == Views[1], "Slot 0 holds %p, expected the chroma plane %p\n", Got[0], Views[1]);
        ok(Got[1] == Views[0], "Slot 1 holds %p, expected the luma plane %p\n", Got[1], Views[0]);
        DROP(Got[0]);
        DROP(Got[1]);
        Context->ClearState();

        Context->ClearUnorderedAccessViewUint(Views[0], Values[0]);
        Context->ClearUnorderedAccessViewUint(Views[1], Values[1]);
        Texture->GetDesc(&Desc);
        Desc.Usage = D3D11_USAGE_STAGING;
        Desc.BindFlags = 0;
        Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        check_hr(Device->CreateTexture2D(&Desc, NULL, &Staging), S_OK, "CreateTexture2D(staging)");
        if (Staging)
        {
            Context->CopyResource(Staging, Texture);
            check_hr(Context->Map(Staging, 0, D3D11_MAP_READ, 0, &Map), S_OK, "Map");
            const BYTE *Bytes = (const BYTE *)Map.pData;
            UINT BadLuma = 0, BadChroma = 0;
            for (UINT y = 0; y < Size; ++y)
                for (UINT x = 0; x < Size; ++x)
                    BadLuma += Bytes[y * Map.RowPitch + x] != 0x55;
            for (UINT y = 0; y < Size / 2; ++y)
                for (UINT x = 0; x < Size; ++x)
                    BadChroma += Bytes[(Size + y) * Map.RowPitch + x] != (x & 1 ? 0x22 : 0x11);
            ok(BadLuma == 0, "%u luma bytes are wrong\n", BadLuma);
            ok(BadChroma == 0, "%u chroma bytes are wrong\n", BadChroma);
            Context->Unmap(Staging, 0);
        }
        DROP(Staging);
    }
    DROP(Views[0]);
    DROP(Views[1]);
    DROP(Texture);
}

START_TEST(plane_views)
{
    static const DXGI_FORMAT Luma8[2] = { DXGI_FORMAT_R8_UNORM, DXGI_FORMAT_R8_UINT };
    static const DXGI_FORMAT Chroma8[2] = { DXGI_FORMAT_R8G8_UNORM, DXGI_FORMAT_R8G8_UINT };
    static const DXGI_FORMAT Luma16[2] = { DXGI_FORMAT_R16_UNORM, DXGI_FORMAT_R16_UINT };
    static const DXGI_FORMAT Chroma16[2] = { DXGI_FORMAT_R16G16_UNORM, DXGI_FORMAT_R16G16_UINT };
    static const D3D_FEATURE_LEVEL Level = D3D_FEATURE_LEVEL_11_0;
    const UINT Needed = D3D11_FORMAT_SUPPORT_TEXTURE2D | D3D11_FORMAT_SUPPORT_SHADER_LOAD | D3D11_FORMAT_SUPPORT_RENDER_TARGET;
    ID3D11Device *Device = NULL;
    ID3D11Device3 *Device3 = NULL;
    ID3D11DeviceContext *Context = NULL;
    UINT Support;
    HRESULT Result;

    Result = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Device, NULL, &Context);
    if (FAILED(Result))
        Result = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Device, NULL, &Context);
    check_hr(Result, S_OK, "D3D11CreateDevice");
    if (FAILED(Result))
        return;
    check_hr(Device->QueryInterface(IID_PPV_ARGS(&Device3)), S_OK, "QueryInterface(ID3D11Device3)");
    if (Device3)
    {
        TestSinglePlane(Device3);
        Support = 0;
        if (SUCCEEDED(Device->CheckFormatSupport(DXGI_FORMAT_NV12, &Support)) && (Support & Needed) == Needed)
        {
            TestTwoPlanes(Device3, DXGI_FORMAT_NV12, Luma8, Chroma8);
            TestShaderAndTarget(Device3, Context);
            TestAccess(Device3, Context);
        }
        else
        {
            skip("The adapter cannot render to NV12\n");
        }
        Support = 0;
        if (SUCCEEDED(Device->CheckFormatSupport(DXGI_FORMAT_P010, &Support)) && (Support & Needed) == Needed)
            TestTwoPlanes(Device3, DXGI_FORMAT_P010, Luma16, Chroma16);
        else
            skip("The adapter cannot render to P010\n");
    }
    DROP(Device3);
    DROP(Context);
    DROP(Device);
}
