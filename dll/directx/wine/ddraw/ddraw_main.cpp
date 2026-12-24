/*
 * PROJECT:     LiberNT DirectDraw
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     DirectDraw entry points, class factory, clipper, palette, pixel helpers
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include "ddraw_private.h"

LONG g_ddraw_module_refs = 0;
static LONG g_palette_generation = 0;

static SRWLOCK g_dc_lock = SRWLOCK_INIT;

struct SurfaceDCEntry
{
    HDC hdc;
    DDrawSurface *surface;
};

static std::vector<SurfaceDCEntry> g_dc_map;

void DDrawRegisterSurfaceDC(HDC hdc, DDrawSurface *surface)
{
    AcquireSRWLockExclusive(&g_dc_lock);
    g_dc_map.push_back({ hdc, surface });
    ReleaseSRWLockExclusive(&g_dc_lock);
}

void DDrawUnregisterSurfaceDC(HDC hdc)
{
    AcquireSRWLockExclusive(&g_dc_lock);
    for (size_t i = 0; i < g_dc_map.size(); ++i)
    {
        if (g_dc_map[i].hdc != hdc) continue;
        g_dc_map.erase(g_dc_map.begin() + i);
        break;
    }
    ReleaseSRWLockExclusive(&g_dc_lock);
}

DDrawSurface *DDrawLookupSurfaceByDC(HDC hdc)
{
    if (!hdc) return NULL;
    DDrawSurface *found = NULL;
    AcquireSRWLockShared(&g_dc_lock);
    for (const SurfaceDCEntry &entry : g_dc_map)
        if (entry.hdc == hdc) found = entry.surface;
    ReleaseSRWLockShared(&g_dc_lock);
    return found;
}

HRESULT DDrawSurfaceFromDC(HDC hdc, LPDIRECTDRAWSURFACE *surface, HDC *out_hdc)
{
    if (!surface) return E_INVALIDARG;
    *surface = NULL;
    if (!out_hdc) return E_INVALIDARG;
    *out_hdc = NULL;
    DDrawSurface *s = DDrawLookupSurfaceByDC(hdc);
    if (!s) return DDERR_NOTFOUND;
    *out_hdc = s->DeviceDC();
    s->AddRefFace(DDRAW_FACE_V1);
    *surface = s->AsV1();
    return DD_OK;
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
    if (!data) return DDERR_INVALIDPARAMS;
    if ((flags & DDSPD_IUNKNOWNPOINTER) && size != sizeof(IUnknown *)) return DDERR_INVALIDPARAMS;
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
        copy = malloc(sizeof(IUnknown *));
        if (!copy) return E_OUTOFMEMORY;
        IUnknown *u = (IUnknown *)data;
        u->AddRef();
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
    for (UINT i = 0; i < m_count; ++i)
    {
        if (IsEqualGUID(m_items[i].guid, guid))
        {
            if (!size) return DDERR_INVALIDPARAMS;
            if (*size < m_items[i].size)
            {
                *size = m_items[i].size;
                return DDERR_MOREDATA;
            }
            if (!data) return DDERR_INVALIDPARAMS;
            if (m_items[i].size > 0 && m_items[i].data) memcpy(data, m_items[i].data, m_items[i].size);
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

bool DDrawIsDesc(const DDSURFACEDESC2 *desc)
{
    return desc && (desc->dwSize == sizeof(DDSURFACEDESC2) || desc->dwSize == sizeof(DDSURFACEDESC));
}

void DDrawReturnDesc(const DDSURFACEDESC2 &from, DDSURFACEDESC2 *to)
{
    const DWORD size = to->dwSize;
    if (size >= sizeof(DDSURFACEDESC2)) *to = from;
    else DDrawDesc2ToDesc1(&from, reinterpret_cast<DDSURFACEDESC *>(to));
    to->dwSize = size;
}

UINT DDrawBlockBytes(const DDPIXELFORMAT &pf)
{
    if (!(pf.dwFlags & DDPF_FOURCC)) return 0;
    switch (pf.dwFourCC)
    {
        case MAKEFOURCC('D','X','T','1'): return 8;
        case MAKEFOURCC('D','X','T','2'):
        case MAKEFOURCC('D','X','T','3'):
        case MAKEFOURCC('D','X','T','4'):
        case MAKEFOURCC('D','X','T','5'): return 16;
        default: return 0;
    }
}

UINT DDrawRowBytes(const DDPIXELFORMAT &pf, UINT width)
{
    UINT block = DDrawBlockBytes(pf);
    if (block) return (width + 3) / 4 * block;
    return width * (pf.dwRGBBitCount ? (pf.dwRGBBitCount + 7u) / 8u : 4u);
}

void DDrawDecodeBlock(DWORD fourcc, const uint8_t *block, DWORD out[16])
{
    const bool dxt1 = fourcc == MAKEFOURCC('D','X','T','1');
    const bool interpolated = fourcc == MAKEFOURCC('D','X','T','4') || fourcc == MAKEFOURCC('D','X','T','5');
    const uint8_t *color = dxt1 ? block : block + 8;
    UINT ends[2] = { color[0] | (UINT)color[1] << 8, color[2] | (UINT)color[3] << 8 };
    UINT rgb[4][3];
    DWORD palette[4];

    for (UINT i = 0; i < 2; ++i)
    {
        UINT r = ends[i] >> 11, g = ends[i] >> 5 & 63, b = ends[i] & 31;
        rgb[i][0] = r << 3 | r >> 2;
        rgb[i][1] = g << 2 | g >> 4;
        rgb[i][2] = b << 3 | b >> 2;
    }
    const bool three = dxt1 && ends[0] <= ends[1];
    for (UINT c = 0; c < 3; ++c)
    {
        rgb[2][c] = three ? (rgb[0][c] + rgb[1][c]) / 2 : (2 * rgb[0][c] + rgb[1][c]) / 3;
        rgb[3][c] = three ? 0 : (rgb[0][c] + 2 * rgb[1][c]) / 3;
    }
    for (UINT i = 0; i < 4; ++i)
        palette[i] = (three && i == 3 ? 0 : 0xff000000u) | rgb[i][0] << 16 | rgb[i][1] << 8 | rgb[i][2];

    DWORD indices = color[4] | (DWORD)color[5] << 8 | (DWORD)color[6] << 16 | (DWORD)color[7] << 24;
    ULONGLONG alpha = 0;
    for (UINT i = 0; i < 8 && !dxt1; ++i) alpha |= (ULONGLONG)block[i] << (8 * i);
    for (UINT i = 0; i < 16; ++i)
    {
        out[i] = palette[indices >> (2 * i) & 3];
        if (dxt1) continue;
        UINT value;
        if (interpolated)
        {
            UINT a0 = block[0], a1 = block[1], index = (UINT)(alpha >> (16 + 3 * i)) & 7;
            if (index == 0) value = a0;
            else if (index == 1) value = a1;
            else if (a0 > a1) value = ((8 - index) * a0 + (index - 1) * a1) / 7;
            else if (index < 6) value = ((6 - index) * a0 + (index - 1) * a1) / 5;
            else value = index == 6 ? 0 : 255;
        }
        else value = ((UINT)(alpha >> (4 * i)) & 15) * 17;
        out[i] = (out[i] & 0xffffffu) | (DWORD)value << 24;
    }
}

static UINT PackColor565(DWORD color)
{
    return (color >> 16 & 255) * 31 / 255 << 11 | (color >> 8 & 255) * 63 / 255 << 5 | (color & 255) * 31 / 255;
}

static UINT ColorDistance(DWORD a, DWORD b)
{
    UINT sum = 0;
    for (UINT shift = 0; shift < 24; shift += 8)
    {
        const int d = (int)(a >> shift & 255) - (int)(b >> shift & 255);
        sum += (UINT)(d * d);
    }
    return sum;
}

void DDrawEncodeBlock(DWORD fourcc, const DWORD texels[16], uint8_t *block)
{
    const bool dxt1 = fourcc == MAKEFOURCC('D','X','T','1');
    const bool interpolated = fourcc == MAKEFOURCC('D','X','T','4') || fourcc == MAKEFOURCC('D','X','T','5');
    uint8_t *color = dxt1 ? block : block + 8;

    UINT ends[2] = {}, widest = 0;
    bool punched = false, any = false;
    for (UINT i = 0; i < 16; ++i)
    {
        if (dxt1 && texels[i] >> 24 < 128) { punched = true; continue; }
        if (!any) ends[0] = ends[1] = PackColor565(texels[i]);
        any = true;
        for (UINT j = 0; j < i; ++j)
        {
            if (dxt1 && texels[j] >> 24 < 128) continue;
            const UINT apart = ColorDistance(texels[i], texels[j]);
            if (apart <= widest) continue;
            widest = apart;
            ends[0] = PackColor565(texels[i]);
            ends[1] = PackColor565(texels[j]);
        }
    }
    if (punched ? ends[0] > ends[1] : ends[0] < ends[1]) { const UINT swap = ends[0]; ends[0] = ends[1]; ends[1] = swap; }
    uint8_t choices[16] = { (uint8_t)ends[0], (uint8_t)(ends[0] >> 8), (uint8_t)ends[1], (uint8_t)(ends[1] >> 8), 0xe4 };
    DWORD palette[16], indices = 0;
    DDrawDecodeBlock(MAKEFOURCC('D','X','T','1'), choices, palette);
    for (UINT i = 0; i < 16; ++i)
    {
        UINT best = 0, error = ~0u;
        if (dxt1 && texels[i] >> 24 < 128) best = 3;
        else
            for (UINT c = 0; c < (ends[0] <= ends[1] ? 3u : 4u); ++c)
            {
                const UINT apart = ColorDistance(texels[i], palette[c]);
                if (apart < error) { error = apart; best = c; }
            }
        indices |= (DWORD)best << (2 * i);
    }
    memcpy(color, choices, 4);
    memcpy(color + 4, &indices, 4);
    if (dxt1) return;

    ULONGLONG alpha = 0;
    if (!interpolated)
    {
        for (UINT i = 0; i < 16; ++i) alpha |= (ULONGLONG)(((texels[i] >> 24) + 8) / 17) << (4 * i);
        memcpy(block, &alpha, 8);
        return;
    }
    UINT high = 0, low = 255;
    for (UINT i = 0; i < 16; ++i)
    {
        const UINT value = texels[i] >> 24;
        if (value > high) high = value;
        if (value < low) low = value;
    }
    alpha = high | low << 8;
    for (UINT i = 0; i < 16 && high != low; ++i)
    {
        /* Index 0 is the high end, 1 the low end and 2 to 7 the steps from high to low */
        const UINT step = ((high - (texels[i] >> 24)) * 7 + (high - low) / 2) / (high - low);
        alpha |= (ULONGLONG)(step == 0 ? 0 : step == 7 ? 1 : step + 1) << (16 + 3 * i);
    }
    memcpy(block, &alpha, 8);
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
    if (!(src->ddsCaps.dwCaps & DDSCAPS_ZBUFFER)) return;
    if ((src->dwFlags & DDSD_ZBUFFERBITDEPTH) && !(src->dwFlags & DDSD_PIXELFORMAT))
    {
        const DWORD depth = src->dwZBufferBitDepth;
        memset(&dst->ddpfPixelFormat, 0, sizeof(dst->ddpfPixelFormat));
        dst->ddpfPixelFormat.dwSize = sizeof(dst->ddpfPixelFormat);
        dst->ddpfPixelFormat.dwFlags = DDPF_ZBUFFER;
        dst->ddpfPixelFormat.dwZBufferBitDepth = depth;
        dst->ddpfPixelFormat.dwZBitMask = depth >= 32 ? ~0u : (1u << depth) - 1;
        dst->dwFlags |= DDSD_PIXELFORMAT;
    }
    dst->dwFlags &= ~DDSD_ZBUFFERBITDEPTH;
    dst->dwMipMapCount = 0;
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
    if (src->ddsCaps.dwCaps & DDSCAPS_ZBUFFER)
    {
        dst->dwFlags = (dst->dwFlags & ~DDSD_PIXELFORMAT) | DDSD_ZBUFFERBITDEPTH;
        dst->dwZBufferBitDepth = src->ddpfPixelFormat.dwZBufferBitDepth;
    }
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

/* Programs call clippers that are gone, Windows refuses those by looking the object up */
static SRWLOCK g_clippers_lock = SRWLOCK_INIT;
static std::vector<const DDrawClipper *> g_clippers;

bool DDrawClipper::IsLive() const
{
    AcquireSRWLockShared(&g_clippers_lock);
    const bool live = std::find(g_clippers.begin(), g_clippers.end(), this) != g_clippers.end();
    ReleaseSRWLockShared(&g_clippers_lock);
    return live;
}

DDrawClipper::DDrawClipper() : m_ref(1), m_initialized(false), m_hwnd(NULL), m_rgn(NULL)
{
    m_vtable = *reinterpret_cast<void *const *>(this);
    AcquireSRWLockExclusive(&g_clippers_lock);
    g_clippers.push_back(this);
    ReleaseSRWLockExclusive(&g_clippers_lock);
    InterlockedIncrement(&g_ddraw_module_refs);
}

DDrawClipper::~DDrawClipper()
{
    AcquireSRWLockExclusive(&g_clippers_lock);
    g_clippers.erase(std::find(g_clippers.begin(), g_clippers.end(), this));
    ReleaseSRWLockExclusive(&g_clippers_lock);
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
    if (!IsLive()) return 0;
    return (ULONG)InterlockedIncrement(&m_ref);
}

STDMETHODIMP_(ULONG) DDrawClipper::Release()
{
    if (!IsLive() || *reinterpret_cast<void *const *>(this) != m_vtable) return 0;
    LONG r = InterlockedDecrement(&m_ref);
    if (r == 0) delete this;
    return (ULONG)r;
}

HRESULT DDrawClipper::CopyRegion(HRGN *out) const
{
    if (m_hwnd)
    {
        RECT rc;
        POINT pt = { 0, 0 };
        if (!GetClientRect(m_hwnd, &rc)) return E_FAIL;
        ClientToScreen(m_hwnd, &pt);
        OffsetRect(&rc, pt.x, pt.y);
        *out = CreateRectRgnIndirect(&rc);
        return *out ? DD_OK : E_OUTOFMEMORY;
    }
    if (!m_rgn) return DDERR_NOCLIPLIST;
    *out = CreateRectRgn(0, 0, 0, 0);
    if (!*out) return E_OUTOFMEMORY;
    CombineRgn(*out, m_rgn, NULL, RGN_COPY);
    return DD_OK;
}

HRESULT DDrawClipper::ClipRects(const RECT &bounds, std::vector<RECT> *rects) const
{
    HRGN rgn = NULL;
    HRESULT hr = CopyRegion(&rgn);
    if (FAILED(hr)) return hr;
    DWORD size = GetRegionData(rgn, 0, NULL);
    std::vector<uint64_t> buffer((size + 7) / 8);
    RGNDATA *data = reinterpret_cast<RGNDATA *>(buffer.data());
    if (!size || !GetRegionData(rgn, size, data)) hr = E_FAIL;
    DeleteObject(rgn);
    if (FAILED(hr)) return hr;
    const RECT *all = reinterpret_cast<const RECT *>(data->Buffer);
    for (DWORD i = 0; i < data->rdh.nCount; ++i)
    {
        RECT part;
        if (IntersectRect(&part, &all[i], &bounds)) rects->push_back(part);
    }
    return DD_OK;
}

STDMETHODIMP DDrawClipper::GetClipList(LPRECT lpRect, LPRGNDATA lpClipList, LPDWORD lpdwSize)
{
    if (!lpdwSize) return DDERR_INVALIDPARAMS;
    HRGN rgn = NULL;
    HRESULT hr = CopyRegion(&rgn);
    if (FAILED(hr)) return hr;
    if (lpRect)
    {
        HRGN clip = CreateRectRgnIndirect(lpRect);
        CombineRgn(rgn, rgn, clip, RGN_AND);
        DeleteObject(clip);
    }
    DWORD needed = GetRegionData(rgn, 0, NULL);
    if (!lpClipList)
    {
        *lpdwSize = needed;
        DeleteObject(rgn);
        return DD_OK;
    }
    if (*lpdwSize < needed)
    {
        *lpdwSize = needed;
        DeleteObject(rgn);
        return DDERR_REGIONTOOSMALL;
    }
    *lpdwSize = GetRegionData(rgn, needed, lpClipList);
    DeleteObject(rgn);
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
    if (!IsLive()) return DDERR_INVALIDPARAMS;
    if (dwFlags != 0) return DDERR_INVALIDPARAMS;
    if (m_initialized) return DDERR_ALREADYINITIALIZED;
    m_initialized = true;
    return DD_OK;
}

STDMETHODIMP DDrawClipper::IsClipListChanged(BOOL *lpbChanged)
{
    if (!IsLive()) return DDERR_INVALIDPARAMS;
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
    return DD_OK;
}

DDrawPalette::DDrawPalette()
    : m_ref(1), m_initialized(false), m_caps(0), m_count(0), m_generation(0)
{
    memset(m_entries, 0, sizeof(m_entries));
    InterlockedIncrement(&g_ddraw_module_refs);
}

DDrawPalette::~DDrawPalette()
{
    /* Programs release the reference a surface holds, and Windows survives it */
    for (DDrawSurface *surface : m_users) surface->ForgetPalette();
    if (m_owner) m_owner->ReleaseFace(m_owner_face);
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
    FixEnds();
    m_generation = (UINT)InterlockedIncrement(&g_palette_generation);
    return DD_OK;
}

void DDrawPalette::FixEnds()
{
    if ((m_caps & (DDPCAPS_8BIT | DDPCAPS_ALLOW256)) != DDPCAPS_8BIT) return;
    m_entries[0].peRed = m_entries[0].peGreen = m_entries[0].peBlue = 0;
    m_entries[255].peRed = m_entries[255].peGreen = m_entries[255].peBlue = 255;
}

void DDrawPalette::AttachTo(DDrawSurface *surface)
{
    AddRef();
    m_users.push_back(surface);
    if (surface->IsPrimary()) m_caps |= DDPCAPS_PRIMARYSURFACE;
}

void DDrawPalette::DetachFrom(DDrawSurface *surface)
{
    std::erase(m_users, surface);
    if (surface->IsPrimary()) m_caps &= ~DDPCAPS_PRIMARYSURFACE;
    Release();
}

void DDrawPalette::HoldOwner(DDrawInstance *owner, DDrawFace face)
{
    m_owner = owner;
    m_owner_face = face;
    m_owner->AddRefFace(face);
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
    FixEnds();
    m_generation = (UINT)InterlockedIncrement(&g_palette_generation);
    for (DDrawSurface *surface : m_users) surface->PaletteChanged();
    return DD_OK;
}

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
            DDrawClipper *c = new DDrawClipper();
            if (!c) return E_OUTOFMEMORY;
            HRESULT hr = c->QueryInterface(riid, ppv);
            c->Release();
            return hr;
        }
        DDrawInstance *dd = new DDrawInstance();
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

    DDrawInstance *dd = new DDrawInstance();
    if (!dd) return E_OUTOFMEMORY;
    HRESULT hr = dd->InitializeCore(lpGUID);
    if (FAILED(hr))
    {
        dd->ReleaseCore();
        return hr;
    }
    dd->AddRefFace(DDRAW_FACE_V1);
    dd->ReleaseCore();
    *lplpDD = dd->AsV1();
    return DD_OK;
}

HRESULT WINAPI DirectDrawCreateEx(GUID *lpGUID, LPVOID *lplpDD, REFIID iid, IUnknown *pUnkOuter)
{
    if (pUnkOuter) return CLASS_E_NOAGGREGATION;
    if (!lplpDD || !IsEqualGUID(iid, IID_IDirectDraw7)) return DDERR_INVALIDPARAMS;

    DDrawInstance *dd = new DDrawInstance();
    if (!dd) return E_OUTOFMEMORY;
    HRESULT hr = dd->InitializeCore(lpGUID);
    if (FAILED(hr))
    {
        dd->ReleaseCore();
        return hr;
    }
    dd->SetCreatedEx();
    dd->AddRefFace(DDRAW_FACE_V7);
    dd->ReleaseCore();
    *lplpDD = dd->AsV7();
    return DD_OK;
}

HRESULT WINAPI DirectDrawCreateClipper(DWORD dwFlags, LPDIRECTDRAWCLIPPER *lplpDDClipper, IUnknown *pUnkOuter)
{
    if (pUnkOuter) return CLASS_E_NOAGGREGATION;
    if (dwFlags != 0 || !lplpDDClipper) return DDERR_INVALIDPARAMS;
    DDrawClipper *c = new DDrawClipper();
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

HRESULT WINAPI DirectDrawEnumerateW(LPDDENUMCALLBACKW lpCallback, LPVOID)
{
    return lpCallback ? DDERR_UNSUPPORTED : DDERR_INVALIDPARAMS;
}

HRESULT WINAPI DirectDrawEnumerateExA(LPDDENUMCALLBACKEXA lpCallback, LPVOID lpContext, DWORD dwFlags)
{
    const DWORD valid = DDENUM_ATTACHEDSECONDARYDEVICES | DDENUM_DETACHEDSECONDARYDEVICES | DDENUM_NONDISPLAYDEVICES;
    if (!lpCallback || (dwFlags & ~valid)) return DDERR_INVALIDPARAMS;
    lpCallback(NULL, (LPSTR)"Primary Display Driver", (LPSTR)"display", lpContext, NULL);
    return DD_OK;
}

HRESULT WINAPI DirectDrawEnumerateExW(LPDDENUMCALLBACKEXW, LPVOID, DWORD)
{
    return DDERR_UNSUPPORTED;
}

HRESULT WINAPI GetSurfaceFromDC(HDC hdc, LPDIRECTDRAWSURFACE *surface, HDC *out_hdc)
{
    return DDrawSurfaceFromDC(hdc, surface, out_hdc);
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

    DDrawClassFactory *f = new DDrawClassFactory(kind);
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

VOID D7CoreAttach(HMODULE module);
VOID D7CoreDetach(VOID);

/* Programs patch the method tables of DirectDraw objects, on Windows they can be written */
static void UnlockMethodTables(HINSTANCE module)
{
    const IMAGE_DOS_HEADER *dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(module);
    BYTE *base = reinterpret_cast<BYTE *>(module);
    const IMAGE_NT_HEADERS *nt = reinterpret_cast<const IMAGE_NT_HEADERS *>(base + dos->e_lfanew);
    const IMAGE_SECTION_HEADER *section = IMAGE_FIRST_SECTION(nt);
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section)
    {
        DWORD old;
        if (!memcmp(section->Name, ".rdata", 7))
            VirtualProtect(base + section->VirtualAddress, section->Misc.VirtualSize, PAGE_WRITECOPY, &old);
    }
}

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID reserved)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        D7CoreAttach(hinst);
        UnlockMethodTables(hinst);
        DisableThreadLibraryCalls(hinst);
    }
    else if (reason == DLL_PROCESS_DETACH && !reserved)
    {
        D7CoreDetach();
    }
    return TRUE;
}

}
