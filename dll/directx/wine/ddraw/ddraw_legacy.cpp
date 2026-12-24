/*
 * PROJECT:     LiberNT DirectDraw
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Direct3D 2, 3, 5 and 6 interfaces on top of the Direct3D 7 device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ddraw_d3d7.h"

static const D7Matrix LegacyIdentity = { { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 }, { 0, 0, 0, 1 } } };

enum LegacyKind { LEGACY_FREE, LEGACY_TEXTURE, LEGACY_MATERIAL, LEGACY_MATRIX };

struct LegacyHandle
{
    void *object;
    LegacyKind kind;
};

static SRWLOCK g_handle_lock = SRWLOCK_INIT;
static std::vector<LegacyHandle> g_handles;

static DWORD LegacyNewHandle(void *object, LegacyKind kind)
{
    AcquireSRWLockExclusive(&g_handle_lock);
    size_t slot = 0;
    while (slot < g_handles.size() && g_handles[slot].kind != LEGACY_FREE) ++slot;
    if (slot == g_handles.size()) g_handles.push_back({ object, kind });
    else g_handles[slot] = { object, kind };
    ReleaseSRWLockExclusive(&g_handle_lock);
    return (DWORD)(slot + 1);
}

template <typename T> static T *LegacyObject(DWORD handle, LegacyKind kind)
{
    void *object = NULL;
    AcquireSRWLockShared(&g_handle_lock);
    if (handle && handle <= g_handles.size() && g_handles[handle - 1].kind == kind) object = g_handles[handle - 1].object;
    ReleaseSRWLockShared(&g_handle_lock);
    return static_cast<T *>(object);
}

static void LegacySetHandle(DWORD handle, void *object)
{
    if (!handle) return;
    AcquireSRWLockExclusive(&g_handle_lock);
    g_handles[handle - 1].object = object;
    ReleaseSRWLockExclusive(&g_handle_lock);
}

void LegacyFreeHandle(DWORD handle)
{
    if (!handle) return;
    AcquireSRWLockExclusive(&g_handle_lock);
    g_handles[handle - 1] = { NULL, LEGACY_FREE };
    ReleaseSRWLockExclusive(&g_handle_lock);
}

static DWORD LegacyTextureHandle(DDrawSurface *surface)
{
    if (!surface) return 0;
    if (!surface->TextureHandle()) surface->TextureHandle() = LegacyNewHandle(surface, LEGACY_TEXTURE);
    return surface->TextureHandle();
}

STDMETHODIMP DDrawSurface::Texture1::GetHandle(LPDIRECT3DDEVICE device, LPD3DTEXTUREHANDLE handle)
{
    if (!device || !handle) return DDERR_INVALIDPARAMS;
    *handle = LegacyTextureHandle(p);
    return D3D_OK;
}

STDMETHODIMP DDrawSurface::Texture2::GetHandle(LPDIRECT3DDEVICE2 device, LPD3DTEXTUREHANDLE handle)
{
    if (!device || !handle) return DDERR_INVALIDPARAMS;
    *handle = LegacyTextureHandle(p);
    return D3D_OK;
}

HRESULT DDrawSurface::LoadTexture(IUnknown *source)
{
    DDrawSurface *from = FromIUnknown(source), *to = this;
    if (!from) return DDERR_INVALIDPARAMS;
    if (from == to) return D3D_OK;
    for (; to && from; to = D7NextLevel(to), from = D7NextLevel(from))
    {
        to->m_desc.ddsCaps.dwCaps &= ~DDSCAPS_ALLOCONLOAD;
        if (from->m_palette)
        {
            PALETTEENTRY entries[256];
            UINT count = from->m_palette->EntryCount();
            if (!to->m_palette) return DDERR_NOPALETTEATTACHED;
            if (count > to->m_palette->EntryCount()) count = to->m_palette->EntryCount();
            memcpy(entries, from->m_palette->Entries(), sizeof(entries));
            to->m_palette->SetEntries(0, 0, count, entries);
        }
        if (from->m_desc.dwWidth != to->m_desc.dwWidth || from->m_desc.dwHeight != to->m_desc.dwHeight)
            return D3DERR_TEXTURE_LOAD_FAILED;
        if (from->m_ck_flags & DDCKEY_SRCBLT) to->CopyColorKeys(from->m_desc, DDCKEY_SRCBLT);
        HRESULT hr = to->BltCore(NULL, from, NULL, DDBLT_WAIT, NULL);
        if (FAILED(hr)) return D3DERR_TEXTURE_LOAD_FAILED;
    }
    return D3D_OK;
}

static void LegacyFillDesc(const d3d9::D3DCAPS9 &from, const GUID &guid, D3DDEVICEDESC *to)
{
    D3DDEVICEDESC7 caps;
    D7FillCaps(from, guid, &caps);
    memset(to, 0, sizeof(*to));
    to->dwSize = sizeof(*to);
    to->dwFlags = D3DDD_COLORMODEL | D3DDD_DEVCAPS | D3DDD_TRANSFORMCAPS | D3DDD_LIGHTINGCAPS | D3DDD_BCLIPPING |
                  D3DDD_LINECAPS | D3DDD_TRICAPS | D3DDD_DEVICERENDERBITDEPTH | D3DDD_DEVICEZBUFFERBITDEPTH |
                  D3DDD_MAXBUFFERSIZE | D3DDD_MAXVERTEXCOUNT;
    to->dcmColorModel = D3DCOLOR_RGB;
    to->dwDevCaps = caps.dwDevCaps;
    to->dtcTransformCaps.dwSize = sizeof(to->dtcTransformCaps);
    to->dtcTransformCaps.dwCaps = D3DTRANSFORMCAPS_CLIP;
    to->bClipping = TRUE;
    to->dlcLightingCaps.dwSize = sizeof(to->dlcLightingCaps);
    to->dlcLightingCaps.dwCaps = D3DLIGHTCAPS_POINT | D3DLIGHTCAPS_SPOT | D3DLIGHTCAPS_DIRECTIONAL |
                                 D3DLIGHTCAPS_PARALLELPOINT;
    to->dlcLightingCaps.dwLightingModel = D3DLIGHTINGMODEL_RGB;
    to->dlcLightingCaps.dwNumLights = caps.dwMaxActiveLights;
    to->dpcLineCaps = caps.dpcLineCaps;
    to->dpcTriCaps = caps.dpcTriCaps;
    to->dwDeviceRenderBitDepth = caps.dwDeviceRenderBitDepth;
    to->dwDeviceZBufferBitDepth = caps.dwDeviceZBufferBitDepth;
    /* Games size one vertex buffer by this and rewrite all of it for every draw */
    to->dwMaxVertexCount = 2048;
    to->dwMinTextureWidth = caps.dwMinTextureWidth;
    to->dwMinTextureHeight = caps.dwMinTextureHeight;
    to->dwMaxTextureWidth = caps.dwMaxTextureWidth;
    to->dwMaxTextureHeight = caps.dwMaxTextureHeight;
    to->dwMinStippleWidth = 1;
    to->dwMinStippleHeight = 1;
    to->dwMaxStippleWidth = 32;
    to->dwMaxStippleHeight = 32;
    to->dwMaxTextureRepeat = caps.dwMaxTextureRepeat;
    to->dwMaxTextureAspectRatio = caps.dwMaxTextureAspectRatio;
    to->dwMaxAnisotropy = caps.dwMaxAnisotropy;
    to->dvGuardBandLeft = caps.dvGuardBandLeft;
    to->dvGuardBandTop = caps.dvGuardBandTop;
    to->dvGuardBandRight = caps.dvGuardBandRight;
    to->dvGuardBandBottom = caps.dvGuardBandBottom;
    to->dvExtentsAdjust = caps.dvExtentsAdjust;
    to->dwStencilCaps = caps.dwStencilCaps;
    to->dwFVFCaps = caps.dwFVFCaps;
    to->dwTextureOpCaps = caps.dwTextureOpCaps;
    to->wMaxTextureBlendStages = caps.wMaxTextureBlendStages;
    to->wMaxSimultaneousTextures = caps.wMaxSimultaneousTextures;
}

static void LegacyClearDesc(D3DDEVICEDESC *desc)
{
    memset(desc, 0, sizeof(*desc));
    desc->dtcTransformCaps.dwSize = sizeof(desc->dtcTransformCaps);
    desc->dlcLightingCaps.dwSize = sizeof(desc->dlcLightingCaps);
    desc->dpcLineCaps.dwSize = sizeof(desc->dpcLineCaps);
    desc->dpcTriCaps.dwSize = sizeof(desc->dpcTriCaps);
}

static void LegacyHalEmulation(const D3DDEVICEDESC &hal, D3DDEVICEDESC *desc)
{
    LegacyClearDesc(desc);
    desc->dwFlags = D3DDD_COLORMODEL | D3DDD_DEVCAPS | D3DDD_TRANSFORMCAPS | D3DDD_LIGHTINGCAPS | D3DDD_BCLIPPING;
    desc->dwDevCaps = D3DDEVCAPS_FLOATTLVERTEX;
    desc->dtcTransformCaps = hal.dtcTransformCaps;
    desc->bClipping = hal.bClipping;
    desc->dlcLightingCaps = hal.dlcLightingCaps;
    desc->dlcLightingCaps.dwNumLights = 0;
    desc->dwMaxVertexCount = hal.dwMaxVertexCount;
}

static void LegacyDescribe(const d3d9::D3DCAPS9 &from, const GUID &guid, UINT version, D3DDEVICEDESC *hal, D3DDEVICEDESC *hel)
{
    LegacyFillDesc(from, guid, hal);
    if (!D7SoftwareDevice(guid))
    {
        LegacyHalEmulation(*hal, hel);
        hal->dwFlags = D3DDD_COLORMODEL | D3DDD_DEVCAPS | D3DDD_LINECAPS | D3DDD_TRICAPS | D3DDD_DEVICERENDERBITDEPTH |
                       D3DDD_DEVICEZBUFFERBITDEPTH;
        return;
    }
    *hel = *hal;
    LegacyClearDesc(hal);
    hel->dwDevCaps = D3DDEVCAPS_FLOATTLVERTEX | D3DDEVCAPS_EXECUTESYSTEMMEMORY | D3DDEVCAPS_TLVERTEXSYSTEMMEMORY |
                     D3DDEVCAPS_TEXTURESYSTEMMEMORY | D3DDEVCAPS_DRAWPRIMTLVERTEX;
    hel->dwDeviceZBufferBitDepth = DDBD_16;
    if (version != 3)
    {
        hel->dwFlags &= ~D3DDD_LINECAPS;
        hel->dwDevCaps |= D3DDEVCAPS_SORTINCREASINGZ | D3DDEVCAPS_SORTEXACT;
        hel->dpcLineCaps.dwTextureBlendCaps = hel->dpcTriCaps.dwTextureBlendCaps =
            D3DPTBLENDCAPS_MODULATE | D3DPTBLENDCAPS_COPY;
    }
    hel->dpcLineCaps.dwTextureCaps |= D3DPTEXTURECAPS_POW2 | D3DPTEXTURECAPS_PERSPECTIVE;
    hel->dpcTriCaps.dwTextureCaps |= D3DPTEXTURECAPS_POW2 | D3DPTEXTURECAPS_PERSPECTIVE;
    if (IsEqualGUID(guid, IID_IDirect3DRampDevice)) hel->dcmColorModel = D3DCOLOR_MONO;
}

static HRESULT LegacyEnumDevices(DDrawInstance *owner, LPD3DENUMDEVICESCALLBACK cb, LPVOID ctx, UINT version)
{
    if (!cb) return DDERR_INVALIDPARAMS;
    D7Engine *engine = owner->Engine();
    if (!engine) return E_OUTOFMEMORY;
    if (!engine->OpenCore()) return D3D_OK;

    static const DWORD sizes[3] = { offsetof(D3DDEVICEDESC, dwMinTextureWidth),
                                    offsetof(D3DDEVICEDESC, dwMaxTextureRepeat), sizeof(D3DDEVICEDESC) };
    /* Games keep these strings and write to them and the identifier, some past the end of the text */
    static struct { const GUID *guid; UINT first, last; char description[128], name[64]; } devices[] =
    {
        { &IID_IDirect3DRampDevice, 1, 2, "Microsoft Direct3D Mono(Ramp) Software Emulation", "Ramp Emulation" },
        { &IID_IDirect3DRGBDevice, 1, 3, "Microsoft Direct3D RGB Software Emulation", "RGB Emulation" },
        { &IID_IDirect3DHALDevice, 1, 3, "Microsoft Direct3D Hardware acceleration through Direct3D HAL", "Direct3D HAL" },
        { &IID_IDirect3DMMXDevice, 2, 2, "Microsoft Direct3D MMX Software Emulation", "MMX Emulation" },
    };
    static GUID guids[ARRAYSIZE(devices)];
    for (auto &device : devices)
    {
        if (version < device.first || version > device.last) continue;
        D3DDEVICEDESC hal, hel;
        LegacyDescribe(engine->caps, *device.guid, version, &hal, &hel);
        hal.dwSize = hel.dwSize = sizes[version - 1];
        GUID &guid = guids[&device - devices];
        guid = *device.guid;
        if (cb(&guid, device.description, device.name, &hal, &hel, ctx) != D3DENUMRET_OK) break;
    }
    return D3D_OK;
}

template <typename Result, typename Desc>
static void LegacyFillResult(LPD3DFINDDEVICERESULT to, const D3DDEVICEDESC &desc, DWORD size)
{
    Result *result = reinterpret_cast<Result *>(to);
    memcpy(&result->ddHwDesc, &desc, sizeof(Desc));
    memcpy(&result->ddSwDesc, &desc, sizeof(Desc));
    result->ddHwDesc.dwSize = size;
    result->ddSwDesc.dwSize = size;
}

static HRESULT LegacyFindDevice(DDrawInstance *owner, LPD3DFINDDEVICESEARCH search, LPD3DFINDDEVICERESULT result,
                                UINT version)
{
    if (!search || !result || search->dwSize != sizeof(*search)) return DDERR_INVALIDPARAMS;
    if (result->dwSize != sizeof(D3DFINDDEVICERESULT) && result->dwSize != sizeof(D3DFINDDEVICERESULT1) &&
        result->dwSize != sizeof(D3DFINDDEVICERESULT2))
        return DDERR_INVALIDPARAMS;
    D7Engine *engine = owner->Engine();
    if (!engine) return E_OUTOFMEMORY;
    if (!engine->OpenCore()) return DDERR_NOTFOUND;

    GUID guid = IID_IDirect3DHALDevice;
    if (search->dwFlags & D3DFDS_GUID)
    {
        guid = search->guid;
        const bool mono = version != 3 && IsEqualGUID(guid, IID_IDirect3DRampDevice);
        const bool mmx = version == 2 && IsEqualGUID(guid, IID_IDirect3DMMXDevice);
        if (!IsEqualGUID(guid, IID_IDirect3DHALDevice) && !IsEqualGUID(guid, IID_IDirect3DRGBDevice) && !mono && !mmx)
            return DDERR_NOTFOUND;
    }
    static const DWORD sizes[3] = { sizeof(D3DDEVICEDESC1), sizeof(D3DDEVICEDESC2), sizeof(D3DDEVICEDESC) };
    D3DDEVICEDESC desc;
    LegacyFillDesc(engine->caps, guid, &desc);
    result->guid = guid;
    if (result->dwSize == sizeof(D3DFINDDEVICERESULT1))
        LegacyFillResult<D3DFINDDEVICERESULT1, D3DDEVICEDESC1>(result, desc, sizes[version - 1]);
    else if (result->dwSize == sizeof(D3DFINDDEVICERESULT2))
        LegacyFillResult<D3DFINDDEVICERESULT2, D3DDEVICEDESC2>(result, desc, sizes[version - 1]);
    else
        LegacyFillResult<D3DFINDDEVICERESULT, D3DDEVICEDESC>(result, desc, sizes[version - 1]);
    return D3D_OK;
}

class LegacyViewport;

class LegacyLight final : public IDirect3DLight
{
public:
    STDMETHOD(QueryInterface)(REFIID riid, void **out) override
    {
        if (!out) return E_POINTER;
        *out = NULL;
        if (!IsEqualGUID(riid, IID_IUnknown) && !IsEqualGUID(riid, IID_IDirect3DLight)) return E_NOINTERFACE;
        AddRef();
        *out = this;
        return S_OK;
    }
    STDMETHOD_(ULONG, AddRef)() override { return (ULONG)InterlockedIncrement(&m_ref); }
    STDMETHOD_(ULONG, Release)() override
    {
        LONG left = InterlockedDecrement(&m_ref);
        if (!left) delete this;
        return (ULONG)left;
    }
    STDMETHOD(Initialize)(LPDIRECT3D) override { return D3D_OK; }
    STDMETHOD(SetLight)(LPD3DLIGHT light) override;
    STDMETHOD(GetLight)(LPD3DLIGHT light) override
    {
        if (!light || (light->dwSize != sizeof(D3DLIGHT) && light->dwSize != sizeof(D3DLIGHT2))) return DDERR_INVALIDPARAMS;
        if (m_set) memcpy(light, &m_light, light->dwSize < m_light.dwSize ? light->dwSize : m_light.dwSize);
        return D3D_OK;
    }

    static bool Usable(D3DLIGHTTYPE type) { return type >= D3DLIGHT_POINT && type <= D3DLIGHT_PARALLELPOINT; }
    bool Active() const { return m_set && (m_light.dwFlags & D3DLIGHT_ACTIVE) && Usable(m_light.dltType); }
    void Convert(D3DLIGHT7 *to) const;

    LegacyViewport *m_viewport = NULL;
    DWORD m_slot = 0;
    bool m_enabled = false;

private:
    LONG m_ref = 1;
    bool m_set = false;
    D3DLIGHT2 m_light = {};
};

class LegacyMaterial
{
public:
    LegacyMaterial() { m_v1.p = m_v2.p = m_v3.p = this; }
    ~LegacyMaterial()
    {
        for (const DeviceHandle &known : m_handles) LegacyFreeHandle(known.handle);
    }

    IDirect3DMaterial *AsV1() { return &m_v1; }
    IDirect3DMaterial2 *AsV2() { return &m_v2; }
    IDirect3DMaterial3 *AsV3() { return &m_v3; }
    const D3DMATERIAL &Data() const { return m_data; }
    UINT Generation() const { return m_generation; }

private:
    HRESULT Query(REFIID riid, void **out)
    {
        if (!out) return E_POINTER;
        *out = NULL;
        if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirect3DMaterial3)) *out = &m_v3;
        else if (IsEqualGUID(riid, IID_IDirect3DMaterial2)) *out = &m_v2;
        else if (IsEqualGUID(riid, IID_IDirect3DMaterial)) *out = &m_v1;
        else return E_NOINTERFACE;
        InterlockedIncrement(&m_ref);
        return S_OK;
    }
    ULONG Drop()
    {
        LONG left = InterlockedDecrement(&m_ref);
        if (!left) delete this;
        return (ULONG)left;
    }
    HRESULT Set(LPD3DMATERIAL material)
    {
        if (!material || material->dwSize != sizeof(*material)) return DDERR_INVALIDPARAMS;
        m_data = *material;
        ++m_generation;
        return D3D_OK;
    }
    HRESULT Get(LPD3DMATERIAL material) const
    {
        if (!material) return DDERR_INVALIDPARAMS;
        DWORD size = material->dwSize < sizeof(m_data) ? material->dwSize : sizeof(m_data);
        memcpy(material, &m_data, size);
        if (size >= sizeof(DWORD)) material->dwSize = size;
        return D3D_OK;
    }
    HRESULT Handle(IUnknown *device, LPD3DMATERIALHANDLE handle)
    {
        if (!device || !handle) return DDERR_INVALIDPARAMS;
        for (const DeviceHandle &known : m_handles)
        {
            if (known.device != device) continue;
            *handle = known.handle;
            return D3D_OK;
        }
        *handle = LegacyNewHandle(this, LEGACY_MATERIAL);
        m_handles.push_back({ device, *handle });
        return D3D_OK;
    }

    template <typename Base, typename Device> class Shared : public Base
    {
    public:
        LegacyMaterial *p;
        STDMETHOD(QueryInterface)(REFIID riid, void **out) override { return p->Query(riid, out); }
        STDMETHOD_(ULONG, AddRef)() override { return (ULONG)InterlockedIncrement(&p->m_ref); }
        STDMETHOD_(ULONG, Release)() override { return p->Drop(); }
        STDMETHOD(SetMaterial)(LPD3DMATERIAL material) override { return p->Set(material); }
        STDMETHOD(GetMaterial)(LPD3DMATERIAL material) override { return p->Get(material); }
        STDMETHOD(GetHandle)(Device device, LPD3DMATERIALHANDLE handle) override { return p->Handle(device, handle); }
    };
    class V1 final : public Shared<IDirect3DMaterial, LPDIRECT3DDEVICE>
    {
    public:
        STDMETHOD(Initialize)(LPDIRECT3D) override { return DDERR_ALREADYINITIALIZED; }
        STDMETHOD(Reserve)() override { return DDERR_UNSUPPORTED; }
        STDMETHOD(Unreserve)() override { return DDERR_UNSUPPORTED; }
    };
    class V2 final : public Shared<IDirect3DMaterial2, LPDIRECT3DDEVICE2> {};
    class V3 final : public Shared<IDirect3DMaterial3, LPDIRECT3DDEVICE3> {};

    V1 m_v1;
    V2 m_v2;
    V3 m_v3;
    LONG m_ref = 1;
    D3DMATERIAL m_data = {};
    struct DeviceHandle { const void *device; DWORD handle; };
    std::vector<DeviceHandle> m_handles;
    UINT m_generation = 1;
};

class LegacyViewport final : public IDirect3DViewport3
{
public:
    ~LegacyViewport()
    {
        while (!m_lights.empty()) DeleteLight(m_lights.back());
        if (m_depth) m_depth->Release();
    }

    STDMETHOD(QueryInterface)(REFIID riid, void **out) override
    {
        if (!out) return E_POINTER;
        *out = NULL;
        if (!IsEqualGUID(riid, IID_IUnknown) && !IsEqualGUID(riid, IID_IDirect3DViewport) &&
            !IsEqualGUID(riid, IID_IDirect3DViewport2) && !IsEqualGUID(riid, IID_IDirect3DViewport3))
            return E_NOINTERFACE;
        AddRef();
        *out = this;
        return S_OK;
    }
    STDMETHOD_(ULONG, AddRef)() override { return (ULONG)InterlockedIncrement(&m_ref); }
    STDMETHOD_(ULONG, Release)() override
    {
        LONG left = InterlockedDecrement(&m_ref);
        if (!left) delete this;
        return (ULONG)left;
    }
    STDMETHOD(Initialize)(LPDIRECT3D) override { return DDERR_ALREADYINITIALIZED; }
    STDMETHOD(GetViewport)(LPD3DVIEWPORT data) override;
    STDMETHOD(SetViewport)(LPD3DVIEWPORT data) override;
    STDMETHOD(TransformVertices)(DWORD count, LPD3DTRANSFORMDATA data, DWORD flags, LPDWORD offscreen) override;
    STDMETHOD(LightElements)(DWORD, LPD3DLIGHTDATA) override { return DDERR_UNSUPPORTED; }
    STDMETHOD(SetBackground)(D3DMATERIALHANDLE material) override
    {
        if (!LegacyObject<LegacyMaterial>(material, LEGACY_MATERIAL)) return DDERR_INVALIDPARAMS;
        m_background = material;
        return D3D_OK;
    }
    STDMETHOD(GetBackground)(LPD3DMATERIALHANDLE material, LPBOOL valid) override
    {
        if (valid) *valid = m_background != 0;
        if (material) *material = m_background;
        return D3D_OK;
    }
    /* TODO: the background depth image is kept but Clear does not use it */
    STDMETHOD(SetBackgroundDepth)(LPDIRECTDRAWSURFACE surface) override { return KeepDepth(surface); }
    STDMETHOD(GetBackgroundDepth)(LPDIRECTDRAWSURFACE *surface, LPBOOL valid) override
    {
        return FetchDepth(IID_IDirectDrawSurface, (void **)surface, valid);
    }
    STDMETHOD(Clear)(DWORD count, LPD3DRECT rects, DWORD flags) override;
    STDMETHOD(AddLight)(LPDIRECT3DLIGHT light) override;
    STDMETHOD(DeleteLight)(LPDIRECT3DLIGHT light) override;
    STDMETHOD(NextLight)(LPDIRECT3DLIGHT light, LPDIRECT3DLIGHT *next, DWORD flags) override;
    STDMETHOD(GetViewport2)(LPD3DVIEWPORT2 data) override;
    STDMETHOD(SetViewport2)(LPD3DVIEWPORT2 data) override;
    STDMETHOD(SetBackgroundDepth2)(LPDIRECTDRAWSURFACE4 surface) override { return KeepDepth(surface); }
    STDMETHOD(GetBackgroundDepth2)(LPDIRECTDRAWSURFACE4 *surface, LPBOOL valid) override
    {
        return FetchDepth(IID_IDirectDrawSurface4, (void **)surface, valid);
    }
    STDMETHOD(Clear2)(DWORD count, LPD3DRECT rects, DWORD flags, DWORD color, D3DVALUE z, DWORD stencil) override;

    bool HasData() const { return m_set; }
    const D3DVIEWPORT2 &Data() const { return m_data; }
    D7Matrix ClipSpace() const;

    LegacyDevice *m_device = NULL;
    std::vector<LegacyLight *> m_lights;

private:
    HRESULT KeepDepth(IUnknown *surface)
    {
        if (surface) surface->AddRef();
        if (m_depth) m_depth->Release();
        m_depth = surface;
        return D3D_OK;
    }
    HRESULT FetchDepth(REFIID riid, void **out, LPBOOL valid)
    {
        if (valid) *valid = m_depth != NULL;
        if (!out) return DDERR_INVALIDPARAMS;
        *out = NULL;
        return m_depth ? m_depth->QueryInterface(riid, out) : D3D_OK;
    }
    HRESULT Store(const D3DVIEWPORT2 &data);

    LONG m_ref = 1;
    bool m_set = false;
    D3DVIEWPORT2 m_data = {};
    DWORD m_background = 0;
    IUnknown *m_depth = NULL;
};

static HRESULT LegacyCreateObjects(IUnknown *outer, void *out)
{
    if (outer) return CLASS_E_NOAGGREGATION;
    return out ? D3D_OK : DDERR_INVALIDPARAMS;
}

class LegacyExecuteBuffer final : public IDirect3DExecuteBuffer
{
public:
    ~LegacyExecuteBuffer() { free(m_owned); }
    HRESULT Open(const D3DEXECUTEBUFFERDESC &desc)
    {
        m_desc = desc;
        if (!(desc.dwFlags & D3DDEB_BUFSIZE)) m_desc.dwBufferSize = 0;
        if (!(desc.dwFlags & D3DDEB_LPDATA) || !desc.lpData)
        {
            m_desc.lpData = m_owned = calloc(m_desc.dwBufferSize ? m_desc.dwBufferSize : 1, 1);
            if (!m_owned) return E_OUTOFMEMORY;
        }
        if (!(desc.dwFlags & D3DDEB_CAPS)) m_desc.dwCaps = D3DDEBCAPS_SYSTEMMEMORY;
        m_desc.dwSize = sizeof(m_desc);
        m_desc.dwFlags |= D3DDEB_LPDATA | D3DDEB_BUFSIZE | D3DDEB_CAPS;
        return D3D_OK;
    }

    STDMETHOD(QueryInterface)(REFIID riid, void **out) override
    {
        if (!out) return E_POINTER;
        *out = NULL;
        if (!IsEqualGUID(riid, IID_IUnknown) && !IsEqualGUID(riid, IID_IDirect3DExecuteBuffer)) return E_NOINTERFACE;
        AddRef();
        *out = this;
        return S_OK;
    }
    STDMETHOD_(ULONG, AddRef)() override { return (ULONG)InterlockedIncrement(&m_ref); }
    STDMETHOD_(ULONG, Release)() override
    {
        LONG left = InterlockedDecrement(&m_ref);
        if (!left) delete this;
        return (ULONG)left;
    }
    STDMETHOD(Initialize)(LPDIRECT3DDEVICE, LPD3DEXECUTEBUFFERDESC) override { return DDERR_ALREADYINITIALIZED; }
    STDMETHOD(Lock)(LPD3DEXECUTEBUFFERDESC desc) override
    {
        if (!desc || desc->dwSize != sizeof(*desc)) return DDERR_INVALIDPARAMS;
        if (m_locked) return D3DERR_EXECUTE_LOCKED;
        *desc = m_desc;
        m_locked = true;
        return D3D_OK;
    }
    STDMETHOD(Unlock)() override
    {
        if (!m_locked) return D3DERR_EXECUTE_NOT_LOCKED;
        m_locked = false;
        return D3D_OK;
    }
    STDMETHOD(SetExecuteData)(LPD3DEXECUTEDATA data) override
    {
        if (!data || data->dwSize != sizeof(*data)) return DDERR_INVALIDPARAMS;
        m_data = *data;
        D3DTLVERTEX blank;
        memset((void *)&blank, 0, sizeof(blank));
        m_vertices.assign(Fits(data->dwVertexOffset, data->dwVertexCount, sizeof(blank)) ? data->dwVertexCount : 0, blank);
        return D3D_OK;
    }
    STDMETHOD(GetExecuteData)(LPD3DEXECUTEDATA data) override
    {
        if (!data) return DDERR_INVALIDPARAMS;
        *data = m_data;
        data->dwSize = sizeof(*data);
        return D3D_OK;
    }
    STDMETHOD(Validate)(LPDWORD, LPD3DVALIDATECALLBACK, LPVOID, DWORD) override { return DDERR_UNSUPPORTED; }
    STDMETHOD(Optimize)(DWORD) override { return DDERR_UNSUPPORTED; }

    HRESULT Run(LegacyDevice *device);

private:
    bool Fits(DWORD offset, DWORD count, size_t size) const
    {
        return offset <= m_desc.dwBufferSize && count <= (m_desc.dwBufferSize - offset) / size;
    }
    const uint8_t *Bytes(DWORD offset) const { return (const uint8_t *)m_desc.lpData + offset; }
    void RunVertices(LegacyDevice *device, const D3DPROCESSVERTICES &op);
    void Extend(DWORD first, DWORD count);

    LONG m_ref = 1;
    D3DEXECUTEBUFFERDESC m_desc = {};
    D3DEXECUTEDATA m_data = {};
    std::vector<D3DTLVERTEX> m_vertices;
    void *m_owned = NULL;
    bool m_locked = false;
};

static DWORD LegacyFvf(D3DVERTEXTYPE type)
{
    switch (type)
    {
        case D3DVT_VERTEX: return D3DFVF_VERTEX;
        case D3DVT_LVERTEX: return D3DFVF_LVERTEX;
        case D3DVT_TLVERTEX: return D3DFVF_TLVERTEX;
        default: return 0;
    }
}

class LegacyDevice
{
public:
    LegacyDevice(D7Device *core, UINT version, DDrawSurface *outer) : m_core(core), m_version(version), m_outer(outer)
    {
        m_v1.p = m_v2.p = m_v3.p = this;
        m_core->m_legacy = true;
        m_core->SetRenderState(D3DRENDERSTATE_NORMALIZENORMALS, TRUE);
        m_core->SetRenderState(D3DRENDERSTATE_LIGHTING, FALSE);
        if (version == 1) m_core->SetRenderState(D3DRENDERSTATE_COLORKEYENABLE, TRUE);
        if (version == 2) m_core->SetRenderState(D3DRENDERSTATE_SPECULARENABLE, TRUE);
        SetRenderState(D3DRENDERSTATE_TEXTUREMAPBLEND, D3DTBLEND_MODULATE);
    }
    ~LegacyDevice()
    {
        while (!m_viewports.empty()) DeleteViewport(m_viewports.back());
        m_core->Release();
    }

    IDirect3DDevice *AsV1() { return &m_v1; }
    IDirect3DDevice2 *AsV2() { return &m_v2; }
    IDirect3DDevice3 *AsV3() { return &m_v3; }
    static LegacyDevice *From(IDirect3DDevice3 *face) { return static_cast<V3 *>(face)->p; }

    HRESULT QueryInterface(REFIID riid, void **out)
    {
        if (!out) return E_POINTER;
        *out = NULL;
        if (m_outer) return m_outer->QueryInterfaceCore(riid, out);
        if (IsEqualGUID(riid, IID_IDirect3DDevice)) *out = &m_v1;
        else if (IsEqualGUID(riid, IID_IUnknown)) *out = m_version == 3 ? (void *)&m_v3 : (void *)&m_v2;
        else if (IsEqualGUID(riid, IID_IDirect3DDevice2)) *out = &m_v2;
        else if (m_version == 3 && IsEqualGUID(riid, IID_IDirect3DDevice3)) *out = &m_v3;
        else return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    ULONG AddRef() { return m_outer ? m_outer->AddRefFace(m_outer->Version()) : (ULONG)InterlockedIncrement(&m_ref); }
    ULONG Release()
    {
        if (m_outer) return m_outer->ReleaseFace(m_outer->Version());
        LONG left = InterlockedDecrement(&m_ref);
        if (!left) delete this;
        return (ULONG)left;
    }

    HRESULT GetCaps(LPD3DDEVICEDESC hw, LPD3DDEVICEDESC hel);
    HRESULT SwapTextureHandles(IUnknown *first, IUnknown *second);
    HRESULT GetStats(LPD3DSTATS stats);
    HRESULT AddViewport(IDirect3DViewport *face);
    HRESULT DeleteViewport(IDirect3DViewport *face);
    HRESULT NextViewport(IDirect3DViewport *face, IDirect3DViewport3 **next, DWORD flags);
    HRESULT SetCurrentViewport(IDirect3DViewport *face);
    HRESULT GetCurrentViewport(IDirect3DViewport3 **out);
    HRESULT EnumTextureFormats(LPD3DENUMTEXTUREFORMATSCALLBACK cb, LPVOID ctx);
    HRESULT GetDirect3D(REFIID riid, void **out);
    HRESULT SetRenderTarget(IUnknown *face);
    HRESULT GetRenderTarget(REFIID riid, void **out);
    HRESULT Begin(D3DPRIMITIVETYPE type, DWORD fvf, DWORD flags);
    HRESULT BeginIndexed(D3DPRIMITIVETYPE type, DWORD fvf, const void *vertices, DWORD count, DWORD flags);
    HRESULT Vertex(const void *vertex);
    HRESULT Index(WORD index);
    HRESULT End();
    HRESULT GetRenderState(DWORD state, LPDWORD value);
    HRESULT SetRenderState(DWORD state, DWORD value);
    HRESULT GetLightState(DWORD state, LPDWORD value);
    HRESULT SetLightState(DWORD state, DWORD value);
    HRESULT SetTransform(DWORD state, LPD3DMATRIX matrix);
    HRESULT GetTransform(DWORD state, LPD3DMATRIX matrix);
    HRESULT MultiplyTransform(DWORD state, LPD3DMATRIX matrix);
    HRESULT Draw(D3DPRIMITIVETYPE type, DWORD fvf, const void *vertices, DWORD count, const WORD *indices,
                 DWORD index_count, DWORD flags);
    HRESULT SetTexture(DWORD stage, IDirect3DTexture2 *texture);
    HRESULT SetTextureStageState(DWORD stage, D3DTEXTURESTAGESTATETYPE type, DWORD value);
    HRESULT ComputeSphereVisibility(LPD3DVECTOR centers, LPD3DVALUE radii, DWORD count, LPDWORD result);
    HRESULT SetMatrix(DWORD handle, LPD3DMATRIX matrix);
    void UseMatrix(DWORD state, DWORD handle);

    void Activate(LegacyViewport *viewport, bool lights);
    void Deactivate(LegacyViewport *viewport);
    void ActivateLight(LegacyLight *light);
    void DeactivateLight(LegacyLight *light);
    void SyncMaterial();
    void SyncTexture();
    void SetupLighting(DWORD fvf, DWORD flags);
    bool HasMaterial() const { return m_material != 0; }
    D7Device *Core() const { return m_core; }
    UINT Version() const { return m_version; }
    LegacyViewport *Current() const { return m_current; }
    const D7Matrix &Projection() const { return m_projection; }

private:
    void FixAlphaOp();
    void Stage(D3DTEXTURESTAGESTATETYPE type, DWORD value) { m_core->SetTextureStageState(0, type, value); }

    class V1 final : public IDirect3DDevice
    {
    public:
        LegacyDevice *p;
        STDMETHOD(QueryInterface)(REFIID riid, void **out) override { return p->QueryInterface(riid, out); }
        STDMETHOD_(ULONG, AddRef)() override { return p->AddRef(); }
        STDMETHOD_(ULONG, Release)() override { return p->Release(); }
        STDMETHOD(Initialize)(LPDIRECT3D, LPGUID, LPD3DDEVICEDESC) override { return DDERR_ALREADYINITIALIZED; }
        STDMETHOD(GetCaps)(LPD3DDEVICEDESC hw, LPD3DDEVICEDESC hel) override { return p->GetCaps(hw, hel); }
        STDMETHOD(SwapTextureHandles)(LPDIRECT3DTEXTURE a, LPDIRECT3DTEXTURE b) override { return p->SwapTextureHandles(a, b); }
        STDMETHOD(CreateExecuteBuffer)(LPD3DEXECUTEBUFFERDESC desc, LPDIRECT3DEXECUTEBUFFER *out, IUnknown *outer) override;
        STDMETHOD(GetStats)(LPD3DSTATS stats) override { return p->GetStats(stats); }
        STDMETHOD(Execute)(LPDIRECT3DEXECUTEBUFFER buffer, LPDIRECT3DVIEWPORT viewport, DWORD flags) override;
        STDMETHOD(AddViewport)(LPDIRECT3DVIEWPORT v) override { return p->AddViewport(v); }
        STDMETHOD(DeleteViewport)(LPDIRECT3DVIEWPORT v) override { return p->DeleteViewport(v); }
        STDMETHOD(NextViewport)(LPDIRECT3DVIEWPORT v, LPDIRECT3DVIEWPORT *next, DWORD flags) override
        {
            return p->NextViewport(v, (IDirect3DViewport3 **)next, flags);
        }
        /* TODO: picking finds nothing */
        STDMETHOD(Pick)(LPDIRECT3DEXECUTEBUFFER, LPDIRECT3DVIEWPORT, DWORD, LPD3DRECT) override { return D3D_OK; }
        STDMETHOD(GetPickRecords)(LPDWORD count, LPD3DPICKRECORD) override
        {
            if (!count) return DDERR_INVALIDPARAMS;
            *count = 0;
            return D3D_OK;
        }
        STDMETHOD(EnumTextureFormats)(LPD3DENUMTEXTUREFORMATSCALLBACK cb, LPVOID ctx) override { return p->EnumTextureFormats(cb, ctx); }
        STDMETHOD(CreateMatrix)(LPD3DMATRIXHANDLE handle) override;
        STDMETHOD(SetMatrix)(D3DMATRIXHANDLE handle, LPD3DMATRIX matrix) override { return p->SetMatrix(handle, matrix); }
        STDMETHOD(GetMatrix)(D3DMATRIXHANDLE handle, LPD3DMATRIX matrix) override;
        STDMETHOD(DeleteMatrix)(D3DMATRIXHANDLE handle) override;
        STDMETHOD(BeginScene)() override { return p->m_core->BeginScene(); }
        STDMETHOD(EndScene)() override { return p->m_core->EndScene(); }
        STDMETHOD(GetDirect3D)(LPDIRECT3D *out) override { return p->GetDirect3D(IID_IDirect3D, (void **)out); }
    };

    class V2 final : public IDirect3DDevice2
    {
    public:
        LegacyDevice *p;
        STDMETHOD(QueryInterface)(REFIID riid, void **out) override { return p->QueryInterface(riid, out); }
        STDMETHOD_(ULONG, AddRef)() override { return p->AddRef(); }
        STDMETHOD_(ULONG, Release)() override { return p->Release(); }
        STDMETHOD(GetCaps)(LPD3DDEVICEDESC hw, LPD3DDEVICEDESC hel) override { return p->GetCaps(hw, hel); }
        STDMETHOD(SwapTextureHandles)(LPDIRECT3DTEXTURE2 a, LPDIRECT3DTEXTURE2 b) override { return p->SwapTextureHandles(a, b); }
        STDMETHOD(GetStats)(LPD3DSTATS stats) override { return p->GetStats(stats); }
        STDMETHOD(AddViewport)(LPDIRECT3DVIEWPORT2 v) override { return p->AddViewport(v); }
        STDMETHOD(DeleteViewport)(LPDIRECT3DVIEWPORT2 v) override { return p->DeleteViewport(v); }
        STDMETHOD(NextViewport)(LPDIRECT3DVIEWPORT2 v, LPDIRECT3DVIEWPORT2 *next, DWORD flags) override
        {
            return p->NextViewport(v, (IDirect3DViewport3 **)next, flags);
        }
        STDMETHOD(EnumTextureFormats)(LPD3DENUMTEXTUREFORMATSCALLBACK cb, LPVOID ctx) override { return p->EnumTextureFormats(cb, ctx); }
        STDMETHOD(BeginScene)() override { return p->m_core->BeginScene(); }
        STDMETHOD(EndScene)() override { return p->m_core->EndScene(); }
        STDMETHOD(GetDirect3D)(LPDIRECT3D2 *out) override { return p->GetDirect3D(IID_IDirect3D2, (void **)out); }
        STDMETHOD(SetCurrentViewport)(LPDIRECT3DVIEWPORT2 v) override { return p->SetCurrentViewport(v); }
        STDMETHOD(GetCurrentViewport)(LPDIRECT3DVIEWPORT2 *out) override { return p->GetCurrentViewport((IDirect3DViewport3 **)out); }
        STDMETHOD(SetRenderTarget)(LPDIRECTDRAWSURFACE surface, DWORD) override { return p->SetRenderTarget(surface); }
        STDMETHOD(GetRenderTarget)(LPDIRECTDRAWSURFACE *out) override { return p->GetRenderTarget(IID_IDirectDrawSurface, (void **)out); }
        STDMETHOD(Begin)(D3DPRIMITIVETYPE type, D3DVERTEXTYPE vertex, DWORD flags) override
        {
            return p->Begin(type, LegacyFvf(vertex), flags);
        }
        STDMETHOD(BeginIndexed)(D3DPRIMITIVETYPE type, D3DVERTEXTYPE vertex, LPVOID vertices, DWORD count, DWORD flags) override
        {
            return p->BeginIndexed(type, LegacyFvf(vertex), vertices, count, flags);
        }
        STDMETHOD(Vertex)(LPVOID vertex) override { return p->Vertex(vertex); }
        STDMETHOD(Index)(WORD index) override { return p->Index(index); }
        STDMETHOD(End)(DWORD) override { return p->End(); }
        STDMETHOD(GetRenderState)(D3DRENDERSTATETYPE state, LPDWORD value) override { return p->GetRenderState(state, value); }
        STDMETHOD(SetRenderState)(D3DRENDERSTATETYPE state, DWORD value) override { return p->SetRenderState(state, value); }
        STDMETHOD(GetLightState)(D3DLIGHTSTATETYPE state, LPDWORD value) override { return p->GetLightState(state, value); }
        STDMETHOD(SetLightState)(D3DLIGHTSTATETYPE state, DWORD value) override { return p->SetLightState(state, value); }
        STDMETHOD(SetTransform)(D3DTRANSFORMSTATETYPE state, LPD3DMATRIX m) override { return p->SetTransform(state, m); }
        STDMETHOD(GetTransform)(D3DTRANSFORMSTATETYPE state, LPD3DMATRIX m) override { return p->GetTransform(state, m); }
        STDMETHOD(MultiplyTransform)(D3DTRANSFORMSTATETYPE state, LPD3DMATRIX m) override { return p->MultiplyTransform(state, m); }
        STDMETHOD(DrawPrimitive)(D3DPRIMITIVETYPE type, D3DVERTEXTYPE vertex, LPVOID vertices, DWORD count, DWORD flags) override
        {
            DWORD fvf = LegacyFvf(vertex);
            return fvf ? p->Draw(type, fvf, vertices, count, NULL, 0, flags) : DDERR_INVALIDPARAMS;
        }
        STDMETHOD(DrawIndexedPrimitive)(D3DPRIMITIVETYPE type, D3DVERTEXTYPE vertex, LPVOID vertices, DWORD count,
                                        LPWORD indices, DWORD index_count, DWORD flags) override
        {
            DWORD fvf = LegacyFvf(vertex);
            if (!fvf) return DDERR_INVALIDPARAMS;
            return indices ? p->Draw(type, fvf, vertices, count, indices, index_count, flags) : D3D_OK;
        }
        STDMETHOD(SetClipStatus)(LPD3DCLIPSTATUS status) override { return p->m_core->SetClipStatus(status); }
        STDMETHOD(GetClipStatus)(LPD3DCLIPSTATUS status) override { return p->m_core->GetClipStatus(status); }
    };

    class V3 final : public IDirect3DDevice3
    {
    public:
        LegacyDevice *p;
        STDMETHOD(QueryInterface)(REFIID riid, void **out) override { return p->QueryInterface(riid, out); }
        STDMETHOD_(ULONG, AddRef)() override { return p->AddRef(); }
        STDMETHOD_(ULONG, Release)() override { return p->Release(); }
        STDMETHOD(GetCaps)(LPD3DDEVICEDESC hw, LPD3DDEVICEDESC hel) override { return p->GetCaps(hw, hel); }
        STDMETHOD(GetStats)(LPD3DSTATS stats) override { return p->GetStats(stats); }
        STDMETHOD(AddViewport)(LPDIRECT3DVIEWPORT3 v) override { return p->AddViewport(v); }
        STDMETHOD(DeleteViewport)(LPDIRECT3DVIEWPORT3 v) override { return p->DeleteViewport(v); }
        STDMETHOD(NextViewport)(LPDIRECT3DVIEWPORT3 v, LPDIRECT3DVIEWPORT3 *next, DWORD flags) override { return p->NextViewport(v, next, flags); }
        STDMETHOD(EnumTextureFormats)(LPD3DENUMPIXELFORMATSCALLBACK cb, LPVOID ctx) override { return p->m_core->EnumTextureFormats(cb, ctx); }
        STDMETHOD(BeginScene)() override { return p->m_core->BeginScene(); }
        STDMETHOD(EndScene)() override { return p->m_core->EndScene(); }
        STDMETHOD(GetDirect3D)(LPDIRECT3D3 *out) override { return p->GetDirect3D(IID_IDirect3D3, (void **)out); }
        STDMETHOD(SetCurrentViewport)(LPDIRECT3DVIEWPORT3 v) override { return p->SetCurrentViewport(v); }
        STDMETHOD(GetCurrentViewport)(LPDIRECT3DVIEWPORT3 *out) override { return p->GetCurrentViewport(out); }
        STDMETHOD(SetRenderTarget)(LPDIRECTDRAWSURFACE4 surface, DWORD) override { return p->SetRenderTarget(surface); }
        STDMETHOD(GetRenderTarget)(LPDIRECTDRAWSURFACE4 *out) override { return p->GetRenderTarget(IID_IDirectDrawSurface4, (void **)out); }
        STDMETHOD(Begin)(D3DPRIMITIVETYPE type, DWORD fvf, DWORD flags) override { return p->Begin(type, fvf, flags); }
        STDMETHOD(BeginIndexed)(D3DPRIMITIVETYPE type, DWORD fvf, LPVOID vertices, DWORD count, DWORD flags) override
        {
            return p->BeginIndexed(type, fvf, vertices, count, flags);
        }
        STDMETHOD(Vertex)(LPVOID vertex) override { return p->Vertex(vertex); }
        STDMETHOD(Index)(WORD index) override { return p->Index(index); }
        STDMETHOD(End)(DWORD) override { return p->End(); }
        STDMETHOD(GetRenderState)(D3DRENDERSTATETYPE state, LPDWORD value) override { return p->GetRenderState(state, value); }
        STDMETHOD(SetRenderState)(D3DRENDERSTATETYPE state, DWORD value) override { return p->SetRenderState(state, value); }
        STDMETHOD(GetLightState)(D3DLIGHTSTATETYPE state, LPDWORD value) override { return p->GetLightState(state, value); }
        STDMETHOD(SetLightState)(D3DLIGHTSTATETYPE state, DWORD value) override { return p->SetLightState(state, value); }
        STDMETHOD(SetTransform)(D3DTRANSFORMSTATETYPE state, LPD3DMATRIX m) override { return p->SetTransform(state, m); }
        STDMETHOD(GetTransform)(D3DTRANSFORMSTATETYPE state, LPD3DMATRIX m) override { return p->GetTransform(state, m); }
        STDMETHOD(MultiplyTransform)(D3DTRANSFORMSTATETYPE state, LPD3DMATRIX m) override { return p->MultiplyTransform(state, m); }
        STDMETHOD(DrawPrimitive)(D3DPRIMITIVETYPE type, DWORD fvf, LPVOID vertices, DWORD count, DWORD flags) override
        {
            return p->Draw(type, fvf, vertices, count, NULL, 0, flags);
        }
        STDMETHOD(DrawIndexedPrimitive)(D3DPRIMITIVETYPE type, DWORD fvf, LPVOID vertices, DWORD count, LPWORD indices,
                                        DWORD index_count, DWORD flags) override
        {
            return indices ? p->Draw(type, fvf, vertices, count, indices, index_count, flags) : D3D_OK;
        }
        STDMETHOD(SetClipStatus)(LPD3DCLIPSTATUS status) override { return p->m_core->SetClipStatus(status); }
        STDMETHOD(GetClipStatus)(LPD3DCLIPSTATUS status) override { return p->m_core->GetClipStatus(status); }
        STDMETHOD(DrawPrimitiveStrided)(D3DPRIMITIVETYPE type, DWORD fvf, LPD3DDRAWPRIMITIVESTRIDEDDATA data, DWORD count,
                                        DWORD flags) override
        {
            p->SetupLighting(fvf, flags);
            return p->m_core->DrawPrimitiveStrided(type, fvf, data, count, flags);
        }
        STDMETHOD(DrawIndexedPrimitiveStrided)(D3DPRIMITIVETYPE type, DWORD fvf, LPD3DDRAWPRIMITIVESTRIDEDDATA data,
                                               DWORD count, LPWORD indices, DWORD index_count, DWORD flags) override
        {
            p->SetupLighting(fvf, flags);
            return p->m_core->DrawIndexedPrimitiveStrided(type, fvf, data, count, indices, index_count, flags);
        }
        STDMETHOD(DrawPrimitiveVB)(D3DPRIMITIVETYPE type, LPDIRECT3DVERTEXBUFFER buffer, DWORD start, DWORD count,
                                   DWORD flags) override
        {
            D7VertexBuffer *vb = D7VertexBuffer::FromV6(buffer);
            if (!vb || !vb->Holds(start, count)) return DDERR_INVALIDPARAMS;
            return p->Draw(type, vb->Fvf(), vb->Vertices(start), count, NULL, 0, flags);
        }
        STDMETHOD(DrawIndexedPrimitiveVB)(D3DPRIMITIVETYPE type, LPDIRECT3DVERTEXBUFFER buffer, LPWORD indices,
                                          DWORD index_count, DWORD flags) override
        {
            D7VertexBuffer *vb = D7VertexBuffer::FromV6(buffer);
            D3DVERTEXBUFFERDESC desc = {};
            if (!vb) return DDERR_INVALIDPARAMS;
            if (!indices) return D3D_OK;
            vb->GetVertexBufferDesc(&desc);
            return p->Draw(type, vb->Fvf(), vb->Vertices(0), desc.dwNumVertices, indices, index_count, flags);
        }
        STDMETHOD(ComputeSphereVisibility)(LPD3DVECTOR centers, LPD3DVALUE radii, DWORD count, DWORD, LPDWORD result) override
        {
            return p->ComputeSphereVisibility(centers, radii, count, result);
        }
        STDMETHOD(GetTexture)(DWORD stage, LPDIRECT3DTEXTURE2 *out) override;
        STDMETHOD(SetTexture)(DWORD stage, LPDIRECT3DTEXTURE2 texture) override { return p->SetTexture(stage, texture); }
        STDMETHOD(GetTextureStageState)(DWORD stage, D3DTEXTURESTAGESTATETYPE type, LPDWORD value) override
        {
            return p->m_core->GetTextureStageState(stage, type, value);
        }
        STDMETHOD(SetTextureStageState)(DWORD stage, D3DTEXTURESTAGESTATETYPE type, DWORD value) override
        {
            return p->SetTextureStageState(stage, type, value);
        }
        STDMETHOD(ValidateDevice)(LPDWORD passes) override { return p->m_core->ValidateDevice(passes); }
    };

    V1 m_v1;
    V2 m_v2;
    V3 m_v3;
    LONG m_ref = 1;
    D7Device *m_core;
    UINT m_version;
    DDrawSurface *m_outer;
    std::vector<LegacyViewport *> m_viewports;
    LegacyViewport *m_current = NULL;
    std::vector<LegacyLight *> m_slots;
    D7Matrix m_projection = LegacyIdentity;
    D7Matrix m_clip = LegacyIdentity;
    DWORD m_matrices[4] = {};
    DWORD m_material = 0;
    UINT m_material_generation = 0;
    DWORD m_texture_handle = 0;
    DWORD m_map_blend = 0;
    bool m_legacy_blending = false;

    struct
    {
        bool open = false, indexed = false;
        D3DPRIMITIVETYPE type = D3DPT_POINTLIST;
        DWORD fvf = 0, flags = 0, stride = 0;
        std::vector<uint8_t> vertices;
        std::vector<WORD> indices;
    } m_batch;
};

STDMETHODIMP LegacyLight::SetLight(LPD3DLIGHT light)
{
    if (!light || (light->dwSize != sizeof(D3DLIGHT) && light->dwSize != sizeof(D3DLIGHT2))) return DDERR_INVALIDPARAMS;
    /* Windows takes anything from the older structure */
    const bool newer = light->dwSize == sizeof(D3DLIGHT2);
    const bool aimed = light->dltType == D3DLIGHT_SPOT || light->dltType == D3DLIGHT_DIRECTIONAL;
    const D3DVECTOR &aim = light->dvDirection;
    if (newer && (!Usable(light->dltType) || (aimed && aim.x == 0.0f && aim.y == 0.0f && aim.z == 0.0f)))
        return DDERR_INVALIDPARAMS;
    DWORD flags = newer ? ((LPD3DLIGHT2)light)->dwFlags : D3DLIGHT_ACTIVE;
    memcpy(&m_light, light, sizeof(*light));
    m_light.dwFlags = flags;
    m_set = true;
    LegacyDevice *device = m_viewport ? m_viewport->m_device : NULL;
    if (!device || device->Current() != m_viewport) return D3D_OK;
    if (Active()) device->ActivateLight(this);
    else device->DeactivateLight(this);
    return D3D_OK;
}

void LegacyLight::Convert(D3DLIGHT7 *to) const
{
    memset(to, 0, sizeof(*to));
    to->dltType = m_light.dltType;
    to->dcvDiffuse = m_light.dcvColor;
    if (!(m_light.dwFlags & D3DLIGHT_NO_SPECULAR)) to->dcvSpecular = m_light.dcvColor;
    to->dvPosition = m_light.dvPosition;
    to->dvDirection = m_light.dvDirection;
    to->dvRange = m_light.dvRange;
    to->dvFalloff = m_light.dvFalloff;
    to->dvAttenuation0 = m_light.dvAttenuation0;
    to->dvAttenuation1 = m_light.dvAttenuation1;
    to->dvAttenuation2 = m_light.dvAttenuation2;
    to->dvTheta = m_light.dvTheta;
    to->dvPhi = m_light.dvPhi;
}

void LegacyDevice::ActivateLight(LegacyLight *light)
{
    if (!light->Active()) return;
    if (!light->m_enabled)
    {
        size_t slot = 0;
        while (slot < m_slots.size() && m_slots[slot]) ++slot;
        if (slot == m_slots.size()) m_slots.push_back(light);
        else m_slots[slot] = light;
        light->m_slot = (DWORD)slot;
        light->m_enabled = true;
    }
    D3DLIGHT7 data;
    light->Convert(&data);
    m_core->SetLegacyLight(light->m_slot, &data);
}

void LegacyDevice::DeactivateLight(LegacyLight *light)
{
    if (!light->m_enabled) return;
    m_core->SetLegacyLight(light->m_slot, NULL);
    m_slots[light->m_slot] = NULL;
    light->m_enabled = false;
}

D7Matrix LegacyViewport::ClipSpace() const
{
    D7Matrix clip = LegacyIdentity;
    float depth = m_data.dvMaxZ - m_data.dvMinZ;
    clip.m[0][0] = 2.0f / m_data.dvClipWidth;
    clip.m[1][1] = 2.0f / m_data.dvClipHeight;
    clip.m[2][2] = 1.0f / depth;
    clip.m[3][0] = -2.0f * m_data.dvClipX / m_data.dvClipWidth - 1.0f;
    clip.m[3][1] = -2.0f * m_data.dvClipY / m_data.dvClipHeight + 1.0f;
    clip.m[3][2] = -m_data.dvMinZ / depth;
    return clip;
}

HRESULT LegacyViewport::Store(const D3DVIEWPORT2 &data)
{
    if (!m_device) return D3DERR_VIEWPORTHASNODEVICE;
    if (m_device->Version() > 1)
    {
        const DDSURFACEDESC2 &target = m_device->Core()->Target()->Desc();
        if (data.dwX > target.dwWidth || data.dwWidth > target.dwWidth - data.dwX || data.dwY > target.dwHeight ||
            data.dwHeight > target.dwHeight - data.dwY)
            return DDERR_INVALIDPARAMS;
    }
    m_data = data;
    m_set = true;
    if (m_device->Current() == this) m_device->Activate(this, true);
    return D3D_OK;
}

STDMETHODIMP LegacyViewport::SetViewport(LPD3DVIEWPORT data)
{
    if (!data || data->dwSize != sizeof(*data)) return DDERR_INVALIDPARAMS;
    D3DVIEWPORT2 full = {};
    full.dwSize = sizeof(full);
    full.dwX = data->dwX;
    full.dwY = data->dwY;
    full.dwWidth = data->dwWidth;
    full.dwHeight = data->dwHeight;
    full.dvClipWidth = data->dvScaleX != 0.0f ? data->dwWidth / data->dvScaleX : 0.0f;
    full.dvClipHeight = data->dvScaleY != 0.0f ? data->dwHeight / data->dvScaleY : 0.0f;
    full.dvClipX = full.dvClipWidth / -2.0f;
    full.dvClipY = full.dvClipHeight / 2.0f;
    full.dvMaxZ = 1.0f;
    return Store(full);
}

STDMETHODIMP LegacyViewport::SetViewport2(LPD3DVIEWPORT2 data)
{
    if (!data || data->dwSize != sizeof(*data)) return DDERR_INVALIDPARAMS;
    return Store(*data);
}

STDMETHODIMP LegacyViewport::GetViewport(LPD3DVIEWPORT data)
{
    if (!data || data->dwSize != sizeof(*data)) return DDERR_INVALIDPARAMS;
    if (!m_set) return D3DERR_VIEWPORTDATANOTSET;
    data->dwX = m_data.dwX;
    data->dwY = m_data.dwY;
    data->dwWidth = m_data.dwWidth;
    data->dwHeight = m_data.dwHeight;
    data->dvScaleX = (float)m_data.dwWidth / m_data.dvClipWidth;
    data->dvScaleY = (float)m_data.dwHeight / m_data.dvClipHeight;
    data->dvMaxX = m_data.dvClipX + m_data.dvClipWidth;
    data->dvMaxY = m_data.dvClipY;
    data->dvMinZ = 0.0f;
    data->dvMaxZ = 1.0f;
    return D3D_OK;
}

STDMETHODIMP LegacyViewport::GetViewport2(LPD3DVIEWPORT2 data)
{
    if (!data || data->dwSize != sizeof(*data)) return DDERR_INVALIDPARAMS;
    if (!m_set) return D3DERR_VIEWPORTDATANOTSET;
    *data = m_data;
    return D3D_OK;
}

STDMETHODIMP LegacyViewport::TransformVertices(DWORD count, LPD3DTRANSFORMDATA data, DWORD flags, LPDWORD offscreen)
{
    if (!m_device) return D3DERR_VIEWPORTHASNODEVICE;
    if (!data || data->dwSize != sizeof(*data) || !offscreen) return DDERR_INVALIDPARAMS;
    if (!(flags & (D3DTRANSFORM_CLIPPED | D3DTRANSFORM_UNCLIPPED))) return DDERR_INVALIDPARAMS;
    if (!m_set) return D3DERR_VIEWPORTDATANOTSET;

    D7Matrix world, view, clip = ClipSpace();
    m_device->Core()->GetTransform(D3DTRANSFORMSTATE_WORLD, (LPD3DMATRIX)&world);
    m_device->Core()->GetTransform(D3DTRANSFORMSTATE_VIEW, (LPD3DMATRIX)&view);
    D7Matrix all = D7Multiply(D7Multiply(D7Multiply(world, view), m_device->Projection()), clip);
    const float (*m)[4] = all.m;
    *offscreen = flags & D3DTRANSFORM_CLIPPED ? ~0u : 0;

    for (DWORD i = 0; i < count; ++i)
    {
        const uint8_t *in = (const uint8_t *)data->lpIn + (size_t)i * data->dwInSize;
        uint8_t *out = (uint8_t *)data->lpOut + (size_t)i * data->dwOutSize;
        float p[3], v[4];
        memcpy(p, in, sizeof(p));
        for (UINT j = 0; j < 4; ++j) v[j] = p[0] * m[0][j] + p[1] * m[1][j] + p[2] * m[2][j] + m[3][j];
        if (flags & D3DTRANSFORM_CLIPPED)
        {
            D3DHVERTEX &h = data->lpHOut[i];
            h.hx = (v[0] - clip.m[3][0] * v[3]) / clip.m[0][0];
            h.hy = (v[1] - clip.m[3][1] * v[3]) / clip.m[1][1];
            h.hz = (v[2] - clip.m[3][2] * v[3]) / clip.m[2][2];
            h.dwFlags = (v[0] < -v[3] ? D3DCLIP_LEFT : 0) | (v[0] > v[3] ? D3DCLIP_RIGHT : 0) |
                        (v[1] > v[3] ? D3DCLIP_TOP : 0) | (v[1] < -v[3] ? D3DCLIP_BOTTOM : 0) |
                        (v[2] < 0.0f ? D3DCLIP_FRONT : 0) | (v[2] > v[3] ? D3DCLIP_BACK : 0);
            *offscreen &= h.dwFlags;
            if (h.dwFlags)
            {
                memcpy(out, v, sizeof(v));
                continue;
            }
        }
        float rhw = 1.0f / v[3];
        const float screen[4] =
        {
            (v[0] * rhw + 1.0f) * m_data.dwWidth * 0.5f + m_data.dwX,
            (1.0f - v[1] * rhw) * m_data.dwHeight * 0.5f + m_data.dwY,
            v[2] * rhw,
            rhw,
        };
        /* The colors and coordinates follow the four bytes a D3DLVERTEX keeps free after its position */
        uint8_t rest[sizeof(D3DTLVERTEX) - sizeof(screen)];
        memcpy(rest, in + sizeof(screen), sizeof(rest));
        memcpy(out, screen, sizeof(screen));
        memcpy(out + sizeof(screen), rest, sizeof(rest));
    }
    return D3D_OK;
}

STDMETHODIMP LegacyViewport::Clear2(DWORD count, LPD3DRECT rects, DWORD flags, DWORD color, D3DVALUE z, DWORD stencil)
{
    if (!count || !rects) return D3D_OK;
    if (!m_device) return D3DERR_VIEWPORTHASNODEVICE;
    LegacyViewport *current = m_device->Current();
    if (current != this) m_device->Activate(this, false);
    HRESULT hr = m_device->Core()->Clear(count, rects, flags, color, z, stencil);
    if (current && current != this) m_device->Activate(current, false);
    return hr;
}

STDMETHODIMP LegacyViewport::Clear(DWORD count, LPD3DRECT rects, DWORD flags)
{
    DWORD color = 0;
    if (LegacyMaterial *material = LegacyObject<LegacyMaterial>(m_background, LEGACY_MATERIAL))
    {
        const D3DCOLORVALUE &diffuse = material->Data().diffuse;
        color = D3DRGBA(diffuse.r, diffuse.g, diffuse.b, diffuse.a);
    }
    return Clear2(count, rects, flags & (D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER), color, 1.0f, 0);
}

STDMETHODIMP LegacyViewport::AddLight(LPDIRECT3DLIGHT face)
{
    LegacyLight *light = static_cast<LegacyLight *>(face);
    if (!light) return DDERR_INVALIDPARAMS;
    if (light->m_viewport) return D3DERR_LIGHTHASVIEWPORT;
    light->AddRef();
    light->m_viewport = this;
    m_lights.push_back(light);
    if (m_device && m_device->Current() == this) m_device->ActivateLight(light);
    return D3D_OK;
}

STDMETHODIMP LegacyViewport::DeleteLight(LPDIRECT3DLIGHT face)
{
    LegacyLight *light = static_cast<LegacyLight *>(face);
    if (!light || light->m_viewport != this) return DDERR_INVALIDPARAMS;
    if (m_device) m_device->DeactivateLight(light);
    for (size_t i = 0; i < m_lights.size(); ++i)
        if (m_lights[i] == light)
        {
            m_lights.erase(m_lights.begin() + i);
            break;
        }
    light->m_viewport = NULL;
    light->Release();
    return D3D_OK;
}

template <typename T> static T *LegacyNext(const std::vector<T *> &list, const T *from, DWORD flags)
{
    if (list.empty()) return NULL;
    if (flags == D3DNEXT_HEAD) return list.front();
    if (flags == D3DNEXT_TAIL) return list.back();
    if (flags != D3DNEXT_NEXT) return NULL;
    for (size_t i = 0; i + 1 < list.size(); ++i)
        if (list[i] == from) return list[i + 1];
    return NULL;
}

STDMETHODIMP LegacyViewport::NextLight(LPDIRECT3DLIGHT face, LPDIRECT3DLIGHT *next, DWORD flags)
{
    if (!next) return DDERR_INVALIDPARAMS;
    LegacyLight *found = LegacyNext(m_lights, static_cast<LegacyLight *>(face), flags);
    if (found) found->AddRef();
    *next = found;
    return found ? D3D_OK : DDERR_INVALIDPARAMS;
}

void LegacyDevice::Activate(LegacyViewport *viewport, bool lights)
{
    if (lights)
        for (LegacyLight *light : viewport->m_lights) ActivateLight(light);
    if (!viewport->HasData()) return;
    const D3DVIEWPORT2 &data = viewport->Data();
    D3DVIEWPORT7 area = { data.dwX, data.dwY, data.dwWidth, data.dwHeight, 0.0f, 1.0f };
    m_clip = viewport->ClipSpace();
    D7Matrix projection = D7Multiply(m_projection, m_clip);
    m_core->SetTransform(D3DTRANSFORMSTATE_PROJECTION, (LPD3DMATRIX)&projection);
    m_core->SetViewport(&area);
}

void LegacyDevice::Deactivate(LegacyViewport *viewport)
{
    for (LegacyLight *light : viewport->m_lights) DeactivateLight(light);
}

static LegacyViewport *LegacyFromFace(IDirect3DViewport *face)
{
    return static_cast<LegacyViewport *>(static_cast<IDirect3DViewport3 *>(face));
}

HRESULT LegacyDevice::AddViewport(IDirect3DViewport *face)
{
    LegacyViewport *viewport = LegacyFromFace(face);
    if (!viewport || viewport->m_device) return DDERR_INVALIDPARAMS;
    viewport->AddRef();
    viewport->m_device = this;
    m_viewports.insert(m_viewports.begin(), viewport);
    return D3D_OK;
}

HRESULT LegacyDevice::DeleteViewport(IDirect3DViewport *face)
{
    LegacyViewport *viewport = LegacyFromFace(face);
    if (!viewport || viewport->m_device != this) return DDERR_INVALIDPARAMS;
    bool current = m_current == viewport;
    if (current)
    {
        Deactivate(viewport);
        m_current = NULL;
    }
    for (size_t i = 0; i < m_viewports.size(); ++i)
        if (m_viewports[i] == viewport)
        {
            m_viewports.erase(m_viewports.begin() + i);
            break;
        }
    viewport->m_device = NULL;
    if (current) viewport->Release();
    viewport->Release();
    return D3D_OK;
}

HRESULT LegacyDevice::NextViewport(IDirect3DViewport *face, IDirect3DViewport3 **next, DWORD flags)
{
    if (!next) return DDERR_INVALIDPARAMS;
    *next = NULL;
    if (flags != D3DNEXT_NEXT && flags != D3DNEXT_HEAD && flags != D3DNEXT_TAIL) return DDERR_INVALIDPARAMS;
    if (flags == D3DNEXT_NEXT && (!face || LegacyFromFace(face)->m_device != this)) return DDERR_INVALIDPARAMS;
    LegacyViewport *found = LegacyNext(m_viewports, LegacyFromFace(face), flags);
    if (found) found->AddRef();
    *next = found;
    return D3D_OK;
}

HRESULT LegacyDevice::SetCurrentViewport(IDirect3DViewport *face)
{
    LegacyViewport *viewport = LegacyFromFace(face);
    if (!viewport || viewport->m_device != this) return DDERR_INVALIDPARAMS;
    if (viewport == m_current) return D3D_OK;
    viewport->AddRef();
    LegacyViewport *old = m_current;
    if (old) Deactivate(old);
    m_current = viewport;
    if (old) old->Release();
    Activate(viewport, true);
    return D3D_OK;
}

HRESULT LegacyDevice::GetCurrentViewport(IDirect3DViewport3 **out)
{
    if (!m_current) return D3DERR_NOCURRENTVIEWPORT;
    if (!out) return DDERR_INVALIDPARAMS;
    m_current->AddRef();
    *out = m_current;
    return D3D_OK;
}

HRESULT LegacyDevice::GetCaps(LPD3DDEVICEDESC hw, LPD3DDEVICEDESC hel)
{
    LPD3DDEVICEDESC both[2] = { hw, hel };
    for (LPD3DDEVICEDESC desc : both)
        if (!desc || (desc->dwSize != sizeof(D3DDEVICEDESC1) && desc->dwSize != sizeof(D3DDEVICEDESC2) &&
                      desc->dwSize != sizeof(D3DDEVICEDESC)))
            return DDERR_INVALIDPARAMS;
    D3DDEVICEDESC full[2];
    LegacyDescribe(m_core->Engine()->caps, m_core->Guid(), m_version, &full[0], &full[1]);
    for (UINT i = 0; i < 2; ++i)
    {
        DWORD size = both[i]->dwSize;
        memcpy(both[i], &full[i], size);
        both[i]->dwSize = size;
    }
    return D3D_OK;
}

HRESULT LegacyDevice::SwapTextureHandles(IUnknown *first, IUnknown *second)
{
    DDrawSurface *a = DDrawSurface::FromIUnknown(first), *b = DDrawSurface::FromIUnknown(second);
    if (!a || !b) return DDERR_INVALIDPARAMS;
    DWORD to_b = a->TextureHandle(), to_a = b->TextureHandle();
    if (!to_a || !to_b) return E_INVALIDARG;
    LegacySetHandle(to_a, a);
    LegacySetHandle(to_b, b);
    a->TextureHandle() = to_a;
    b->TextureHandle() = to_b;
    return D3D_OK;
}

HRESULT LegacyDevice::GetStats(LPD3DSTATS stats)
{
    if (!stats || stats->dwSize != sizeof(*stats)) return DDERR_INVALIDPARAMS;
    *stats = m_core->m_stats;
    return D3D_OK;
}

struct LegacyFormatCall
{
    LPD3DENUMTEXTUREFORMATSCALLBACK cb;
    LPVOID ctx;
    bool stopped;
};

static HRESULT CALLBACK LegacyFormat(LPDDPIXELFORMAT format, LPVOID ctx)
{
    LegacyFormatCall *call = static_cast<LegacyFormatCall *>(ctx);
    DDSURFACEDESC desc = {};
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | DDSD_PIXELFORMAT;
    desc.ddsCaps.dwCaps = DDSCAPS_TEXTURE;
    desc.ddpfPixelFormat = *format;
    HRESULT hr = call->cb(&desc, call->ctx);
    call->stopped = hr == D3DENUMRET_CANCEL;
    return hr;
}

HRESULT LegacyDevice::EnumTextureFormats(LPD3DENUMTEXTUREFORMATSCALLBACK cb, LPVOID ctx)
{
    if (!cb) return DDERR_INVALIDPARAMS;
    LegacyFormatCall call = { cb, ctx, false };
    HRESULT hr = m_core->EnumTextureFormats(LegacyFormat, &call);
    if (FAILED(hr) || call.stopped) return hr;
    DDPIXELFORMAT indexed = {};
    DDrawFillPixelFormat(&indexed, 8);
    LegacyFormat(&indexed, &call);
    return D3D_OK;
}

HRESULT LegacyDevice::GetDirect3D(REFIID riid, void **out)
{
    return out ? m_core->Owner()->QueryInterfaceCore(riid, out) : DDERR_INVALIDPARAMS;
}

HRESULT LegacyDevice::SetRenderTarget(IUnknown *face)
{
    DDrawSurface *target = DDrawSurface::FromIUnknown(face);
    if (!target) return DDERR_INVALIDPARAMS;
    DWORD caps = target->Desc().ddsCaps.dwCaps;
    if (!(caps & DDSCAPS_3DDEVICE)) return DDERR_INVALIDCAPS;
    if ((target->Desc().ddpfPixelFormat.dwFlags & DDPF_PALETTEINDEXED8) && !target->Palette()) return DDERR_INVALIDCAPS;
    HRESULT hr = m_core->ChangeTarget(target, face);
    return SUCCEEDED(hr) && (caps & DDSCAPS_ZBUFFER) ? DDERR_INVALIDPIXELFORMAT : hr;
}

HRESULT LegacyDevice::GetRenderTarget(REFIID riid, void **out)
{
    return out ? m_core->Target()->QueryInterfaceCore(riid, out) : DDERR_INVALIDPARAMS;
}

void LegacyDevice::FixAlphaOp()
{
    if (!m_legacy_blending || m_map_blend != D3DTBLEND_MODULATE) return;
    DDrawSurface *texture = m_core->m_textures[0];
    bool alpha = !texture || (texture->Desc().ddpfPixelFormat.dwFlags & DDPF_ALPHAPIXELS);
    Stage(D3DTSS_ALPHAOP, alpha ? D3DTOP_SELECTARG1 : D3DTOP_SELECTARG2);
}

HRESULT LegacyDevice::SetRenderState(DWORD state, DWORD value)
{
    if (state >= D3DSTATE_OVERRIDE_BIAS) return DDERR_INVALIDPARAMS;
    switch (state)
    {
        case D3DRENDERSTATE_TEXTUREHANDLE:
        {
            DDrawSurface *surface = LegacyObject<DDrawSurface>(value, LEGACY_TEXTURE);
            if (value && !surface) return DDERR_INVALIDPARAMS;
            HRESULT hr = SetTexture(0, surface ? surface->AsTexture2() : NULL);
            if (SUCCEEDED(hr)) m_texture_handle = value;
            return hr;
        }
        case D3DRENDERSTATE_LIGHTING:
        case D3DRENDERSTATE_NORMALIZENORMALS:
        case D3DRENDERSTATE_LOCALVIEWER: return D3D_OK;
        case D3DRENDERSTATE_TEXTUREMAPBLEND: break;
        default: return m_core->SetRenderState((D3DRENDERSTATETYPE)state, value);
    }

    if (value == m_map_blend) return D3D_OK;
    m_map_blend = value;
    m_legacy_blending = true;
    static const struct { DWORD blend, color_op, alpha_op; } ops[] =
    {
        { D3DTBLEND_DECAL, D3DTOP_SELECTARG1, D3DTOP_SELECTARG1 },
        { D3DTBLEND_COPY, D3DTOP_SELECTARG1, D3DTOP_SELECTARG1 },
        { D3DTBLEND_MODULATE, D3DTOP_MODULATE, D3DTOP_SELECTARG1 },
        { D3DTBLEND_DECALALPHA, D3DTOP_BLENDTEXTUREALPHA, D3DTOP_SELECTARG2 },
        { D3DTBLEND_MODULATEALPHA, D3DTOP_MODULATE, D3DTOP_MODULATE },
        { D3DTBLEND_ADD, D3DTOP_ADD, D3DTOP_SELECTARG2 },
    };
    for (const auto &op : ops)
    {
        if (op.blend != value) continue;
        Stage(D3DTSS_COLORARG1, D3DTA_TEXTURE);
        Stage(D3DTSS_COLORARG2, D3DTA_CURRENT);
        Stage(D3DTSS_COLOROP, op.color_op);
        Stage(D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
        Stage(D3DTSS_ALPHAARG2, D3DTA_CURRENT);
        Stage(D3DTSS_ALPHAOP, op.alpha_op);
        FixAlphaOp();
        return D3D_OK;
    }
    /* TODO: D3DTBLEND_DECALMASK and D3DTBLEND_MODULATEMASK leave the stage as it was */
    return D3D_OK;
}

HRESULT LegacyDevice::GetRenderState(DWORD state, LPDWORD value)
{
    if (!value) return DDERR_INVALIDPARAMS;
    switch (state)
    {
        case D3DRENDERSTATE_TEXTUREHANDLE: 
            *value = m_texture_handle ? m_texture_handle : LegacyTextureHandle(m_core->m_textures[0]);
            return D3D_OK;
        case D3DRENDERSTATE_TEXTUREMAPBLEND: *value = m_map_blend; return D3D_OK;
        case D3DRENDERSTATE_LIGHTING:
        case D3DRENDERSTATE_NORMALIZENORMALS:
        case D3DRENDERSTATE_LOCALVIEWER: *value = 0xffffffffu; return D3D_OK;
        default: return m_core->GetRenderState((D3DRENDERSTATETYPE)state, value);
    }
}

HRESULT LegacyDevice::SetTexture(DWORD stage, IDirect3DTexture2 *texture)
{
    DDrawSurface *surface = DDrawSurface::FromIUnknown(texture);
    if (stage >= D7Stages) return DDERR_INVALIDPARAMS;
    if (!stage) m_texture_handle = 0;
    HRESULT hr = m_core->Set(D7_TEXTURE, stage, 0, &surface);
    if (SUCCEEDED(hr) && !stage) FixAlphaOp();
    return hr;
}

STDMETHODIMP LegacyDevice::V3::GetTexture(DWORD stage, LPDIRECT3DTEXTURE2 *out)
{
    if (!out || stage >= D7Stages) return DDERR_INVALIDPARAMS;
    DDrawSurface *surface = p->m_core->m_textures[stage];
    *out = surface ? surface->AsTexture2() : NULL;
    if (*out) (*out)->AddRef();
    return D3D_OK;
}

HRESULT LegacyDevice::SetTextureStageState(DWORD stage, D3DTEXTURESTAGESTATETYPE type, DWORD value)
{
    DWORD old;
    HRESULT hr = m_core->GetTextureStageState(stage, type, &old);
    if (FAILED(hr) || old == value) return hr;
    if (type != D3DTSS_COLOROP) m_legacy_blending = false;
    return m_core->SetTextureStageState(stage, type, value);
}

static DWORD LegacyLightRenderState(DWORD state)
{
    switch (state)
    {
        case D3DLIGHTSTATE_AMBIENT: return D3DRENDERSTATE_AMBIENT;
        case D3DLIGHTSTATE_FOGMODE: return D3DRENDERSTATE_FOGVERTEXMODE;
        case D3DLIGHTSTATE_FOGSTART: return D3DRENDERSTATE_FOGSTART;
        case D3DLIGHTSTATE_FOGEND: return D3DRENDERSTATE_FOGEND;
        case D3DLIGHTSTATE_FOGDENSITY: return D3DRENDERSTATE_FOGDENSITY;
        case D3DLIGHTSTATE_COLORVERTEX: return D3DRENDERSTATE_COLORVERTEX;
        default: return 0;
    }
}

HRESULT LegacyDevice::SetLightState(DWORD state, DWORD value)
{
    if (state == D3DLIGHTSTATE_MATERIAL)
    {
        if (value && !LegacyObject<LegacyMaterial>(value, LEGACY_MATERIAL)) return DDERR_INVALIDPARAMS;
        m_material = value;
        m_material_generation = 0;
        return D3D_OK;
    }
    if (state == D3DLIGHTSTATE_COLORMODEL) return value == D3DCOLOR_RGB || value == D3DCOLOR_MONO ? D3D_OK : DDERR_INVALIDPARAMS;
    DWORD render = LegacyLightRenderState(state);
    return render ? m_core->SetRenderState((D3DRENDERSTATETYPE)render, value) : DDERR_INVALIDPARAMS;
}

HRESULT LegacyDevice::GetLightState(DWORD state, LPDWORD value)
{
    if (!value) return DDERR_INVALIDPARAMS;
    if (state == D3DLIGHTSTATE_MATERIAL) *value = m_material;
    else if (state == D3DLIGHTSTATE_COLORMODEL) *value = D3DCOLOR_RGB;
    else
    {
        DWORD render = LegacyLightRenderState(state);
        return render ? m_core->GetRenderState((D3DRENDERSTATETYPE)render, value) : DDERR_INVALIDPARAMS;
    }
    return D3D_OK;
}

void LegacyDevice::SyncTexture()
{
    DDrawSurface *surface = LegacyObject<DDrawSurface>(m_texture_handle, LEGACY_TEXTURE);
    const DWORD handle = m_texture_handle;
    if (!handle || surface == m_core->m_textures[0]) return;
    SetTexture(0, surface ? surface->AsTexture2() : NULL);
    m_texture_handle = handle;
}

void LegacyDevice::SyncMaterial()
{
    LegacyMaterial *material = LegacyObject<LegacyMaterial>(m_material, LEGACY_MATERIAL);
    if (!material || material->Generation() == m_material_generation) return;
    const D3DMATERIAL &from = material->Data();
    D3DMATERIAL7 to = {};
    to.diffuse = from.diffuse;
    to.ambient = from.ambient;
    to.specular = from.specular;
    to.emissive = from.emissive;
    to.power = from.power;
    m_core->SetMaterial(&to);
    m_material_generation = material->Generation();
}

void LegacyDevice::SetupLighting(DWORD fvf, DWORD flags)
{
    SyncTexture();
    bool lit = m_material && (fvf & D3DFVF_NORMAL) && !(flags & D3DDP_DONOTLIGHT);
    if (lit) SyncMaterial();
    if ((m_core->m_render[D3DRENDERSTATE_LIGHTING] != 0) != lit) m_core->SetRenderState(D3DRENDERSTATE_LIGHTING, lit);
}

D7Device *LegacyCore(IDirect3DDevice3 *face, bool *lit)
{
    LegacyDevice *device = LegacyDevice::From(face);
    device->SyncMaterial();
    *lit = device->HasMaterial();
    return device->Core();
}

HRESULT LegacyDevice::SetTransform(DWORD state, LPD3DMATRIX matrix)
{
    if (!matrix) return DDERR_INVALIDPARAMS;
    if (state != D3DTRANSFORMSTATE_PROJECTION) return m_core->SetTransform((D3DTRANSFORMSTATETYPE)state, matrix);
    memcpy(&m_projection, matrix, sizeof(m_projection));
    D7Matrix projection = D7Multiply(m_projection, m_clip);
    return m_core->SetTransform(D3DTRANSFORMSTATE_PROJECTION, (LPD3DMATRIX)&projection);
}

HRESULT LegacyDevice::GetTransform(DWORD state, LPD3DMATRIX matrix)
{
    if (!matrix) return DDERR_INVALIDPARAMS;
    if (state != D3DTRANSFORMSTATE_PROJECTION) return m_core->GetTransform((D3DTRANSFORMSTATETYPE)state, matrix);
    memcpy(matrix, &m_projection, sizeof(m_projection));
    return D3D_OK;
}

HRESULT LegacyDevice::MultiplyTransform(DWORD state, LPD3DMATRIX matrix)
{
    if (!matrix) return DDERR_INVALIDPARAMS;
    if (state != D3DTRANSFORMSTATE_PROJECTION) return m_core->MultiplyTransform((D3DTRANSFORMSTATETYPE)state, matrix);
    D7Matrix left;
    memcpy(&left, matrix, sizeof(left));
    D7Matrix product = D7Multiply(left, m_projection);
    return SetTransform(state, (LPD3DMATRIX)&product);
}

HRESULT LegacyDevice::Draw(D3DPRIMITIVETYPE type, DWORD fvf, const void *vertices, DWORD count, const WORD *indices,
                           DWORD index_count, DWORD flags)
{
    SetupLighting(fvf, flags);
    return m_core->Draw(type, fvf, vertices, count, indices, index_count);
}

HRESULT LegacyDevice::Begin(D3DPRIMITIVETYPE type, DWORD fvf, DWORD flags)
{
    if (m_batch.open) return D3DERR_INBEGIN;
    DWORD stride = D7VertexSize(fvf);
    if (!stride || type < D3DPT_POINTLIST || type > D3DPT_TRIANGLEFAN) return DDERR_INVALIDPARAMS;
    m_batch.open = true;
    m_batch.indexed = false;
    m_batch.type = type;
    m_batch.fvf = fvf;
    m_batch.flags = flags;
    m_batch.stride = stride;
    m_batch.vertices.clear();
    m_batch.indices.clear();
    return D3D_OK;
}

HRESULT LegacyDevice::BeginIndexed(D3DPRIMITIVETYPE type, DWORD fvf, const void *vertices, DWORD count, DWORD flags)
{
    if (!vertices && count) return DDERR_INVALIDPARAMS;
    HRESULT hr = Begin(type, fvf, flags);
    if (FAILED(hr)) return hr;
    m_batch.indexed = true;
    const uint8_t *bytes = static_cast<const uint8_t *>(vertices);
    m_batch.vertices.assign(bytes, bytes + (size_t)count * m_batch.stride);
    return D3D_OK;
}

HRESULT LegacyDevice::Vertex(const void *vertex)
{
    if (!m_batch.open || m_batch.indexed) return D3DERR_NOTINBEGIN;
    if (!vertex) return DDERR_INVALIDPARAMS;
    const uint8_t *bytes = static_cast<const uint8_t *>(vertex);
    m_batch.vertices.insert(m_batch.vertices.end(), bytes, bytes + m_batch.stride);
    return D3D_OK;
}

HRESULT LegacyDevice::Index(WORD index)
{
    if (!m_batch.open || !m_batch.indexed) return D3DERR_NOTINBEGIN;
    m_batch.indices.push_back(index);
    return D3D_OK;
}

HRESULT LegacyDevice::End()
{
    if (!m_batch.open) return D3DERR_NOTINBEGIN;
    m_batch.open = false;
    DWORD count = (DWORD)(m_batch.vertices.size() / m_batch.stride);
    if (!count || (m_batch.indexed && m_batch.indices.empty())) return D3D_OK;
    return Draw(m_batch.type, m_batch.fvf, m_batch.vertices.data(), count,
                m_batch.indexed ? m_batch.indices.data() : NULL, (DWORD)m_batch.indices.size(), m_batch.flags);
}

HRESULT LegacyDevice::ComputeSphereVisibility(LPD3DVECTOR centers, LPD3DVALUE radii, DWORD count, LPDWORD result)
{
    if (!centers || !radii || !count || !result) return DDERR_INVALIDPARAMS;
    float planes[6][4];
    HRESULT hr = m_core->FrustumPlanes(planes);
    if (FAILED(hr)) return hr;
    for (DWORD sphere = 0; sphere < count; ++sphere)
    {
        bool outside = false, crossing = false;
        result[sphere] = 0;
        for (UINT i = 0; i < 6; ++i)
        {
            float distance = D7PlaneDistance(planes[i], ((const D3DVECTOR *)centers)[sphere]);
            /* The older devices report spheres that come within half a unit of a plane */
            if (distance >= radii[sphere] + 0.5f) continue;
            bool out = distance < -radii[sphere];
            result[sphere] |= (out ? D3DVIS_OUTSIDE_LEFT : D3DVIS_INTERSECT_LEFT) << (2 * i);
            if (out) outside = true;
            else crossing = true;
        }
        if (outside) result[sphere] |= D3DVIS_OUTSIDE_FRUSTUM;
        else if (crossing) result[sphere] |= D3DVIS_INTERSECT_FRUSTUM;
    }
    return D3D_OK;
}

STDMETHODIMP LegacyDevice::V1::CreateMatrix(LPD3DMATRIXHANDLE handle)
{
    if (!handle) return DDERR_INVALIDPARAMS;
    D7Matrix *matrix = new (std::nothrow) D7Matrix();
    if (!matrix) return E_OUTOFMEMORY;
    *handle = LegacyNewHandle(matrix, LEGACY_MATRIX);
    return D3D_OK;
}

STDMETHODIMP LegacyDevice::V1::GetMatrix(D3DMATRIXHANDLE handle, LPD3DMATRIX matrix)
{
    D7Matrix *stored = LegacyObject<D7Matrix>(handle, LEGACY_MATRIX);
    if (!matrix || !stored) return DDERR_INVALIDPARAMS;
    memcpy(matrix, stored, sizeof(*stored));
    return D3D_OK;
}

STDMETHODIMP LegacyDevice::V1::DeleteMatrix(D3DMATRIXHANDLE handle)
{
    D7Matrix *stored = LegacyObject<D7Matrix>(handle, LEGACY_MATRIX);
    if (!stored) return DDERR_INVALIDPARAMS;
    LegacyFreeHandle(handle);
    delete stored;
    return D3D_OK;
}

HRESULT LegacyDevice::SetMatrix(DWORD handle, LPD3DMATRIX matrix)
{
    D7Matrix *stored = LegacyObject<D7Matrix>(handle, LEGACY_MATRIX);
    if (!matrix || !stored) return DDERR_INVALIDPARAMS;
    memcpy(stored, matrix, sizeof(*stored));
    for (DWORD state = D3DTRANSFORMSTATE_WORLD; state <= D3DTRANSFORMSTATE_PROJECTION; ++state)
        if (m_matrices[state] == handle) SetTransform(state, matrix);
    return D3D_OK;
}

void LegacyDevice::UseMatrix(DWORD state, DWORD handle)
{
    D7Matrix *stored = LegacyObject<D7Matrix>(handle, LEGACY_MATRIX);
    if (!stored || state < D3DTRANSFORMSTATE_WORLD || state > D3DTRANSFORMSTATE_PROJECTION) return;
    m_matrices[state] = handle;
    SetTransform(state, (LPD3DMATRIX)stored);
}

STDMETHODIMP LegacyDevice::V1::CreateExecuteBuffer(LPD3DEXECUTEBUFFERDESC desc, LPDIRECT3DEXECUTEBUFFER *out, IUnknown *outer)
{
    HRESULT hr = LegacyCreateObjects(outer, out);
    if (FAILED(hr)) return hr;
    *out = NULL;
    if (!desc || desc->dwSize != sizeof(*desc)) return DDERR_INVALIDPARAMS;
    LegacyExecuteBuffer *buffer = new (std::nothrow) LegacyExecuteBuffer;
    if (!buffer) return E_OUTOFMEMORY;
    hr = buffer->Open(*desc);
    if (FAILED(hr)) buffer->Release();
    else *out = buffer;
    return hr;
}

STDMETHODIMP LegacyDevice::V1::Execute(LPDIRECT3DEXECUTEBUFFER face, LPDIRECT3DVIEWPORT viewport, DWORD)
{
    LegacyExecuteBuffer *buffer = static_cast<LegacyExecuteBuffer *>(face);
    if (!buffer) return DDERR_INVALIDPARAMS;
    HRESULT hr = p->SetCurrentViewport(viewport);
    return FAILED(hr) ? hr : buffer->Run(p);
}

void LegacyExecuteBuffer::Extend(DWORD first, DWORD count)
{
    D3DRECT &extent = m_data.dsStatus.drExtent;
    for (DWORD i = first; i < first + count; ++i)
    {
        LONG x = (LONG)m_vertices[i].sx, y = (LONG)m_vertices[i].sy;
        if (x < extent.x1) extent.x1 = x;
        if (y < extent.y1) extent.y1 = y;
        if (x > extent.x2) extent.x2 = x;
        if (y > extent.y2) extent.y2 = y;
    }
}

void LegacyExecuteBuffer::RunVertices(LegacyDevice *device, const D3DPROCESSVERTICES &op)
{
    DWORD have = (DWORD)m_vertices.size(), kind = op.dwFlags & D3DPROCESSVERTICES_OPMASK;
    if (op.wStart > have || op.dwCount > have - op.wStart || op.wDest > have || op.dwCount > have - op.wDest) return;
    const uint8_t *in = Bytes(m_data.dwVertexOffset) + (size_t)op.wStart * sizeof(D3DTLVERTEX);
    D3DTLVERTEX *out = m_vertices.data() + op.wDest;
    if (!op.dwCount) return;
    if (kind == D3DPROCESSVERTICES_COPY) memcpy(out, in, (size_t)op.dwCount * sizeof(*out));
    else if (kind == D3DPROCESSVERTICES_TRANSFORMLIGHT || kind == D3DPROCESSVERTICES_TRANSFORM)
    {
        bool light = kind == D3DPROCESSVERTICES_TRANSFORMLIGHT;
        if (light) device->SyncMaterial();
        device->Core()->Process(light ? D3DFVF_VERTEX : D3DFVF_LVERTEX, in, op.dwCount, D3DFVF_TLVERTEX, (uint8_t *)out,
                                (const uint8_t *)(m_vertices.data() + have), light && device->HasMaterial());
    }
    else return;
    if (op.dwFlags & D3DPROCESSVERTICES_UPDATEEXTENTS) Extend(op.wDest, op.dwCount);
}

template <typename T> static T LegacyRead(const uint8_t *at)
{
    T value;
    memcpy(&value, at, sizeof(value));
    return value;
}

HRESULT LegacyExecuteBuffer::Run(LegacyDevice *device)
{
    if (m_locked) return D3DERR_EXECUTE_LOCKED;
    if (!Fits(m_data.dwInstructionOffset, m_data.dwInstructionLength, 1)) return DDERR_INVALIDPARAMS;
    const uint8_t *code = Bytes(m_data.dwInstructionOffset);
    size_t length = m_data.dwInstructionLength, at = 0;
    DWORD have = (DWORD)m_vertices.size();

    while (length - at >= sizeof(D3DINSTRUCTION))
    {
        const size_t start = at;
        D3DINSTRUCTION instruction = LegacyRead<D3DINSTRUCTION>(code + at);
        at += sizeof(instruction);
        size_t size = instruction.bSize, count = instruction.wCount;
        if (instruction.bOpcode == D3DOP_EXIT) break;
        if (size * count > length - at) return DDERR_INVALIDPARAMS;

        static const struct { BYTE opcode, size; } operands[] =
        {
            { D3DOP_POINT, sizeof(D3DPOINT) }, { D3DOP_LINE, sizeof(D3DLINE) }, { D3DOP_TRIANGLE, sizeof(D3DTRIANGLE) },
            { D3DOP_MATRIXMULTIPLY, sizeof(D3DMATRIXMULTIPLY) }, { D3DOP_STATETRANSFORM, sizeof(D3DSTATE) },
            { D3DOP_STATELIGHT, sizeof(D3DSTATE) }, { D3DOP_STATERENDER, sizeof(D3DSTATE) },
            { D3DOP_PROCESSVERTICES, sizeof(D3DPROCESSVERTICES) }, { D3DOP_TEXTURELOAD, sizeof(D3DTEXTURELOAD) },
            { D3DOP_BRANCHFORWARD, sizeof(D3DBRANCH) }, { D3DOP_SETSTATUS, sizeof(D3DSTATUS) },
        };
        bool known = false;
        for (const auto &operand : operands)
        {
            if (operand.opcode != instruction.bOpcode) continue;
            known = true;
            if (count && size < operand.size) return DDERR_INVALIDPARAMS;
        }

        std::vector<WORD> indices;
        bool jumped = false;
        for (size_t i = 0; known && !jumped && i < count; ++i)
        {
            const uint8_t *data = code + at + i * size;
            switch (instruction.bOpcode)
            {
                case D3DOP_POINT:
                {
                    D3DPOINT op = LegacyRead<D3DPOINT>(data);
                    if (op.wFirst <= have && op.wCount <= have - op.wFirst)
                        device->Draw(D3DPT_POINTLIST, D3DFVF_TLVERTEX, m_vertices.data() + op.wFirst, op.wCount, NULL, 0, 0);
                    break;
                }
                case D3DOP_LINE:
                {
                    D3DLINE op = LegacyRead<D3DLINE>(data);
                    if (op.v1 >= have || op.v2 >= have) break;
                    indices.insert(indices.end(), { op.v1, op.v2 });
                    break;
                }
                case D3DOP_TRIANGLE:
                {
                    D3DTRIANGLE op = LegacyRead<D3DTRIANGLE>(data);
                    if (op.v1 >= have || op.v2 >= have || op.v3 >= have) break;
                    indices.insert(indices.end(), { op.v1, op.v2, op.v3 });
                    break;
                }
                case D3DOP_MATRIXMULTIPLY:
                {
                    D3DMATRIXMULTIPLY op = LegacyRead<D3DMATRIXMULTIPLY>(data);
                    D7Matrix *a = LegacyObject<D7Matrix>(op.hSrcMatrix1, LEGACY_MATRIX);
                    D7Matrix *b = LegacyObject<D7Matrix>(op.hSrcMatrix2, LEGACY_MATRIX);
                    if (!a || !b) break;
                    D7Matrix product = D7Multiply(*a, *b);
                    device->SetMatrix(op.hDestMatrix, (LPD3DMATRIX)&product);
                    break;
                }
                case D3DOP_STATETRANSFORM:
                {
                    D3DSTATE op = LegacyRead<D3DSTATE>(data);
                    device->UseMatrix(op.dtstTransformStateType, op.dwArg[0]);
                    break;
                }
                case D3DOP_STATELIGHT:
                {
                    D3DSTATE op = LegacyRead<D3DSTATE>(data);
                    device->SetLightState(op.dlstLightStateType, op.dwArg[0]);
                    break;
                }
                case D3DOP_STATERENDER:
                {
                    D3DSTATE op = LegacyRead<D3DSTATE>(data);
                    device->SetRenderState(op.drstRenderStateType, op.dwArg[0]);
                    break;
                }
                case D3DOP_PROCESSVERTICES: RunVertices(device, LegacyRead<D3DPROCESSVERTICES>(data)); break;
                case D3DOP_TEXTURELOAD:
                {
                    D3DTEXTURELOAD op = LegacyRead<D3DTEXTURELOAD>(data);
                    DDrawSurface *to = LegacyObject<DDrawSurface>(op.hDestTexture, LEGACY_TEXTURE);
                    DDrawSurface *from = LegacyObject<DDrawSurface>(op.hSrcTexture, LEGACY_TEXTURE);
                    if (to && from) to->AsTexture2()->Load(from->AsTexture2());
                    break;
                }
                case D3DOP_BRANCHFORWARD:
                {
                    D3DBRANCH op = LegacyRead<D3DBRANCH>(data);
                    bool match = (m_data.dsStatus.dwStatus & op.dwMask) == op.dwValue;
                    if (match == (op.bNegate != 0)) break;
                    if (!op.dwOffset) return D3D_OK;
                    if (op.dwOffset < sizeof(D3DINSTRUCTION) || op.dwOffset > length - start) return DDERR_INVALIDPARAMS;
                    at = start + op.dwOffset;
                    jumped = true;
                    break;
                }
                case D3DOP_SETSTATUS: m_data.dsStatus = LegacyRead<D3DSTATUS>(data); break;
            }
        }
        if (!indices.empty())
            device->Draw(instruction.bOpcode == D3DOP_LINE ? D3DPT_LINELIST : D3DPT_TRIANGLELIST, D3DFVF_TLVERTEX,
                         m_vertices.data(), have, indices.data(), (DWORD)indices.size(), 0);
        if (!jumped) at += size * count;
    }
    return D3D_OK;
}

static HRESULT LegacyCreateDevice(DDrawInstance *owner, REFIID guid, DDrawSurface *target, IUnknown *face, UINT version,
                                  LegacyDevice **out)
{
    if (!target) return DDERR_INVALIDPARAMS;
    const bool hardware = IsEqualGUID(guid, IID_IDirect3DHALDevice);
    const bool ramp = IsEqualGUID(guid, IID_IDirect3DRampDevice);
    if (!hardware && ((ramp && version == 3) || (!D7SoftwareDevice(guid) && !D7RemovedDevice(guid)))) return DDERR_INVALIDPARAMS;
    const DDSURFACEDESC2 &desc = target->Desc();
    if (!(desc.ddsCaps.dwCaps & DDSCAPS_3DDEVICE) || (desc.ddsCaps.dwCaps & DDSCAPS_ZBUFFER)) return DDERR_INVALIDCAPS;
    if (D7RemovedDevice(guid)) return E_NOINTERFACE;
    if ((desc.ddpfPixelFormat.dwFlags & DDPF_PALETTEINDEXED8) && !target->Palette()) return DDERR_NOPALETTEATTACHED;
    if (hardware && (desc.ddsCaps.dwCaps & DDSCAPS_SYSTEMMEMORY)) return D3DERR_SURFACENOTINVIDMEM;
    if (!owner->Engine()) return E_OUTOFMEMORY;

    D7Device *core = new (std::nothrow) D7Device(owner, guid, target, face);
    if (!core) return E_OUTOFMEMORY;
    HRESULT hr = core->Open();
    if (SUCCEEDED(hr))
    {
        *out = new (std::nothrow) LegacyDevice(core, version, face ? NULL : target);
        if (*out) return D3D_OK;
        hr = E_OUTOFMEMORY;
    }
    core->Release();
    return hr;
}

HRESULT LegacyCreateAggregated(DDrawSurface *surface, REFIID riid, LegacyDevice **device, LPVOID *out)
{
    *out = NULL;
    if (!*device)
    {
        HRESULT hr = LegacyCreateDevice(surface->Owner(), riid, surface, NULL, 1, device);
        if (FAILED(hr)) return hr;
    }
    (*device)->AddRef();
    *out = (*device)->AsV1();
    return S_OK;
}

void LegacyDestroyAggregated(LegacyDevice *device) { delete device; }

STDMETHODIMP DDrawInstance::Legacy1::EnumDevices(LPD3DENUMDEVICESCALLBACK cb, LPVOID ctx) { return LegacyEnumDevices(p, cb, ctx, 1); }
STDMETHODIMP DDrawInstance::Legacy2::EnumDevices(LPD3DENUMDEVICESCALLBACK cb, LPVOID ctx) { return LegacyEnumDevices(p, cb, ctx, 2); }
STDMETHODIMP DDrawInstance::Legacy3::EnumDevices(LPD3DENUMDEVICESCALLBACK cb, LPVOID ctx) { return LegacyEnumDevices(p, cb, ctx, 3); }

STDMETHODIMP DDrawInstance::Legacy1::FindDevice(LPD3DFINDDEVICESEARCH search, LPD3DFINDDEVICERESULT result)
{
    return LegacyFindDevice(p, search, result, 1);
}

STDMETHODIMP DDrawInstance::Legacy2::FindDevice(LPD3DFINDDEVICESEARCH search, LPD3DFINDDEVICERESULT result)
{
    return LegacyFindDevice(p, search, result, 2);
}

STDMETHODIMP DDrawInstance::Legacy3::FindDevice(LPD3DFINDDEVICESEARCH search, LPD3DFINDDEVICERESULT result)
{
    return LegacyFindDevice(p, search, result, 3);
}

template <typename Object, typename Face> static HRESULT LegacyCreateSimple(IUnknown *outer, Face **out)
{
    HRESULT hr = LegacyCreateObjects(outer, out);
    if (FAILED(hr)) return hr;
    *out = new (std::nothrow) Object;
    return *out ? D3D_OK : E_OUTOFMEMORY;
}

STDMETHODIMP DDrawInstance::Legacy1::CreateLight(LPDIRECT3DLIGHT *out, IUnknown *outer) { return LegacyCreateSimple<LegacyLight>(outer, out); }
STDMETHODIMP DDrawInstance::Legacy2::CreateLight(LPDIRECT3DLIGHT *out, IUnknown *outer) { return LegacyCreateSimple<LegacyLight>(outer, out); }
STDMETHODIMP DDrawInstance::Legacy3::CreateLight(LPDIRECT3DLIGHT *out, IUnknown *outer) { return LegacyCreateSimple<LegacyLight>(outer, out); }
STDMETHODIMP DDrawInstance::Legacy1::CreateViewport(LPDIRECT3DVIEWPORT *out, IUnknown *outer) { return LegacyCreateSimple<LegacyViewport>(outer, out); }
STDMETHODIMP DDrawInstance::Legacy2::CreateViewport(LPDIRECT3DVIEWPORT2 *out, IUnknown *outer) { return LegacyCreateSimple<LegacyViewport>(outer, out); }
STDMETHODIMP DDrawInstance::Legacy3::CreateViewport(LPDIRECT3DVIEWPORT3 *out, IUnknown *outer) { return LegacyCreateSimple<LegacyViewport>(outer, out); }

static HRESULT LegacyCreateMaterial(IUnknown *outer, void *out, LegacyMaterial **material)
{
    HRESULT hr = LegacyCreateObjects(outer, out);
    if (FAILED(hr)) return hr;
    *material = new (std::nothrow) LegacyMaterial;
    return *material ? D3D_OK : E_OUTOFMEMORY;
}

STDMETHODIMP DDrawInstance::Legacy1::CreateMaterial(LPDIRECT3DMATERIAL *out, IUnknown *outer)
{
    LegacyMaterial *material;
    HRESULT hr = LegacyCreateMaterial(outer, out, &material);
    if (SUCCEEDED(hr)) *out = material->AsV1();
    return hr;
}

STDMETHODIMP DDrawInstance::Legacy2::CreateMaterial(LPDIRECT3DMATERIAL2 *out, IUnknown *outer)
{
    LegacyMaterial *material;
    HRESULT hr = LegacyCreateMaterial(outer, out, &material);
    if (SUCCEEDED(hr)) *out = material->AsV2();
    return hr;
}

STDMETHODIMP DDrawInstance::Legacy3::CreateMaterial(LPDIRECT3DMATERIAL3 *out, IUnknown *outer)
{
    LegacyMaterial *material;
    HRESULT hr = LegacyCreateMaterial(outer, out, &material);
    if (SUCCEEDED(hr)) *out = material->AsV3();
    return hr;
}

STDMETHODIMP DDrawInstance::Legacy2::CreateDevice(REFCLSID guid, LPDIRECTDRAWSURFACE surface, LPDIRECT3DDEVICE2 *out)
{
    if (!out) return DDERR_INVALIDPARAMS;
    *out = NULL;
    LegacyDevice *device;
    HRESULT hr = LegacyCreateDevice(p, guid, DDrawSurface::FromIUnknown(surface), surface, 2, &device);
    if (SUCCEEDED(hr)) *out = device->AsV2();
    return hr;
}

STDMETHODIMP DDrawInstance::Legacy3::CreateDevice(REFCLSID guid, LPDIRECTDRAWSURFACE4 surface, LPDIRECT3DDEVICE3 *out,
                                                  LPUNKNOWN outer)
{
    HRESULT hr = LegacyCreateObjects(outer, out);
    if (FAILED(hr)) return hr;
    *out = NULL;
    LegacyDevice *device;
    hr = LegacyCreateDevice(p, guid, DDrawSurface::FromIUnknown(surface), surface, 3, &device);
    if (SUCCEEDED(hr)) *out = device->AsV3();
    return hr;
}

STDMETHODIMP DDrawInstance::Legacy3::CreateVertexBuffer(LPD3DVERTEXBUFFERDESC desc, LPDIRECT3DVERTEXBUFFER *out, DWORD,
                                                        LPUNKNOWN outer)
{
    HRESULT hr = LegacyCreateObjects(outer, out);
    if (FAILED(hr)) return hr;
    *out = NULL;
    if (!desc) return DDERR_INVALIDPARAMS;
    D7VertexBuffer *buffer = new (std::nothrow) D7VertexBuffer(p, *desc, true);
    if (!buffer) return E_OUTOFMEMORY;
    if (!buffer->Allocate())
    {
        buffer->Release();
        return DDERR_INVALIDPARAMS;
    }
    *out = buffer->AsV6();
    return D3D_OK;
}

STDMETHODIMP DDrawInstance::Legacy3::EnumZBufferFormats(REFCLSID guid, LPD3DENUMPIXELFORMATSCALLBACK cb, LPVOID ctx)
{
    if (IsEqualGUID(guid, IID_IDirect3DTnLHalDevice)) return DDERR_INVALIDPARAMS;
    if (cb && IsEqualGUID(guid, IID_IDirect3DRampDevice))
    {
        DDPIXELFORMAT format = {};
        format.dwSize = sizeof(format);
        format.dwFlags = DDPF_ZBUFFER;
        format.dwZBufferBitDepth = 16;
        format.dwZBitMask = 0xffff;
        cb(&format, ctx);
        return D3D_OK;
    }
    return p->AsD3D7()->EnumZBufferFormats(guid, cb, ctx);
}
