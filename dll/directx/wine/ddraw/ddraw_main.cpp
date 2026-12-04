/*
 * PROJECT:     LiberNT DirectDraw
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     DirectDraw entry points, class factory, clipper, palette, pixel helpers
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include "ddraw_private.h"

LONG g_ddraw_module_refs = 0;

static CRITICAL_SECTION g_dc_lock;
static bool g_dc_lock_init = false;

struct SurfaceDCEntry
{
    HDC hdc;
    DDrawSurface *surface;
};

static SurfaceDCEntry g_dc_map[64];

static void EnsureDCLock()
{
    if (!g_dc_lock_init)
    {
        InitializeCriticalSection(&g_dc_lock);
        g_dc_lock_init = true;
    }
}

void DDrawRegisterSurfaceDC(HDC hdc, DDrawSurface *surface)
{
    EnsureDCLock();
    EnterCriticalSection(&g_dc_lock);
    for (UINT i = 0; i < 64; ++i)
    {
        if (!g_dc_map[i].hdc)
        {
            g_dc_map[i].hdc = hdc;
            g_dc_map[i].surface = surface;
            break;
        }
    }
    LeaveCriticalSection(&g_dc_lock);
}

void DDrawUnregisterSurfaceDC(HDC hdc)
{
    EnsureDCLock();
    EnterCriticalSection(&g_dc_lock);
    for (UINT i = 0; i < 64; ++i)
    {
        if (g_dc_map[i].hdc == hdc)
        {
            g_dc_map[i].hdc = NULL;
            g_dc_map[i].surface = NULL;
            break;
        }
    }
    LeaveCriticalSection(&g_dc_lock);
}

DDrawSurface *DDrawLookupSurfaceByDC(HDC hdc)
{
    if (!hdc) return NULL;
    EnsureDCLock();
    DDrawSurface *found = NULL;
    EnterCriticalSection(&g_dc_lock);
    for (UINT i = 0; i < 64; ++i)
    {
        if (g_dc_map[i].hdc == hdc)
        {
            found = g_dc_map[i].surface;
            break;
        }
    }
    LeaveCriticalSection(&g_dc_lock);
    return found;
}

void DDrawPrivateDataStore::Clear()
{
    for (UINT i = 0; i < m_count; ++i)
    {
        if ((m_items[i].flags & DDSPD_IUNKNOWNPOINTER) && m_items[i].data)
        {
            IUnknown *u = *(IUnknown **)m_items[i].data;
            if (u) u->Release();
        }
        free(m_items[i].data);
    }
    free(m_items);
    m_items = NULL;
    m_count = 0;
    m_cap = 0;
}

HRESULT DDrawPrivateDataStore::Set(REFGUID guid, const void *data, DWORD size, DWORD flags)
{
    if (!data && size > 0) return DDERR_INVALIDPARAMS;
    Free(guid);
    if (m_count == m_cap)
    {
        UINT nc = m_cap ? m_cap * 2 : 4;
        DDrawPrivateDataEntry *ni = (DDrawPrivateDataEntry *)realloc(m_items, nc * sizeof(DDrawPrivateDataEntry));
        if (!ni) return E_OUTOFMEMORY;
        m_items = ni;
        m_cap = nc;
    }
    void *copy = NULL;
    if (flags & DDSPD_IUNKNOWNPOINTER)
    {
        if (size != sizeof(IUnknown *)) return DDERR_INVALIDPARAMS;
        copy = malloc(sizeof(IUnknown *));
        if (!copy) return E_OUTOFMEMORY;
        IUnknown *u = (IUnknown *)data;
        if (u) u->AddRef();
        *(IUnknown **)copy = u;
    }
    else if (size > 0)
    {
        copy = malloc(size);
        if (!copy) return E_OUTOFMEMORY;
        memcpy(copy, data, size);
    }
    m_items[m_count].guid = guid;
    m_items[m_count].data = copy;
    m_items[m_count].size = size;
    m_items[m_count].flags = flags;
    ++m_count;
    return DD_OK;
}

HRESULT DDrawPrivateDataStore::Get(REFGUID guid, void *data, DWORD *size)
{
    if (!size) return DDERR_INVALIDPARAMS;
    for (UINT i = 0; i < m_count; ++i)
    {
        if (IsEqualGUID(m_items[i].guid, guid))
        {
            if (*size < m_items[i].size || !data)
            {
                *size = m_items[i].size;
                return DDERR_MOREDATA;
            }
            if (m_items[i].size > 0 && m_items[i].data)
            {
                memcpy(data, m_items[i].data, m_items[i].size);
                if (m_items[i].flags & DDSPD_IUNKNOWNPOINTER)
                {
                    IUnknown *u = *(IUnknown **)m_items[i].data;
                    if (u) u->AddRef();
                }
            }
            *size = m_items[i].size;
            return DD_OK;
        }
    }
    return DDERR_NOTFOUND;
}

HRESULT DDrawPrivateDataStore::Free(REFGUID guid)
{
    for (UINT i = 0; i < m_count; ++i)
    {
        if (IsEqualGUID(m_items[i].guid, guid))
        {
            if ((m_items[i].flags & DDSPD_IUNKNOWNPOINTER) && m_items[i].data)
            {
                IUnknown *u = *(IUnknown **)m_items[i].data;
                if (u) u->Release();
            }
            free(m_items[i].data);
            for (UINT j = i + 1; j < m_count; ++j) m_items[j - 1] = m_items[j];
            --m_count;
            return DD_OK;
        }
    }
    return DDERR_NOTFOUND;
}

void DDrawFillPixelFormat(DDPIXELFORMAT *pf, DWORD bpp)
{
    memset(pf, 0, sizeof(*pf));
    pf->dwSize = sizeof(*pf);
    if (bpp == 8)
    {
        pf->dwFlags = DDPF_RGB | DDPF_PALETTEINDEXED8;
        pf->dwRGBBitCount = 8;
    }
    else if (bpp == 16)
    {
        pf->dwFlags = DDPF_RGB;
        pf->dwRGBBitCount = 16;
        pf->dwRBitMask = 0xF800;
        pf->dwGBitMask = 0x07E0;
        pf->dwBBitMask = 0x001F;
    }
    else if (bpp == 24)
    {
        pf->dwFlags = DDPF_RGB;
        pf->dwRGBBitCount = 24;
        pf->dwRBitMask = 0x00FF0000;
        pf->dwGBitMask = 0x0000FF00;
        pf->dwBBitMask = 0x000000FF;
    }
    else
    {
        pf->dwFlags = DDPF_RGB;
        pf->dwRGBBitCount = 32;
        pf->dwRBitMask = 0x00FF0000;
        pf->dwGBitMask = 0x0000FF00;
        pf->dwBBitMask = 0x000000FF;
    }
}

void DDrawDesc1ToDesc2(const DDSURFACEDESC *src, DDSURFACEDESC2 *dst)
{
    memset(dst, 0, sizeof(*dst));
    dst->dwSize = sizeof(*dst);
    if (!src) return;
    dst->dwFlags = src->dwFlags;
    dst->dwHeight = src->dwHeight;
    dst->dwWidth = src->dwWidth;
    dst->lPitch = src->lPitch;
    dst->dwBackBufferCount = src->dwBackBufferCount;
    dst->dwMipMapCount = src->dwMipMapCount;
    dst->dwAlphaBitDepth = src->dwAlphaBitDepth;
    dst->dwReserved = src->dwReserved;
    dst->lpSurface = src->lpSurface;
    dst->ddckCKDestOverlay = src->ddckCKDestOverlay;
    dst->ddckCKDestBlt = src->ddckCKDestBlt;
    dst->ddckCKSrcOverlay = src->ddckCKSrcOverlay;
    dst->ddckCKSrcBlt = src->ddckCKSrcBlt;
    dst->ddpfPixelFormat = src->ddpfPixelFormat;
    dst->ddsCaps.dwCaps = src->ddsCaps.dwCaps;
}

void DDrawDesc2ToDesc1(const DDSURFACEDESC2 *src, DDSURFACEDESC *dst)
{
    memset(dst, 0, sizeof(*dst));
    dst->dwSize = sizeof(*dst);
    if (!src) return;
    dst->dwFlags = src->dwFlags;
    dst->dwHeight = src->dwHeight;
    dst->dwWidth = src->dwWidth;
    dst->lPitch = src->lPitch;
    dst->dwBackBufferCount = src->dwBackBufferCount;
    dst->dwMipMapCount = src->dwMipMapCount;
    dst->dwAlphaBitDepth = src->dwAlphaBitDepth;
    dst->dwReserved = src->dwReserved;
    dst->lpSurface = src->lpSurface;
    dst->ddckCKDestOverlay = src->ddckCKDestOverlay;
    dst->ddckCKDestBlt = src->ddckCKDestBlt;
    dst->ddckCKSrcOverlay = src->ddckCKSrcOverlay;
    dst->ddckCKSrcBlt = src->ddckCKSrcBlt;
    dst->ddpfPixelFormat = src->ddpfPixelFormat;
    dst->ddsCaps.dwCaps = src->ddsCaps.dwCaps;
}

static UINT MaskShift(DWORD mask)
{
    if (!mask) return 0;
    UINT s = 0;
    while ((mask & 1u) == 0) { mask >>= 1; ++s; }
    return s;
}

static UINT MaskBits(DWORD mask)
{
    if (!mask) return 0;
    mask >>= MaskShift(mask);
    UINT b = 0;
    while (mask & 1u) { mask >>= 1; ++b; }
    return b;
}

static uint8_t ExtractChannel(DWORD raw, DWORD mask)
{
    if (!mask) return 0;
    UINT shift = MaskShift(mask);
    UINT bits = MaskBits(mask);
    DWORD v = (raw & mask) >> shift;
    if (bits == 0) return 0;
    if (bits >= 8) return (uint8_t)(v >> (bits - 8));
    return (uint8_t)((v * 255u) / ((1u << bits) - 1u));
}

static DWORD InsertChannel(uint8_t c, DWORD mask)
{
    if (!mask) return 0;
    UINT shift = MaskShift(mask);
    UINT bits = MaskBits(mask);
    if (bits == 0) return 0;
    DWORD v = (bits >= 8) ? ((DWORD)c << (bits - 8)) : ((DWORD)c >> (8 - bits));
    return (v << shift) & mask;
}

DWORD DDrawPixelToBGRA(DWORD raw, const DDPIXELFORMAT &pf, const DDrawPalette *pal)
{
    if (pf.dwRGBBitCount == 8)
    {
        uint8_t idx = (uint8_t)(raw & 0xFFu);
        if (pal)
        {
            const PALETTEENTRY &e = pal->Entries()[idx];
            uint8_t a = (pal->Caps() & DDPCAPS_ALPHA) ? e.peFlags : 0xFFu;
            return ((DWORD)a << 24) | ((DWORD)e.peRed << 16) | ((DWORD)e.peGreen << 8) | (DWORD)e.peBlue;
        }
        return 0xFF000000u | ((DWORD)idx << 16) | ((DWORD)idx << 8) | (DWORD)idx;
    }
    if (pf.dwRGBBitCount == 32 && pf.dwRBitMask == 0x00FF0000u && pf.dwGBitMask == 0x0000FF00u && pf.dwBBitMask == 0x000000FFu)
    {
        return (pf.dwFlags & DDPF_ALPHAPIXELS) ? raw : (raw | 0xFF000000u);
    }
    uint8_t r = ExtractChannel(raw, pf.dwRBitMask);
    uint8_t g = ExtractChannel(raw, pf.dwGBitMask);
    uint8_t b = ExtractChannel(raw, pf.dwBBitMask);
    uint8_t a = (pf.dwFlags & DDPF_ALPHAPIXELS) ? ExtractChannel(raw, pf.dwRGBAlphaBitMask) : 0xFFu;
    return ((DWORD)a << 24) | ((DWORD)r << 16) | ((DWORD)g << 8) | (DWORD)b;
}

DWORD DDrawBGRAToPixel(DWORD bgra, const DDPIXELFORMAT &pf)
{
    if (pf.dwRGBBitCount == 8) return bgra & 0xFFu;
    if (pf.dwRGBBitCount == 32 && pf.dwRBitMask == 0x00FF0000u && pf.dwGBitMask == 0x0000FF00u && pf.dwBBitMask == 0x000000FFu)
        return bgra;
    uint8_t a = (uint8_t)((bgra >> 24) & 0xFFu);
    uint8_t r = (uint8_t)((bgra >> 16) & 0xFFu);
    uint8_t g = (uint8_t)((bgra >> 8) & 0xFFu);
    uint8_t b = (uint8_t)(bgra & 0xFFu);
    DWORD out = InsertChannel(r, pf.dwRBitMask) | InsertChannel(g, pf.dwGBitMask) | InsertChannel(b, pf.dwBBitMask);
    if (pf.dwFlags & DDPF_ALPHAPIXELS) out |= InsertChannel(a, pf.dwRGBAlphaBitMask);
    return out;
}

/* ========================= DDrawClipper ========================= */

DDrawClipper::DDrawClipper() : m_ref(1), m_initialized(false), m_hwnd(NULL), m_rgn(NULL)
{
    InterlockedIncrement(&g_ddraw_module_refs);
}

DDrawClipper::~DDrawClipper()
{
    if (m_rgn) DeleteObject(m_rgn);
    InterlockedDecrement(&g_ddraw_module_refs);
}

STDMETHODIMP DDrawClipper::QueryInterface(REFIID riid, LPVOID *ppv)
{
    if (!ppv) return DDERR_INVALIDPARAMS;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirectDrawClipper))
    {
        *ppv = static_cast<IDirectDrawClipper *>(this);
        AddRef();
        return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
}

STDMETHODIMP_(ULONG) DDrawClipper::AddRef()
{
    return (ULONG)InterlockedIncrement(&m_ref);
}

STDMETHODIMP_(ULONG) DDrawClipper::Release()
{
    LONG r = InterlockedDecrement(&m_ref);
    if (r == 0) delete this;
    return (ULONG)r;
}

STDMETHODIMP DDrawClipper::GetClipList(LPRECT lpRect, LPRGNDATA lpClipList, LPDWORD lpdwSize)
{
    if (!lpdwSize) return DDERR_INVALIDPARAMS;
    HRGN rgn = NULL;
    bool owned = false;
    if (m_hwnd)
    {
        RECT rc;
        if (!GetClientRect(m_hwnd, &rc)) return DDERR_INVALIDPARAMS;
        POINT pt = { 0, 0 };
        ClientToScreen(m_hwnd, &pt);
        OffsetRect(&rc, pt.x, pt.y);
        rgn = CreateRectRgnIndirect(&rc);
        owned = true;
    }
    else if (m_rgn)
    {
        rgn = CreateRectRgn(0, 0, 0, 0);
        CombineRgn(rgn, m_rgn, NULL, RGN_COPY);
        owned = true;
    }
    else
    {
        return DDERR_NOCLIPLIST;
    }
    if (lpRect && rgn)
    {
        HRGN clip = CreateRectRgnIndirect(lpRect);
        CombineRgn(rgn, rgn, clip, RGN_AND);
        DeleteObject(clip);
    }
    DWORD needed = GetRegionData(rgn, 0, NULL);
    if (!lpClipList)
    {
        *lpdwSize = needed;
        if (owned && rgn) DeleteObject(rgn);
        return DD_OK;
    }
    if (*lpdwSize < needed)
    {
        *lpdwSize = needed;
        if (owned && rgn) DeleteObject(rgn);
        return DDERR_REGIONTOOSMALL;
    }
    *lpdwSize = GetRegionData(rgn, needed, lpClipList);
    if (owned && rgn) DeleteObject(rgn);
    return DD_OK;
}

STDMETHODIMP DDrawClipper::GetHWnd(HWND *lphWnd)
{
    if (!lphWnd) return DDERR_INVALIDPARAMS;
    *lphWnd = m_hwnd;
    return m_hwnd ? DD_OK : DDERR_NOHWND;
}

STDMETHODIMP DDrawClipper::Initialize(LPDIRECTDRAW, DWORD dwFlags)
{
    if (dwFlags != 0) return DDERR_INVALIDPARAMS;
    if (m_initialized) return DDERR_ALREADYINITIALIZED;
    m_initialized = true;
    return DD_OK;
}

STDMETHODIMP DDrawClipper::IsClipListChanged(BOOL *lpbChanged)
{
    if (!lpbChanged) return DDERR_INVALIDPARAMS;
    *lpbChanged = FALSE;
    return DD_OK;
}

STDMETHODIMP DDrawClipper::SetClipList(LPRGNDATA lpClipList, DWORD dwFlags)
{
    if (dwFlags != 0) return DDERR_INVALIDPARAMS;
    if (m_hwnd) return DDERR_CLIPPERISUSINGHWND;
    if (m_rgn) { DeleteObject(m_rgn); m_rgn = NULL; }
    if (!lpClipList) return DD_OK;
    DWORD sz = sizeof(RGNDATAHEADER) + lpClipList->rdh.nCount * sizeof(RECT);
    m_rgn = ExtCreateRegion(NULL, sz, lpClipList);
    return m_rgn ? DD_OK : DDERR_INVALIDCLIPLIST;
}

STDMETHODIMP DDrawClipper::SetHWnd(DWORD dwFlags, HWND hWnd)
{
    if (dwFlags != 0) return DDERR_INVALIDPARAMS;
    m_hwnd = hWnd;
    if (m_rgn) { DeleteObject(m_rgn); m_rgn = NULL; }
    return DD_OK;
}

/* ========================= DDrawPalette ========================= */

DDrawPalette::DDrawPalette()
    : m_ref(1), m_initialized(false), m_caps(0), m_count(0), m_generation(1)
{
    memset(m_entries, 0, sizeof(m_entries));
    InterlockedIncrement(&g_ddraw_module_refs);
}

DDrawPalette::~DDrawPalette()
{
    InterlockedDecrement(&g_ddraw_module_refs);
}

HRESULT DDrawPalette::Init(DWORD caps, const PALETTEENTRY *entries)
{
    const DWORD valid_mask = DDPCAPS_1BIT | DDPCAPS_2BIT | DDPCAPS_4BIT | DDPCAPS_8BIT |
                             DDPCAPS_8BITENTRIES | DDPCAPS_ALLOW256 | DDPCAPS_ALPHA;
    if (caps & ~valid_mask)
        return DDERR_INVALIDPARAMS;

    DWORD depth_bits = caps & (DDPCAPS_1BIT | DDPCAPS_2BIT | DDPCAPS_4BIT | DDPCAPS_8BIT);
    UINT count = 0;
    if (depth_bits == DDPCAPS_1BIT) count = 2;
    else if (depth_bits == DDPCAPS_2BIT) count = 4;
    else if (depth_bits == DDPCAPS_4BIT) count = 16;
    else if (depth_bits == DDPCAPS_8BIT) count = 256;
    else return DDERR_INVALIDPARAMS;

    if ((caps & DDPCAPS_ALLOW256) && !(caps & DDPCAPS_8BIT))
        return DDERR_INVALIDPARAMS;
    if ((caps & DDPCAPS_8BITENTRIES) && ((caps & DDPCAPS_8BIT) || (caps & DDPCAPS_ALPHA)))
        return DDERR_INVALIDPARAMS;

    m_caps = caps;
    m_count = count;
    m_initialized = true;
    if (entries)
        memcpy(m_entries, entries, count * sizeof(PALETTEENTRY));
    ++m_generation;
    return DD_OK;
}

STDMETHODIMP DDrawPalette::QueryInterface(REFIID riid, LPVOID *ppv)
{
    if (!ppv) return DDERR_INVALIDPARAMS;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirectDrawPalette))
    {
        *ppv = static_cast<IDirectDrawPalette *>(this);
        AddRef();
        return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
}

STDMETHODIMP_(ULONG) DDrawPalette::AddRef() { return (ULONG)InterlockedIncrement(&m_ref); }

STDMETHODIMP_(ULONG) DDrawPalette::Release()
{
    LONG r = InterlockedDecrement(&m_ref);
    if (r == 0) delete this;
    return (ULONG)r;
}

STDMETHODIMP DDrawPalette::GetCaps(LPDWORD lpdwCaps)
{
    if (!lpdwCaps) return DDERR_INVALIDPARAMS;
    *lpdwCaps = m_caps;
    return DD_OK;
}

STDMETHODIMP DDrawPalette::GetEntries(DWORD dwFlags, DWORD dwBase, DWORD dwNumEntries, LPPALETTEENTRY lpEntries)
{
    if (dwFlags != 0 || !lpEntries || dwNumEntries == 0) return DDERR_INVALIDPARAMS;
    if (dwBase >= m_count || dwNumEntries > m_count - dwBase) return DDERR_INVALIDPARAMS;
    memcpy(lpEntries, &m_entries[dwBase], dwNumEntries * sizeof(PALETTEENTRY));
    return DD_OK;
}

STDMETHODIMP DDrawPalette::Initialize(LPDIRECTDRAW, DWORD, LPPALETTEENTRY)
{
    return m_initialized ? DDERR_ALREADYINITIALIZED : DD_OK;
}

STDMETHODIMP DDrawPalette::SetEntries(DWORD dwFlags, DWORD dwStartingEntry, DWORD dwCount, LPPALETTEENTRY lpEntries)
{
    if (dwFlags != 0 || !lpEntries || dwCount == 0) return DDERR_INVALIDPARAMS;
    if (dwStartingEntry >= m_count || dwCount > m_count - dwStartingEntry) return DDERR_INVALIDPARAMS;
    memcpy(&m_entries[dwStartingEntry], lpEntries, dwCount * sizeof(PALETTEENTRY));
    ++m_generation;
    return DD_OK;
}

/* ========================= Class Factory & Exports ========================= */

class DDrawClassFactory final : public IClassFactory
{
public:
    enum Kind { KIND_DDRAW, KIND_DDRAW7, KIND_CLIPPER };
    explicit DDrawClassFactory(Kind k) : m_ref(1), m_kind(k) { InterlockedIncrement(&g_ddraw_module_refs); }
    ~DDrawClassFactory() { InterlockedDecrement(&g_ddraw_module_refs); }

    STDMETHOD(QueryInterface)(REFIID riid, LPVOID *ppv) override
    {
        if (!ppv) return E_INVALIDARG;
        if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IClassFactory))
        {
            *ppv = static_cast<IClassFactory *>(this);
            AddRef();
            return S_OK;
        }
        *ppv = NULL;
        return E_NOINTERFACE;
    }
    STDMETHOD_(ULONG, AddRef)() override { return (ULONG)InterlockedIncrement(&m_ref); }
    STDMETHOD_(ULONG, Release)() override
    {
        LONG r = InterlockedDecrement(&m_ref);
        if (r == 0) delete this;
        return (ULONG)r;
    }
    STDMETHOD(CreateInstance)(IUnknown *outer, REFIID riid, LPVOID *ppv) override
    {
        if (!ppv) return E_POINTER;
        *ppv = NULL;
        if (outer) return CLASS_E_NOAGGREGATION;
        if (m_kind == KIND_CLIPPER)
        {
            DDrawClipper *c = new (std::nothrow) DDrawClipper();
            if (!c) return E_OUTOFMEMORY;
            HRESULT hr = c->QueryInterface(riid, ppv);
            c->Release();
            return hr;
        }
        DDrawInstance *dd = new (std::nothrow) DDrawInstance();
        if (!dd) return E_OUTOFMEMORY;
        HRESULT hr = dd->QueryInterfaceCore(riid, ppv);
        dd->ReleaseCore();
        return hr;
    }
    STDMETHOD(LockServer)(BOOL fLock) override
    {
        if (fLock) InterlockedIncrement(&g_ddraw_module_refs);
        else InterlockedDecrement(&g_ddraw_module_refs);
        return S_OK;
    }

private:
    LONG m_ref;
    Kind m_kind;
};

extern "C" {

HRESULT WINAPI DirectDrawCreate(GUID *lpGUID, LPDIRECTDRAW *lplpDD, IUnknown *pUnkOuter)
{
    if (pUnkOuter) return CLASS_E_NOAGGREGATION;
    if (!lplpDD) return DDERR_INVALIDPARAMS;

    DDrawInstance *dd = new (std::nothrow) DDrawInstance();
    if (!dd) return E_OUTOFMEMORY;
    HRESULT hr = dd->InitializeCore(lpGUID);
    if (FAILED(hr))
    {
        dd->ReleaseCore();
        return hr;
    }
    *lplpDD = dd->AsV1();
    return DD_OK;
}

HRESULT WINAPI DirectDrawCreateEx(GUID *lpGUID, LPVOID *lplpDD, REFIID iid, IUnknown *pUnkOuter)
{
    if (pUnkOuter) return CLASS_E_NOAGGREGATION;
    if (!lplpDD || !IsEqualGUID(iid, IID_IDirectDraw7)) return DDERR_INVALIDPARAMS;

    DDrawInstance *dd = new (std::nothrow) DDrawInstance();
    if (!dd) return E_OUTOFMEMORY;
    HRESULT hr = dd->InitializeCore(lpGUID);
    if (FAILED(hr))
    {
        dd->ReleaseCore();
        return hr;
    }
    *lplpDD = dd->AsV7();
    return DD_OK;
}

HRESULT WINAPI DirectDrawCreateClipper(DWORD dwFlags, LPDIRECTDRAWCLIPPER *lplpDDClipper, IUnknown *pUnkOuter)
{
    if (pUnkOuter) return CLASS_E_NOAGGREGATION;
    if (dwFlags != 0 || !lplpDDClipper) return DDERR_INVALIDPARAMS;
    DDrawClipper *c = new (std::nothrow) DDrawClipper();
    if (!c) return E_OUTOFMEMORY;
    *lplpDDClipper = c;
    return DD_OK;
}

HRESULT WINAPI DirectDrawEnumerateA(LPDDENUMCALLBACKA lpCallback, LPVOID lpContext)
{
    if (!lpCallback) return DDERR_INVALIDPARAMS;
    lpCallback(NULL, (LPSTR)"Primary Display Driver", (LPSTR)"display", lpContext);
    return DD_OK;
}

HRESULT WINAPI DirectDrawEnumerateW(LPDDENUMCALLBACKW lpCallback, LPVOID lpContext)
{
    if (!lpCallback) return DDERR_INVALIDPARAMS;
    lpCallback(NULL, (LPWSTR)L"Primary Display Driver", (LPWSTR)L"display", lpContext);
    return DD_OK;
}

HRESULT WINAPI DirectDrawEnumerateExA(LPDDENUMCALLBACKEXA lpCallback, LPVOID lpContext, DWORD)
{
    if (!lpCallback) return DDERR_INVALIDPARAMS;
    lpCallback(NULL, (LPSTR)"Primary Display Driver", (LPSTR)"display", lpContext, NULL);
    return DD_OK;
}

HRESULT WINAPI DirectDrawEnumerateExW(LPDDENUMCALLBACKEXW lpCallback, LPVOID lpContext, DWORD)
{
    if (!lpCallback) return DDERR_INVALIDPARAMS;
    lpCallback(NULL, (LPWSTR)L"Primary Display Driver", (LPWSTR)L"display", lpContext, NULL);
    return DD_OK;
}

HRESULT WINAPI GetSurfaceFromDC(HDC hdc, LPDIRECTDRAWSURFACE *surface, HDC *out_hdc)
{
    if (!surface) return DDERR_INVALIDPARAMS;
    *surface = NULL;
    if (out_hdc) *out_hdc = hdc;
    DDrawSurface *s = DDrawLookupSurfaceByDC(hdc);
    if (!s) return DDERR_NOTFOUND;
    s->AddRefCore();
    *surface = s->AsV1();
    return DD_OK;
}

HRESULT WINAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, LPVOID *ppv)
{
    if (!ppv) return E_INVALIDARG;
    *ppv = NULL;

    DDrawClassFactory::Kind kind;
    if (IsEqualGUID(rclsid, CLSID_DirectDraw)) kind = DDrawClassFactory::KIND_DDRAW;
    else if (IsEqualGUID(rclsid, CLSID_DirectDraw7)) kind = DDrawClassFactory::KIND_DDRAW7;
    else if (IsEqualGUID(rclsid, CLSID_DirectDrawClipper)) kind = DDrawClassFactory::KIND_CLIPPER;
    else return CLASS_E_CLASSNOTAVAILABLE;

    if (!IsEqualGUID(riid, IID_IClassFactory) && !IsEqualGUID(riid, IID_IUnknown))
        return E_NOINTERFACE;

    DDrawClassFactory *f = new (std::nothrow) DDrawClassFactory(kind);
    if (!f) return E_OUTOFMEMORY;
    *ppv = static_cast<IClassFactory *>(f);
    return S_OK;
}

HRESULT WINAPI DllCanUnloadNow(void)
{
    return (g_ddraw_module_refs == 0) ? S_OK : S_FALSE;
}

static void RegisterClsid(const WCHAR *clsid_str, const WCHAR *desc)
{
    WCHAR key_path[128];
    lstrcpyW(key_path, L"CLSID\\");
    lstrcatW(key_path, clsid_str);
    HKEY hKey = NULL;
    if (RegCreateKeyExW(HKEY_CLASSES_ROOT, key_path, 0, NULL, 0, KEY_WRITE, NULL, &hKey, NULL) == ERROR_SUCCESS)
    {
        RegSetValueExW(hKey, NULL, 0, REG_SZ, (const BYTE *)desc, (lstrlenW(desc) + 1) * sizeof(WCHAR));
        HKEY hInproc = NULL;
        if (RegCreateKeyExW(hKey, L"InprocServer32", 0, NULL, 0, KEY_WRITE, NULL, &hInproc, NULL) == ERROR_SUCCESS)
        {
            const WCHAR *dll = L"ddraw.dll";
            const WCHAR *tm = L"Both";
            RegSetValueExW(hInproc, NULL, 0, REG_SZ, (const BYTE *)dll, (lstrlenW(dll) + 1) * sizeof(WCHAR));
            RegSetValueExW(hInproc, L"ThreadingModel", 0, REG_SZ, (const BYTE *)tm, (lstrlenW(tm) + 1) * sizeof(WCHAR));
            RegCloseKey(hInproc);
        }
        RegCloseKey(hKey);
    }
}

static void UnregisterClsid(const WCHAR *clsid_str)
{
    WCHAR key_path[128];
    lstrcpyW(key_path, L"CLSID\\");
    lstrcatW(key_path, clsid_str);
    lstrcatW(key_path, L"\\InprocServer32");
    RegDeleteKeyW(HKEY_CLASSES_ROOT, key_path);
    lstrcpyW(key_path, L"CLSID\\");
    lstrcatW(key_path, clsid_str);
    RegDeleteKeyW(HKEY_CLASSES_ROOT, key_path);
}

HRESULT WINAPI DllRegisterServer(void)
{
    RegisterClsid(L"{D7B70EE0-4340-11CF-B063-0020AFC2CD35}", L"DirectDraw Object");
    RegisterClsid(L"{3C305196-50DB-11D3-9CFE-00C04FD930C5}", L"DirectDraw 7 Object");
    RegisterClsid(L"{593817A0-7DB3-11CF-A2DE-00AA00B93356}", L"DirectDraw Clipper Object");
    return S_OK;
}

HRESULT WINAPI DllUnregisterServer(void)
{
    UnregisterClsid(L"{D7B70EE0-4340-11CF-B063-0020AFC2CD35}");
    UnregisterClsid(L"{3C305196-50DB-11D3-9CFE-00C04FD930C5}");
    UnregisterClsid(L"{593817A0-7DB3-11CF-A2DE-00AA00B93356}");
    return S_OK;
}

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(hinst);
        EnsureDCLock();
    }
    else if (reason == DLL_PROCESS_DETACH && g_dc_lock_init)
    {
        DeleteCriticalSection(&g_dc_lock);
        g_dc_lock_init = false;
    }
    return TRUE;
}

} /* extern "C" */
