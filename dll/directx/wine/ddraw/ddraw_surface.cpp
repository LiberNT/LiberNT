/*
 * PROJECT:     LiberNT DirectDraw
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     IDirectDrawSurface* implementation (Lock/Unlock, 2D Blt/BltFast, Flip, GDI DC, D3D11 present)
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include "ddraw_private.h"
#include <d3dkmthk.h>

static const GUID IID_DDrawSurfaceInternal =
    { 0x9b8c7d6e, 0x5f40, 0x4123, { 0x9a, 0xbc, 0xde, 0xf0, 0x12, 0x34, 0x56, 0x78 } };

DDrawSurface::DDrawSurface(DDrawInstance *owner, const DDSURFACEDESC2 &desc, DDrawFace version, DDrawSurface *root)
    : m_ref(1), m_version(version == DDRAW_FACE_V2 || version == DDRAW_FACE_V3 ? DDRAW_FACE_V1 : version),
      m_creator(version), m_implicit(root != NULL), m_owner(owner), m_desc(desc),
      m_pixels(NULL), m_owns_pixels(true), m_pitch(0), m_locked(false), m_lock_has_rect(false),
      m_dc(NULL), m_dib(NULL),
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
    m_gamma.p = this;
    m_texture1.p = this;
    m_texture2.p = this;
    m_owner->AddRefCore();
    m_owner->RegisterSurface(this);
    InterlockedIncrement(&g_ddraw_module_refs);
}

DDrawSurface::~DDrawSurface()
{
    if (m_device1) LegacyDestroyAggregated(m_device1);
    if (m_texture_handle) LegacyFreeHandle(m_texture_handle);
    if (m_dc) ReleaseDCCore(m_dc);
    if (m_saved_ramp) SetGammaRampCore(0, m_saved_ramp);
    delete m_saved_ramp;
    ReleaseGpu();
    while (m_flip_next && m_flip_head == this) UnlinkFlip(m_flip_next);
    while (m_attached_count) DropAttachment(m_attached_count - 1);
    free(m_attached);
    if (m_clipper) m_clipper->Release();
    if (m_palette) m_palette->DetachFrom(this);
    if (m_owns_pixels) free(m_pixels);
    DDrawChargeVideoMemory(-(LONG)m_video_bytes);
    m_owner->UnregisterSurface(this);
    if (m_desc.ddsCaps.dwCaps & DDSCAPS_PRIMARYSURFACE) m_owner->PrimaryGone();
    m_owner->ReleaseCore();
    InterlockedDecrement(&g_ddraw_module_refs);
}

bool DDrawSurface::AllocateBuffer()
{
    const DDPIXELFORMAT &pf = m_desc.ddpfPixelFormat;
    const UINT block = DDrawBlockBytes(pf), row = DDrawRowBytes(pf, m_desc.dwWidth);
    const size_t rows = DDrawRowCount(pf, m_desc.dwHeight);
    const bool user = (m_desc.dwFlags & DDSD_LPSURFACE) && m_desc.lpSurface;
    const LONG asked = m_desc.lPitch;

    m_desc.dwFlags &= ~(DDSD_PITCH | DDSD_LINEARSIZE | DDSD_LPSURFACE);
    /* 32-bit Windows aligns system memory to 8 bytes as well, 64-bit Windows to 4 */
    const UINT align = sizeof(void *) == 8 && (m_desc.ddsCaps.dwCaps & DDSCAPS_SYSTEMMEMORY) ? 4 : 8;
    m_pitch = block ? row : (row + align - 1) & ~(align - 1);
    if (user && !block) m_pitch = (UINT)asked;
    if (user)
    {
        m_pixels = (uint8_t *)m_desc.lpSurface;
        m_owns_pixels = false;
    }
    else
    {
        m_pixels = (uint8_t *)calloc(m_pitch, rows);
        if (!m_pixels) return false;
        m_owns_pixels = true;
        if (m_desc.ddsCaps.dwCaps & DDSCAPS_VIDEOMEMORY)
        {
            m_video_bytes = (DWORD)(m_pitch * rows);
            DDrawChargeVideoMemory((LONG)m_video_bytes);
        }
    }
    if (block)
    {
        m_desc.dwLinearSize = user ? ~0u : (DWORD)(m_pitch * rows);
        m_desc.dwFlags |= DDSD_LINEARSIZE;
    }
    else
    {
        m_desc.lPitch = (LONG)m_pitch;
        m_desc.dwFlags |= DDSD_PITCH;
    }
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

ULONG DDrawSurface::AddRefFace(DDrawFace face)
{
    bool first;
    ULONG count = m_faces.Add(face, &first);
    if (first)
    {
        AddRefCore();
        if (HoldsOwner()) m_owner->AddRefFace(m_version);
    }
    return count;
}

ULONG DDrawSurface::ReleaseFace(DDrawFace face)
{
    bool last;
    ULONG count = m_faces.Drop(face, &last);
    if (last)
    {
        DDrawInstance *owner = HoldsOwner() ? m_owner : NULL;
        DDrawFace version = m_version;
        if (owner) owner->AddRefCore();
        ReleaseCore();
        if (owner)
        {
            owner->ReleaseFace(version);
            owner->ReleaseCore();
        }
    }
    return count;
}

IUnknown *DDrawSurface::Face(DDrawFace face)
{
    switch (face)
    {
        case DDRAW_FACE_V2: return AsV2();
        case DDRAW_FACE_V3: return AsV3();
        case DDRAW_FACE_V4: return AsV4();
        case DDRAW_FACE_V7: return AsV7();
        case DDRAW_FACE_GAMMA: return &m_gamma;
        default: return AsV1();
    }
}

IUnknown *DDrawSurface::Publish(DDrawFace face)
{
    AddRefFace(face);
    ReleaseCore();
    return Face(face);
}

HRESULT DDrawSurface::QueryInterfaceCore(REFIID riid, LPVOID *ppv)
{
    if (!ppv || DDrawIsNullIid(riid)) return DDERR_INVALIDPARAMS;
    if (IsEqualGUID(riid, IID_DDrawSurfaceInternal))
    {
        *ppv = this;
        return S_OK;
    }

    DDrawFace face = DDRAW_FACE_V1;
    *ppv = NULL;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirectDrawSurface)) *ppv = AsV1();
    else if (IsEqualGUID(riid, IID_IDirectDrawSurface2)) { *ppv = AsV2(); face = DDRAW_FACE_V2; }
    else if (IsEqualGUID(riid, IID_IDirectDrawSurface3)) { *ppv = AsV3(); face = DDRAW_FACE_V3; }
    else if (IsEqualGUID(riid, IID_IDirectDrawSurface4)) { *ppv = AsV4(); face = DDRAW_FACE_V4; }
    else if (IsEqualGUID(riid, IID_IDirectDrawSurface7)) { *ppv = AsV7(); face = DDRAW_FACE_V7; }
    else if (IsEqualGUID(riid, IID_IDirectDrawGammaControl)) { *ppv = &m_gamma; face = DDRAW_FACE_GAMMA; }
    else if (IsEqualGUID(riid, IID_IDirectDrawColorControl) || m_version == DDRAW_FACE_V7) return E_NOINTERFACE;
    else if (IsEqualGUID(riid, IID_IDirect3DTexture)) { *ppv = AsTexture1(); face = m_version; }
    else if (IsEqualGUID(riid, IID_IDirect3DTexture2)) { *ppv = AsTexture2(); face = m_version; }
    else if (IsEqualGUID(riid, IID_IDirect3DHALDevice) || IsEqualGUID(riid, IID_IDirect3DRGBDevice) ||
             IsEqualGUID(riid, IID_IDirect3DRampDevice) || IsEqualGUID(riid, IID_IDirect3DMMXDevice) ||
             IsEqualGUID(riid, IID_IDirect3DRefDevice) || IsEqualGUID(riid, IID_IDirect3DNullDevice))
        return LegacyCreateAggregated(this, riid, &m_device1, ppv);
    else return E_INVALIDARG;
    AddRefFace(face);
    return S_OK;
}

HRESULT DDrawSurface::GetGammaRampCore(DWORD flags, LPDDGAMMARAMP ramp)
{
    if (!ramp) return DDERR_INVALIDPARAMS;
    if (flags || !IsPrimary()) return DDERR_UNSUPPORTED;
    HDC screen = GetDC(NULL);
    BOOL done = screen && GetDeviceGammaRamp(screen, ramp);
    if (screen) ReleaseDC(NULL, screen);
    return done ? DD_OK : DDERR_UNSUPPORTED;
}

HRESULT DDrawSurface::SetGammaRampCore(DWORD flags, LPDDGAMMARAMP ramp)
{
    if (!ramp) return DDERR_INVALIDPARAMS;
    if (flags || !IsPrimary()) return DDERR_UNSUPPORTED;
    if (!m_saved_ramp)
    {
        m_saved_ramp = new (std::nothrow) DDGAMMARAMP;
        if (!m_saved_ramp) return E_OUTOFMEMORY;
        HRESULT hr = GetGammaRampCore(0, m_saved_ramp);
        if (FAILED(hr))
        {
            delete m_saved_ramp;
            m_saved_ramp = NULL;
            return hr;
        }
    }
    HDC screen = GetDC(NULL);
    BOOL done = screen && SetDeviceGammaRamp(screen, ramp);
    if (screen) ReleaseDC(NULL, screen);
    return done ? DD_OK : DDERR_UNSUPPORTED;
}

DDrawSurface *DDrawSurface::FromIUnknown(IUnknown *unk)
{
    if (!unk) return NULL;
    void *ptr = NULL;
    if (SUCCEEDED(unk->QueryInterface(IID_DDrawSurfaceInternal, &ptr)))
        return (DDrawSurface *)ptr;
    return NULL;
}

HRESULT DDrawSurface::Attach(DDrawSurface *child, IUnknown *face)
{
    if (m_attached_count == m_attached_cap)
    {
        UINT nc = m_attached_cap ? m_attached_cap * 2 : 4;
        DDrawAttachment *na = (DDrawAttachment *)realloc(m_attached, nc * sizeof(DDrawAttachment));
        if (!na) return E_OUTOFMEMORY;
        m_attached = na;
        m_attached_cap = nc;
    }
    face->AddRef();
    if (child->m_implicit) child->m_attached_to = this;
    m_attached[m_attached_count++] = { child, face };
    return DD_OK;
}

HRESULT DDrawSurface::AttachChild(DDrawSurface *child) { return Attach(child, child->Face(child->m_version)); }

void DDrawSurface::DropAttachment(UINT index)
{
    DDrawAttachment gone = m_attached[index];
    for (UINT i = index + 1; i < m_attached_count; ++i) m_attached[i - 1] = m_attached[i];
    --m_attached_count;
    if (gone.surface->m_attached_to == this) gone.surface->m_attached_to = NULL;
    gone.face->Release();
}

void DDrawSurface::UpdateFlipCaps()
{
    DDrawSurface *front = m_flip_head, *member = m_flip_head;
    do
    {
        const DWORD caps = member->m_desc.ddsCaps.dwCaps;
        if ((caps & DDSCAPS_PRIMARYSURFACE) || ((caps & DDSCAPS_FRONTBUFFER) && !front->IsPrimary())) front = member;
        member->m_desc.ddsCaps.dwCaps = (caps & ~DDSCAPS_BACKBUFFER) | DDSCAPS_FLIP | member->m_flip_restore;
        member = member->m_flip_next;
    }
    while (member != m_flip_head);
    front->m_desc.ddsCaps.dwCaps |= DDSCAPS_FRONTBUFFER;
    if (front->m_desc.dwFlags & DDSD_BACKBUFFERCOUNT)
    {
        front->m_desc.dwBackBufferCount = 0;
        for (member = front->m_flip_next; member != front; member = member->m_flip_next) ++front->m_desc.dwBackBufferCount;
    }
    front->m_flip_next->m_desc.ddsCaps.dwCaps |= DDSCAPS_BACKBUFFER;
}

void DDrawSurface::LinkFlip(DDrawSurface *other, IUnknown *face)
{
    if (!m_flip_next)
    {
        m_flip_next = m_flip_head = this;
        m_flip_restore = m_desc.ddsCaps.dwCaps & DDSCAPS_BACKBUFFER;
    }
    other->m_flip_restore = other->m_desc.ddsCaps.dwCaps & DDSCAPS_BACKBUFFER;
    other->m_flip_head = m_flip_head;
    other->m_flip_next = m_flip_next;
    other->m_flip_face = face ? face : other->Face(other->m_version);
    other->m_flip_face->AddRef();
    m_flip_next = other;
    UpdateFlipCaps();
}

void DDrawSurface::LeaveFlip()
{
    m_desc.ddsCaps.dwCaps &= ~(DDSCAPS_FLIP | DDSCAPS_FRONTBUFFER | DDSCAPS_BACKBUFFER);
    m_desc.ddsCaps.dwCaps |= m_flip_restore;
    m_flip_next = m_flip_head = NULL;
}

void DDrawSurface::UnlinkFlip(DDrawSurface *other)
{
    IUnknown *face = other->m_flip_face;
    m_flip_next = other->m_flip_next;
    other->LeaveFlip();
    other->m_flip_face = NULL;
    if (m_flip_next == this) LeaveFlip();
    else UpdateFlipCaps();
    face->Release();
}

static bool DDrawCanFlip(DWORD caps)
{
    return !(caps & (DDSCAPS_ZBUFFER | DDSCAPS_TEXTURE | DDSCAPS_OVERLAY));
}

HRESULT DDrawSurface::AddAttachedSurfaceCore(IUnknown *face, DDrawFace through)
{
    DDrawSurface *other = FromIUnknown(face);
    if (!other) return DDERR_INVALIDPARAMS;
    if (other == this) return DDERR_CANNOTATTACHSURFACE;
    DWORD caps = m_desc.ddsCaps.dwCaps, other_caps = other->m_desc.ddsCaps.dwCaps;
    const DWORD plain = DDSCAPS_PRIMARYSURFACE | DDSCAPS_OFFSCREENPLAIN;
    bool same_size = m_desc.dwWidth == other->m_desc.dwWidth && m_desc.dwHeight == other->m_desc.dwHeight;

    if (other_caps & DDSCAPS_ZBUFFER)
    {
        if (through != DDRAW_FACE_V7 && !(caps & (DDSCAPS_PRIMARYSURFACE | DDSCAPS_3DDEVICE)))
            return DDERR_CANNOTATTACHSURFACE;
        if (!same_size) return DDERR_CANNOTATTACHSURFACE;
    }
    else if (through == DDRAW_FACE_V7) return DDERR_CANNOTATTACHSURFACE;
    else if (m_version == DDRAW_FACE_V1 && DDrawCanFlip(caps) && DDrawCanFlip(other_caps))
    {
        if (m_flip_next == other || (other->m_flip_next == this && other->m_flip_head == other && !m_flip_head))
            return DDERR_SURFACEALREADYATTACHED;
        if (IsPrimary() && !(m_owner->CoopFlags() & DDSCL_EXCLUSIVE)) return DDERR_NOEXCLUSIVEMODE;
        if (!same_size || other->m_flip_next) return DDERR_CANNOTATTACHSURFACE;
        LinkFlip(other, face);
        return DD_OK;
    }
    else if (!(caps & plain) || !(other_caps & plain) || !same_size) return DDERR_CANNOTATTACHSURFACE;

    for (UINT i = 0; i < other->m_attached_count; ++i)
        if (other->m_attached[i].surface == this) return DDERR_SURFACEALREADYATTACHED;
    for (UINT i = 0; i < m_attached_count; ++i)
        if (m_attached[i].surface == other)
            return m_attached[i].face == face ? DDERR_SURFACEALREADYATTACHED : DDERR_CANNOTATTACHSURFACE;
    return Attach(other, face);
}

HRESULT DDrawSurface::DeleteAttachedSurfaceCore(DWORD flags, IUnknown *face)
{
    if (flags != 0) return DDERR_INVALIDPARAMS;
    if (!face)
    {
        for (UINT i = m_attached_count; i > 0; --i)
            if (!m_attached[i - 1].surface->m_implicit) DropAttachment(i - 1);
        return DD_OK;
    }

    DDrawSurface *other = FromIUnknown(face);
    if (!other) return DDERR_INVALIDPARAMS;
    if (m_version == DDRAW_FACE_V1 && DDrawCanFlip(m_desc.ddsCaps.dwCaps) && DDrawCanFlip(other->m_desc.ddsCaps.dwCaps))
    {
        if (m_flip_next != other) return DDERR_SURFACENOTATTACHED;
        if (other->m_implicit || other->m_flip_head == other) return DDERR_CANNOTDETACHSURFACE;
        UnlinkFlip(other);
        return DD_OK;
    }
    if (other->m_implicit) return DDERR_CANNOTDETACHSURFACE;
    for (UINT i = 0; i < m_attached_count; ++i)
    {
        if (m_attached[i].surface != other) continue;
        if (m_attached[i].face != face) break;
        DropAttachment(i);
        return DD_OK;
    }
    if (m_version != DDRAW_FACE_V7)
        for (UINT i = 0; i < other->m_attached_count; ++i)
            if (other->m_attached[i].surface == this) return DDERR_CANNOTDETACHSURFACE;
    return DDERR_SURFACENOTATTACHED;
}

DDrawSurface *DDrawSurface::FindAttached(const DDSCAPS2 *caps) const
{
    if (m_flip_next && (m_flip_next->m_desc.ddsCaps.dwCaps & caps->dwCaps) == caps->dwCaps) return m_flip_next;
    for (UINT i = 0; i < m_attached_count; ++i)
    {
        const DDSCAPS2 &have = m_attached[i].surface->m_desc.ddsCaps;
        if ((have.dwCaps & caps->dwCaps) == caps->dwCaps && (have.dwCaps2 & caps->dwCaps2) == caps->dwCaps2)
            return m_attached[i].surface;
    }
    return NULL;
}

DDrawSurface *DDrawSurface::NextLevel() const
{
    for (UINT i = 0; i < m_attached_count; ++i)
    {
        const DDSCAPS2 &have = m_attached[i].surface->m_desc.ddsCaps;
        if ((have.dwCaps & DDSCAPS_TEXTURE) && (have.dwCaps & DDSCAPS_MIPMAP) &&
            (!(have.dwCaps2 & DDSCAPS2_CUBEMAP) || (have.dwCaps2 & DDSCAPS2_MIPMAPSUBLEVEL)))
            return m_attached[i].surface;
    }
    return NULL;
}

DDrawSurface *DDrawSurface::CubeFace(UINT face)
{
    const DWORD wanted = DDSCAPS2_CUBEMAP_POSITIVEX << face;
    if (m_desc.ddsCaps.dwCaps2 & wanted) return this;
    for (UINT i = 0; i < m_attached_count; ++i)
        if (m_attached[i].surface->m_desc.ddsCaps.dwCaps2 & wanted) return m_attached[i].surface;
    return NULL;
}

HRESULT DDrawSurface::GetAttachedSurfaceCore(const DDSCAPS2 *caps, DDrawSurface **out, DDrawFace face)
{
    if (!caps || !out) return DDERR_INVALIDPARAMS;
    if (IsLost()) return DDERR_SURFACELOST;
    *out = FindAttached(caps);
    if (!*out) return DDERR_NOTFOUND;
    (*out)->AddRefFace(face);
    return DD_OK;
}

HRESULT DDrawSurface::EnumAttachedSurfacesCore(void *ctx, void *cb, int ver)
{
    if (!cb) return DDERR_INVALIDPARAMS;
    std::vector<DDrawSurface *> found;
    if (m_flip_next && m_flip_next != m_flip_head) found.push_back(m_flip_next);
    for (UINT i = m_attached_count; i > 0; --i)
        if (m_attached[i - 1].surface->m_implicit) found.push_back(m_attached[i - 1].surface);
    for (UINT i = 0; i < m_attached_count; ++i)
        if (!m_attached[i].surface->m_implicit) found.push_back(m_attached[i].surface);
    DDrawFace face = ver == 7 ? DDRAW_FACE_V7 : ver == 4 ? DDRAW_FACE_V4 : DDRAW_FACE_V1;
    for (DDrawSurface *s : found) s->AddRefCore();

    bool stopped = false;
    for (DDrawSurface *s : found)
    {
        if (!stopped)
        {
            s->AddRefFace(face);
            DDSURFACEDESC2 d2 = s->m_desc;
            HRESULT r = DDENUMRET_OK;
            if (ver == 7) r = ((LPDDENUMSURFACESCALLBACK7)cb)(s->AsV7(), &d2, ctx);
            else if (ver == 4) r = ((LPDDENUMSURFACESCALLBACK2)cb)(s->AsV4(), &d2, ctx);
            else
            {
                DDSURFACEDESC d1;
                DDrawDesc2ToDesc1(&d2, &d1);
                r = ((LPDDENUMSURFACESCALLBACK)cb)(s->AsV1(), &d1, ctx);
            }
            stopped = r == DDENUMRET_CANCEL;
        }
        s->ReleaseCore();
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

static inline bool MatchColorKey(DWORD val, const DDCOLORKEY &ck, DWORD mask)
{
    return (val & mask) >= (ck.dwColorSpaceLowValue & mask) && (val & mask) <= (ck.dwColorSpaceHighValue & mask);
}

bool DDrawSurface::HoldsRect(const RECT &rect, bool clipped) const
{
    if (rect.left >= rect.right || rect.top >= rect.bottom) return false;
    return clipped || (rect.left >= 0 && rect.top >= 0 && rect.right <= (LONG)m_desc.dwWidth &&
                       rect.bottom <= (LONG)m_desc.dwHeight);
}

static void DecodeBlocks(const DDPIXELFORMAT &pf, const uint8_t *pixels, UINT pitch, UINT width, UINT height,
                         std::vector<DWORD> *out)
{
    out->resize((size_t)width * height);
    for (UINT y = 0; y < height; y += 4)
        for (UINT x = 0; x < width; x += 4)
        {
            DWORD texels[16];
            DDrawDecodeBlock(pf.dwFourCC, pixels + (size_t)(y / 4) * pitch + DDrawRowBytes(pf, x), texels);
            for (UINT i = 0; i < 16; ++i)
                if (x + i % 4 < width && y + i / 4 < height) (*out)[(size_t)(y + i / 4) * width + x + i % 4] = texels[i];
        }
}

static void EncodeBlocks(const DDPIXELFORMAT &pf, uint8_t *pixels, UINT pitch, UINT width, UINT height, const RECT &area,
                         const std::vector<DWORD> &from)
{
    for (UINT y = (UINT)area.top & ~3u; y < (UINT)area.bottom; y += 4)
        for (UINT x = (UINT)area.left & ~3u; x < (UINT)area.right; x += 4)
        {
            DWORD texels[16];
            for (UINT i = 0; i < 16; ++i)
            {
                const UINT tx = x + i % 4 < width ? x + i % 4 : width - 1, ty = y + i / 4 < height ? y + i / 4 : height - 1;
                texels[i] = from[(size_t)ty * width + tx];
            }
            DDrawEncodeBlock(pf.dwFourCC, texels, pixels + (size_t)(y / 4) * pitch + DDrawRowBytes(pf, x));
        }
}

HRESULT DDrawSurface::CopyBlocks(const RECT &to, const DDrawSurface *src, const RECT &from)
{
    auto aligned = [](const DDrawSurface *surface, const RECT &rect)
    {
        return !((rect.left | rect.top) & 3) && (!(rect.right & 3) || rect.right == (LONG)surface->m_desc.dwWidth) &&
               (!(rect.bottom & 3) || rect.bottom == (LONG)surface->m_desc.dwHeight);
    };
    const DDPIXELFORMAT &pf = m_desc.ddpfPixelFormat;
    if (!src || src->m_desc.ddpfPixelFormat.dwFourCC != pf.dwFourCC || !DDrawBlockBytes(src->m_desc.ddpfPixelFormat) ||
        to.right - to.left != from.right - from.left || to.bottom - to.top != from.bottom - from.top ||
        !aligned(this, to) || !aligned(src, from))
        return S_FALSE;
    const size_t row = DDrawRowBytes(pf, to.right - to.left);
    for (UINT y = 0; y < DDrawRowCount(pf, to.bottom - to.top); ++y)
        memmove(m_pixels + (size_t)(to.top / 4 + y) * m_pitch + DDrawRowBytes(pf, to.left),
                src->m_pixels + (size_t)(from.top / 4 + y) * src->m_pitch + DDrawRowBytes(pf, from.left), row);
    ++m_uniqueness;
    return DD_OK;
}

bool DDrawSameFormat(const DDPIXELFORMAT &a, const DDPIXELFORMAT &b)
{
    const DWORD kind = DDPF_RGB | DDPF_ALPHAPIXELS | DDPF_PALETTEINDEXED8 | DDPF_LUMINANCE | DDPF_BUMPDUDV | DDPF_ALPHA;
    return !((a.dwFlags ^ b.dwFlags) & kind) && a.dwRGBBitCount == b.dwRGBBitCount && a.dwRBitMask == b.dwRBitMask &&
           a.dwGBitMask == b.dwGBitMask && a.dwBBitMask == b.dwBBitMask;
}

/* The first two interfaces take the destination key from the source surface, even one that has been removed again */
HRESULT DDrawSurface::BltOldCore(LPRECT dst_rect, DDrawSurface *src, LPRECT src_rect, DWORD flags, LPDDBLTFX fx)
{
    if (!src || (flags & (DDBLT_KEYDEST | DDBLT_KEYDESTOVERRIDE)) != DDBLT_KEYDEST || !(m_ck_flags & DDCKEY_DESTBLT))
        return BltCore(dst_rect, src, src_rect, flags, fx);
    DDBLTFX keyed = {};
    if (fx) keyed = *fx;
    keyed.dwSize = sizeof(keyed);
    keyed.ddckDestColorkey = src->m_ck_dst_blt;
    return BltCore(dst_rect, src, src_rect, (flags & ~DDBLT_KEYDEST) | DDBLT_KEYDESTOVERRIDE, &keyed);
}

HRESULT DDrawSurface::BltCore(LPRECT dst_rect, DDrawSurface *src, LPRECT src_rect, DWORD flags, LPDDBLTFX fx)
{
    if (IsLost() || (src && src->IsLost())) return DDERR_SURFACELOST;
    const bool depth = (m_desc.ddsCaps.dwCaps & DDSCAPS_ZBUFFER) != 0;
    if ((flags & DDBLT_COLORFILL) && ((flags & DDBLT_ROP) || depth)) return DDERR_INVALIDPARAMS;
    if ((flags & (DDBLT_COLORFILL | DDBLT_DEPTHFILL)) == DDBLT_DEPTHFILL && !depth) return DDERR_INVALIDPARAMS;
    if ((flags & (DDBLT_COLORFILL | DDBLT_DEPTHFILL | DDBLT_ROP)) && !fx) return DDERR_INVALIDPARAMS;
    if ((flags & (DDBLT_COLORFILL | DDBLT_DEPTHFILL)) && src) return DDERR_INVALIDPARAMS;
    bool filling = (flags & (DDBLT_COLORFILL | DDBLT_DEPTHFILL)) != 0;
    DWORD fill = filling ? fx->dwFillColor : 0;
    if (!filling && (flags & DDBLT_ROP) && fx->dwROP != SRCCOPY)
    {
        if (fx->dwROP != BLACKNESS && fx->dwROP != WHITENESS) return DDERR_NORASTEROPHW;
        if (src && src_rect && !src->HoldsRect(*src_rect, false)) return DDERR_INVALIDRECT;
        filling = true;
        fill = fx->dwROP == WHITENESS ? ~0u : 0;
        src = NULL;
    }
    if (!filling && !src) return DDERR_INVALIDPARAMS;
    if ((flags & DDBLT_KEYSRCOVERRIDE) && (!fx || (flags & DDBLT_KEYSRC))) return DDERR_INVALIDPARAMS;
    if ((flags & DDBLT_KEYDESTOVERRIDE) && (!fx || (flags & DDBLT_KEYDEST))) return DDERR_INVALIDPARAMS;
    if (src && (flags & DDBLT_KEYSRC) && !(src->m_ck_flags & DDCKEY_SRCBLT)) return DDERR_INVALIDPARAMS;
    if (src && (flags & DDBLT_KEYDEST) && !(m_ck_flags & DDCKEY_DESTBLT)) return DDERR_INVALIDPARAMS;
    if (src && ((m_desc.ddsCaps.dwCaps & src->m_desc.ddsCaps.dwCaps & DDSCAPS_SYSTEMMEMORY) || m_owner != src->m_owner) &&
        !((m_desc.ddpfPixelFormat.dwFlags | src->m_desc.ddpfPixelFormat.dwFlags) & (DDPF_FOURCC | DDPF_ZBUFFER)) &&
        !DDrawSameFormat(m_desc.ddpfPixelFormat, src->m_desc.ddpfPixelFormat))
        return E_NOTIMPL;
    if (filling && (m_desc.ddpfPixelFormat.dwFlags & DDPF_FOURCC)) return DDERR_UNSUPPORTED;
    if (filling && depth)
        return dst_rect && !HoldsRect(*dst_rect, false) ? DDERR_INVALIDRECT : DepthFill(fill, dst_rect);
    if (src && (m_desc.ddsCaps.dwCaps & src->m_desc.ddsCaps.dwCaps & DDSCAPS_ZBUFFER))
        return DepthBlt(dst_rect, src, src_rect);

    if (dst_rect && !HoldsRect(*dst_rect, m_clipper != NULL)) return DDERR_INVALIDRECT;
    if (src && src_rect && !src->HoldsRect(*src_rect, false)) return DDERR_INVALIDRECT;
    RECT dr = dst_rect ? *dst_rect : RECT{ 0, 0, (LONG)m_desc.dwWidth, (LONG)m_desc.dwHeight };

    RECT sr = { 0, 0, 0, 0 };
    if (src)
        sr = src_rect ? *src_rect : RECT{ 0, 0, (LONG)src->m_desc.dwWidth, (LONG)src->m_desc.dwHeight };

    LONG dw_full = dr.right - dr.left;
    LONG dh_full = dr.bottom - dr.top;
    LONG sw_full = sr.right - sr.left;
    LONG sh_full = sr.bottom - sr.top;

    LONG x0 = dr.left < 0 ? 0 : dr.left;
    LONG y0 = dr.top < 0 ? 0 : dr.top;
    LONG x1 = dr.right > (LONG)m_desc.dwWidth ? (LONG)m_desc.dwWidth : dr.right;
    LONG y1 = dr.bottom > (LONG)m_desc.dwHeight ? (LONG)m_desc.dwHeight : dr.bottom;
    if (x0 >= x1 || y0 >= y1) return DD_OK;
    std::vector<RECT> parts;
    if (m_clipper)
    {
        HRESULT clip = m_clipper->ClipRects({ x0, y0, x1, y1 }, &parts);
        if (FAILED(clip)) return clip;
        if (parts.empty()) return DD_OK;
    }
    else parts.push_back({ x0, y0, x1, y1 });

    const bool shows = IsWindowedPrimary();
    if (src && GpuBlt(dr, src, sr, parts, flags, fx))
    {
        if (IsPrimary() && !shows) PresentPrimary();
        return DD_OK;
    }
    HRESULT sync = SyncToCpu();
    if (SUCCEEDED(sync) && src) sync = src->SyncToCpu();
    if (FAILED(sync)) return sync;
    if (src && src->IsWindowedPrimary()) src->ReadScreen(sr);
    if (shows && (flags & (DDBLT_KEYDEST | DDBLT_KEYDESTOVERRIDE))) ReadScreen({ x0, y0, x1, y1 });
    if (shows) m_screen_read = {};
    auto show = [&]
    {
        if (shows) ShowOnScreen(parts, false);
        else if (IsPrimary()) PresentPrimary();
    };

    const DDPIXELFORMAT own_pf = m_desc.ddpfPixelFormat;
    DDPIXELFORMAT dst_pf = own_pf;
    uint8_t *dst_pixels = m_pixels;
    UINT dst_pitch = m_pitch;
    std::vector<DWORD> canvas;
    if (DDrawBlockBytes(own_pf))
    {
        HRESULT copied = CopyBlocks(dr, src, sr);
        if (copied != S_FALSE) return copied;
        DecodeBlocks(own_pf, m_pixels, m_pitch, m_desc.dwWidth, m_desc.dwHeight, &canvas);
        DDrawFillPixelFormat(&dst_pf, 32);
        dst_pf.dwFlags |= DDPF_ALPHAPIXELS;
        dst_pf.dwRGBAlphaBitMask = 0xff000000u;
        dst_pixels = reinterpret_cast<uint8_t *>(canvas.data());
        dst_pitch = m_desc.dwWidth * 4;
    }

    UINT dst_bpp = (dst_pf.dwRGBBitCount + 7u) / 8u;
    if (dst_bpp == 0) dst_bpp = 4;

    if (filling)
    {
        for (const RECT &part : parts)
        for (LONG y = part.top; y < part.bottom; ++y)
        {
            uint8_t *row = dst_pixels + (size_t)y * dst_pitch;
            if (dst_bpp == 1)
                memset(row + part.left, (int)(fill & 0xFFu), (size_t)(part.right - part.left));
            else
                for (LONG x = part.left; x < part.right; ++x) WriteRawPixel(row, (UINT)x, dst_bpp, fill);
        }
        ++m_uniqueness;
        show();
        return DD_OK;
    }

    DDPIXELFORMAT src_pf = src->m_desc.ddpfPixelFormat;
    const uint8_t *src_pixels = src->m_pixels;
    UINT src_pitch = src->m_pitch;
    std::vector<DWORD> decoded;
    if (DDrawBlockBytes(src_pf))
    {
        const UINT width = src->m_desc.dwWidth;
        DecodeBlocks(src_pf, src_pixels, src_pitch, width, src->m_desc.dwHeight, &decoded);
        DDrawFillPixelFormat(&src_pf, 32);
        src_pf.dwFlags |= DDPF_ALPHAPIXELS;
        src_pf.dwRGBAlphaBitMask = 0xff000000u;
        src_pixels = reinterpret_cast<const uint8_t *>(decoded.data());
        src_pitch = width * 4;
    }
    UINT src_bpp = (src_pf.dwRGBBitCount + 7u) / 8u;
    if (src_bpp == 0) src_bpp = 4;

    bool use_src_ck = false, use_dst_ck = false;
    DDCOLORKEY src_ck = {}, dst_ck = {};
    auto key_mask = [](const DDPIXELFORMAT &pf)
    {
        const DWORD rgb = pf.dwRBitMask | pf.dwGBitMask | pf.dwBBitMask;
        return (pf.dwFlags & (DDPF_RGB | DDPF_ALPHAPIXELS | DDPF_PALETTEINDEXED8)) == DDPF_RGB && rgb ? rgb : ~0u;
    };
    const DWORD src_mask = key_mask(src_pf), dst_mask = key_mask(dst_pf);
    if ((flags & DDBLT_KEYSRCOVERRIDE) && fx) { use_src_ck = true; src_ck = fx->ddckSrcColorkey; }
    else if ((flags & DDBLT_KEYSRC) && (src->m_ck_flags & DDCKEY_SRCBLT)) { use_src_ck = true; src_ck = src->m_ck_src_blt; }
    if ((flags & DDBLT_KEYDESTOVERRIDE) && fx) { use_dst_ck = true; dst_ck = fx->ddckDestColorkey; }
    else if ((flags & DDBLT_KEYDEST) && (m_ck_flags & DDCKEY_DESTBLT)) { use_dst_ck = true; dst_ck = m_ck_dst_blt; }

    bool mirror_x = (flags & DDBLT_DDFX) && fx && (fx->dwDDFX & DDBLTFX_MIRRORLEFTRIGHT);
    bool mirror_y = (flags & DDBLT_DDFX) && fx && (fx->dwDDFX & DDBLTFX_MIRRORUPDOWN);

    bool same_fmt = (src_pf.dwRGBBitCount == dst_pf.dwRGBBitCount &&
                     src_pf.dwRBitMask == dst_pf.dwRBitMask &&
                     src_pf.dwGBitMask == dst_pf.dwGBitMask &&
                     src_pf.dwBBitMask == dst_pf.dwBBitMask);

    if (same_fmt && !use_src_ck && !use_dst_ck && !mirror_x && !mirror_y &&
        dw_full == sw_full && dh_full == sh_full && src != this)
    {
        for (const RECT &part : parts)
        for (LONG y = part.top; y < part.bottom; ++y)
        {
            LONG sy = sr.top + (y - dr.top);
            if (sy < 0 || sy >= (LONG)src->m_desc.dwHeight) continue;
            LONG sx0 = sr.left + (part.left - dr.left);
            LONG count = part.right - part.left;
            if (sx0 < 0) { count += sx0; sx0 = 0; }
            if (sx0 + count > (LONG)src->m_desc.dwWidth) count = (LONG)src->m_desc.dwWidth - sx0;
            if (count <= 0) continue;
            memcpy(dst_pixels + (size_t)y * dst_pitch + (size_t)part.left * dst_bpp,
                   src_pixels + (size_t)sy * src_pitch + (size_t)sx0 * src_bpp,
                   (size_t)count * dst_bpp);
        }
    }
    else
    {
        uint8_t *tmp_src = NULL;
        const uint8_t *src_base = src_pixels;
        if (src == this)
        {
            size_t total = (size_t)src_pitch * (size_t)src->m_desc.dwHeight;
            tmp_src = (uint8_t *)malloc(total);
            if (tmp_src) { memcpy(tmp_src, src_pixels, total); src_base = tmp_src; }
        }
        DDrawPalette *spal = src->m_palette ? src->m_palette : m_palette;
        for (const RECT &part : parts)
        for (LONG y = part.top; y < part.bottom; ++y)
        {
            LONG dy_off = mirror_y ? (dh_full - 1 - (y - dr.top)) : (y - dr.top);
            LONG sy = sr.top + (LONG)((int64_t)dy_off * sh_full / dh_full);
            if (sy < 0 || sy >= (LONG)src->m_desc.dwHeight) continue;
            const uint8_t *srow = src_base + (size_t)sy * src_pitch;
            uint8_t *drow = dst_pixels + (size_t)y * dst_pitch;
            for (LONG x = part.left; x < part.right; ++x)
            {
                LONG dx_off = mirror_x ? (dw_full - 1 - (x - dr.left)) : (x - dr.left);
                LONG sx = sr.left + (LONG)((int64_t)dx_off * sw_full / dw_full);
                if (sx < 0 || sx >= (LONG)src->m_desc.dwWidth) continue;
                DWORD sval = ReadRawPixel(srow, (UINT)sx, src_bpp);
                if (use_src_ck && MatchColorKey(sval, src_ck, src_mask)) continue;
                if (use_dst_ck)
                {
                    DWORD dval = ReadRawPixel(drow, (UINT)x, dst_bpp);
                    if (!MatchColorKey(dval, dst_ck, dst_mask)) continue;
                }
                DWORD out = same_fmt ? sval : DDrawBGRAToPixel(DDrawPixelToBGRA(sval, src_pf, spal), dst_pf);
                WriteRawPixel(drow, (UINT)x, dst_bpp, out);
            }
        }
        free(tmp_src);
    }
    if (src && !DDrawBlockBytes(src->m_desc.ddpfPixelFormat) && !(src->m_desc.ddpfPixelFormat.dwFlags & DDPF_ALPHAPIXELS))
        for (size_t i = 0; i < canvas.size(); ++i)
            if ((LONG)(i % m_desc.dwWidth) >= x0 && (LONG)(i % m_desc.dwWidth) < x1 && (LONG)(i / m_desc.dwWidth) >= y0 &&
                (LONG)(i / m_desc.dwWidth) < y1)
                canvas[i] |= 0xff000000u;
    if (!canvas.empty()) EncodeBlocks(own_pf, m_pixels, m_pitch, m_desc.dwWidth, m_desc.dwHeight, { x0, y0, x1, y1 }, canvas);

    ++m_uniqueness;
    show();
    return DD_OK;
}

HRESULT DDrawSurface::BltFastCore(DWORD x, DWORD y, DDrawSurface *src, LPRECT src_rect, DWORD trans)
{
    if (!src) return DDERR_INVALIDPARAMS;
    if (m_clipper) return DDERR_BLTFASTCANTCLIP;
    RECT sr = src_rect ? *src_rect : RECT{ 0, 0, (LONG)src->m_desc.dwWidth, (LONG)src->m_desc.dwHeight };
    RECT dr = { (LONG)x, (LONG)y, (LONG)x + (sr.right - sr.left), (LONG)y + (sr.bottom - sr.top) };
    DWORD flags = DDBLT_WAIT;
    if (trans & DDBLTFAST_SRCCOLORKEY) flags |= DDBLT_KEYSRC;
    if (trans & DDBLTFAST_DESTCOLORKEY) flags |= DDBLT_KEYDEST;
    return BltCore(&dr, src, &sr, flags, NULL);
}

HRESULT DDrawSurface::FlipCore(DDrawSurface *override_target, DWORD)
{
    if (!m_flip_next || !(m_desc.ddsCaps.dwCaps & DDSCAPS_FRONTBUFFER)) return DDERR_NOTFLIPPABLE;
    if (IsLost()) return DDERR_SURFACELOST;
    if (IsPrimary() && !(m_owner->CoopFlags() & DDSCL_EXCLUSIVE)) return DDERR_NOEXCLUSIVEMODE;
    std::vector<DDrawSurface *> chain(1, this);
    for (DDrawSurface *member = m_flip_next; member != this; member = member->m_flip_next)
        if (!override_target || member == override_target) chain.push_back(member);
    UINT n = (UINT)chain.size();
    if (n < 2) return DDERR_NOTFLIPPABLE;

    for (UINT i = 0; i + 1 < n; ++i) chain[i]->SwapStorage(chain[i + 1]);

    if (IsPrimary())
    {
        PresentPrimary();
        m_owner->PaceFlip();
    }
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
    DDCOLORKEY key = {};
    if (ck) key = *ck;
    if (ck && (flags & DDCKEY_COLORSPACE) && ck->dwColorSpaceLowValue != ck->dwColorSpaceHighValue)
        return DDERR_NOCOLORKEYHW;
    if (!(flags & DDCKEY_COLORSPACE)) key.dwColorSpaceHighValue = key.dwColorSpaceLowValue;
    auto apply = [&](DWORD which, DWORD desc_flag, DDCOLORKEY &slot, DDCOLORKEY &desc_slot)
    {
        if (!(target & which)) return;
        if (ck) slot = key;
        desc_slot = key;
        m_ck_flags = ck ? m_ck_flags | which : m_ck_flags & ~which;
        m_desc.dwFlags = ck ? m_desc.dwFlags | desc_flag : m_desc.dwFlags & ~desc_flag;
    };
    apply(DDCKEY_SRCBLT, DDSD_CKSRCBLT, m_ck_src_blt, m_desc.ddckCKSrcBlt);
    apply(DDCKEY_DESTBLT, DDSD_CKDESTBLT, m_ck_dst_blt, m_desc.ddckCKDestBlt);
    apply(DDCKEY_SRCOVERLAY, DDSD_CKSRCOVERLAY, m_ck_src_ovr, m_desc.ddckCKSrcOverlay);
    apply(DDCKEY_DESTOVERLAY, DDSD_CKDESTOVERLAY, m_ck_dst_ovr, m_desc.ddckCKDestOverlay);
    return DD_OK;
}

void DDrawSurface::CopyColorKeys(const DDSURFACEDESC2 &from, DWORD which)
{
    auto copy = [&](DWORD key_flag, DWORD desc_flag, DDCOLORKEY key)
    {
        if (which & key_flag) SetColorKeyCore(key_flag | DDCKEY_COLORSPACE, (from.dwFlags & desc_flag) ? &key : NULL);
    };
    copy(DDCKEY_SRCBLT, DDSD_CKSRCBLT, from.ddckCKSrcBlt);
    copy(DDCKEY_DESTBLT, DDSD_CKDESTBLT, from.ddckCKDestBlt);
    copy(DDCKEY_SRCOVERLAY, DDSD_CKSRCOVERLAY, from.ddckCKSrcOverlay);
    copy(DDCKEY_DESTOVERLAY, DDSD_CKDESTOVERLAY, from.ddckCKDestOverlay);
}

static D3DDDIFORMAT DDrawDCFormat(const DDPIXELFORMAT &pf)
{
    const bool alpha = (pf.dwFlags & DDPF_ALPHAPIXELS) != 0;
    if ((pf.dwFlags & DDPF_PALETTEINDEXED8) && pf.dwRGBBitCount == 8) return D3DDDIFMT_P8;
    if (!(pf.dwFlags & DDPF_RGB)) return D3DDDIFMT_UNKNOWN;
    if (pf.dwRBitMask == 0xff0000 && pf.dwGBitMask == 0xff00 && pf.dwBBitMask == 0xff)
    {
        if (pf.dwRGBBitCount == 32) return alpha ? D3DDDIFMT_A8R8G8B8 : D3DDDIFMT_X8R8G8B8;
        if (pf.dwRGBBitCount == 24) return D3DDDIFMT_R8G8B8;
    }
    if (pf.dwRGBBitCount != 16) return D3DDDIFMT_UNKNOWN;
    if (pf.dwRBitMask == 0xf800 && pf.dwGBitMask == 0x7e0) return D3DDDIFMT_R5G6B5;
    if (pf.dwRBitMask == 0x7c00) return alpha ? D3DDDIFMT_A1R5G5B5 : D3DDDIFMT_X1R5G5B5;
    if (pf.dwRBitMask == 0xf00) return alpha ? D3DDDIFMT_A4R4G4B4 : D3DDDIFMT_X4R4G4B4;
    return D3DDDIFMT_UNKNOWN;
}

HRESULT DDrawSurface::CreateMemoryDC(HDC *dc, HBITMAP *bitmap)
{
    D3DKMT_CREATEDCFROMMEMORY create = {};
    PALETTEENTRY colors[256];
    create.pMemory = m_pixels;
    create.Format = DDrawDCFormat(m_desc.ddpfPixelFormat);
    create.Width = m_desc.dwWidth;
    create.Height = m_desc.dwHeight;
    create.Pitch = m_pitch;
    if (create.Format == D3DDDIFMT_UNKNOWN) return DDERR_CANTCREATEDC;
    if (create.Format == D3DDDIFMT_P8)
    {
        const DDrawPalette *palette = m_palette ? m_palette : m_owner->ScreenPalette();
        for (UINT i = 0; i < 256; ++i)
        {
            const BYTE gray = (BYTE)i;
            colors[i] = palette ? palette->Entries()[i] : PALETTEENTRY{ gray, gray, gray, 0 };
            colors[i].peFlags = 0;
        }
        create.pColorTable = colors;
    }
    create.hDeviceDc = CreateCompatibleDC(NULL);
    if (!create.hDeviceDc) return E_OUTOFMEMORY;
    NTSTATUS status = D3DKMTCreateDCFromMemory(&create);
    DeleteDC(create.hDeviceDc);
    if (status < 0) return DDERR_CANTCREATEDC;
    *dc = create.hDc;
    *bitmap = static_cast<HBITMAP>(create.hBitmap);
    return DD_OK;
}

HRESULT DDrawSurface::GetDCCore(HDC *out)
{
    if (!out) return DDERR_INVALIDPARAMS;
    if (IsLost()) return DDERR_SURFACELOST;
    if (m_dc) return DDERR_DCALREADYCREATED;
    *out = NULL;
    if (m_desc.ddpfPixelFormat.dwFlags & DDPF_FOURCC) return DDERR_CANTCREATEDC;
    HRESULT sync = SyncToCpu();
    if (FAILED(sync)) return sync;

    if (IsWindowedPrimary()) MarkUntouched({ 0, 0, (LONG)m_desc.dwWidth, (LONG)m_desc.dwHeight });
    HRESULT made = CreateMemoryDC(&m_dc, &m_dib);
    if (FAILED(made)) return made;
    DDrawRegisterSurfaceDC(m_dc, this);
    *out = m_dc;
    return DD_OK;
}

HDC DDrawSurface::DeviceDC()
{
    if (!m_device_dc) m_device_dc = CreateDCW(L"DISPLAY", NULL, NULL, NULL);
    return m_device_dc;
}

HRESULT DDrawSurface::ReleaseDCCore(HDC hdc)
{
    if (!m_dc) return DDERR_NODC;
    if (hdc != m_dc) return DDERR_INVALIDPARAMS;
    GdiFlush();
    DDrawUnregisterSurfaceDC(m_dc);
    D3DKMT_DESTROYDCFROMMEMORY destroy = { m_dc, m_dib };
    D3DKMTDestroyDCFromMemory(&destroy);
    if (m_device_dc) DeleteDC(m_device_dc);
    m_device_dc = NULL;
    m_dc = NULL;
    m_dib = NULL;
    ++m_uniqueness;
    if (IsWindowedPrimary()) ShowOnScreen({ { 0, 0, (LONG)m_desc.dwWidth, (LONG)m_desc.dwHeight } }, true);
    else if (IsPrimary()) PresentPrimary();
    return DD_OK;
}

HRESULT DDrawSurface::GetPaletteCore(LPDIRECTDRAWPALETTE *out)
{
    if (!out) return DDERR_INVALIDPARAMS;
    if (IsLost()) return DDERR_SURFACELOST;
    if (!m_palette) { *out = NULL; return DDERR_NOPALETTEATTACHED; }
    m_palette->AddRef();
    *out = m_palette;
    return DD_OK;
}

HRESULT DDrawSurface::SetPaletteCore(LPDIRECTDRAWPALETTE pal)
{
    if (m_version == DDRAW_FACE_V7 && (m_desc.ddsCaps.dwCaps2 & DDSCAPS2_MIPMAPSUBLEVEL)) return DDERR_NOTONMIPMAPSUBLEVEL;
    if (IsLost()) return DDERR_SURFACELOST;
    if (pal && (static_cast<DDrawPalette *>(pal)->Caps() & DDPCAPS_ALPHA) && !(m_desc.ddsCaps.dwCaps & DDSCAPS_TEXTURE))
        return DDERR_INVALIDSURFACETYPE;
    if (!(m_desc.ddpfPixelFormat.dwFlags & (DDPF_PALETTEINDEXED1 | DDPF_PALETTEINDEXED2 | DDPF_PALETTEINDEXED4 |
                                            DDPF_PALETTEINDEXED8)))
        return DDERR_INVALIDPIXELFORMAT;
    DDrawPalette *old = m_palette;
    m_palette = static_cast<DDrawPalette *>(pal);
    if (m_palette) m_palette->AttachTo(this);
    if (old) old->DetachFrom(this);
    if (IsPrimary() && !IsWindowedPrimary()) PresentPrimary();
    return DD_OK;
}

void DDrawSurface::PaletteChanged()
{
    if (IsPrimary() && !IsWindowedPrimary() && !IsLost()) PresentPrimary();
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
    if (IsPrimary() && IsLost()) DDrawFillPixelFormat(&out->ddpfPixelFormat, m_owner->ModeBpp());
    return DD_OK;
}

HRESULT DDrawSurface::LockCore(LPRECT rect, DDSURFACEDESC2 *desc, DWORD flags, HANDLE)
{
    /* Windows checks neither the size nor the rectangle for DirectDraw 7 textures outside video memory */
    const bool lax = m_version == DDRAW_FACE_V7 &&
                     (m_desc.ddsCaps.dwCaps & (DDSCAPS_TEXTURE | DDSCAPS_VIDEOMEMORY)) == DDSCAPS_TEXTURE;
    if (!desc || (!lax && !DDrawIsDesc(desc))) return DDERR_INVALIDPARAMS;
    if (IsLost()) return DDERR_SURFACELOST;
    if (m_locked || m_dc) return DDERR_SURFACEBUSY;
    HRESULT sync = SyncToCpu();
    if (FAILED(sync)) return sync;

    size_t offset = 0;
    const bool misplaced = rect && (rect->left < 0 || rect->top < 0 || rect->right > (LONG)m_desc.dwWidth ||
                                    rect->bottom > (LONG)m_desc.dwHeight || rect->left > rect->right ||
                                    rect->top > rect->bottom);
    if (misplaced && lax) rect = NULL;
    if (rect)
    {
        if (misplaced)
        {
            desc->lpSurface = NULL;
            return DDERR_INVALIDPARAMS;
        }
        const DDPIXELFORMAT &pf = m_desc.ddpfPixelFormat;
        const UINT cell = DDrawBlockBytes(pf) ? 4 : 1;
        offset = (size_t)(rect->top / cell) * m_pitch + DDrawRowBytes(pf, rect->left / cell * cell);
        m_lock_rect = *rect;
        m_lock_has_rect = true;
    }
    else
    {
        m_lock_has_rect = false;
    }

    m_locked = true;
    m_lock_writes = !(flags & DDLOCK_READONLY);
    if (IsWindowedPrimary())
    {
        if (!m_lock_has_rect) m_lock_rect = { 0, 0, (LONG)m_desc.dwWidth, (LONG)m_desc.dwHeight };
        MarkUntouched(m_lock_rect);
    }
    DDSURFACEDESC2 locked = m_desc;
    locked.lpSurface = m_pixels + offset;
    DDrawReturnDesc(locked, desc);
    return DD_OK;
}

HRESULT DDrawSurface::UnlockCore(const RECT *)
{
    if (!m_locked) return DDERR_NOTLOCKED;
    m_locked = false;
    ++m_uniqueness;
    if (m_lock_writes) DepthWritten();
    if (IsWindowedPrimary())
    {
        if (m_lock_writes) ShowOnScreen({ m_lock_rect }, true);
    }
    else if (IsPrimary()) PresentPrimary();
    return DD_OK;
}

bool DDrawSurface::IsLost()
{
    if (!CanBeLost()) return false;
    m_owner->UpdateLost();
    return m_lost || m_owner->HasLostFocus();
}

HRESULT DDrawSurface::RestoreCore()
{
    if (!CanBeLost()) return DD_OK;
    m_owner->UpdateLost();
    if (m_owner->HasLostFocus()) return DDERR_WRONGMODE;
    if (IsPrimary() && (m_desc.dwWidth != m_owner->ModeWidth() || m_desc.dwHeight != m_owner->ModeHeight() ||
                        m_desc.ddpfPixelFormat.dwRGBBitCount != m_owner->ModeBpp()))
        return DDERR_WRONGMODE;
    m_lost = false;
    for (DDrawSurface *member = m_flip_next; member && member != this; member = member->m_flip_next)
        if (member->m_implicit) member->m_lost = false;
    for (UINT i = 0; i < m_attached_count; ++i)
        if (m_attached[i].surface->m_implicit) m_attached[i].surface->RestoreCore();
    return DD_OK;
}

HRESULT DDrawSurface::CheckManaged() const
{
    const DWORD managed = DDSCAPS2_TEXTUREMANAGE | DDSCAPS2_D3DTEXTUREMANAGE;
    if (!(m_desc.ddsCaps.dwCaps & DDSCAPS_TEXTURE)) return DDERR_INVALIDOBJECT;
    return (m_desc.ddsCaps.dwCaps2 & managed) && !m_implicit ? DD_OK : DDERR_INVALIDPARAMS;
}

HRESULT DDrawSurface::GetDDInterfaceCore(LPVOID *out)
{
    if (!out) return DDERR_INVALIDPARAMS;
    const IID *iid = &IID_IDirectDraw;
    if (m_creator == DDRAW_FACE_V2) iid = &IID_IDirectDraw2;
    if (m_version == DDRAW_FACE_V4) iid = &IID_IDirectDraw4;
    if (m_version == DDRAW_FACE_V7) iid = &IID_IDirectDraw7;
    return m_owner->QueryInterfaceCore(*iid, out);
}

HRESULT DDrawSurface::SetSurfaceDescCore(const DDSURFACEDESC2 *desc, DWORD flags)
{
    const DWORD allowed = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PITCH | DDSD_PIXELFORMAT | DDSD_LPSURFACE;
    const DWORD managed = DDSCAPS2_TEXTUREMANAGE | DDSCAPS2_D3DTEXTUREMANAGE;

    if (!desc || flags != 0) return DDERR_INVALIDPARAMS;
    if (!(m_desc.ddsCaps.dwCaps & DDSCAPS_SYSTEMMEMORY) || (m_desc.ddsCaps.dwCaps2 & managed) || IsPrimary())
        return DDERR_INVALIDSURFACETYPE;
    if ((desc->dwFlags & ~allowed) || !(desc->dwFlags & DDSD_LPSURFACE) || !desc->lpSurface) return DDERR_INVALIDPARAMS;
    if ((desc->dwFlags & DDSD_CAPS) && desc->ddsCaps.dwCaps) return DDERR_INVALIDCAPS;
    if ((desc->dwFlags & DDSD_HEIGHT) && !desc->dwHeight) return DDERR_INVALIDPARAMS;
    if (!(desc->dwFlags & DDSD_WIDTH) != !(desc->dwFlags & DDSD_PITCH)) return DDERR_INVALIDPARAMS;
    if ((desc->dwFlags & DDSD_WIDTH) && (!desc->dwWidth || desc->lPitch <= 0 || (desc->lPitch & 3)))
        return DDERR_INVALIDPARAMS;
    if (m_locked || m_dc) return DDERR_SURFACEBUSY;

    ReleaseGpu();
    if (desc->dwFlags & DDSD_HEIGHT) m_desc.dwHeight = desc->dwHeight;
    if (desc->dwFlags & DDSD_WIDTH)
    {
        m_desc.dwWidth = desc->dwWidth;
        m_desc.lPitch = desc->lPitch;
        m_pitch = (UINT)desc->lPitch;
    }
    if (desc->dwFlags & DDSD_PIXELFORMAT) m_desc.ddpfPixelFormat = desc->ddpfPixelFormat;
    if (m_owns_pixels) free(m_pixels);
    m_owns_pixels = false;
    m_pixels = (uint8_t *)desc->lpSurface;
    ++m_uniqueness;
    return DD_OK;
}

bool DDrawSurface::IsWindowedPrimary() const
{
    return IsPrimary() && !(m_owner->CoopFlags() & DDSCL_FULLSCREEN);
}

static const DWORD DDrawUntouched = 0xff00ffu;

/* TODO: an indexed windowed primary has no such colour, so it is read from the screen and written back whole */
bool DDrawSurface::SkipsUntouched() const
{
    const DDPIXELFORMAT &pf = m_desc.ddpfPixelFormat;
    return (pf.dwFlags & DDPF_RGB) && !(pf.dwFlags & DDPF_PALETTEINDEXED8) && pf.dwRGBBitCount >= 16;
}

void DDrawSurface::MarkUntouched(const RECT &rect)
{
    RECT known;
    const bool read = IntersectRect(&known, &m_screen_read, &rect) && EqualRect(&known, &rect);
    if (!read && !SkipsUntouched()) ReadScreen(rect);
    m_screen_read = {};
    if (read || !SkipsUntouched()) return;
    const UINT bytes = (m_desc.ddpfPixelFormat.dwRGBBitCount + 7u) / 8u;
    const DWORD value = DDrawBGRAToPixel(DDrawUntouched, m_desc.ddpfPixelFormat);
    for (LONG y = rect.top; y < rect.bottom; ++y)
        for (LONG x = rect.left; x < rect.right; ++x) WriteRawPixel(m_pixels + (size_t)y * m_pitch, (UINT)x, bytes, value);
}

void DDrawSurface::ReadScreen(const RECT &rect)
{
    HDC memory;
    HBITMAP bitmap;
    if (FAILED(CreateMemoryDC(&memory, &bitmap))) return;
    if (HDC screen = GetDC(NULL))
    {
        BitBlt(memory, rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top, screen, rect.left, rect.top, SRCCOPY);
        ReleaseDC(NULL, screen);
    }
    GdiFlush();
    D3DKMT_DESTROYDCFROMMEMORY destroy = { memory, bitmap };
    D3DKMTDestroyDCFromMemory(&destroy);
    ++m_uniqueness;
    m_screen_read = rect;
}

void DDrawSurface::DrawToDC(HDC dc, POINT origin, const RECT &rect, bool written_only)
{
    HDC memory;
    HBITMAP bitmap;
    if (FAILED(CreateMemoryDC(&memory, &bitmap))) return;
    const int x = rect.left - origin.x, y = rect.top - origin.y;
    const int width = rect.right - rect.left, height = rect.bottom - rect.top;
    if (written_only && SkipsUntouched())
        GdiTransparentBlt(dc, x, y, width, height, memory, rect.left, rect.top, width, height, RGB(0xff, 0, 0xff));
    else
        BitBlt(dc, x, y, width, height, memory, rect.left, rect.top, SRCCOPY);
    GdiFlush();
    D3DKMT_DESTROYDCFROMMEMORY destroy = { memory, bitmap };
    D3DKMTDestroyDCFromMemory(&destroy);
}

void DDrawSurface::ShowOnScreen(const std::vector<RECT> &parts, bool written_only)
{
    HWND bound = m_clipper ? m_clipper->GetBoundHWnd() : NULL;
    if (bound)
    {
        POINT origin = { 0, 0 };
        HDC dc = GetDCEx(bound, NULL, DCX_CACHE | DCX_CLIPSIBLINGS);
        if (!dc) return;
        ClientToScreen(bound, &origin);
        for (const RECT &part : parts) DrawToDC(dc, origin, part, written_only);
        ReleaseDC(bound, dc);
        return;
    }

    /* FIXME: other windows of the program keep their picture */
    HWND window = m_owner->CoopHWnd();
    HDC screen = GetDC(NULL);
    for (const RECT &part : parts)
    {
        POINT middle = { (part.left + part.right) / 2, (part.top + part.bottom) / 2 };
        HWND shown = window && IsWindow(window) ? window : GetAncestor(WindowFromPoint(middle), GA_ROOT);
        DWORD process = 0;
        RECT frame;
        if (shown) GetWindowThreadProcessId(shown, &process);
        const bool own = process == GetCurrentProcessId() && IsWindowVisible(shown) && GetWindowRect(shown, &frame);
        if (screen)
        {
            const int state = SaveDC(screen);
            if (own) ExcludeClipRect(screen, frame.left, frame.top, frame.right, frame.bottom);
            DrawToDC(screen, { 0, 0 }, part, written_only);
            RestoreDC(screen, state);
        }
        HDC dc = own ? GetDCEx(shown, NULL, DCX_WINDOW | DCX_CACHE | DCX_CLIPSIBLINGS) : NULL;
        if (!dc) continue;
        DrawToDC(dc, { frame.left, frame.top }, part, written_only);
        ReleaseDC(shown, dc);
    }
    if (screen) ReleaseDC(NULL, screen);
}

void DDrawSurface::PresentPrimary()
{
    HWND target = m_clipper && m_clipper->GetBoundHWnd() ? m_clipper->GetBoundHWnd() : m_owner->CoopHWnd();
    if (!m_pixels || !target || !IsWindow(target)) return;
    if (m_owner->PresentRendered(this, target)) return;
    if (FAILED(SyncToCpu())) return;
    if (!m_owner->Presenter().EnsureDevice(m_owner->Adapter())) return;
    RECT whole = { 0, 0, (LONG)m_desc.dwWidth, (LONG)m_desc.dwHeight };
    m_owner->Presenter().PresentSurface(target, m_pixels, m_desc.dwWidth, m_desc.dwHeight, m_pitch, m_desc.ddpfPixelFormat,
                                        m_palette, &whole, NULL);
}

STDMETHODIMP DDrawSurface::V1::AddAttachedSurface(LPDIRECTDRAWSURFACE s) { return p->AddAttachedSurfaceCore(s, DDRAW_FACE_V1); }
STDMETHODIMP DDrawSurface::V1::Blt(LPRECT d, LPDIRECTDRAWSURFACE s, LPRECT sr, DWORD f, LPDDBLTFX fx) { return p->BltOldCore(d, FromIUnknown(s), sr, f, fx); }
STDMETHODIMP DDrawSurface::V1::BltFast(DWORD x, DWORD y, LPDIRECTDRAWSURFACE s, LPRECT sr, DWORD t) { return p->BltFastCore(x, y, FromIUnknown(s), sr, t); }
STDMETHODIMP DDrawSurface::V1::DeleteAttachedSurface(DWORD f, LPDIRECTDRAWSURFACE s) { return p->DeleteAttachedSurfaceCore(f, s); }
STDMETHODIMP DDrawSurface::V1::Flip(LPDIRECTDRAWSURFACE s, DWORD f) { return p->FlipCore(FromIUnknown(s), f); }
STDMETHODIMP DDrawSurface::V1::GetAttachedSurface(LPDDSCAPS c, LPDIRECTDRAWSURFACE *o)
{
    if (!c || !o) return DDERR_INVALIDPARAMS;
    DDSCAPS2 c2 = {}; c2.dwCaps = c->dwCaps;
    DDrawSurface *out = NULL;
    HRESULT hr = p->GetAttachedSurfaceCore(&c2, &out, DDRAW_FACE_V1);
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
    return p->LockCore(r, reinterpret_cast<DDSURFACEDESC2 *>(d), f, e);
}

STDMETHODIMP DDrawSurface::V2::AddAttachedSurface(LPDIRECTDRAWSURFACE2 s) { return p->AddAttachedSurfaceCore(s, DDRAW_FACE_V2); }
STDMETHODIMP DDrawSurface::V2::Blt(LPRECT d, LPDIRECTDRAWSURFACE2 s, LPRECT sr, DWORD f, LPDDBLTFX fx) { return p->BltOldCore(d, FromIUnknown(s), sr, f, fx); }
STDMETHODIMP DDrawSurface::V2::BltFast(DWORD x, DWORD y, LPDIRECTDRAWSURFACE2 s, LPRECT sr, DWORD t) { return p->BltFastCore(x, y, FromIUnknown(s), sr, t); }
STDMETHODIMP DDrawSurface::V2::DeleteAttachedSurface(DWORD f, LPDIRECTDRAWSURFACE2 s) { return p->DeleteAttachedSurfaceCore(f, s); }
STDMETHODIMP DDrawSurface::V2::Flip(LPDIRECTDRAWSURFACE2 s, DWORD f) { return p->FlipCore(FromIUnknown(s), f); }
STDMETHODIMP DDrawSurface::V2::GetAttachedSurface(LPDDSCAPS c, LPDIRECTDRAWSURFACE2 *o)
{
    if (!c || !o) return DDERR_INVALIDPARAMS;
    DDSCAPS2 c2 = {}; c2.dwCaps = c->dwCaps;
    DDrawSurface *out = NULL;
    HRESULT hr = p->GetAttachedSurfaceCore(&c2, &out, DDRAW_FACE_V2);
    *o = SUCCEEDED(hr) ? out->AsV2() : NULL;
    return hr;
}
STDMETHODIMP DDrawSurface::V2::GetCaps(LPDDSCAPS c) { return p->m_v1.GetCaps(c); }
STDMETHODIMP DDrawSurface::V2::GetSurfaceDesc(LPDDSURFACEDESC o) { return p->m_v1.GetSurfaceDesc(o); }
STDMETHODIMP DDrawSurface::V2::Lock(LPRECT r, LPDDSURFACEDESC d, DWORD f, HANDLE e) { return p->m_v1.Lock(r, d, f, e); }

STDMETHODIMP DDrawSurface::V3::AddAttachedSurface(LPDIRECTDRAWSURFACE3 s) { return p->AddAttachedSurfaceCore(s, DDRAW_FACE_V3); }
STDMETHODIMP DDrawSurface::V3::Blt(LPRECT d, LPDIRECTDRAWSURFACE3 s, LPRECT sr, DWORD f, LPDDBLTFX fx) { return p->BltCore(d, FromIUnknown(s), sr, f, fx); }
STDMETHODIMP DDrawSurface::V3::BltFast(DWORD x, DWORD y, LPDIRECTDRAWSURFACE3 s, LPRECT sr, DWORD t) { return p->BltFastCore(x, y, FromIUnknown(s), sr, t); }
STDMETHODIMP DDrawSurface::V3::DeleteAttachedSurface(DWORD f, LPDIRECTDRAWSURFACE3 s) { return p->DeleteAttachedSurfaceCore(f, s); }
STDMETHODIMP DDrawSurface::V3::Flip(LPDIRECTDRAWSURFACE3 s, DWORD f) { return p->FlipCore(FromIUnknown(s), f); }
STDMETHODIMP DDrawSurface::V3::GetAttachedSurface(LPDDSCAPS c, LPDIRECTDRAWSURFACE3 *o)
{
    if (!c || !o) return DDERR_INVALIDPARAMS;
    DDSCAPS2 c2 = {}; c2.dwCaps = c->dwCaps;
    DDrawSurface *out = NULL;
    HRESULT hr = p->GetAttachedSurfaceCore(&c2, &out, DDRAW_FACE_V3);
    *o = SUCCEEDED(hr) ? out->AsV3() : NULL;
    return hr;
}
STDMETHODIMP DDrawSurface::V3::GetCaps(LPDDSCAPS c) { return p->m_v1.GetCaps(c); }
STDMETHODIMP DDrawSurface::V3::GetSurfaceDesc(LPDDSURFACEDESC o) { return p->m_v1.GetSurfaceDesc(o); }
STDMETHODIMP DDrawSurface::V3::Lock(LPRECT r, LPDDSURFACEDESC d, DWORD f, HANDLE e) { return p->m_v1.Lock(r, d, f, e); }
STDMETHODIMP DDrawSurface::V3::SetSurfaceDesc(LPDDSURFACEDESC d, DWORD f)
{
    if (!d || d->dwSize != sizeof(DDSURFACEDESC)) return DDERR_INVALIDPARAMS;
    DDSURFACEDESC2 d2;
    DDrawDesc1ToDesc2(d, &d2);
    return p->SetSurfaceDescCore(&d2, f);
}

STDMETHODIMP DDrawSurface::V4::AddAttachedSurface(LPDIRECTDRAWSURFACE4 s) { return p->AddAttachedSurfaceCore(s, DDRAW_FACE_V4); }
STDMETHODIMP DDrawSurface::V4::Blt(LPRECT d, LPDIRECTDRAWSURFACE4 s, LPRECT sr, DWORD f, LPDDBLTFX fx) { return p->BltCore(d, FromIUnknown(s), sr, f, fx); }
STDMETHODIMP DDrawSurface::V4::BltFast(DWORD x, DWORD y, LPDIRECTDRAWSURFACE4 s, LPRECT sr, DWORD t) { return p->BltFastCore(x, y, FromIUnknown(s), sr, t); }
STDMETHODIMP DDrawSurface::V4::DeleteAttachedSurface(DWORD f, LPDIRECTDRAWSURFACE4 s) { return p->DeleteAttachedSurfaceCore(f, s); }
STDMETHODIMP DDrawSurface::V4::Flip(LPDIRECTDRAWSURFACE4 s, DWORD f) { return p->FlipCore(FromIUnknown(s), f); }
STDMETHODIMP DDrawSurface::V4::GetAttachedSurface(LPDDSCAPS2 c, LPDIRECTDRAWSURFACE4 *o)
{
    if (!c || !o) return DDERR_INVALIDPARAMS;
    DDrawSurface *out = NULL;
    HRESULT hr = p->GetAttachedSurfaceCore(c, &out, DDRAW_FACE_V4);
    *o = SUCCEEDED(hr) ? out->AsV4() : NULL;
    return hr;
}

STDMETHODIMP DDrawSurface::V7::AddAttachedSurface(LPDIRECTDRAWSURFACE7 s) { return p->AddAttachedSurfaceCore(s, DDRAW_FACE_V7); }
STDMETHODIMP DDrawSurface::V7::Blt(LPRECT d, LPDIRECTDRAWSURFACE7 s, LPRECT sr, DWORD f, LPDDBLTFX fx) { return p->BltCore(d, FromIUnknown(s), sr, f, fx); }
STDMETHODIMP DDrawSurface::V7::BltFast(DWORD x, DWORD y, LPDIRECTDRAWSURFACE7 s, LPRECT sr, DWORD t) { return p->BltFastCore(x, y, FromIUnknown(s), sr, t); }
STDMETHODIMP DDrawSurface::V7::DeleteAttachedSurface(DWORD f, LPDIRECTDRAWSURFACE7 s) { return p->DeleteAttachedSurfaceCore(f, s); }
STDMETHODIMP DDrawSurface::V7::Flip(LPDIRECTDRAWSURFACE7 s, DWORD f) { return p->FlipCore(FromIUnknown(s), f); }
STDMETHODIMP DDrawSurface::V7::GetAttachedSurface(LPDDSCAPS2 c, LPDIRECTDRAWSURFACE7 *o)
{
    if (!c || !o) return DDERR_INVALIDPARAMS;
    DDrawSurface *out = NULL;
    HRESULT hr = p->GetAttachedSurfaceCore(c, &out, DDRAW_FACE_V7);
    *o = SUCCEEDED(hr) ? out->AsV7() : NULL;
    return hr;
}
