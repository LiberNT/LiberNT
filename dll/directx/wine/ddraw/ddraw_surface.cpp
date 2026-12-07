/*
 * PROJECT:     LiberNT DirectDraw
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     IDirectDrawSurface* implementation (Lock/Unlock, 2D Blt/BltFast, Flip, GDI DC, D3D11 present)
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include "ddraw_private.h"

static const GUID IID_DDrawSurfaceInternal =
    { 0x9b8c7d6e, 0x5f40, 0x4123, { 0x9a, 0xbc, 0xde, 0xf0, 0x12, 0x34, 0x56, 0x78 } };

DDrawSurface::DDrawSurface(DDrawInstance *owner, const DDSURFACEDESC2 &desc, bool owns_owner_ref)
    : m_ref(1), m_owner(owner), m_owns_owner_ref(owns_owner_ref), m_desc(desc),
      m_pixels(NULL), m_owns_pixels(true), m_pitch(0), m_locked(false), m_lock_has_rect(false),
      m_dc(NULL), m_dib(NULL), m_dib_bits(NULL), m_old_bmp(NULL),
      m_clipper(NULL), m_palette(NULL),
      m_attached(NULL), m_attached_count(0), m_attached_cap(0),
      m_ck_flags(0), m_uniqueness(1), m_priority(0), m_lod(0)
{
    memset(&m_lock_rect, 0, sizeof(m_lock_rect));
    memset(&m_ck_src_blt, 0, sizeof(m_ck_src_blt));
    memset(&m_ck_dst_blt, 0, sizeof(m_ck_dst_blt));
    memset(&m_ck_src_ovr, 0, sizeof(m_ck_src_ovr));
    memset(&m_ck_dst_ovr, 0, sizeof(m_ck_dst_ovr));
    m_v1.p = this;
    m_v2.p = this;
    m_v3.p = this;
    m_v4.p = this;
    m_v7.p = this;
    if (m_owner)
    {
        if (m_owns_owner_ref) m_owner->AddRefCore();
        m_owner->RegisterSurface(this);
    }
    InterlockedIncrement(&g_ddraw_module_refs);
}

DDrawSurface::~DDrawSurface()
{
    if (m_dc) ReleaseDCCore(m_dc);
    for (UINT i = 0; i < m_attached_count; ++i)
    {
        if (m_attached[i]) m_attached[i]->ReleaseCore();
    }
    free(m_attached);
    if (m_clipper) m_clipper->Release();
    if (m_palette) m_palette->Release();
    if (m_owns_pixels) free(m_pixels);
    if (m_owner)
    {
        m_owner->UnregisterSurface(this);
        if (m_owns_owner_ref) m_owner->ReleaseCore();
    }
    InterlockedDecrement(&g_ddraw_module_refs);
}

bool DDrawSurface::AllocateBuffer()
{
    UINT bpp = m_desc.ddpfPixelFormat.dwRGBBitCount;
    if (bpp == 0) bpp = 32;
    UINT bytes_pp = (bpp + 7u) / 8u;
    if ((m_desc.dwFlags & DDSD_LPSURFACE) && m_desc.lpSurface)
    {
        m_pixels = (uint8_t *)m_desc.lpSurface;
        m_owns_pixels = false;
        m_pitch = (m_desc.dwFlags & DDSD_PITCH) && m_desc.lPitch > 0 ? (UINT)m_desc.lPitch : (m_desc.dwWidth * bytes_pp);
        m_desc.lPitch = (LONG)m_pitch;
        m_desc.dwFlags |= DDSD_PITCH;
        return true;
    }
    m_pitch = ((m_desc.dwWidth * bytes_pp) + 3u) & ~3u;
    size_t total = (size_t)m_pitch * (size_t)m_desc.dwHeight;
    if (total == 0) total = 4;
    m_pixels = (uint8_t *)calloc(1, total);
    if (!m_pixels) return false;
    m_owns_pixels = true;
    m_desc.lPitch = (LONG)m_pitch;
    m_desc.dwFlags |= DDSD_PITCH;
    return true;
}

ULONG DDrawSurface::AddRefCore()
{
    return (ULONG)InterlockedIncrement(&m_ref);
}

ULONG DDrawSurface::ReleaseCore()
{
    LONG r = InterlockedDecrement(&m_ref);
    if (r == 0) delete this;
    return (ULONG)r;
}

HRESULT DDrawSurface::QueryInterfaceCore(REFIID riid, LPVOID *ppv)
{
    if (!ppv) return DDERR_INVALIDPARAMS;
    if (IsEqualGUID(riid, IID_DDrawSurfaceInternal))
    {
        *ppv = this;
        return S_OK;
    }
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirectDrawSurface))
        *ppv = AsV1();
    else if (IsEqualGUID(riid, IID_IDirectDrawSurface2))
        *ppv = AsV2();
    else if (IsEqualGUID(riid, IID_IDirectDrawSurface3))
        *ppv = AsV3();
    else if (IsEqualGUID(riid, IID_IDirectDrawSurface4))
        *ppv = AsV4();
    else if (IsEqualGUID(riid, IID_IDirectDrawSurface7))
        *ppv = AsV7();
    else
    {
        *ppv = NULL;
        return E_NOINTERFACE;
    }
    AddRefCore();
    return S_OK;
}

DDrawSurface *DDrawSurface::FromIUnknown(IUnknown *unk)
{
    if (!unk) return NULL;
    void *ptr = NULL;
    if (SUCCEEDED(unk->QueryInterface(IID_DDrawSurfaceInternal, &ptr)))
        return (DDrawSurface *)ptr;
    return NULL;
}

HRESULT DDrawSurface::AddAttachedSurfaceCore(DDrawSurface *other)
{
    if (!other || other == this) return DDERR_INVALIDPARAMS;
    for (UINT i = 0; i < m_attached_count; ++i)
        if (m_attached[i] == other) return DDERR_SURFACEALREADYATTACHED;
    if (m_attached_count == m_attached_cap)
    {
        UINT nc = m_attached_cap ? m_attached_cap * 2 : 4;
        DDrawSurface **na = (DDrawSurface **)realloc(m_attached, nc * sizeof(DDrawSurface *));
        if (!na) return E_OUTOFMEMORY;
        m_attached = na;
        m_attached_cap = nc;
    }
    other->AddRefCore();
    m_attached[m_attached_count++] = other;
    return DD_OK;
}

HRESULT DDrawSurface::DeleteAttachedSurfaceCore(DWORD flags, DDrawSurface *other)
{
    if (flags != 0) return DDERR_INVALIDPARAMS;
    if (!other)
    {
        for (UINT i = 0; i < m_attached_count; ++i) m_attached[i]->ReleaseCore();
        m_attached_count = 0;
        return DD_OK;
    }
    for (UINT i = 0; i < m_attached_count; ++i)
    {
        if (m_attached[i] == other)
        {
            other->ReleaseCore();
            for (UINT j = i + 1; j < m_attached_count; ++j) m_attached[j - 1] = m_attached[j];
            --m_attached_count;
            return DD_OK;
        }
    }
    return DDERR_SURFACENOTATTACHED;
}

HRESULT DDrawSurface::GetAttachedSurfaceCore(const DDSCAPS2 *caps, DDrawSurface **out)
{
    if (!caps || !out) return DDERR_INVALIDPARAMS;
    *out = NULL;
    for (UINT i = 0; i < m_attached_count; ++i)
    {
        if ((m_attached[i]->m_desc.ddsCaps.dwCaps & caps->dwCaps) == caps->dwCaps)
        {
            m_attached[i]->AddRefCore();
            *out = m_attached[i];
            return DD_OK;
        }
    }
    return DDERR_NOTFOUND;
}

HRESULT DDrawSurface::EnumAttachedSurfacesCore(void *ctx, void *cb, int ver)
{
    if (!cb) return DDERR_INVALIDPARAMS;
    for (UINT i = 0; i < m_attached_count; ++i)
    {
        DDrawSurface *s = m_attached[i];
        s->AddRefCore();
        DDSURFACEDESC2 d2 = s->m_desc;
        HRESULT r = DDENUMRET_OK;
        if (ver == 7)
            r = ((LPDDENUMSURFACESCALLBACK7)cb)(s->AsV7(), &d2, ctx);
        else if (ver == 4)
            r = ((LPDDENUMSURFACESCALLBACK2)cb)(s->AsV4(), &d2, ctx);
        else
        {
            DDSURFACEDESC d1;
            DDrawDesc2ToDesc1(&d2, &d1);
            r = ((LPDDENUMSURFACESCALLBACK)cb)(s->AsV1(), &d1, ctx);
        }
        if (r == DDENUMRET_CANCEL) break;
    }
    return DD_OK;
}

static inline DWORD ReadRawPixel(const uint8_t *row, UINT x, UINT bytes_pp)
{
    if (bytes_pp == 1) return row[x];
    if (bytes_pp == 2) return ((const uint16_t *)row)[x];
    if (bytes_pp == 4) return ((const uint32_t *)row)[x];
    const uint8_t *p = row + x * 3;
    return (DWORD)p[0] | ((DWORD)p[1] << 8) | ((DWORD)p[2] << 16);
}

static inline void WriteRawPixel(uint8_t *row, UINT x, UINT bytes_pp, DWORD val)
{
    if (bytes_pp == 1) { row[x] = (uint8_t)val; return; }
    if (bytes_pp == 2) { ((uint16_t *)row)[x] = (uint16_t)val; return; }
    if (bytes_pp == 4) { ((uint32_t *)row)[x] = val; return; }
    uint8_t *p = row + x * 3;
    p[0] = (uint8_t)(val & 0xFFu);
    p[1] = (uint8_t)((val >> 8) & 0xFFu);
    p[2] = (uint8_t)((val >> 16) & 0xFFu);
}

static inline bool MatchColorKey(DWORD val, const DDCOLORKEY &ck)
{
    return val >= ck.dwColorSpaceLowValue && val <= ck.dwColorSpaceHighValue;
}

HRESULT DDrawSurface::BltCore(LPRECT dst_rect, DDrawSurface *src, LPRECT src_rect, DWORD flags, LPDDBLTFX fx)
{
    if (!m_pixels) return DDERR_SURFACELOST;
    if ((flags & DDBLT_COLORFILL) && !fx) return DDERR_INVALIDPARAMS;
    if (!(flags & DDBLT_COLORFILL) && !src) return DDERR_INVALIDPARAMS;
    if (src && !src->m_pixels) return DDERR_SURFACELOST;

    RECT dr = dst_rect ? *dst_rect : RECT{ 0, 0, (LONG)m_desc.dwWidth, (LONG)m_desc.dwHeight };
    if (dr.left >= dr.right || dr.top >= dr.bottom) return DD_OK;

    RECT screen_dirty = dr;
    RECT sr = { 0, 0, 0, 0 };
    if (src)
        sr = src_rect ? *src_rect : RECT{ 0, 0, (LONG)src->m_desc.dwWidth, (LONG)src->m_desc.dwHeight };

    LONG dw_full = dr.right - dr.left;
    LONG dh_full = dr.bottom - dr.top;
    LONG sw_full = sr.right - sr.left;
    LONG sh_full = sr.bottom - sr.top;
    if (!(flags & DDBLT_COLORFILL) && (sw_full <= 0 || sh_full <= 0)) return DD_OK;

    LONG x0 = dr.left < 0 ? 0 : dr.left;
    LONG y0 = dr.top < 0 ? 0 : dr.top;
    LONG x1 = dr.right > (LONG)m_desc.dwWidth ? (LONG)m_desc.dwWidth : dr.right;
    LONG y1 = dr.bottom > (LONG)m_desc.dwHeight ? (LONG)m_desc.dwHeight : dr.bottom;
    if (x0 >= x1 || y0 >= y1) return DD_OK;

    UINT dst_bpp = (m_desc.ddpfPixelFormat.dwRGBBitCount + 7u) / 8u;
    if (dst_bpp == 0) dst_bpp = 4;

    if (flags & DDBLT_COLORFILL)
    {
        DWORD fill = fx->dwFillColor;
        for (LONG y = y0; y < y1; ++y)
        {
            uint8_t *row = m_pixels + (size_t)y * m_pitch;
            if (dst_bpp == 1)
                memset(row + x0, (int)(fill & 0xFFu), (size_t)(x1 - x0));
            else
                for (LONG x = x0; x < x1; ++x) WriteRawPixel(row, (UINT)x, dst_bpp, fill);
        }
        ++m_uniqueness;
        if (IsPrimary()) PresentPrimary(&screen_dirty);
        return DD_OK;
    }

    UINT src_bpp = (src->m_desc.ddpfPixelFormat.dwRGBBitCount + 7u) / 8u;
    if (src_bpp == 0) src_bpp = 4;

    bool use_src_ck = false, use_dst_ck = false;
    DDCOLORKEY src_ck = {}, dst_ck = {};
    if ((flags & DDBLT_KEYSRCOVERRIDE) && fx) { use_src_ck = true; src_ck = fx->ddckSrcColorkey; }
    else if ((flags & DDBLT_KEYSRC) && (src->m_ck_flags & DDCKEY_SRCBLT)) { use_src_ck = true; src_ck = src->m_ck_src_blt; }
    if ((flags & DDBLT_KEYDESTOVERRIDE) && fx) { use_dst_ck = true; dst_ck = fx->ddckDestColorkey; }
    else if ((flags & DDBLT_KEYDEST) && (m_ck_flags & DDCKEY_DESTBLT)) { use_dst_ck = true; dst_ck = m_ck_dst_blt; }

    bool mirror_x = (flags & DDBLT_DDFX) && fx && (fx->dwDDFX & DDBLTFX_MIRRORLEFTRIGHT);
    bool mirror_y = (flags & DDBLT_DDFX) && fx && (fx->dwDDFX & DDBLTFX_MIRRORUPDOWN);

    bool same_fmt = (src->m_desc.ddpfPixelFormat.dwRGBBitCount == m_desc.ddpfPixelFormat.dwRGBBitCount &&
                     src->m_desc.ddpfPixelFormat.dwRBitMask == m_desc.ddpfPixelFormat.dwRBitMask &&
                     src->m_desc.ddpfPixelFormat.dwGBitMask == m_desc.ddpfPixelFormat.dwGBitMask &&
                     src->m_desc.ddpfPixelFormat.dwBBitMask == m_desc.ddpfPixelFormat.dwBBitMask);

    if (same_fmt && !use_src_ck && !use_dst_ck && !mirror_x && !mirror_y &&
        dw_full == sw_full && dh_full == sh_full && src != this)
    {
        for (LONG y = y0; y < y1; ++y)
        {
            LONG sy = sr.top + (y - dr.top);
            if (sy < 0 || sy >= (LONG)src->m_desc.dwHeight) continue;
            LONG sx0 = sr.left + (x0 - dr.left);
            LONG count = x1 - x0;
            if (sx0 < 0) { count += sx0; sx0 = 0; }
            if (sx0 + count > (LONG)src->m_desc.dwWidth) count = (LONG)src->m_desc.dwWidth - sx0;
            if (count <= 0) continue;
            memcpy(m_pixels + (size_t)y * m_pitch + (size_t)x0 * dst_bpp,
                   src->m_pixels + (size_t)sy * src->m_pitch + (size_t)sx0 * src_bpp,
                   (size_t)count * dst_bpp);
        }
    }
    else
    {
        uint8_t *tmp_src = NULL;
        const uint8_t *src_base = src->m_pixels;
        if (src == this)
        {
            size_t total = (size_t)src->m_pitch * (size_t)src->m_desc.dwHeight;
            tmp_src = (uint8_t *)malloc(total);
            if (tmp_src) { memcpy(tmp_src, src->m_pixels, total); src_base = tmp_src; }
        }
        DDrawPalette *spal = src->m_palette ? src->m_palette : m_palette;
        for (LONG y = y0; y < y1; ++y)
        {
            LONG dy_off = mirror_y ? (dh_full - 1 - (y - dr.top)) : (y - dr.top);
            LONG sy = sr.top + (LONG)((int64_t)dy_off * sh_full / dh_full);
            if (sy < 0 || sy >= (LONG)src->m_desc.dwHeight) continue;
            const uint8_t *srow = src_base + (size_t)sy * src->m_pitch;
            uint8_t *drow = m_pixels + (size_t)y * m_pitch;
            for (LONG x = x0; x < x1; ++x)
            {
                LONG dx_off = mirror_x ? (dw_full - 1 - (x - dr.left)) : (x - dr.left);
                LONG sx = sr.left + (LONG)((int64_t)dx_off * sw_full / dw_full);
                if (sx < 0 || sx >= (LONG)src->m_desc.dwWidth) continue;
                DWORD sval = ReadRawPixel(srow, (UINT)sx, src_bpp);
                if (use_src_ck && MatchColorKey(sval, src_ck)) continue;
                if (use_dst_ck)
                {
                    DWORD dval = ReadRawPixel(drow, (UINT)x, dst_bpp);
                    if (!MatchColorKey(dval, dst_ck)) continue;
                }
                DWORD out = same_fmt ? sval : DDrawBGRAToPixel(DDrawPixelToBGRA(sval, src->m_desc.ddpfPixelFormat, spal), m_desc.ddpfPixelFormat);
                WriteRawPixel(drow, (UINT)x, dst_bpp, out);
            }
        }
        free(tmp_src);
    }

    ++m_uniqueness;
    if (IsPrimary()) PresentPrimary(&screen_dirty);
    return DD_OK;
}

HRESULT DDrawSurface::BltFastCore(DWORD x, DWORD y, DDrawSurface *src, LPRECT src_rect, DWORD trans)
{
    if (!src) return DDERR_INVALIDPARAMS;
    RECT sr = src_rect ? *src_rect : RECT{ 0, 0, (LONG)src->m_desc.dwWidth, (LONG)src->m_desc.dwHeight };
    RECT dr = { (LONG)x, (LONG)y, (LONG)x + (sr.right - sr.left), (LONG)y + (sr.bottom - sr.top) };
    DWORD flags = DDBLT_WAIT;
    if (trans & DDBLTFAST_SRCCOLORKEY) flags |= DDBLT_KEYSRC;
    if (trans & DDBLTFAST_DESTCOLORKEY) flags |= DDBLT_KEYDEST;
    return BltCore(&dr, src, &sr, flags, NULL);
}

DDrawSurface *DDrawSurface::FindFlipChainNext()
{
    for (UINT i = 0; i < m_attached_count; ++i)
    {
        if (m_attached[i]->m_desc.ddsCaps.dwCaps & (DDSCAPS_BACKBUFFER | DDSCAPS_FLIP))
            return m_attached[i];
    }
    return NULL;
}

HRESULT DDrawSurface::FlipCore(DDrawSurface *override_target, DWORD)
{
    if (!(m_desc.ddsCaps.dwCaps & DDSCAPS_FLIP)) return DDERR_NOTFLIPPABLE;
    DDrawSurface *chain[8];
    UINT n = 0;
    chain[n++] = this;
    if (override_target)
    {
        chain[n++] = override_target;
    }
    else
    {
        DDrawSurface *cur = FindFlipChainNext();
        while (cur && cur != this && n < 8)
        {
            chain[n++] = cur;
            cur = cur->FindFlipChainNext();
        }
    }
    if (n < 2) return DDERR_NOTFLIPPABLE;

    uint8_t *front_pix = chain[0]->m_pixels;
    UINT front_pitch = chain[0]->m_pitch;
    for (UINT i = 0; i + 1 < n; ++i)
    {
        chain[i]->m_pixels = chain[i + 1]->m_pixels;
        chain[i]->m_pitch = chain[i + 1]->m_pitch;
        chain[i]->m_desc.lPitch = (LONG)chain[i]->m_pitch;
        ++chain[i]->m_uniqueness;
    }
    chain[n - 1]->m_pixels = front_pix;
    chain[n - 1]->m_pitch = front_pitch;
    chain[n - 1]->m_desc.lPitch = (LONG)front_pitch;
    ++chain[n - 1]->m_uniqueness;

    PresentPrimary(NULL);
    return DD_OK;
}

HRESULT DDrawSurface::GetCapsCore(DDSCAPS2 *caps)
{
    if (!caps) return DDERR_INVALIDPARAMS;
    *caps = m_desc.ddsCaps;
    return DD_OK;
}

HRESULT DDrawSurface::GetClipperCore(LPDIRECTDRAWCLIPPER *out)
{
    if (!out) return DDERR_INVALIDPARAMS;
    if (!m_clipper) { *out = NULL; return DDERR_NOCLIPPERATTACHED; }
    m_clipper->AddRef();
    *out = m_clipper;
    return DD_OK;
}

HRESULT DDrawSurface::SetClipperCore(LPDIRECTDRAWCLIPPER clipper)
{
    if (m_clipper) { m_clipper->Release(); m_clipper = NULL; }
    if (clipper)
    {
        clipper->AddRef();
        m_clipper = static_cast<DDrawClipper *>(clipper);
    }
    return DD_OK;
}

HRESULT DDrawSurface::GetColorKeyCore(DWORD flags, LPDDCOLORKEY out)
{
    if (!out) return DDERR_INVALIDPARAMS;
    if (flags == DDCKEY_SRCBLT && (m_ck_flags & DDCKEY_SRCBLT)) { *out = m_ck_src_blt; return DD_OK; }
    if (flags == DDCKEY_DESTBLT && (m_ck_flags & DDCKEY_DESTBLT)) { *out = m_ck_dst_blt; return DD_OK; }
    if (flags == DDCKEY_SRCOVERLAY && (m_ck_flags & DDCKEY_SRCOVERLAY)) { *out = m_ck_src_ovr; return DD_OK; }
    if (flags == DDCKEY_DESTOVERLAY && (m_ck_flags & DDCKEY_DESTOVERLAY)) { *out = m_ck_dst_ovr; return DD_OK; }
    return DDERR_NOCOLORKEY;
}

HRESULT DDrawSurface::SetColorKeyCore(DWORD flags, LPDDCOLORKEY ck)
{
    DWORD target = flags & (DDCKEY_SRCBLT | DDCKEY_DESTBLT | DDCKEY_SRCOVERLAY | DDCKEY_DESTOVERLAY);
    if (!target) return DDERR_INVALIDPARAMS;
    if (!ck) { m_ck_flags &= ~target; return DD_OK; }
    if (target & DDCKEY_SRCBLT) { m_ck_src_blt = *ck; m_ck_flags |= DDCKEY_SRCBLT; }
    if (target & DDCKEY_DESTBLT) { m_ck_dst_blt = *ck; m_ck_flags |= DDCKEY_DESTBLT; }
    if (target & DDCKEY_SRCOVERLAY) { m_ck_src_ovr = *ck; m_ck_flags |= DDCKEY_SRCOVERLAY; }
    if (target & DDCKEY_DESTOVERLAY) { m_ck_dst_ovr = *ck; m_ck_flags |= DDCKEY_DESTOVERLAY; }
    return DD_OK;
}

HRESULT DDrawSurface::GetDCCore(HDC *out)
{
    if (!out) return DDERR_INVALIDPARAMS;
    if (m_dc) return DDERR_DCALREADYCREATED;
    if (m_locked) return DDERR_SURFACEBUSY;

    struct { BITMAPINFOHEADER bmiHeader; RGBQUAD bmiColors[256]; } bmi;
    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = (LONG)m_desc.dwWidth;
    bmi.bmiHeader.biHeight = -(LONG)m_desc.dwHeight;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    HDC mem = CreateCompatibleDC(NULL);
    if (!mem) return E_OUTOFMEMORY;
    void *bits = NULL;
    HBITMAP dib = CreateDIBSection(mem, (BITMAPINFO *)&bmi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!dib || !bits)
    {
        DeleteDC(mem);
        return E_OUTOFMEMORY;
    }

    UINT src_bpp = (m_desc.ddpfPixelFormat.dwRGBBitCount + 7u) / 8u;
    if (src_bpp == 0) src_bpp = 4;
    for (UINT y = 0; y < m_desc.dwHeight; ++y)
    {
        const uint8_t *srow = m_pixels + (size_t)y * m_pitch;
        uint32_t *drow = (uint32_t *)bits + (size_t)y * m_desc.dwWidth;
        for (UINT x = 0; x < m_desc.dwWidth; ++x)
            drow[x] = DDrawPixelToBGRA(ReadRawPixel(srow, x, src_bpp), m_desc.ddpfPixelFormat, m_palette);
    }

    m_old_bmp = SelectObject(mem, dib);
    m_dc = mem;
    m_dib = dib;
    m_dib_bits = bits;
    DDrawRegisterSurfaceDC(m_dc, this);
    *out = m_dc;
    return DD_OK;
}

HRESULT DDrawSurface::ReleaseDCCore(HDC hdc)
{
    if (!m_dc || hdc != m_dc) return DDERR_INVALIDPARAMS;
    GdiFlush();
    UINT dst_bpp = (m_desc.ddpfPixelFormat.dwRGBBitCount + 7u) / 8u;
    if (dst_bpp == 0) dst_bpp = 4;
    if (m_dib_bits && m_pixels)
    {
        for (UINT y = 0; y < m_desc.dwHeight; ++y)
        {
            const uint32_t *srow = (const uint32_t *)m_dib_bits + (size_t)y * m_desc.dwWidth;
            uint8_t *drow = m_pixels + (size_t)y * m_pitch;
            for (UINT x = 0; x < m_desc.dwWidth; ++x)
                WriteRawPixel(drow, x, dst_bpp, DDrawBGRAToPixel(srow[x], m_desc.ddpfPixelFormat));
        }
    }
    DDrawUnregisterSurfaceDC(m_dc);
    SelectObject(m_dc, m_old_bmp);
    DeleteObject(m_dib);
    DeleteDC(m_dc);
    m_dc = NULL;
    m_dib = NULL;
    m_dib_bits = NULL;
    m_old_bmp = NULL;
    ++m_uniqueness;
    if (IsPrimary()) PresentPrimary(NULL);
    return DD_OK;
}

HRESULT DDrawSurface::GetPaletteCore(LPDIRECTDRAWPALETTE *out)
{
    if (!out) return DDERR_INVALIDPARAMS;
    if (!m_palette) { *out = NULL; return DDERR_NOPALETTEATTACHED; }
    m_palette->AddRef();
    *out = m_palette;
    return DD_OK;
}

HRESULT DDrawSurface::SetPaletteCore(LPDIRECTDRAWPALETTE pal)
{
    if (m_palette) { m_palette->Release(); m_palette = NULL; }
    if (pal)
    {
        pal->AddRef();
        m_palette = static_cast<DDrawPalette *>(pal);
    }
    if (IsPrimary()) PresentPrimary(NULL);
    return DD_OK;
}

HRESULT DDrawSurface::GetPixelFormatCore(LPDDPIXELFORMAT out)
{
    if (!out || out->dwSize != sizeof(DDPIXELFORMAT)) return DDERR_INVALIDPARAMS;
    *out = m_desc.ddpfPixelFormat;
    return DD_OK;
}

HRESULT DDrawSurface::GetSurfaceDescCore(DDSURFACEDESC2 *out)
{
    if (!out || out->dwSize != sizeof(DDSURFACEDESC2)) return DDERR_INVALIDPARAMS;
    *out = m_desc;
    out->lpSurface = NULL;
    out->dwFlags &= ~DDSD_LPSURFACE;
    return DD_OK;
}

HRESULT DDrawSurface::LockCore(LPRECT rect, DDSURFACEDESC2 *desc, DWORD, HANDLE)
{
    if (!desc || desc->dwSize != sizeof(DDSURFACEDESC2)) return DDERR_INVALIDPARAMS;
    if (m_locked || m_dc) return DDERR_SURFACEBUSY;
    if (!m_pixels) return DDERR_SURFACELOST;

    UINT bpp = (m_desc.ddpfPixelFormat.dwRGBBitCount + 7u) / 8u;
    if (bpp == 0) bpp = 4;
    LONG lx = 0, ly = 0;
    if (rect)
    {
        if (rect->left < 0 || rect->top < 0 || rect->right > (LONG)m_desc.dwWidth ||
            rect->bottom > (LONG)m_desc.dwHeight || rect->left >= rect->right || rect->top >= rect->bottom)
            return DDERR_INVALIDRECT;
        lx = rect->left;
        ly = rect->top;
        m_lock_rect = *rect;
        m_lock_has_rect = true;
    }
    else
    {
        m_lock_has_rect = false;
    }

    m_locked = true;
    *desc = m_desc;
    desc->lPitch = (LONG)m_pitch;
    desc->lpSurface = m_pixels + (size_t)ly * m_pitch + (size_t)lx * bpp;
    desc->dwFlags |= DDSD_PITCH | DDSD_LPSURFACE;
    return DD_OK;
}

HRESULT DDrawSurface::UnlockCore(const RECT *rect)
{
    if (!m_locked) return DDERR_NOTLOCKED;
    m_locked = false;
    ++m_uniqueness;
    if (IsPrimary())
    {
        if (rect) PresentPrimary(rect);
        else if (m_lock_has_rect) PresentPrimary(&m_lock_rect);
        else PresentPrimary(NULL);
    }
    return DD_OK;
}

HRESULT DDrawSurface::RestoreCore()
{
    return DD_OK;
}

HRESULT DDrawSurface::GetDDInterfaceCore(LPVOID *out)
{
    if (!out) return DDERR_INVALIDPARAMS;
    if (!m_owner) { *out = NULL; return DDERR_GENERIC; }
    m_owner->AddRefCore();
    *out = m_owner->AsV1();
    return DD_OK;
}

HRESULT DDrawSurface::SetSurfaceDescCore(const DDSURFACEDESC2 *desc, DWORD flags)
{
    if (!desc || flags != 0) return DDERR_INVALIDPARAMS;
    if (desc->dwFlags & DDSD_LPSURFACE)
    {
        if (m_owns_pixels) { free(m_pixels); m_owns_pixels = false; }
        m_pixels = (uint8_t *)desc->lpSurface;
        if (desc->dwFlags & DDSD_PITCH) m_pitch = (UINT)desc->lPitch;
        m_desc.lPitch = (LONG)m_pitch;
    }
    return DD_OK;
}

void DDrawSurface::SyncGdiWindowRect(HWND hwnd, const RECT *client_dirty)
{
    if (!hwnd || !IsWindow(hwnd) || !m_pixels) return;
    RECT crc;
    if (!GetClientRect(hwnd, &crc)) return;
    POINT origin = { 0, 0 };
    ClientToScreen(hwnd, &origin);

    RECT cr = client_dirty ? *client_dirty : crc;
    if (cr.left < 0) cr.left = 0;
    if (cr.top < 0) cr.top = 0;
    if (cr.right > crc.right) cr.right = crc.right;
    if (cr.bottom > crc.bottom) cr.bottom = crc.bottom;
    if (cr.left >= cr.right || cr.top >= cr.bottom) return;

    LONG w = cr.right - cr.left;
    LONG h = cr.bottom - cr.top;
    uint32_t *tmp = (uint32_t *)malloc((size_t)w * (size_t)h * 4);
    if (!tmp) return;

    UINT src_bpp = (m_desc.ddpfPixelFormat.dwRGBBitCount + 7u) / 8u;
    if (src_bpp == 0) src_bpp = 4;
    for (LONG y = 0; y < h; ++y)
    {
        LONG sy = origin.y + cr.top + y;
        uint32_t *drow = tmp + (size_t)y * (size_t)w;
        if (sy < 0 || sy >= (LONG)m_desc.dwHeight) { memset(drow, 0, (size_t)w * 4); continue; }
        const uint8_t *srow = m_pixels + (size_t)sy * m_pitch;
        for (LONG x = 0; x < w; ++x)
        {
            LONG sx = origin.x + cr.left + x;
            if (sx < 0 || sx >= (LONG)m_desc.dwWidth) { drow[x] = 0; continue; }
            drow[x] = DDrawPixelToBGRA(ReadRawPixel(srow, (UINT)sx, src_bpp), m_desc.ddpfPixelFormat, m_palette);
        }
    }

    BITMAPINFO bmi = {};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    HDC hdc = GetDC(hwnd);
    if (hdc)
    {
        SetDIBitsToDevice(hdc, cr.left, cr.top, (DWORD)w, (DWORD)h, 0, 0, 0, (UINT)h, tmp, &bmi, DIB_RGB_COLORS);
        ReleaseDC(hwnd, hdc);
    }
    free(tmp);
}

void DDrawSurface::PresentPrimary(const RECT *dirty_screen_rect)
{
    if (!m_owner || !m_pixels) return;
    HWND target = m_clipper ? m_clipper->GetBoundHWnd() : m_owner->CoopHWnd();
    if (!target || !IsWindow(target)) return;

    bool is_fullscreen = (m_owner->CoopFlags() & DDSCL_FULLSCREEN) != 0;
    RECT src_rc = { 0, 0, (LONG)m_desc.dwWidth, (LONG)m_desc.dwHeight };
    RECT client_dirty = {};
    const RECT *p_client_dirty = NULL;

    if (!is_fullscreen && m_clipper && m_clipper->GetBoundHWnd())
    {
        RECT crc;
        if (GetClientRect(target, &crc))
        {
            POINT pt = { 0, 0 };
            ClientToScreen(target, &pt);
            src_rc.left = pt.x;
            src_rc.top = pt.y;
            src_rc.right = pt.x + (crc.right - crc.left);
            src_rc.bottom = pt.y + (crc.bottom - crc.top);
            if (src_rc.left < 0) src_rc.left = 0;
            if (src_rc.top < 0) src_rc.top = 0;
            if (src_rc.right > (LONG)m_desc.dwWidth) src_rc.right = (LONG)m_desc.dwWidth;
            if (src_rc.bottom > (LONG)m_desc.dwHeight) src_rc.bottom = (LONG)m_desc.dwHeight;

            if (dirty_screen_rect)
            {
                client_dirty.left = dirty_screen_rect->left - pt.x;
                client_dirty.top = dirty_screen_rect->top - pt.y;
                client_dirty.right = dirty_screen_rect->right - pt.x;
                client_dirty.bottom = dirty_screen_rect->bottom - pt.y;
                p_client_dirty = &client_dirty;
            }
        }
    }

    if (m_owner->Presenter().EnsureDevice(m_owner->Adapter()))
    {
        m_owner->Presenter().PresentSurface(target, m_pixels, m_desc.dwWidth, m_desc.dwHeight,
                                            m_pitch, m_desc.ddpfPixelFormat, m_palette,
                                            &src_rc, NULL);
    }

    if (!is_fullscreen)
        SyncGdiWindowRect(target, p_client_dirty);
}

/* ========================= IDirectDrawSurface* Wrapper Methods ========================= */

STDMETHODIMP DDrawSurface::V1::AddAttachedSurface(LPDIRECTDRAWSURFACE s) { return p->AddAttachedSurfaceCore(FromIUnknown(s)); }
STDMETHODIMP DDrawSurface::V1::Blt(LPRECT d, LPDIRECTDRAWSURFACE s, LPRECT sr, DWORD f, LPDDBLTFX fx) { return p->BltCore(d, FromIUnknown(s), sr, f, fx); }
STDMETHODIMP DDrawSurface::V1::BltFast(DWORD x, DWORD y, LPDIRECTDRAWSURFACE s, LPRECT sr, DWORD t) { return p->BltFastCore(x, y, FromIUnknown(s), sr, t); }
STDMETHODIMP DDrawSurface::V1::DeleteAttachedSurface(DWORD f, LPDIRECTDRAWSURFACE s) { return p->DeleteAttachedSurfaceCore(f, FromIUnknown(s)); }
STDMETHODIMP DDrawSurface::V1::Flip(LPDIRECTDRAWSURFACE s, DWORD f) { return p->FlipCore(FromIUnknown(s), f); }
STDMETHODIMP DDrawSurface::V1::GetAttachedSurface(LPDDSCAPS c, LPDIRECTDRAWSURFACE *o)
{
    if (!c || !o) return DDERR_INVALIDPARAMS;
    DDSCAPS2 c2 = {}; c2.dwCaps = c->dwCaps;
    DDrawSurface *out = NULL;
    HRESULT hr = p->GetAttachedSurfaceCore(&c2, &out);
    *o = SUCCEEDED(hr) ? out->AsV1() : NULL;
    return hr;
}
STDMETHODIMP DDrawSurface::V1::GetCaps(LPDDSCAPS c)
{
    if (!c) return DDERR_INVALIDPARAMS;
    c->dwCaps = p->m_desc.ddsCaps.dwCaps;
    return DD_OK;
}
STDMETHODIMP DDrawSurface::V1::GetSurfaceDesc(LPDDSURFACEDESC o)
{
    if (!o || o->dwSize != sizeof(DDSURFACEDESC)) return DDERR_INVALIDPARAMS;
    DDSURFACEDESC2 d2 = {}; d2.dwSize = sizeof(d2);
    HRESULT hr = p->GetSurfaceDescCore(&d2);
    if (SUCCEEDED(hr)) DDrawDesc2ToDesc1(&d2, o);
    return hr;
}
STDMETHODIMP DDrawSurface::V1::Lock(LPRECT r, LPDDSURFACEDESC d, DWORD f, HANDLE e)
{
    if (!d || d->dwSize != sizeof(DDSURFACEDESC)) return DDERR_INVALIDPARAMS;
    DDSURFACEDESC2 d2 = {}; d2.dwSize = sizeof(d2);
    HRESULT hr = p->LockCore(r, &d2, f, e);
    if (SUCCEEDED(hr)) DDrawDesc2ToDesc1(&d2, d);
    return hr;
}

STDMETHODIMP DDrawSurface::V2::AddAttachedSurface(LPDIRECTDRAWSURFACE2 s) { return p->AddAttachedSurfaceCore(FromIUnknown(s)); }
STDMETHODIMP DDrawSurface::V2::Blt(LPRECT d, LPDIRECTDRAWSURFACE2 s, LPRECT sr, DWORD f, LPDDBLTFX fx) { return p->BltCore(d, FromIUnknown(s), sr, f, fx); }
STDMETHODIMP DDrawSurface::V2::BltFast(DWORD x, DWORD y, LPDIRECTDRAWSURFACE2 s, LPRECT sr, DWORD t) { return p->BltFastCore(x, y, FromIUnknown(s), sr, t); }
STDMETHODIMP DDrawSurface::V2::DeleteAttachedSurface(DWORD f, LPDIRECTDRAWSURFACE2 s) { return p->DeleteAttachedSurfaceCore(f, FromIUnknown(s)); }
STDMETHODIMP DDrawSurface::V2::Flip(LPDIRECTDRAWSURFACE2 s, DWORD f) { return p->FlipCore(FromIUnknown(s), f); }
STDMETHODIMP DDrawSurface::V2::GetAttachedSurface(LPDDSCAPS c, LPDIRECTDRAWSURFACE2 *o)
{
    if (!c || !o) return DDERR_INVALIDPARAMS;
    DDSCAPS2 c2 = {}; c2.dwCaps = c->dwCaps;
    DDrawSurface *out = NULL;
    HRESULT hr = p->GetAttachedSurfaceCore(&c2, &out);
    *o = SUCCEEDED(hr) ? out->AsV2() : NULL;
    return hr;
}
STDMETHODIMP DDrawSurface::V2::GetCaps(LPDDSCAPS c) { return p->m_v1.GetCaps(c); }
STDMETHODIMP DDrawSurface::V2::GetSurfaceDesc(LPDDSURFACEDESC o) { return p->m_v1.GetSurfaceDesc(o); }
STDMETHODIMP DDrawSurface::V2::Lock(LPRECT r, LPDDSURFACEDESC d, DWORD f, HANDLE e) { return p->m_v1.Lock(r, d, f, e); }

STDMETHODIMP DDrawSurface::V3::AddAttachedSurface(LPDIRECTDRAWSURFACE3 s) { return p->AddAttachedSurfaceCore(FromIUnknown(s)); }
STDMETHODIMP DDrawSurface::V3::Blt(LPRECT d, LPDIRECTDRAWSURFACE3 s, LPRECT sr, DWORD f, LPDDBLTFX fx) { return p->BltCore(d, FromIUnknown(s), sr, f, fx); }
STDMETHODIMP DDrawSurface::V3::BltFast(DWORD x, DWORD y, LPDIRECTDRAWSURFACE3 s, LPRECT sr, DWORD t) { return p->BltFastCore(x, y, FromIUnknown(s), sr, t); }
STDMETHODIMP DDrawSurface::V3::DeleteAttachedSurface(DWORD f, LPDIRECTDRAWSURFACE3 s) { return p->DeleteAttachedSurfaceCore(f, FromIUnknown(s)); }
STDMETHODIMP DDrawSurface::V3::Flip(LPDIRECTDRAWSURFACE3 s, DWORD f) { return p->FlipCore(FromIUnknown(s), f); }
STDMETHODIMP DDrawSurface::V3::GetAttachedSurface(LPDDSCAPS c, LPDIRECTDRAWSURFACE3 *o)
{
    if (!c || !o) return DDERR_INVALIDPARAMS;
    DDSCAPS2 c2 = {}; c2.dwCaps = c->dwCaps;
    DDrawSurface *out = NULL;
    HRESULT hr = p->GetAttachedSurfaceCore(&c2, &out);
    *o = SUCCEEDED(hr) ? out->AsV3() : NULL;
    return hr;
}
STDMETHODIMP DDrawSurface::V3::GetCaps(LPDDSCAPS c) { return p->m_v1.GetCaps(c); }
STDMETHODIMP DDrawSurface::V3::GetSurfaceDesc(LPDDSURFACEDESC o) { return p->m_v1.GetSurfaceDesc(o); }
STDMETHODIMP DDrawSurface::V3::Lock(LPRECT r, LPDDSURFACEDESC d, DWORD f, HANDLE e) { return p->m_v1.Lock(r, d, f, e); }
STDMETHODIMP DDrawSurface::V3::SetSurfaceDesc(LPDDSURFACEDESC d, DWORD f)
{
    if (!d) return DDERR_INVALIDPARAMS;
    DDSURFACEDESC2 d2;
    DDrawDesc1ToDesc2(d, &d2);
    return p->SetSurfaceDescCore(&d2, f);
}

STDMETHODIMP DDrawSurface::V4::AddAttachedSurface(LPDIRECTDRAWSURFACE4 s) { return p->AddAttachedSurfaceCore(FromIUnknown(s)); }
STDMETHODIMP DDrawSurface::V4::Blt(LPRECT d, LPDIRECTDRAWSURFACE4 s, LPRECT sr, DWORD f, LPDDBLTFX fx) { return p->BltCore(d, FromIUnknown(s), sr, f, fx); }
STDMETHODIMP DDrawSurface::V4::BltFast(DWORD x, DWORD y, LPDIRECTDRAWSURFACE4 s, LPRECT sr, DWORD t) { return p->BltFastCore(x, y, FromIUnknown(s), sr, t); }
STDMETHODIMP DDrawSurface::V4::DeleteAttachedSurface(DWORD f, LPDIRECTDRAWSURFACE4 s) { return p->DeleteAttachedSurfaceCore(f, FromIUnknown(s)); }
STDMETHODIMP DDrawSurface::V4::Flip(LPDIRECTDRAWSURFACE4 s, DWORD f) { return p->FlipCore(FromIUnknown(s), f); }
STDMETHODIMP DDrawSurface::V4::GetAttachedSurface(LPDDSCAPS2 c, LPDIRECTDRAWSURFACE4 *o)
{
    if (!c || !o) return DDERR_INVALIDPARAMS;
    DDrawSurface *out = NULL;
    HRESULT hr = p->GetAttachedSurfaceCore(c, &out);
    *o = SUCCEEDED(hr) ? out->AsV4() : NULL;
    return hr;
}

STDMETHODIMP DDrawSurface::V7::AddAttachedSurface(LPDIRECTDRAWSURFACE7 s) { return p->AddAttachedSurfaceCore(FromIUnknown(s)); }
STDMETHODIMP DDrawSurface::V7::Blt(LPRECT d, LPDIRECTDRAWSURFACE7 s, LPRECT sr, DWORD f, LPDDBLTFX fx) { return p->BltCore(d, FromIUnknown(s), sr, f, fx); }
STDMETHODIMP DDrawSurface::V7::BltFast(DWORD x, DWORD y, LPDIRECTDRAWSURFACE7 s, LPRECT sr, DWORD t) { return p->BltFastCore(x, y, FromIUnknown(s), sr, t); }
STDMETHODIMP DDrawSurface::V7::DeleteAttachedSurface(DWORD f, LPDIRECTDRAWSURFACE7 s) { return p->DeleteAttachedSurfaceCore(f, FromIUnknown(s)); }
STDMETHODIMP DDrawSurface::V7::Flip(LPDIRECTDRAWSURFACE7 s, DWORD f) { return p->FlipCore(FromIUnknown(s), f); }
STDMETHODIMP DDrawSurface::V7::GetAttachedSurface(LPDDSCAPS2 c, LPDIRECTDRAWSURFACE7 *o)
{
    if (!c || !o) return DDERR_INVALIDPARAMS;
    DDrawSurface *out = NULL;
    HRESULT hr = p->GetAttachedSurfaceCore(c, &out);
    *o = SUCCEEDED(hr) ? out->AsV7() : NULL;
    return hr;
}
