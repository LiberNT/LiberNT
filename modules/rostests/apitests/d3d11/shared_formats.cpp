/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Which texture formats each kind of sharing accepts, and what a second device opens
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <d3d11_4.h>
#include <dxgi1_2.h>

static const UINT Kinds[] = { D3D11_RESOURCE_MISC_SHARED, D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX,
                              D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_NTHANDLE,
                              D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX | D3D11_RESOURCE_MISC_SHARED_NTHANDLE };

enum STAGE { NotMade, NoHandle, NotOpened, Different, Shared };

static STAGE Share(ID3D11Device *Maker, ID3D11Device1 *Opener, const D3D11_TEXTURE2D_DESC &Desc, HRESULT *Hr)
{
    ID3D11Texture2D *Texture = NULL, *Opened = NULL;
    D3D11_TEXTURE2D_DESC Found = {};
    IDXGIResource1 *Resource = NULL;
    STAGE Stage = NotMade;
    HANDLE Handle = NULL;

    *Hr = Maker->CreateTexture2D(&Desc, NULL, &Texture);
    if (FAILED(*Hr))
        return NotMade;
    Texture->QueryInterface(__uuidof(IDXGIResource1), (void **)&Resource);
    if (Desc.MiscFlags & D3D11_RESOURCE_MISC_SHARED_NTHANDLE)
        *Hr = Resource->CreateSharedHandle(NULL, DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE, NULL, &Handle);
    else
        *Hr = Resource->GetSharedHandle(&Handle);
    Stage = NoHandle;
    if (SUCCEEDED(*Hr))
    {
        Stage = NotOpened;
        if (Desc.MiscFlags & D3D11_RESOURCE_MISC_SHARED_NTHANDLE)
            *Hr = Opener->OpenSharedResource1(Handle, __uuidof(ID3D11Texture2D), (void **)&Opened);
        else
            *Hr = Opener->OpenSharedResource(Handle, __uuidof(ID3D11Texture2D), (void **)&Opened);
    }
    if (Opened)
    {
        Opened->GetDesc(&Found);
        Stage = memcmp(&Found, &Desc, sizeof(Desc)) ? Different : Shared;
        Opened->Release();
    }
    if (Handle && (Desc.MiscFlags & D3D11_RESOURCE_MISC_SHARED_NTHANDLE))
        CloseHandle(Handle);
    Resource->Release();
    Texture->Release();
    return Stage;
}

static void Run(D3D_DRIVER_TYPE Type)
{
    D3D11_FEATURE_DATA_D3D11_OPTIONS5 Options5 = {};
    D3D11_FEATURE_DATA_D3D11_OPTIONS4 Options4 = {};
    D3D11_FEATURE_DATA_DISPLAYABLE Displayable = {};
    ID3D11Device *Maker = NULL, *Other = NULL;
    ID3D11Device1 *Opener = NULL;

    if (FAILED(D3D11CreateDevice(NULL, Type, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Maker, NULL, NULL))
        || FAILED(D3D11CreateDevice(NULL, Type, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Other, NULL, NULL)))
    {
        skip("no driver type %u\n", Type);
        if (Maker)
            Maker->Release();
        return;
    }
    Other->QueryInterface(__uuidof(ID3D11Device1), (void **)&Opener);
    Maker->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS5, &Options5, sizeof(Options5));
    Maker->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS4, &Options4, sizeof(Options4));
    ok(Options5.SharedResourceTier == D3D11_SHARED_RESOURCE_TIER_3, "type %u: tier %u\n", Type, Options5.SharedResourceTier);
    ok(Options4.ExtendedNV12SharedTextureSupported, "type %u: no extended NV12 sharing\n", Type);
    Maker->CheckFeatureSupport(D3D11_FEATURE_DISPLAYABLE, &Displayable, sizeof(Displayable));
    ok(Displayable.SharedResourceTier == Options5.SharedResourceTier, "type %u: tiers %u and %u\n", Type, Displayable.SharedResourceTier, Options5.SharedResourceTier);
    for (UINT Format = 1; Format <= DXGI_FORMAT_B4G4R4A4_UNORM; Format++)
    {
        D3D11_FEATURE_DATA_FORMAT_SUPPORT2 Second = { (DXGI_FORMAT)Format };
        UINT Support = 0;

        Maker->CheckFormatSupport((DXGI_FORMAT)Format, &Support);
        Maker->CheckFeatureSupport(D3D11_FEATURE_FORMAT_SUPPORT2, &Second, sizeof(Second));
        if (!(Support & D3D11_FORMAT_SUPPORT_TEXTURE2D))
            continue;
        for (UINT Shape = 0; Shape < 4; Shape++)
        {
            D3D11_TEXTURE2D_DESC Desc = { 16, 16, Shape == 1 ? 2u : 1u, Shape == 2 ? 2u : 1u, (DXGI_FORMAT)Format, { 1, 0 }, D3D11_USAGE_DEFAULT,
                                          Shape == 3 ? (UINT)D3D11_BIND_RENDER_TARGET : (UINT)D3D11_BIND_SHADER_RESOURCE, 0, 0 };

            const BOOL Made = SUCCEEDED(Maker->CreateTexture2D(&Desc, NULL, NULL));

            for (UINT Kind = 0; Kind < ARRAYSIZE(Kinds); Kind++)
            {
                HRESULT Hr;
                STAGE Stage, Expected;

                Desc.MiscFlags = Kinds[Kind];
                Stage = Share(Maker, Opener, Desc, &Hr);
                Expected = Made && (Kind < 2 || (Second.OutFormatSupport2 & D3D11_FORMAT_SUPPORT2_SHAREABLE)) ? Shared : NotMade;
                ok(Stage == Expected && Hr == (Expected == Shared ? S_OK : E_INVALIDARG), "type %u, format %u, shape %u, flags %#x: stage %u, %#lx, expected stage %u\n",
                   Type, Format, Shape, Desc.MiscFlags, Stage, Hr, Expected);
            }
        }
    }
    Opener->Release();
    Other->Release();
    Maker->Release();
}

START_TEST(shared_formats)
{
    Run(D3D_DRIVER_TYPE_WARP);
    Run(D3D_DRIVER_TYPE_HARDWARE);
}
