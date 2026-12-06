/*
 * PROJECT:     LiberNT Direct3D 9
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Pure COM Direct3D 9 / 9Ex runtime backed by D3D11 and DXGI
 * COPYRIGHT:   Copyright 2026 Earzu Chan <contact@earzuchan.me>
 */

#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d9.h>
#include <d3d9on12.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <d3dcompiler.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>
#include <new>

#ifndef MAKEFOURCC
#define MAKEFOURCC(a, b, c, d) ((DWORD)(BYTE)(a) | ((DWORD)(BYTE)(b) << 8) | ((DWORD)(BYTE)(c) << 16) | ((DWORD)(BYTE)(d) << 24))
#endif

static const D3DFORMAT D3DFMT_INTZ = (D3DFORMAT)MAKEFOURCC('I', 'N', 'T', 'Z');
static const D3DFORMAT D3DFMT_NULL = (D3DFORMAT)MAKEFOURCC('N', 'U', 'L', 'L');
static const D3DFORMAT D3DFMT_RESZ = (D3DFORMAT)MAKEFOURCC('R', 'E', 'S', 'Z');
static const D3DFORMAT D3DFMT_ATOC = (D3DFORMAT)MAKEFOURCC('A', 'T', 'O', 'C');

static const UINT D3D9_MAX_RT = 4;
static const UINT D3D9_MAX_STREAMS = 16;
static const UINT D3D9_MAX_SAMPLERS = 16;
static const UINT D3D9_MAX_VS_SAMPLERS = 4;
static const UINT D3D9_MAX_TSS = 8;
static const UINT D3D9_MAX_CLIP_PLANES = 6;
static const UINT D3D9_MAX_LIGHTS = 8;
static const UINT D3D9_MAX_VS_CONSTF = 256;
static const UINT D3D9_MAX_PS_CONSTF = 224;
static const UINT D3D9_MAX_CONSTI = 16;
static const UINT D3D9_MAX_CONSTB = 16;
static const UINT D3D9_MAX_RS = 256;
static const UINT D3D9_MAX_SAMP_STATES = 16;
static const UINT D3D9_MAX_TSS_STATES = 36;
static const UINT D3D9_MAX_TEXTURES = 20; /* 0..15 PS, 16..19 VS (D3DVERTEXTEXTURESAMPLER0..3) */

template <typename T>
static inline void SafeRelease(T *&p)
{
    if (p)
    {
        p->Release();
        p = NULL;
    }
}

/* Simple growable POD vector to avoid STL exception/allocator bloat in system DLLs. */
template <typename T>
struct SimpleVec
{
    T *data = NULL;
    size_t count = 0;
    size_t cap = 0;

    ~SimpleVec() { free(data); }
    void Clear() { count = 0; }
    bool Reserve(size_t n)
    {
        if (n <= cap) return true;
        size_t nc = cap ? cap * 2 : 16;
        while (nc < n) nc *= 2;
        T *p = (T *)realloc(data, nc * sizeof(T));
        if (!p) return false;
        data = p;
        cap = nc;
        return true;
    }
    bool Push(const T &v)
    {
        if (!Reserve(count + 1)) return false;
        data[count++] = v;
        return true;
    }
    bool Resize(size_t n)
    {
        if (!Reserve(n)) return false;
        if (n > count) memset(data + count, 0, (n - count) * sizeof(T));
        count = n;
        return true;
    }
    T &operator[](size_t i) { return data[i]; }
    const T &operator[](size_t i) const { return data[i]; }
};

struct PrivateDataEntry
{
    GUID guid;
    void *data;
    DWORD size;
    DWORD flags;
};

struct PrivateDataStore
{
    SimpleVec<PrivateDataEntry> entries;

    ~PrivateDataStore() { Clear(); }
    void Clear();
    HRESULT Set(REFGUID guid, const void *data, DWORD size, DWORD flags);
    HRESULT Get(REFGUID guid, void *data, DWORD *size) const;
    HRESULT Free(REFGUID guid);
};

/* Format helpers */
DXGI_FORMAT D3D9FormatToDXGI(D3DFORMAT fmt, bool for_ds_typeless = false);
DXGI_FORMAT D3D9FormatToDXGIDSV(D3DFORMAT fmt);
DXGI_FORMAT D3D9FormatToDXGISRV(D3DFORMAT fmt);
D3DFORMAT DXGIToD3D9Format(DXGI_FORMAT fmt);
UINT D3D9FormatBytesPerPixel(D3DFORMAT fmt);
bool D3D9FormatIsBlockCompressed(D3DFORMAT fmt);
bool D3D9FormatIsDepthStencil(D3DFORMAT fmt);
UINT D3D9CalcRowPitch(D3DFORMAT fmt, UINT width);
UINT D3D9CalcSlicePitch(D3DFORMAT fmt, UINT width, UINT height);
UINT D3D9CalcMipLevels(UINT width, UINT height, UINT depth);
bool D3D9FormatNeedsCPUConvert(D3DFORMAT fmt);
bool D3D9FormatNeedsRB10Swap(D3DFORMAT fmt);
void D3D9SwapRB10(const BYTE *src, UINT src_pitch, BYTE *dst, UINT dst_pitch, UINT width, UINT height);
void D3D9ConvertToRGBA8(D3DFORMAT fmt, const BYTE *src, UINT src_pitch, BYTE *dst, UINT dst_pitch, UINT width, UINT height);
void D3D9ConvertFromRGBA8(D3DFORMAT fmt, const BYTE *src, UINT src_pitch, BYTE *dst, UINT dst_pitch, UINT width, UINT height);

/* Sampler index helper: 0..15 -> 0..15, D3DVERTEXTEXTURESAMPLER0..3 (257..260) -> 16..19 */
static inline int D3D9SamplerToSlot(DWORD sampler)
{
    if (sampler < 16) return (int)sampler;
    if (sampler >= D3DVERTEXTEXTURESAMPLER0 && sampler <= D3DVERTEXTEXTURESAMPLER3)
        return 16 + (int)(sampler - D3DVERTEXTEXTURESAMPLER0);
    return -1;
}

class D3D9Instance;
class D3D9Device;
class D3D9Surface;
class D3D9Texture;
class D3D9CubeTexture;
class D3D9VolumeTexture;
class D3D9Volume;
class D3D9VertexBuffer;
class D3D9IndexBuffer;
class D3D9VertexDeclaration;
class D3D9VertexShader;
class D3D9PixelShader;
class D3D9SwapChain;
class D3D9Query;
class D3D9StateBlock;

struct D3D9StreamSource
{
    D3D9VertexBuffer *vb;
    UINT offset;
    UINT stride;
    UINT freq;
};

struct D3D9LightSlot
{
    D3DLIGHT9 light;
    BOOL enabled;
    BOOL set;
};

struct D3D9DeviceState
{
    DWORD rs[D3D9_MAX_RS];
    DWORD tss[D3D9_MAX_TSS][D3D9_MAX_TSS_STATES];
    DWORD samp[D3D9_MAX_TEXTURES][D3D9_MAX_SAMP_STATES];
    IDirect3DBaseTexture9 *textures[D3D9_MAX_TEXTURES];
    D3D9StreamSource streams[D3D9_MAX_STREAMS];
    D3D9IndexBuffer *ib;
    D3D9VertexDeclaration *vdecl;
    DWORD fvf;
    D3D9VertexShader *vs;
    D3D9PixelShader *ps;
    float vs_const_f[D3D9_MAX_VS_CONSTF * 4];
    float ps_const_f[D3D9_MAX_PS_CONSTF * 4];
    int vs_const_i[D3D9_MAX_CONSTI * 4];
    int ps_const_i[D3D9_MAX_CONSTI * 4];
    BOOL vs_const_b[D3D9_MAX_CONSTB];
    BOOL ps_const_b[D3D9_MAX_CONSTB];
    D3DMATRIX world[4];
    D3DMATRIX view;
    D3DMATRIX proj;
    D3DMATRIX tex_mat[D3D9_MAX_TSS];
    D3DMATERIAL9 material;
    D3D9LightSlot lights[D3D9_MAX_LIGHTS];
    float clip_planes[D3D9_MAX_CLIP_PLANES][4];
    D3DVIEWPORT9 viewport;
    RECT scissor;
    BOOL has_scissor;
    float npatch_mode;

    void InitDefaults(UINT width, UINT height);
    void ReleaseRefs();
};

/* Shader compilation / translation helpers */
HRESULT D3D9CompileHLSL(const char *hlsl, size_t len, const char *entry, const char *target, ID3DBlob **blob);
HRESULT D3D9TranslateVertexShader(const DWORD *tokens, UINT token_count,
                                  ID3D11Device *d3d11, ID3D11VertexShader **out_vs,
                                  ID3DBlob **out_bytecode, bool *out_uses_pos_t);
HRESULT D3D9TranslatePixelShader(const DWORD *tokens, UINT token_count,
                                 ID3D11Device *d3d11, ID3D11PixelShader **out_ps,
                                 UINT *out_sampler_mask);

/* FFP shader key & generator */
struct D3D9FFPVSKey
{
    uint32_t fvf_flags;
    uint8_t has_pos_rhw;
    uint8_t has_normal;
    uint8_t has_diffuse;
    uint8_t has_specular;
    uint8_t tex_count;
    uint8_t lighting;
    uint8_t light_mask;
    uint8_t clip_plane_mask;
    uint8_t fog_enable;
    uint8_t color_vertex;
    uint8_t tex_coord_dim[8];
    uint8_t pad[2];

    bool operator==(const D3D9FFPVSKey &o) const { return memcmp(this, &o, sizeof(*this)) == 0; }
};

struct D3D9FFPPSKey
{
    uint8_t stage_count;
    uint8_t alpha_test;
    uint8_t fog_enable;
    uint8_t tex_bound_mask;
    struct
    {
        uint8_t color_op;
        uint8_t color_arg1;
        uint8_t color_arg2;
        uint8_t color_arg0;
        uint8_t alpha_op;
        uint8_t alpha_arg1;
        uint8_t alpha_arg2;
        uint8_t alpha_arg0;
        uint8_t tex_coord_idx;
        uint8_t is_cube;
        uint8_t is_vol;
        uint8_t pad;
    } stage[D3D9_MAX_TSS];

    bool operator==(const D3D9FFPPSKey &o) const { return memcmp(this, &o, sizeof(*this)) == 0; }
};

HRESULT D3D9CompileFFPVS(const D3D9FFPVSKey &key, ID3D11Device *d3d11, ID3D11VertexShader **out_vs, ID3DBlob **out_blob);
HRESULT D3D9CompileFFPPS(const D3D9FFPPSKey &key, ID3D11Device *d3d11, ID3D11PixelShader **out_ps);

/* FVF -> D3DVERTEXELEMENT9 conversion */
UINT D3D9FVFToElements(DWORD fvf, D3DVERTEXELEMENT9 out[32]);
UINT D3D9FVFStride(DWORD fvf);
DXGI_FORMAT D3D9DeclTypeToDXGI(BYTE type);

/* Class declarations */
class D3D9Instance : public IDirect3D9Ex
{
public:
    LONG m_ref;
    BOOL m_is_ex;
    IDXGIFactory1 *m_factory;
    SimpleVec<IDXGIAdapter1 *> m_adapters;

    struct ModeCache
    {
        D3DFORMAT format;
        SimpleVec<D3DDISPLAYMODEEX> modes;
    };
    SimpleVec<ModeCache *> m_mode_caches;

    D3D9Instance(BOOL is_ex);
    virtual ~D3D9Instance();
    HRESULT Initialize();
    void PopulateModesForAdapter(UINT adapter_idx, D3DFORMAT fmt, SimpleVec<D3DDISPLAYMODEEX> &out);

    /* IUnknown */
    STDMETHOD(QueryInterface)(REFIID riid, void **ppv) override;
    STDMETHOD_(ULONG, AddRef)() override;
    STDMETHOD_(ULONG, Release)() override;
    /* IDirect3D9 */
    STDMETHOD(RegisterSoftwareDevice)(void *pInitializeFunction) override;
    STDMETHOD_(UINT, GetAdapterCount)() override;
    STDMETHOD(GetAdapterIdentifier)(UINT Adapter, DWORD Flags, D3DADAPTER_IDENTIFIER9 *pIdentifier) override;
    STDMETHOD_(UINT, GetAdapterModeCount)(UINT Adapter, D3DFORMAT Format) override;
    STDMETHOD(EnumAdapterModes)(UINT Adapter, D3DFORMAT Format, UINT Mode, D3DDISPLAYMODE *pMode) override;
    STDMETHOD(GetAdapterDisplayMode)(UINT Adapter, D3DDISPLAYMODE *pMode) override;
    STDMETHOD(CheckDeviceType)(UINT Adapter, D3DDEVTYPE DevType, D3DFORMAT AdapterFormat, D3DFORMAT BackBufferFormat, BOOL bWindowed) override;
    STDMETHOD(CheckDeviceFormat)(UINT Adapter, D3DDEVTYPE DeviceType, D3DFORMAT AdapterFormat, DWORD Usage, D3DRESOURCETYPE RType, D3DFORMAT CheckFormat) override;
    STDMETHOD(CheckDeviceMultiSampleType)(UINT Adapter, D3DDEVTYPE DeviceType, D3DFORMAT SurfaceFormat, BOOL Windowed, D3DMULTISAMPLE_TYPE MultiSampleType, DWORD *pQualityLevels) override;
    STDMETHOD(CheckDepthStencilMatch)(UINT Adapter, D3DDEVTYPE DeviceType, D3DFORMAT AdapterFormat, D3DFORMAT RenderTargetFormat, D3DFORMAT DepthStencilFormat) override;
    STDMETHOD(CheckDeviceFormatConversion)(UINT Adapter, D3DDEVTYPE DeviceType, D3DFORMAT SourceFormat, D3DFORMAT TargetFormat) override;
    STDMETHOD(GetDeviceCaps)(UINT Adapter, D3DDEVTYPE DeviceType, D3DCAPS9 *pCaps) override;
    STDMETHOD_(HMONITOR, GetAdapterMonitor)(UINT Adapter) override;
    STDMETHOD(CreateDevice)(UINT Adapter, D3DDEVTYPE DeviceType, HWND hFocusWindow, DWORD BehaviorFlags, D3DPRESENT_PARAMETERS *pPresentationParameters, IDirect3DDevice9 **ppReturnedDeviceInterface) override;
    /* IDirect3D9Ex */
    STDMETHOD_(UINT, GetAdapterModeCountEx)(UINT Adapter, const D3DDISPLAYMODEFILTER *pFilter) override;
    STDMETHOD(EnumAdapterModesEx)(UINT Adapter, const D3DDISPLAYMODEFILTER *pFilter, UINT Mode, D3DDISPLAYMODEEX *pMode) override;
    STDMETHOD(GetAdapterDisplayModeEx)(UINT Adapter, D3DDISPLAYMODEEX *pMode, D3DDISPLAYROTATION *pRotation) override;
    STDMETHOD(CreateDeviceEx)(UINT Adapter, D3DDEVTYPE DeviceType, HWND hFocusWindow, DWORD BehaviorFlags, D3DPRESENT_PARAMETERS *pPresentationParameters, D3DDISPLAYMODEEX *pFullscreenDisplayMode, IDirect3DDevice9Ex **ppReturnedDeviceInterface) override;
    STDMETHOD(GetAdapterLUID)(UINT Adapter, LUID *pLUID) override;
};

class D3D9Surface : public IDirect3DSurface9
{
public:
    LONG m_ref;
    LONG m_int_ref;
    D3D9Device *m_device;
    IUnknown *m_container;
    D3DSURFACE_DESC m_desc;
    ID3D11Texture2D *m_tex;
    ID3D11Texture2D *m_staging;
    ID3D11RenderTargetView *m_rtv;
    ID3D11DepthStencilView *m_dsv;
    ID3D11ShaderResourceView *m_srv;
    UINT m_subresource;
    UINT m_mip_level;
    UINT m_array_slice;
    BOOL m_owns_tex;
    BYTE *m_sysmem;
    UINT m_sysmem_pitch;
    BOOL m_locked;
    BOOL m_lock_readonly;
    BOOL m_cpu_dirty;
    BOOL m_gpu_dirty;
    HDC m_dc;
    HBITMAP m_dc_bmp;
    HBITMAP m_dc_old_bmp;
    BYTE *m_dc_bits;
    PrivateDataStore m_private;

    D3D9Surface(D3D9Device *dev, IUnknown *container, const D3DSURFACE_DESC &desc,
                ID3D11Texture2D *tex, UINT mip, UINT slice, BOOL owns_tex);
    virtual ~D3D9Surface();

    ID3D11RenderTargetView *GetRTV();
    ID3D11DepthStencilView *GetDSV();
    ID3D11ShaderResourceView *GetSRV();
    bool EnsureStaging();
    bool EnsureSysMem();
    void UploadSysMemToGPU();
    void DownloadGPUToSysMem();
    void AddIntRef();
    void ReleaseIntRef();

    STDMETHOD(QueryInterface)(REFIID riid, void **ppv) override;
    STDMETHOD_(ULONG, AddRef)() override;
    STDMETHOD_(ULONG, Release)() override;
    STDMETHOD(GetDevice)(IDirect3DDevice9 **ppDevice) override;
    STDMETHOD(SetPrivateData)(REFGUID refguid, const void *pData, DWORD SizeOfData, DWORD Flags) override;
    STDMETHOD(GetPrivateData)(REFGUID refguid, void *pData, DWORD *pSizeOfData) override;
    STDMETHOD(FreePrivateData)(REFGUID refguid) override;
    STDMETHOD_(DWORD, SetPriority)(DWORD PriorityNew) override;
    STDMETHOD_(DWORD, GetPriority)() override;
    STDMETHOD_(void, PreLoad)() override;
    STDMETHOD_(D3DRESOURCETYPE, GetType)() override;
    STDMETHOD(GetContainer)(REFIID riid, void **ppContainer) override;
    STDMETHOD(GetDesc)(D3DSURFACE_DESC *pDesc) override;
    STDMETHOD(LockRect)(D3DLOCKED_RECT *pLockedRect, const RECT *pRect, DWORD Flags) override;
    STDMETHOD(UnlockRect)() override;
    STDMETHOD(GetDC)(HDC *phdc) override;
    STDMETHOD(ReleaseDC)(HDC hdc) override;
};

class D3D9Texture : public IDirect3DTexture9
{
public:
    LONG m_ref;
    D3D9Device *m_device;
    UINT m_width, m_height, m_levels;
    DWORD m_usage;
    D3DFORMAT m_format;
    D3DPOOL m_pool;
    DWORD m_lod;
    D3DTEXTUREFILTERTYPE m_autogen_filter;
    ID3D11Texture2D *m_tex;
    ID3D11ShaderResourceView *m_srv;
    SimpleVec<D3D9Surface *> m_surfaces;
    PrivateDataStore m_private;

    D3D9Texture(D3D9Device *dev, UINT w, UINT h, UINT levels, DWORD usage, D3DFORMAT fmt, D3DPOOL pool);
    virtual ~D3D9Texture();
    HRESULT Initialize(HANDLE *shared_handle);
    ID3D11ShaderResourceView *GetSRV();
    void SyncDirtyLevels();

    STDMETHOD(QueryInterface)(REFIID riid, void **ppv) override;
    STDMETHOD_(ULONG, AddRef)() override;
    STDMETHOD_(ULONG, Release)() override;
    STDMETHOD(GetDevice)(IDirect3DDevice9 **ppDevice) override;
    STDMETHOD(SetPrivateData)(REFGUID refguid, const void *pData, DWORD SizeOfData, DWORD Flags) override;
    STDMETHOD(GetPrivateData)(REFGUID refguid, void *pData, DWORD *pSizeOfData) override;
    STDMETHOD(FreePrivateData)(REFGUID refguid) override;
    STDMETHOD_(DWORD, SetPriority)(DWORD PriorityNew) override;
    STDMETHOD_(DWORD, GetPriority)() override;
    STDMETHOD_(void, PreLoad)() override;
    STDMETHOD_(D3DRESOURCETYPE, GetType)() override;
    STDMETHOD_(DWORD, SetLOD)(DWORD LODNew) override;
    STDMETHOD_(DWORD, GetLOD)() override;
    STDMETHOD_(DWORD, GetLevelCount)() override;
    STDMETHOD(SetAutoGenFilterType)(D3DTEXTUREFILTERTYPE FilterType) override;
    STDMETHOD_(D3DTEXTUREFILTERTYPE, GetAutoGenFilterType)() override;
    STDMETHOD_(void, GenerateMipSubLevels)() override;
    STDMETHOD(GetLevelDesc)(UINT Level, D3DSURFACE_DESC *pDesc) override;
    STDMETHOD(GetSurfaceLevel)(UINT Level, IDirect3DSurface9 **ppSurfaceLevel) override;
    STDMETHOD(LockRect)(UINT Level, D3DLOCKED_RECT *pLockedRect, const RECT *pRect, DWORD Flags) override;
    STDMETHOD(UnlockRect)(UINT Level) override;
    STDMETHOD(AddDirtyRect)(const RECT *pDirtyRect) override;
};

class D3D9CubeTexture : public IDirect3DCubeTexture9
{
public:
    LONG m_ref;
    D3D9Device *m_device;
    UINT m_edge, m_levels;
    DWORD m_usage;
    D3DFORMAT m_format;
    D3DPOOL m_pool;
    DWORD m_lod;
    D3DTEXTUREFILTERTYPE m_autogen_filter;
    ID3D11Texture2D *m_tex;
    ID3D11ShaderResourceView *m_srv;
    SimpleVec<D3D9Surface *> m_surfaces; /* face * levels + level */
    PrivateDataStore m_private;

    D3D9CubeTexture(D3D9Device *dev, UINT edge, UINT levels, DWORD usage, D3DFORMAT fmt, D3DPOOL pool);
    virtual ~D3D9CubeTexture();
    HRESULT Initialize(HANDLE *shared_handle);
    ID3D11ShaderResourceView *GetSRV();
    void SyncDirtyLevels();

    STDMETHOD(QueryInterface)(REFIID riid, void **ppv) override;
    STDMETHOD_(ULONG, AddRef)() override;
    STDMETHOD_(ULONG, Release)() override;
    STDMETHOD(GetDevice)(IDirect3DDevice9 **ppDevice) override;
    STDMETHOD(SetPrivateData)(REFGUID refguid, const void *pData, DWORD SizeOfData, DWORD Flags) override;
    STDMETHOD(GetPrivateData)(REFGUID refguid, void *pData, DWORD *pSizeOfData) override;
    STDMETHOD(FreePrivateData)(REFGUID refguid) override;
    STDMETHOD_(DWORD, SetPriority)(DWORD PriorityNew) override;
    STDMETHOD_(DWORD, GetPriority)() override;
    STDMETHOD_(void, PreLoad)() override;
    STDMETHOD_(D3DRESOURCETYPE, GetType)() override;
    STDMETHOD_(DWORD, SetLOD)(DWORD LODNew) override;
    STDMETHOD_(DWORD, GetLOD)() override;
    STDMETHOD_(DWORD, GetLevelCount)() override;
    STDMETHOD(SetAutoGenFilterType)(D3DTEXTUREFILTERTYPE FilterType) override;
    STDMETHOD_(D3DTEXTUREFILTERTYPE, GetAutoGenFilterType)() override;
    STDMETHOD_(void, GenerateMipSubLevels)() override;
    STDMETHOD(GetLevelDesc)(UINT Level, D3DSURFACE_DESC *pDesc) override;
    STDMETHOD(GetCubeMapSurface)(D3DCUBEMAP_FACES FaceType, UINT Level, IDirect3DSurface9 **ppCubeMapSurface) override;
    STDMETHOD(LockRect)(D3DCUBEMAP_FACES FaceType, UINT Level, D3DLOCKED_RECT *pLockedRect, const RECT *pRect, DWORD Flags) override;
    STDMETHOD(UnlockRect)(D3DCUBEMAP_FACES FaceType, UINT Level) override;
    STDMETHOD(AddDirtyRect)(D3DCUBEMAP_FACES FaceType, const RECT *pDirtyRect) override;
};

class D3D9Volume : public IDirect3DVolume9
{
public:
    LONG m_ref;
    D3D9Device *m_device;
    D3D9VolumeTexture *m_container;
    D3DVOLUME_DESC m_desc;
    UINT m_mip_level;
    BYTE *m_sysmem;
    UINT m_row_pitch;
    UINT m_slice_pitch;
    BOOL m_locked;
    BOOL m_dirty;
    PrivateDataStore m_private;

    D3D9Volume(D3D9Device *dev, D3D9VolumeTexture *container, const D3DVOLUME_DESC &desc, UINT mip);
    virtual ~D3D9Volume();

    STDMETHOD(QueryInterface)(REFIID riid, void **ppv) override;
    STDMETHOD_(ULONG, AddRef)() override;
    STDMETHOD_(ULONG, Release)() override;
    STDMETHOD(GetDevice)(IDirect3DDevice9 **ppDevice) override;
    STDMETHOD(SetPrivateData)(REFGUID refguid, const void *pData, DWORD SizeOfData, DWORD Flags) override;
    STDMETHOD(GetPrivateData)(REFGUID refguid, void *pData, DWORD *pSizeOfData) override;
    STDMETHOD(FreePrivateData)(REFGUID refguid) override;
    STDMETHOD(GetContainer)(REFIID riid, void **ppContainer) override;
    STDMETHOD(GetDesc)(D3DVOLUME_DESC *pDesc) override;
    STDMETHOD(LockBox)(D3DLOCKED_BOX *pLockedVolume, const D3DBOX *pBox, DWORD Flags) override;
    STDMETHOD(UnlockBox)() override;
};

class D3D9VolumeTexture : public IDirect3DVolumeTexture9
{
public:
    LONG m_ref;
    D3D9Device *m_device;
    UINT m_width, m_height, m_depth, m_levels;
    DWORD m_usage;
    D3DFORMAT m_format;
    D3DPOOL m_pool;
    DWORD m_lod;
    D3DTEXTUREFILTERTYPE m_autogen_filter;
    ID3D11Texture3D *m_tex;
    ID3D11ShaderResourceView *m_srv;
    SimpleVec<D3D9Volume *> m_volumes;
    PrivateDataStore m_private;

    D3D9VolumeTexture(D3D9Device *dev, UINT w, UINT h, UINT d, UINT levels, DWORD usage, D3DFORMAT fmt, D3DPOOL pool);
    virtual ~D3D9VolumeTexture();
    HRESULT Initialize();
    ID3D11ShaderResourceView *GetSRV();
    void SyncDirtyLevels();

    STDMETHOD(QueryInterface)(REFIID riid, void **ppv) override;
    STDMETHOD_(ULONG, AddRef)() override;
    STDMETHOD_(ULONG, Release)() override;
    STDMETHOD(GetDevice)(IDirect3DDevice9 **ppDevice) override;
    STDMETHOD(SetPrivateData)(REFGUID refguid, const void *pData, DWORD SizeOfData, DWORD Flags) override;
    STDMETHOD(GetPrivateData)(REFGUID refguid, void *pData, DWORD *pSizeOfData) override;
    STDMETHOD(FreePrivateData)(REFGUID refguid) override;
    STDMETHOD_(DWORD, SetPriority)(DWORD PriorityNew) override;
    STDMETHOD_(DWORD, GetPriority)() override;
    STDMETHOD_(void, PreLoad)() override;
    STDMETHOD_(D3DRESOURCETYPE, GetType)() override;
    STDMETHOD_(DWORD, SetLOD)(DWORD LODNew) override;
    STDMETHOD_(DWORD, GetLOD)() override;
    STDMETHOD_(DWORD, GetLevelCount)() override;
    STDMETHOD(SetAutoGenFilterType)(D3DTEXTUREFILTERTYPE FilterType) override;
    STDMETHOD_(D3DTEXTUREFILTERTYPE, GetAutoGenFilterType)() override;
    STDMETHOD_(void, GenerateMipSubLevels)() override;
    STDMETHOD(GetLevelDesc)(UINT Level, D3DVOLUME_DESC *pDesc) override;
    STDMETHOD(GetVolumeLevel)(UINT Level, IDirect3DVolume9 **ppVolumeLevel) override;
    STDMETHOD(LockBox)(UINT Level, D3DLOCKED_BOX *pLockedVolume, const D3DBOX *pBox, DWORD Flags) override;
    STDMETHOD(UnlockBox)(UINT Level) override;
    STDMETHOD(AddDirtyBox)(const D3DBOX *pDirtyBox) override;
};

class D3D9VertexBuffer : public IDirect3DVertexBuffer9
{
public:
    LONG m_ref;
    D3D9Device *m_device;
    D3DVERTEXBUFFER_DESC m_desc;
    ID3D11Buffer *m_buf;
    BYTE *m_sysmem;
    BOOL m_locked;
    BOOL m_dirty;
    BOOL m_dynamic;
    PrivateDataStore m_private;

    D3D9VertexBuffer(D3D9Device *dev, UINT len, DWORD usage, DWORD fvf, D3DPOOL pool);
    virtual ~D3D9VertexBuffer();
    HRESULT Initialize();
    ID3D11Buffer *GetBuffer();

    STDMETHOD(QueryInterface)(REFIID riid, void **ppv) override;
    STDMETHOD_(ULONG, AddRef)() override;
    STDMETHOD_(ULONG, Release)() override;
    STDMETHOD(GetDevice)(IDirect3DDevice9 **ppDevice) override;
    STDMETHOD(SetPrivateData)(REFGUID refguid, const void *pData, DWORD SizeOfData, DWORD Flags) override;
    STDMETHOD(GetPrivateData)(REFGUID refguid, void *pData, DWORD *pSizeOfData) override;
    STDMETHOD(FreePrivateData)(REFGUID refguid) override;
    STDMETHOD_(DWORD, SetPriority)(DWORD PriorityNew) override;
    STDMETHOD_(DWORD, GetPriority)() override;
    STDMETHOD_(void, PreLoad)() override;
    STDMETHOD_(D3DRESOURCETYPE, GetType)() override;
    STDMETHOD(Lock)(UINT OffsetToLock, UINT SizeToLock, void **ppbData, DWORD Flags) override;
    STDMETHOD(Unlock)() override;
    STDMETHOD(GetDesc)(D3DVERTEXBUFFER_DESC *pDesc) override;
};

class D3D9IndexBuffer : public IDirect3DIndexBuffer9
{
public:
    LONG m_ref;
    D3D9Device *m_device;
    D3DINDEXBUFFER_DESC m_desc;
    ID3D11Buffer *m_buf;
    BYTE *m_sysmem;
    BOOL m_locked;
    BOOL m_dirty;
    BOOL m_dynamic;
    PrivateDataStore m_private;

    D3D9IndexBuffer(D3D9Device *dev, UINT len, DWORD usage, D3DFORMAT fmt, D3DPOOL pool);
    virtual ~D3D9IndexBuffer();
    HRESULT Initialize();
    ID3D11Buffer *GetBuffer();

    STDMETHOD(QueryInterface)(REFIID riid, void **ppv) override;
    STDMETHOD_(ULONG, AddRef)() override;
    STDMETHOD_(ULONG, Release)() override;
    STDMETHOD(GetDevice)(IDirect3DDevice9 **ppDevice) override;
    STDMETHOD(SetPrivateData)(REFGUID refguid, const void *pData, DWORD SizeOfData, DWORD Flags) override;
    STDMETHOD(GetPrivateData)(REFGUID refguid, void *pData, DWORD *pSizeOfData) override;
    STDMETHOD(FreePrivateData)(REFGUID refguid) override;
    STDMETHOD_(DWORD, SetPriority)(DWORD PriorityNew) override;
    STDMETHOD_(DWORD, GetPriority)() override;
    STDMETHOD_(void, PreLoad)() override;
    STDMETHOD_(D3DRESOURCETYPE, GetType)() override;
    STDMETHOD(Lock)(UINT OffsetToLock, UINT SizeToLock, void **ppbData, DWORD Flags) override;
    STDMETHOD(Unlock)() override;
    STDMETHOD(GetDesc)(D3DINDEXBUFFER_DESC *pDesc) override;
};

class D3D9VertexDeclaration : public IDirect3DVertexDeclaration9
{
public:
    LONG m_ref;
    D3D9Device *m_device;
    SimpleVec<D3DVERTEXELEMENT9> m_elements;

    D3D9VertexDeclaration(D3D9Device *dev, const D3DVERTEXELEMENT9 *elems);
    virtual ~D3D9VertexDeclaration();

    STDMETHOD(QueryInterface)(REFIID riid, void **ppv) override;
    STDMETHOD_(ULONG, AddRef)() override;
    STDMETHOD_(ULONG, Release)() override;
    STDMETHOD(GetDevice)(IDirect3DDevice9 **ppDevice) override;
    STDMETHOD(GetDeclaration)(D3DVERTEXELEMENT9 *pElement, UINT *pNumElements) override;
};

class D3D9VertexShader : public IDirect3DVertexShader9
{
public:
    LONG m_ref;
    D3D9Device *m_device;
    SimpleVec<DWORD> m_tokens;
    ID3D11VertexShader *m_vs;
    ID3DBlob *m_bytecode;
    bool m_uses_pos_t;

    D3D9VertexShader(D3D9Device *dev, const DWORD *func);
    virtual ~D3D9VertexShader();
    HRESULT Compile();

    STDMETHOD(QueryInterface)(REFIID riid, void **ppv) override;
    STDMETHOD_(ULONG, AddRef)() override;
    STDMETHOD_(ULONG, Release)() override;
    STDMETHOD(GetDevice)(IDirect3DDevice9 **ppDevice) override;
    STDMETHOD(GetFunction)(void *pData, UINT *pSizeOfData) override;
};

class D3D9PixelShader : public IDirect3DPixelShader9
{
public:
    LONG m_ref;
    D3D9Device *m_device;
    SimpleVec<DWORD> m_tokens;
    ID3D11PixelShader *m_ps;
    UINT m_sampler_mask;

    D3D9PixelShader(D3D9Device *dev, const DWORD *func);
    virtual ~D3D9PixelShader();
    HRESULT Compile();

    STDMETHOD(QueryInterface)(REFIID riid, void **ppv) override;
    STDMETHOD_(ULONG, AddRef)() override;
    STDMETHOD_(ULONG, Release)() override;
    STDMETHOD(GetDevice)(IDirect3DDevice9 **ppDevice) override;
    STDMETHOD(GetFunction)(void *pData, UINT *pSizeOfData) override;
};

class D3D9SwapChain : public IDirect3DSwapChain9Ex
{
public:
    LONG m_ref;
    D3D9Device *m_device;
    IDXGISwapChain *m_swapchain;
    D3DPRESENT_PARAMETERS m_pp;
    D3D9Surface *m_backbuffer;
    UINT m_present_count;

    D3D9SwapChain(D3D9Device *dev, const D3DPRESENT_PARAMETERS &pp);
    virtual ~D3D9SwapChain();
    HRESULT Initialize(IDXGIFactory1 *factory);
    HRESULT Resize(const D3DPRESENT_PARAMETERS &pp);

    STDMETHOD(QueryInterface)(REFIID riid, void **ppv) override;
    STDMETHOD_(ULONG, AddRef)() override;
    STDMETHOD_(ULONG, Release)() override;
    STDMETHOD(Present)(const RECT *pSourceRect, const RECT *pDestRect, HWND hDestWindowOverride, const RGNDATA *pDirtyRegion, DWORD dwFlags) override;
    STDMETHOD(GetFrontBufferData)(IDirect3DSurface9 *pDestSurface) override;
    STDMETHOD(GetBackBuffer)(UINT iBackBuffer, D3DBACKBUFFER_TYPE Type, IDirect3DSurface9 **ppBackBuffer) override;
    STDMETHOD(GetRasterStatus)(D3DRASTER_STATUS *pRasterStatus) override;
    STDMETHOD(GetDisplayMode)(D3DDISPLAYMODE *pMode) override;
    STDMETHOD(GetDevice)(IDirect3DDevice9 **ppDevice) override;
    STDMETHOD(GetPresentParameters)(D3DPRESENT_PARAMETERS *pPresentationParameters) override;
    STDMETHOD(GetLastPresentCount)(UINT *pLastPresentCount) override;
    STDMETHOD(GetPresentStats)(D3DPRESENTSTATS *pPresentationStatistics) override;
    STDMETHOD(GetDisplayModeEx)(D3DDISPLAYMODEEX *pMode, D3DDISPLAYROTATION *pRotation) override;
};

class D3D9Query : public IDirect3DQuery9
{
public:
    LONG m_ref;
    D3D9Device *m_device;
    D3DQUERYTYPE m_type;
    ID3D11Query *m_query;

    D3D9Query(D3D9Device *dev, D3DQUERYTYPE type);
    virtual ~D3D9Query();
    HRESULT Initialize();

    STDMETHOD(QueryInterface)(REFIID riid, void **ppv) override;
    STDMETHOD_(ULONG, AddRef)() override;
    STDMETHOD_(ULONG, Release)() override;
    STDMETHOD(GetDevice)(IDirect3DDevice9 **ppDevice) override;
    STDMETHOD_(D3DQUERYTYPE, GetType)() override;
    STDMETHOD_(DWORD, GetDataSize)() override;
    STDMETHOD(Issue)(DWORD dwIssueFlags) override;
    STDMETHOD(GetData)(void *pData, DWORD dwSize, DWORD dwGetDataFlags) override;
};

class D3D9StateBlock : public IDirect3DStateBlock9
{
public:
    LONG m_ref;
    D3D9Device *m_device;
    D3DSTATEBLOCKTYPE m_type;
    D3D9DeviceState m_state;
    bool m_all;
    bool m_rs_mask[D3D9_MAX_RS];
    bool m_tss_mask[D3D9_MAX_TSS][D3D9_MAX_TSS_STATES];
    bool m_samp_mask[D3D9_MAX_TEXTURES][D3D9_MAX_SAMP_STATES];
    bool m_tex_mask[D3D9_MAX_TEXTURES];
    bool m_stream_mask[D3D9_MAX_STREAMS];
    bool m_has_ib, m_has_vdecl, m_has_fvf, m_has_vs, m_has_ps;
    bool m_has_vs_const_f, m_has_ps_const_f;
    bool m_has_vs_const_i, m_has_ps_const_i;
    bool m_has_vs_const_b, m_has_ps_const_b;
    bool m_has_viewport, m_has_scissor, m_has_transforms, m_has_material, m_has_lights, m_has_clip_planes;

    D3D9StateBlock(D3D9Device *dev, D3DSTATEBLOCKTYPE type, bool recording);
    virtual ~D3D9StateBlock();

    STDMETHOD(QueryInterface)(REFIID riid, void **ppv) override;
    STDMETHOD_(ULONG, AddRef)() override;
    STDMETHOD_(ULONG, Release)() override;
    STDMETHOD(GetDevice)(IDirect3DDevice9 **ppDevice) override;
    STDMETHOD(Capture)() override;
    STDMETHOD(Apply)() override;
};

struct CachedBlend { D3D11_BLEND_DESC desc; ID3D11BlendState *obj; };
struct CachedDS { D3D11_DEPTH_STENCIL_DESC desc; ID3D11DepthStencilState *obj; };
struct CachedRast { D3D11_RASTERIZER_DESC desc; ID3D11RasterizerState *obj; };
struct CachedSamp { D3D11_SAMPLER_DESC desc; ID3D11SamplerState *obj; };
struct CachedIL { uint64_t hash; ID3D11InputLayout *obj; };
struct CachedFFPVS { D3D9FFPVSKey key; ID3D11VertexShader *vs; ID3DBlob *blob; };
struct CachedFFPPS { D3D9FFPPSKey key; ID3D11PixelShader *ps; };

class D3D9Device : public IDirect3DDevice9Ex
{
public:
    LONG m_ref;
    D3D9Instance *m_d3d9;
    UINT m_adapter_idx;
    D3DDEVTYPE m_dev_type;
    HWND m_focus_hwnd;
    DWORD m_behavior_flags;
    BOOL m_is_ex;
    CRITICAL_SECTION m_cs;

    ID3D11Device *m_d3d11;
    ID3D11DeviceContext *m_ctx;
    D3D9SwapChain *m_implicit_swapchain;
    D3D9Surface *m_auto_ds;
    D3D9Surface *m_rt[D3D9_MAX_RT];
    D3D9Surface *m_ds;

    D3D9DeviceState m_state;
    D3D9StateBlock *m_recording_sb;
    BOOL m_in_scene;
    BOOL m_show_cursor;
    INT m_gpu_priority;
    UINT m_max_frame_latency;
    D3DGAMMARAMP m_gamma_ramp;

    /* Dynamic ring buffers for DrawPrimitiveUP / DrawIndexedPrimitiveUP */
    ID3D11Buffer *m_ring_vb;
    UINT m_ring_vb_size;
    UINT m_ring_vb_pos;
    ID3D11Buffer *m_ring_ib;
    UINT m_ring_ib_size;
    UINT m_ring_ib_pos;

    /* Constant buffers */
    ID3D11Buffer *m_cb_vs_f;
    ID3D11Buffer *m_cb_ps_f;
    ID3D11Buffer *m_cb_vs_misc; /* clip planes, viewport, int/bool, FFP matrices/lights */
    ID3D11Buffer *m_cb_ps_misc; /* alpha test, tfactor, fog, int/bool */
    ID3D11Buffer *m_cb_ffp_vs;

    /* Utility blit/clear pipeline */
    ID3D11VertexShader *m_util_vs;
    ID3D11PixelShader *m_util_ps_blit;
    ID3D11PixelShader *m_util_ps_solid;
    ID3D11Buffer *m_util_cb;
    ID3D11SamplerState *m_util_samp_point;
    ID3D11SamplerState *m_util_samp_linear;
    ID3D11RasterizerState *m_util_rast;
    ID3D11BlendState *m_util_blend_off;
    ID3D11DepthStencilState *m_util_ds_off;
    ID3D11Texture2D *m_dummy_tex2d;
    ID3D11ShaderResourceView *m_dummy_srv2d;

    /* Pipeline state caches */
    SimpleVec<CachedBlend> m_blend_cache;
    SimpleVec<CachedDS> m_ds_cache;
    SimpleVec<CachedRast> m_rast_cache;
    SimpleVec<CachedSamp> m_samp_cache;
    SimpleVec<CachedIL> m_il_cache;
    SimpleVec<CachedFFPVS> m_ffp_vs_cache;
    SimpleVec<CachedFFPPS> m_ffp_ps_cache;

    D3D9Device(D3D9Instance *d3d9, UINT adapter_idx, D3DDEVTYPE dev_type, HWND focus_hwnd, DWORD flags, BOOL is_ex);
    virtual ~D3D9Device();
    HRESULT Initialize(D3DPRESENT_PARAMETERS *pp);
    HRESULT InitUtilPipelines();

    void Lock() { if (m_behavior_flags & D3DCREATE_MULTITHREADED) EnterCriticalSection(&m_cs); }
    void Unlock() { if (m_behavior_flags & D3DCREATE_MULTITHREADED) LeaveCriticalSection(&m_cs); }

    ID3D11BlendState *GetBlendState();
    ID3D11DepthStencilState *GetDepthStencilState();
    ID3D11RasterizerState *GetRasterizerState();
    ID3D11SamplerState *GetSamplerState(UINT slot);
    ID3D11InputLayout *GetInputLayout(const D3DVERTEXELEMENT9 *elems, UINT elem_count, ID3DBlob *vs_blob);
    bool PrepareDraw(bool is_up, const void *up_vb, UINT up_vb_bytes, UINT up_stride,
                     const void *up_ib, UINT up_ib_bytes, D3DFORMAT up_ib_fmt,
                     D3DPRIMITIVETYPE prim_type, UINT prim_count,
                     UINT *out_index_or_vertex_count, UINT *out_vb_offset, UINT *out_ib_offset,
                     ID3D11Buffer **out_ib_buf, DXGI_FORMAT *out_ib_dxgi);
    void BindRenderTargets();
    void UnbindSRVIfBoundAsRT(ID3D11Resource *res);
    HRESULT BlitSurfaceToSurface(D3D9Surface *src, const RECT *src_rc, D3D9Surface *dst, const RECT *dst_rc, D3DTEXTUREFILTERTYPE filter);
    HRESULT FillSurfaceColor(D3D9Surface *dst, const RECT *dst_rc, D3DCOLOR color);

    /* IUnknown */
    STDMETHOD(QueryInterface)(REFIID riid, void **ppv) override;
    STDMETHOD_(ULONG, AddRef)() override;
    STDMETHOD_(ULONG, Release)() override;
    /* IDirect3DDevice9 */
    STDMETHOD(TestCooperativeLevel)() override;
    STDMETHOD_(UINT, GetAvailableTextureMem)() override;
    STDMETHOD(EvictManagedResources)() override;
    STDMETHOD(GetDirect3D)(IDirect3D9 **ppD3D9) override;
    STDMETHOD(GetDeviceCaps)(D3DCAPS9 *pCaps) override;
    STDMETHOD(GetDisplayMode)(UINT iSwapChain, D3DDISPLAYMODE *pMode) override;
    STDMETHOD(GetCreationParameters)(D3DDEVICE_CREATION_PARAMETERS *pParameters) override;
    STDMETHOD(SetCursorProperties)(UINT XHotSpot, UINT YHotSpot, IDirect3DSurface9 *pCursorBitmap) override;
    STDMETHOD_(void, SetCursorPosition)(int X, int Y, DWORD Flags) override;
    STDMETHOD_(BOOL, ShowCursor)(BOOL bShow) override;
    STDMETHOD(CreateAdditionalSwapChain)(D3DPRESENT_PARAMETERS *pPresentationParameters, IDirect3DSwapChain9 **pSwapChain) override;
    STDMETHOD(GetSwapChain)(UINT iSwapChain, IDirect3DSwapChain9 **pSwapChain) override;
    STDMETHOD_(UINT, GetNumberOfSwapChains)() override;
    STDMETHOD(Reset)(D3DPRESENT_PARAMETERS *pPresentationParameters) override;
    STDMETHOD(Present)(const RECT *pSourceRect, const RECT *pDestRect, HWND hDestWindowOverride, const RGNDATA *pDirtyRegion) override;
    STDMETHOD(GetBackBuffer)(UINT iSwapChain, UINT iBackBuffer, D3DBACKBUFFER_TYPE Type, IDirect3DSurface9 **ppBackBuffer) override;
    STDMETHOD(GetRasterStatus)(UINT iSwapChain, D3DRASTER_STATUS *pRasterStatus) override;
    STDMETHOD(SetDialogBoxMode)(BOOL bEnableDialogs) override;
    STDMETHOD_(void, SetGammaRamp)(UINT iSwapChain, DWORD Flags, const D3DGAMMARAMP *pRamp) override;
    STDMETHOD_(void, GetGammaRamp)(UINT iSwapChain, D3DGAMMARAMP *pRamp) override;
    STDMETHOD(CreateTexture)(UINT Width, UINT Height, UINT Levels, DWORD Usage, D3DFORMAT Format, D3DPOOL Pool, IDirect3DTexture9 **ppTexture, HANDLE *pSharedHandle) override;
    STDMETHOD(CreateVolumeTexture)(UINT Width, UINT Height, UINT Depth, UINT Levels, DWORD Usage, D3DFORMAT Format, D3DPOOL Pool, IDirect3DVolumeTexture9 **ppVolumeTexture, HANDLE *pSharedHandle) override;
    STDMETHOD(CreateCubeTexture)(UINT EdgeLength, UINT Levels, DWORD Usage, D3DFORMAT Format, D3DPOOL Pool, IDirect3DCubeTexture9 **ppCubeTexture, HANDLE *pSharedHandle) override;
    STDMETHOD(CreateVertexBuffer)(UINT Length, DWORD Usage, DWORD FVF, D3DPOOL Pool, IDirect3DVertexBuffer9 **ppVertexBuffer, HANDLE *pSharedHandle) override;
    STDMETHOD(CreateIndexBuffer)(UINT Length, DWORD Usage, D3DFORMAT Format, D3DPOOL Pool, IDirect3DIndexBuffer9 **ppIndexBuffer, HANDLE *pSharedHandle) override;
    STDMETHOD(CreateRenderTarget)(UINT Width, UINT Height, D3DFORMAT Format, D3DMULTISAMPLE_TYPE MultiSample, DWORD MultisampleQuality, BOOL Lockable, IDirect3DSurface9 **ppSurface, HANDLE *pSharedHandle) override;
    STDMETHOD(CreateDepthStencilSurface)(UINT Width, UINT Height, D3DFORMAT Format, D3DMULTISAMPLE_TYPE MultiSample, DWORD MultisampleQuality, BOOL Discard, IDirect3DSurface9 **ppSurface, HANDLE *pSharedHandle) override;
    STDMETHOD(UpdateSurface)(IDirect3DSurface9 *pSourceSurface, const RECT *pSourceRect, IDirect3DSurface9 *pDestinationSurface, const POINT *pDestPoint) override;
    STDMETHOD(UpdateTexture)(IDirect3DBaseTexture9 *pSourceTexture, IDirect3DBaseTexture9 *pDestinationTexture) override;
    STDMETHOD(GetRenderTargetData)(IDirect3DSurface9 *pRenderTarget, IDirect3DSurface9 *pDestSurface) override;
    STDMETHOD(GetFrontBufferData)(UINT iSwapChain, IDirect3DSurface9 *pDestSurface) override;
    STDMETHOD(StretchRect)(IDirect3DSurface9 *pSourceSurface, const RECT *pSourceRect, IDirect3DSurface9 *pDestSurface, const RECT *pDestRect, D3DTEXTUREFILTERTYPE Filter) override;
    STDMETHOD(ColorFill)(IDirect3DSurface9 *pSurface, const RECT *pRect, D3DCOLOR color) override;
    STDMETHOD(CreateOffscreenPlainSurface)(UINT Width, UINT Height, D3DFORMAT Format, D3DPOOL Pool, IDirect3DSurface9 **ppSurface, HANDLE *pSharedHandle) override;
    STDMETHOD(SetRenderTarget)(DWORD RenderTargetIndex, IDirect3DSurface9 *pRenderTarget) override;
    STDMETHOD(GetRenderTarget)(DWORD RenderTargetIndex, IDirect3DSurface9 **ppRenderTarget) override;
    STDMETHOD(SetDepthStencilSurface)(IDirect3DSurface9 *pNewZStencil) override;
    STDMETHOD(GetDepthStencilSurface)(IDirect3DSurface9 **ppZStencilSurface) override;
    STDMETHOD(BeginScene)() override;
    STDMETHOD(EndScene)() override;
    STDMETHOD(Clear)(DWORD Count, const D3DRECT *pRects, DWORD Flags, D3DCOLOR Color, float Z, DWORD Stencil) override;
    STDMETHOD(SetTransform)(D3DTRANSFORMSTATETYPE State, const D3DMATRIX *pMatrix) override;
    STDMETHOD(GetTransform)(D3DTRANSFORMSTATETYPE State, D3DMATRIX *pMatrix) override;
    STDMETHOD(MultiplyTransform)(D3DTRANSFORMSTATETYPE State, const D3DMATRIX *pMatrix) override;
    STDMETHOD(SetViewport)(const D3DVIEWPORT9 *pViewport) override;
    STDMETHOD(GetViewport)(D3DVIEWPORT9 *pViewport) override;
    STDMETHOD(SetMaterial)(const D3DMATERIAL9 *pMaterial) override;
    STDMETHOD(GetMaterial)(D3DMATERIAL9 *pMaterial) override;
    STDMETHOD(SetLight)(DWORD Index, const D3DLIGHT9 *pLight) override;
    STDMETHOD(GetLight)(DWORD Index, D3DLIGHT9 *pLight) override;
    STDMETHOD(LightEnable)(DWORD Index, BOOL Enable) override;
    STDMETHOD(GetLightEnable)(DWORD Index, BOOL *pEnable) override;
    STDMETHOD(SetClipPlane)(DWORD Index, const float *pPlane) override;
    STDMETHOD(GetClipPlane)(DWORD Index, float *pPlane) override;
    STDMETHOD(SetRenderState)(D3DRENDERSTATETYPE State, DWORD Value) override;
    STDMETHOD(GetRenderState)(D3DRENDERSTATETYPE State, DWORD *pValue) override;
    STDMETHOD(CreateStateBlock)(D3DSTATEBLOCKTYPE Type, IDirect3DStateBlock9 **ppSB) override;
    STDMETHOD(BeginStateBlock)() override;
    STDMETHOD(EndStateBlock)(IDirect3DStateBlock9 **ppSB) override;
    STDMETHOD(SetClipStatus)(const D3DCLIPSTATUS9 *pClipStatus) override;
    STDMETHOD(GetClipStatus)(D3DCLIPSTATUS9 *pClipStatus) override;
    STDMETHOD(GetTexture)(DWORD Stage, IDirect3DBaseTexture9 **ppTexture) override;
    STDMETHOD(SetTexture)(DWORD Stage, IDirect3DBaseTexture9 *pTexture) override;
    STDMETHOD(GetTextureStageState)(DWORD Stage, D3DTEXTURESTAGESTATETYPE Type, DWORD *pValue) override;
    STDMETHOD(SetTextureStageState)(DWORD Stage, D3DTEXTURESTAGESTATETYPE Type, DWORD Value) override;
    STDMETHOD(GetSamplerState)(DWORD Sampler, D3DSAMPLERSTATETYPE Type, DWORD *pValue) override;
    STDMETHOD(SetSamplerState)(DWORD Sampler, D3DSAMPLERSTATETYPE Type, DWORD Value) override;
    STDMETHOD(ValidateDevice)(DWORD *pNumPasses) override;
    STDMETHOD(SetPaletteEntries)(UINT PaletteNumber, const PALETTEENTRY *pEntries) override;
    STDMETHOD(GetPaletteEntries)(UINT PaletteNumber, PALETTEENTRY *pEntries) override;
    STDMETHOD(SetCurrentTexturePalette)(UINT PaletteNumber) override;
    STDMETHOD(GetCurrentTexturePalette)(UINT *PaletteNumber) override;
    STDMETHOD(SetScissorRect)(const RECT *pRect) override;
    STDMETHOD(GetScissorRect)(RECT *pRect) override;
    STDMETHOD(SetSoftwareVertexProcessing)(BOOL bSoftware) override;
    STDMETHOD_(BOOL, GetSoftwareVertexProcessing)() override;
    STDMETHOD(SetNPatchMode)(float nSegments) override;
    STDMETHOD_(float, GetNPatchMode)() override;
    STDMETHOD(DrawPrimitive)(D3DPRIMITIVETYPE PrimitiveType, UINT StartVertex, UINT PrimitiveCount) override;
    STDMETHOD(DrawIndexedPrimitive)(D3DPRIMITIVETYPE PrimitiveType, INT BaseVertexIndex, UINT MinVertexIndex, UINT NumVertices, UINT startIndex, UINT primCount) override;
    STDMETHOD(DrawPrimitiveUP)(D3DPRIMITIVETYPE PrimitiveType, UINT PrimitiveCount, const void *pVertexStreamZeroData, UINT VertexStreamZeroStride) override;
    STDMETHOD(DrawIndexedPrimitiveUP)(D3DPRIMITIVETYPE PrimitiveType, UINT MinVertexIndex, UINT NumVertices, UINT PrimitiveCount, const void *pIndexData, D3DFORMAT IndexDataFormat, const void *pVertexStreamZeroData, UINT VertexStreamZeroStride) override;
    STDMETHOD(ProcessVertices)(UINT SrcStartIndex, UINT DestIndex, UINT VertexCount, IDirect3DVertexBuffer9 *pDestBuffer, IDirect3DVertexDeclaration9 *pVertexDecl, DWORD Flags) override;
    STDMETHOD(CreateVertexDeclaration)(const D3DVERTEXELEMENT9 *pVertexElements, IDirect3DVertexDeclaration9 **ppDecl) override;
    STDMETHOD(SetVertexDeclaration)(IDirect3DVertexDeclaration9 *pDecl) override;
    STDMETHOD(GetVertexDeclaration)(IDirect3DVertexDeclaration9 **ppDecl) override;
    STDMETHOD(SetFVF)(DWORD FVF) override;
    STDMETHOD(GetFVF)(DWORD *pFVF) override;
    STDMETHOD(CreateVertexShader)(const DWORD *pFunction, IDirect3DVertexShader9 **ppShader) override;
    STDMETHOD(SetVertexShader)(IDirect3DVertexShader9 *pShader) override;
    STDMETHOD(GetVertexShader)(IDirect3DVertexShader9 **ppShader) override;
    STDMETHOD(SetVertexShaderConstantF)(UINT StartRegister, const float *pConstantData, UINT Vector4fCount) override;
    STDMETHOD(GetVertexShaderConstantF)(UINT StartRegister, float *pConstantData, UINT Vector4fCount) override;
    STDMETHOD(SetVertexShaderConstantI)(UINT StartRegister, const int *pConstantData, UINT Vector4iCount) override;
    STDMETHOD(GetVertexShaderConstantI)(UINT StartRegister, int *pConstantData, UINT Vector4iCount) override;
    STDMETHOD(SetVertexShaderConstantB)(UINT StartRegister, const BOOL *pConstantData, UINT BoolCount) override;
    STDMETHOD(GetVertexShaderConstantB)(UINT StartRegister, BOOL *pConstantData, UINT BoolCount) override;
    STDMETHOD(SetStreamSource)(UINT StreamNumber, IDirect3DVertexBuffer9 *pStreamData, UINT OffsetInBytes, UINT Stride) override;
    STDMETHOD(GetStreamSource)(UINT StreamNumber, IDirect3DVertexBuffer9 **ppStreamData, UINT *pOffsetInBytes, UINT *pStride) override;
    STDMETHOD(SetStreamSourceFreq)(UINT StreamNumber, UINT Setting) override;
    STDMETHOD(GetStreamSourceFreq)(UINT StreamNumber, UINT *pSetting) override;
    STDMETHOD(SetIndices)(IDirect3DIndexBuffer9 *pIndexData) override;
    STDMETHOD(GetIndices)(IDirect3DIndexBuffer9 **ppIndexData) override;
    STDMETHOD(CreatePixelShader)(const DWORD *pFunction, IDirect3DPixelShader9 **ppShader) override;
    STDMETHOD(SetPixelShader)(IDirect3DPixelShader9 *pShader) override;
    STDMETHOD(GetPixelShader)(IDirect3DPixelShader9 **ppShader) override;
    STDMETHOD(SetPixelShaderConstantF)(UINT StartRegister, const float *pConstantData, UINT Vector4fCount) override;
    STDMETHOD(GetPixelShaderConstantF)(UINT StartRegister, float *pConstantData, UINT Vector4fCount) override;
    STDMETHOD(SetPixelShaderConstantI)(UINT StartRegister, const int *pConstantData, UINT Vector4iCount) override;
    STDMETHOD(GetPixelShaderConstantI)(UINT StartRegister, int *pConstantData, UINT Vector4iCount) override;
    STDMETHOD(SetPixelShaderConstantB)(UINT StartRegister, const BOOL *pConstantData, UINT BoolCount) override;
    STDMETHOD(GetPixelShaderConstantB)(UINT StartRegister, BOOL *pConstantData, UINT BoolCount) override;
    STDMETHOD(DrawRectPatch)(UINT Handle, const float *pNumSegs, const D3DRECTPATCH_INFO *pRectPatchInfo) override;
    STDMETHOD(DrawTriPatch)(UINT Handle, const float *pNumSegs, const D3DTRIPATCH_INFO *pTriPatchInfo) override;
    STDMETHOD(DeletePatch)(UINT Handle) override;
    STDMETHOD(CreateQuery)(D3DQUERYTYPE Type, IDirect3DQuery9 **ppQuery) override;
    /* IDirect3DDevice9Ex */
    STDMETHOD(SetConvolutionMonoKernel)(UINT width, UINT height, float *rows, float *columns) override;
    STDMETHOD(ComposeRects)(IDirect3DSurface9 *pSrc, IDirect3DSurface9 *pDst, IDirect3DVertexBuffer9 *pSrcRectDescs, UINT NumRects, IDirect3DVertexBuffer9 *pDstRectDescs, D3DCOMPOSERECTSOP Operation, int Xoffset, int Yoffset) override;
    STDMETHOD(PresentEx)(const RECT *pSourceRect, const RECT *pDestRect, HWND hDestWindowOverride, const RGNDATA *pDirtyRegion, DWORD dwFlags) override;
    STDMETHOD(GetGPUThreadPriority)(INT *pPriority) override;
    STDMETHOD(SetGPUThreadPriority)(INT Priority) override;
    STDMETHOD(WaitForVBlank)(UINT iSwapChain) override;
    STDMETHOD(CheckResourceResidency)(IDirect3DResource9 **pResourceArray, UINT32 NumResources) override;
    STDMETHOD(SetMaximumFrameLatency)(UINT MaxLatency) override;
    STDMETHOD(GetMaximumFrameLatency)(UINT *pMaxLatency) override;
    STDMETHOD(CheckDeviceState)(HWND hDestinationWindow) override;
    STDMETHOD(CreateRenderTargetEx)(UINT Width, UINT Height, D3DFORMAT Format, D3DMULTISAMPLE_TYPE MultiSample, DWORD MultisampleQuality, BOOL Lockable, IDirect3DSurface9 **ppSurface, HANDLE *pSharedHandle, DWORD Usage) override;
    STDMETHOD(CreateOffscreenPlainSurfaceEx)(UINT Width, UINT Height, D3DFORMAT Format, D3DPOOL Pool, IDirect3DSurface9 **ppSurface, HANDLE *pSharedHandle, DWORD Usage) override;
    STDMETHOD(CreateDepthStencilSurfaceEx)(UINT Width, UINT Height, D3DFORMAT Format, D3DMULTISAMPLE_TYPE MultiSample, DWORD MultisampleQuality, BOOL Discard, IDirect3DSurface9 **ppSurface, HANDLE *pSharedHandle, DWORD Usage) override;
    STDMETHOD(ResetEx)(D3DPRESENT_PARAMETERS *pPresentationParameters, D3DDISPLAYMODEEX *pFullscreenDisplayMode) override;
    STDMETHOD(GetDisplayModeEx)(UINT iSwapChain, D3DDISPLAYMODEEX *pMode, D3DDISPLAYROTATION *pRotation) override;
};

struct D3D9DeviceLock
{
    D3D9Device *m_dev;
    explicit D3D9DeviceLock(D3D9Device *dev) : m_dev(dev) { if (m_dev) m_dev->Lock(); }
    ~D3D9DeviceLock() { if (m_dev) m_dev->Unlock(); }
    D3D9DeviceLock(const D3D9DeviceLock &) = delete;
    D3D9DeviceLock &operator=(const D3D9DeviceLock &) = delete;
};
