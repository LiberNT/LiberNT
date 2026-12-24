/*
 * PROJECT:     LiberNT DirectDraw
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Direct3D 7 classes shared with the older Direct3D interfaces
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <windows.h>
#include <objbase.h>

#pragma push_macro("__CRT_UUID_DECL")
#undef __CRT_UUID_DECL
namespace d3d9
{
#include <d3d9.h>
}
#pragma pop_macro("__CRT_UUID_DECL")

using d3d9::D3DCOLOR;
using d3d9::D3DCOLORVALUE;
using d3d9::D3DMATRIX;
using d3d9::D3DRECT;
using d3d9::D3DVECTOR;

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wmacro-redefined"
#undef DIRECT3D_VERSION
#define DIRECT3D_VERSION 0x0700
#include "ddraw_private.h"
#pragma clang diagnostic pop

#include <math.h>
#include <new>
#include <vector>

extern "C" VOID *D7CreateCoreObject(VOID);
extern "C" BOOLEAN D7CoreSharesWindows(VOID *device);

static const UINT D7Stages = 8;
static const UINT D7RenderStates = 153;
static const UINT D7StageStates = 25;
static const float D7ZBiasScale = -1.0f / 65535.0f;

struct D7DepthClear
{
    float depth;
    RECT rect;
};

struct D7SurfaceGpu
{
    d3d9::IDirect3DBaseTexture9 *texture = NULL;
    ULONGLONG texture_generation = 0;
    const DDrawPalette *texture_palette = NULL;
    UINT texture_palette_generation = 0;
    bool texture_keyed = false;
    bool texture_alpha_lifted = false;
    DDCOLORKEY texture_key = {};
    d3d9::IDirect3DSurface9 *target = NULL;
    d3d9::IDirect3DSurface9 *staging = NULL;
    UINT target_generation = 0;
    bool target_newer = false;
    bool target_copied = false;
    UINT copies_read = 0;
    d3d9::IDirect3DSurface9 *depth = NULL;
    bool depth_lockable = false;
    bool depth_newer = false;
    bool depth_written = false;
    std::vector<D7DepthClear> depth_clears;
    bool depth_uniform = false;
    float depth_value = 0.0f;

    void QueueDepthClear(const D7DepthClear &clear, bool whole)
    {
        if (whole) depth_clears.clear();
        depth_clears.push_back(clear);
        depth_uniform = whole || (depth_uniform && depth_value == clear.depth);
        if (whole) depth_value = clear.depth;
    }
};

template <typename T> static void D7Drop(T *&object)
{
    if (object) object->Release();
    object = NULL;
}

class D7Device;

class D7Engine
{
public:
    ~D7Engine();
    bool OpenCore();
    HRESULT OpenDevice();
    HRESULT EnsureTarget(DDrawSurface *surface);
    HRESULT EnsureDepth(DDrawSurface *surface);
    HRESULT Upload(DDrawSurface *surface);
    bool Show(DDrawSurface *surface, const RECT &from, const RECT *to, HWND target);
    HRESULT EnsureTexture(DDrawSurface *surface, bool keyed, bool key_tested);

    d3d9::IDirect3D9Ex *core = NULL;
    d3d9::IDirect3DSwapChain9 *chain = NULL;
    UINT chain_width = 0;
    UINT chain_height = 0;
    bool chain_failed = false;
    bool shares_windows = false;
    d3d9::IDirect3DDevice9Ex *device = NULL;
    d3d9::IDirect3DStateBlock9 *defaults = NULL;
    d3d9::D3DCAPS9 caps = {};
    HWND window = NULL;
    D7Device *current = NULL;
};

enum D7Kind { D7_RENDER, D7_STAGE, D7_TEXTURE, D7_TRANSFORM, D7_VIEWPORT, D7_MATERIAL, D7_LIGHT, D7_LIGHT_ENABLE, D7_CLIP_PLANE };

struct D7Entry
{
    D7Kind kind;
    DWORD a;
    DWORD b;
    BYTE data[sizeof(D3DLIGHT7)];
};

struct D7Block
{
    std::vector<D7Entry> entries;
};

d3d9::D3DFORMAT D7Format(const DDPIXELFORMAT &pf);
HRESULT D7Result(HRESULT hr);
UINT D7VertexSize(DWORD fvf);
bool D7SoftwareDevice(REFIID guid);
bool D7RemovedDevice(REFIID guid);
void D7FillCaps(const d3d9::D3DCAPS9 &from, const GUID &guid, D3DDEVICEDESC7 *to);
DDrawSurface *D7NextLevel(DDrawSurface *surface);
static inline float D7PlaneDistance(const float plane[4], const D3DVECTOR &point)
{
    float length = sqrtf(plane[0] * plane[0] + plane[1] * plane[1] + plane[2] * plane[2]);
    return (plane[0] * point.x + plane[1] * point.y + plane[2] * point.z + plane[3]) / length;
}

D7Device *LegacyCore(IDirect3DDevice3 *device, bool *lit);

struct D7Matrix
{
    float m[4][4];
};

static inline D7Matrix D7Multiply(const D7Matrix &a, const D7Matrix &b)
{
    D7Matrix result;
    for (UINT i = 0; i < 4; ++i)
        for (UINT j = 0; j < 4; ++j)
            result.m[i][j] = a.m[i][0] * b.m[0][j] + a.m[i][1] * b.m[1][j] + a.m[i][2] * b.m[2][j] + a.m[i][3] * b.m[3][j];
    return result;
}

struct D7Lighting
{
    D7Matrix world_view;
    float normal[3][3];
    float eye[3], away[3];
    D3DMATERIAL7 material;
    float power = 0.0f;
    std::vector<D3DLIGHT7> lights;
    float ambient[4];
    DWORD source[4];
    bool vertex_colors, specular, local_viewer, normalize, legacy;
};

class D7VertexBuffer final : public IDirect3DVertexBuffer7
{
public:
    D7VertexBuffer(DDrawInstance *owner, const D3DVERTEXBUFFERDESC &desc, bool version6 = false)
        : m_owner(owner), m_desc(desc), m_version6(version6)
    {
        m_v6.p = this;
        m_owner->AddRefFace(m_version6 ? DDRAW_FACE_V4 : DDRAW_FACE_V7);
    }
    ~D7VertexBuffer()
    {
        free(m_data);
        m_owner->ReleaseFace(m_version6 ? DDRAW_FACE_V4 : DDRAW_FACE_V7);
    }
    bool Allocate()
    {
        m_stride = D7VertexSize(m_desc.dwFVF);
        if (!m_stride || !m_desc.dwNumVertices) return false;
        m_data = (uint8_t *)calloc(m_desc.dwNumVertices, m_stride);
        return m_data != NULL;
    }
    DWORD Fvf() const { return m_desc.dwFVF; }
    bool Holds(DWORD start, DWORD count) const
    {
        return start <= m_desc.dwNumVertices && count <= m_desc.dwNumVertices - start;
    }
    uint8_t *Vertices(DWORD start) const { return m_data + (size_t)start * m_stride; }

    STDMETHOD(QueryInterface)(REFIID riid, void **out) override
    {
        if (!out) return E_POINTER;
        *out = NULL;
        if (!IsEqualGUID(riid, IID_IUnknown) &&
            !IsEqualGUID(riid, m_version6 ? IID_IDirect3DVertexBuffer : IID_IDirect3DVertexBuffer7))
            return E_NOINTERFACE;
        AddRef();
        *out = m_version6 ? (void *)&m_v6 : (void *)this;
        return S_OK;
    }
    STDMETHOD_(ULONG, AddRef)() override { return (ULONG)InterlockedIncrement(&m_ref); }
    STDMETHOD_(ULONG, Release)() override
    {
        LONG left = InterlockedDecrement(&m_ref);
        if (!left) delete this;
        return (ULONG)left;
    }
    STDMETHOD(Lock)(DWORD, LPVOID *data, LPDWORD size) override
    {
        if (!data) return DDERR_INVALIDPARAMS;
        *data = m_data;
        if (size) *size = m_desc.dwNumVertices * m_stride;
        return D3D_OK;
    }
    STDMETHOD(Unlock)() override { return D3D_OK; }
    STDMETHOD(ProcessVertices)(DWORD op, DWORD dst_index, DWORD count, LPDIRECT3DVERTEXBUFFER7 src, DWORD src_index,
                               LPDIRECT3DDEVICE7 device, DWORD flags) override;
    STDMETHOD(GetVertexBufferDesc)(LPD3DVERTEXBUFFERDESC desc) override
    {
        if (!desc) return DDERR_INVALIDPARAMS;
        desc->dwCaps = m_desc.dwCaps;
        desc->dwFVF = m_desc.dwFVF;
        desc->dwNumVertices = m_desc.dwNumVertices;
        return D3D_OK;
    }
    STDMETHOD(Optimize)(LPDIRECT3DDEVICE7, DWORD) override { return D3D_OK; }
    STDMETHOD(ProcessVerticesStrided)(DWORD op, DWORD dst_index, DWORD count, LPD3DDRAWPRIMITIVESTRIDEDDATA data,
                                      DWORD fvf, LPDIRECT3DDEVICE7 device, DWORD flags) override;
    IDirect3DVertexBuffer *AsV6() { return &m_v6; }
    static D7VertexBuffer *FromV6(IDirect3DVertexBuffer *face)
    {
        return face ? static_cast<V6 *>(face)->p : NULL;
    }

    HRESULT Process(DWORD op, DWORD dst_index, DWORD count, DWORD in_fvf, const uint8_t *in, D7Device *device,
                    bool light);

private:
    class V6 final : public IDirect3DVertexBuffer
    {
    public:
        D7VertexBuffer *p;
        STDMETHOD(QueryInterface)(REFIID riid, void **out) override { return p->QueryInterface(riid, out); }
        STDMETHOD_(ULONG, AddRef)() override { return p->AddRef(); }
        STDMETHOD_(ULONG, Release)() override { return p->Release(); }
        STDMETHOD(Lock)(DWORD flags, LPVOID *data, LPDWORD size) override { return p->Lock(flags, data, size); }
        STDMETHOD(Unlock)() override { return p->Unlock(); }
        STDMETHOD(ProcessVertices)(DWORD op, DWORD dst_index, DWORD count, LPDIRECT3DVERTEXBUFFER src, DWORD src_index,
                                   LPDIRECT3DDEVICE3 device, DWORD flags) override;
        STDMETHOD(GetVertexBufferDesc)(LPD3DVERTEXBUFFERDESC desc) override { return p->GetVertexBufferDesc(desc); }
        STDMETHOD(Optimize)(LPDIRECT3DDEVICE3, DWORD) override { return D3D_OK; }
    };

    V6 m_v6;
    LONG m_ref = 1;
    DDrawInstance *m_owner;
    D3DVERTEXBUFFERDESC m_desc;
    uint8_t *m_data = NULL;
    UINT m_stride = 0;
    bool m_version6;
};

class D7Device final : public IDirect3DDevice7
{
public:
    D7Device(DDrawInstance *owner, const GUID &guid, DDrawSurface *target, IUnknown *target_face);
    ~D7Device();
    HRESULT Open();

    STDMETHOD(QueryInterface)(REFIID riid, void **out) override;
    STDMETHOD_(ULONG, AddRef)() override { return (ULONG)InterlockedIncrement(&m_ref); }
    STDMETHOD_(ULONG, Release)() override;
    STDMETHOD(GetCaps)(LPD3DDEVICEDESC7 caps) override;
    STDMETHOD(EnumTextureFormats)(LPD3DENUMPIXELFORMATSCALLBACK cb, LPVOID ctx) override;
    STDMETHOD(BeginScene)() override;
    STDMETHOD(EndScene)() override;
    STDMETHOD(GetDirect3D)(LPDIRECT3D7 *out) override;
    STDMETHOD(SetRenderTarget)(LPDIRECTDRAWSURFACE7 surface, DWORD flags) override;
    STDMETHOD(GetRenderTarget)(LPDIRECTDRAWSURFACE7 *out) override;
    STDMETHOD(Clear)(DWORD count, LPD3DRECT rects, DWORD flags, D3DCOLOR color, D3DVALUE z, DWORD stencil) override;
    STDMETHOD(SetTransform)(D3DTRANSFORMSTATETYPE state, LPD3DMATRIX matrix) override;
    STDMETHOD(GetTransform)(D3DTRANSFORMSTATETYPE state, LPD3DMATRIX matrix) override;
    STDMETHOD(SetViewport)(LPD3DVIEWPORT7 viewport) override;
    STDMETHOD(MultiplyTransform)(D3DTRANSFORMSTATETYPE state, LPD3DMATRIX matrix) override;
    STDMETHOD(GetViewport)(LPD3DVIEWPORT7 viewport) override;
    STDMETHOD(SetMaterial)(LPD3DMATERIAL7 material) override;
    STDMETHOD(GetMaterial)(LPD3DMATERIAL7 material) override;
    STDMETHOD(SetLight)(DWORD index, LPD3DLIGHT7 light) override;
    STDMETHOD(GetLight)(DWORD index, LPD3DLIGHT7 light) override;
    STDMETHOD(SetRenderState)(D3DRENDERSTATETYPE state, DWORD value) override;
    STDMETHOD(GetRenderState)(D3DRENDERSTATETYPE state, LPDWORD value) override;
    STDMETHOD(BeginStateBlock)() override;
    STDMETHOD(EndStateBlock)(LPDWORD handle) override;
    STDMETHOD(PreLoad)(LPDIRECTDRAWSURFACE7 texture) override;
    STDMETHOD(DrawPrimitive)(D3DPRIMITIVETYPE type, DWORD fvf, LPVOID vertices, DWORD count, DWORD flags) override;
    STDMETHOD(DrawIndexedPrimitive)(D3DPRIMITIVETYPE type, DWORD fvf, LPVOID vertices, DWORD count, LPWORD indices,
                                    DWORD index_count, DWORD flags) override;
    STDMETHOD(SetClipStatus)(LPD3DCLIPSTATUS status) override;
    STDMETHOD(GetClipStatus)(LPD3DCLIPSTATUS status) override;
    STDMETHOD(DrawPrimitiveStrided)(D3DPRIMITIVETYPE type, DWORD fvf, LPD3DDRAWPRIMITIVESTRIDEDDATA data, DWORD count,
                                    DWORD flags) override;
    STDMETHOD(DrawIndexedPrimitiveStrided)(D3DPRIMITIVETYPE type, DWORD fvf, LPD3DDRAWPRIMITIVESTRIDEDDATA data,
                                           DWORD count, LPWORD indices, DWORD index_count, DWORD flags) override;
    STDMETHOD(DrawPrimitiveVB)(D3DPRIMITIVETYPE type, LPDIRECT3DVERTEXBUFFER7 buffer, DWORD start, DWORD count,
                               DWORD flags) override;
    STDMETHOD(DrawIndexedPrimitiveVB)(D3DPRIMITIVETYPE type, LPDIRECT3DVERTEXBUFFER7 buffer, DWORD start, DWORD count,
                                      LPWORD indices, DWORD index_count, DWORD flags) override;
    STDMETHOD(ComputeSphereVisibility)(LPD3DVECTOR centers, LPD3DVALUE radii, DWORD count, DWORD flags,
                                       LPDWORD result) override;
    STDMETHOD(GetTexture)(DWORD stage, LPDIRECTDRAWSURFACE7 *out) override;
    STDMETHOD(SetTexture)(DWORD stage, LPDIRECTDRAWSURFACE7 texture) override;
    STDMETHOD(GetTextureStageState)(DWORD stage, D3DTEXTURESTAGESTATETYPE type, LPDWORD value) override;
    STDMETHOD(SetTextureStageState)(DWORD stage, D3DTEXTURESTAGESTATETYPE type, DWORD value) override;
    STDMETHOD(ValidateDevice)(LPDWORD passes) override;
    STDMETHOD(ApplyStateBlock)(DWORD handle) override;
    STDMETHOD(CaptureStateBlock)(DWORD handle) override;
    STDMETHOD(DeleteStateBlock)(DWORD handle) override;
    STDMETHOD(CreateStateBlock)(D3DSTATEBLOCKTYPE type, LPDWORD handle) override;
    STDMETHOD(Load)(LPDIRECTDRAWSURFACE7 dst, LPPOINT point, LPDIRECTDRAWSURFACE7 src, LPRECT rect, DWORD flags) override;
    STDMETHOD(LightEnable)(DWORD index, BOOL enable) override;
    STDMETHOD(GetLightEnable)(DWORD index, BOOL *enable) override;
    STDMETHOD(SetClipPlane)(DWORD index, D3DVALUE *plane) override;
    STDMETHOD(GetClipPlane)(DWORD index, D3DVALUE *plane) override;
    STDMETHOD(GetInfo)(DWORD id, LPVOID info, DWORD size) override;

    HRESULT ChangeTarget(DDrawSurface *target, IUnknown *face);
    DDrawSurface *Target() const { return m_target; }
    D7Engine *Engine() const { return m_engine; }
    DDrawInstance *Owner() const { return m_owner; }
    bool Hardware() const { return !D7SoftwareDevice(m_guid); }
    const GUID &Guid() const { return m_guid; }
    HRESULT CombinedMatrix(D7Matrix *world_view, D7Matrix *combined);
    HRESULT PrepareLights();
    void LightVertex(const float position[3], const float normal[3], const DWORD vertex[2], DWORD has, DWORD out[2]) const;
    HRESULT FrustumPlanes(float planes[6][4]);
    DWORD FogFactor(const float position[3], const D7Matrix &world_view) const;
    HRESULT Process(DWORD in_fvf, const uint8_t *in, DWORD count, DWORD out_fvf, uint8_t *out, const uint8_t *out_end,
                    bool light);
    void Count(D3DPRIMITIVETYPE type, DWORD primitives, DWORD vertices);

    void SetLegacyLight(DWORD slot, const D3DLIGHT7 *light);

    D3DSTATS m_stats = {};
    bool m_legacy = false;

private:
    friend class LegacyDevice;
    d3d9::IDirect3DDevice9Ex *Native() const { return m_engine->device; }
    void MakeCurrent();
    HRESULT BindTarget(bool discard);
    HRESULT SelectDepthRange(bool screen);
    void KeyThroughAlpha(bool on, bool combine);
    HRESULT Prepare();
    HRESULT LightVertices(DWORD *fvf, const void **vertices, DWORD count, std::vector<uint8_t> *lit);
    HRESULT Draw(D3DPRIMITIVETYPE type, DWORD fvf, const void *vertices, DWORD count, const WORD *indices, DWORD index_count);
    HRESULT DrawStrided(D3DPRIMITIVETYPE type, DWORD fvf, const D3DDRAWPRIMITIVESTRIDEDDATA *data, DWORD count,
                        const WORD *indices, DWORD index_count);
    HRESULT Set(D7Kind kind, DWORD a, DWORD b, const void *data);
    HRESULT Apply(D7Kind kind, DWORD a, DWORD b, const void *data);
    HRESULT Fetch(D7Kind kind, DWORD a, DWORD b, void *data);
    HRESULT ApplyRenderState(DWORD state, DWORD value);
    HRESULT ApplyStageState(DWORD stage, DWORD type, DWORD value);
    DDrawSurface *DepthSurface() const;
    D7Block *Block(DWORD handle) const;
    static void DropEntry(D7Entry &entry);
    static void DropBlock(D7Block *block);

    LONG m_ref = 1;
    DDrawInstance *m_owner;
    D7Engine *m_engine;
    GUID m_guid;
    DDrawSurface *m_target;
    IUnknown *m_target_face;
    d3d9::IDirect3DStateBlock9 *m_parked = NULL;
    DDrawSurface *m_textures[D7Stages] = {};
    DWORD m_render[D7RenderStates] = {};
    DWORD m_stage[D7Stages][D7StageStates] = {};
    bool m_key_stages = false;
    D3DVIEWPORT7 m_viewport = {};
    bool m_screen_range = false;
    D3DCLIPSTATUS m_clip_status = {};
    d3d9::IDirect3DSurface9 *m_bound_target = NULL;
    d3d9::IDirect3DSurface9 *m_bound_depth = NULL;
    std::vector<DWORD> m_lights;
    std::vector<D3DLIGHT7> m_legacy_lights;
    D7Lighting m_lighting;
    std::vector<D7Block *> m_blocks;
    D7Block *m_recording = NULL;
    bool m_in_scene = false;
};
