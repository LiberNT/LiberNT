/*
 * PROJECT:     LiberNT DXGI
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Swap chain argument rules and frame statistics shared by the Direct3D runtimes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <assert.h>
#include <libernt/dwmframe.h>

static inline bool DxgiIsFlipEffect(DXGI_SWAP_EFFECT effect)
{
    return effect == DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL || effect == DXGI_SWAP_EFFECT_FLIP_DISCARD;
}

static inline bool DxgiIsFlipFormat(DXGI_FORMAT format)
{
    return format == DXGI_FORMAT_B8G8R8A8_UNORM || format == DXGI_FORMAT_R8G8B8A8_UNORM
            || format == DXGI_FORMAT_R10G10B10A2_UNORM || format == DXGI_FORMAT_R16G16B16A16_FLOAT;
}

static inline HRESULT DxgiCheckResize(DXGI_SWAP_EFFECT effect, UINT current, UINT count, DXGI_FORMAT format, UINT flags)
{
    static const UINT creation_only = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT
            | DXGI_SWAP_CHAIN_FLAG_FOREGROUND_LAYER | DXGI_SWAP_CHAIN_FLAG_YUV_VIDEO | DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
    static const UINT known = 2 * DXGI_SWAP_CHAIN_FLAG_RESTRICTED_TO_ALL_HOLOGRAPHIC_DISPLAYS - 1;
    const bool flip = DxgiIsFlipEffect(effect);

    if (flags & (DXGI_SWAP_CHAIN_FLAG_NONPREROTATED | DXGI_SWAP_CHAIN_FLAG_DISPLAY_ONLY
            | DXGI_SWAP_CHAIN_FLAG_FULLSCREEN_VIDEO)) return DXGI_ERROR_INVALID_CALL;
    if ((flags & ~known) || ((flags ^ current) & creation_only)) return E_INVALIDARG;
    if ((current & DXGI_SWAP_CHAIN_FLAG_HW_PROTECTED) && !(flags & DXGI_SWAP_CHAIN_FLAG_HW_PROTECTED)) return E_INVALIDARG;
    if (count > 16 || (flip && count == 1)) return E_INVALIDARG;
    if (flip && format != DXGI_FORMAT_UNKNOWN && !DxgiIsFlipFormat(format)) return E_INVALIDARG;
    return S_OK;
}

static inline bool DxgiRectInside(const RECT &rect, UINT width, UINT height)
{
    return rect.left >= 0 && rect.top >= 0 && rect.right > rect.left && rect.bottom > rect.top
            && static_cast<UINT>(rect.right) <= width && static_cast<UINT>(rect.bottom) <= height;
}

/* first: no frame was presented since the buffers were allocated, so there is none to update partially. */
static inline HRESULT DxgiCheckPresent(const DXGI_SWAP_CHAIN_DESC1 &desc, bool first, UINT interval, UINT flags,
        const DXGI_PRESENT_PARAMETERS *parameters)
{
    static const UINT known = 2 * DXGI_PRESENT_ALLOW_TEARING - 1;
    static const UINT accepted = DXGI_PRESENT_TEST | DXGI_PRESENT_DO_NOT_SEQUENCE | DXGI_PRESENT_RESTART
            | DXGI_PRESENT_DO_NOT_WAIT | DXGI_PRESENT_USE_DURATION | DXGI_PRESENT_ALLOW_TEARING;
    static const UINT stereo = DXGI_PRESENT_STEREO_TEMPORARY_MONO | DXGI_PRESENT_STEREO_PREFER_RIGHT;
    const bool flip = DxgiIsFlipEffect(desc.SwapEffect);
    UINT refused = flags & ~accepted;

    if (desc.Stereo) refused &= ~stereo;
    if (!flip) refused &= known & ~0x80u;
    if (interval > 4 || refused) return DXGI_ERROR_INVALID_CALL;
    if (!parameters) return S_OK;
    if (parameters->DirtyRectsCount && (!parameters->pDirtyRects || desc.SwapEffect == DXGI_SWAP_EFFECT_DISCARD
            || desc.SwapEffect == DXGI_SWAP_EFFECT_FLIP_DISCARD)) return DXGI_ERROR_INVALID_CALL;
    for (UINT i = 0; i < parameters->DirtyRectsCount; ++i)
        if (!DxgiRectInside(parameters->pDirtyRects[i], desc.Width, desc.Height)) return DXGI_ERROR_INVALID_CALL;
    if (first && (parameters->DirtyRectsCount || parameters->pScrollRect))
    {
        const RECT full = {0, 0, static_cast<LONG>(desc.Width), static_cast<LONG>(desc.Height)};

        if (parameters->pScrollRect || parameters->DirtyRectsCount != 1 || !EqualRect(parameters->pDirtyRects, &full))
            return DXGI_ERROR_INVALID_CALL;
    }
    if (parameters->pScrollRect)
    {
        RECT source = *parameters->pScrollRect;

        if (desc.SwapEffect != DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL || !DxgiRectInside(source, desc.Width, desc.Height))
            return DXGI_ERROR_INVALID_CALL;
        if (parameters->pScrollOffset) OffsetRect(&source, -parameters->pScrollOffset->x, -parameters->pScrollOffset->y);
        if (!DxgiRectInside(source, desc.Width, desc.Height)) return DXGI_ERROR_INVALID_CALL;
    }
    return S_OK;
}

static inline HRESULT DxgiCheckBackgroundColor(const DXGI_RGBA *color)
{
    if (!color || !(color->r >= 0.0f && color->r <= 1.0f) || !(color->g >= 0.0f && color->g <= 1.0f)
            || !(color->b >= 0.0f && color->b <= 1.0f) || !(color->a >= 0.0f && color->a <= 1.0f))
        return DXGI_ERROR_INVALID_CALL;
    return S_OK;
}

static inline HRESULT DxgiCheckRotation(DXGI_SWAP_EFFECT effect, bool composition, DXGI_MODE_ROTATION rotation)
{
    if (!DxgiIsFlipEffect(effect) || rotation < DXGI_MODE_ROTATION_IDENTITY || rotation > DXGI_MODE_ROTATION_ROTATE270)
        return DXGI_ERROR_INVALID_CALL;
    /* TODO: rotated composition chains; refused as unsupported */
    return composition && rotation != DXGI_MODE_ROTATION_IDENTITY ? DXGI_ERROR_UNSUPPORTED : S_OK;
}

static inline HRESULT DxgiGetRotation(DXGI_SWAP_EFFECT effect, DXGI_MODE_ROTATION current, DXGI_MODE_ROTATION *out)
{
    if (!out || !DxgiIsFlipEffect(effect)) return DXGI_ERROR_INVALID_CALL;
    *out = current;
    return S_OK;
}

static inline bool DxgiIsColorSpaceSupported(const DXGI_SWAP_CHAIN_DESC1 &desc, bool composition, DXGI_COLOR_SPACE_TYPE color_space)
{
    /* TODO: composition chains with another color space than sRGB */
    if (composition) return color_space == DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
    if (!DxgiIsFlipEffect(desc.SwapEffect))
        return color_space == (desc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT ? DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709
                                                                             : DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709);
    return DwmDxColorSpaceSupported(desc.Format, color_space);
}

/* vblank is the time of any vertical blank of a display that has one every period. */
static inline UINT DxgiRefreshesBetween(LONGLONG vblank, LONGLONG period, LONGLONG then, LONGLONG now)
{
    assert(period > 0);
    assert(now >= then);
    LONGLONG first = (then - vblank) / period - ((then - vblank) % period < 0);
    LONGLONG second = (now - vblank) / period - ((now - vblank) % period < 0);

    assert(second >= first);
    return second - first > UINT_MAX ? UINT_MAX : static_cast<UINT>(second - first);
}

/* The refresh a frame presented before vblank was first shown at. The clock places it at the first refresh after its
 * present, but an interrupt can come late, and the frame cannot be shown at a refresh known when it was presented. */
static inline UINT DxgiShownRefresh(UINT refreshes, LONGLONG vblank, LONGLONG period, LONGLONG presented, UINT known)
{
    assert(period > 0);
    assert(presented <= vblank);
    assert(known < refreshes || !known);
    LONGLONG back = (vblank - presented) / period;
    UINT shown = back < refreshes ? refreshes - static_cast<UINT>(back) : 1;

    return known && shown <= known ? known + 1 : shown;
}

/* A display without a vertical blank interrupt has no sample, and one that went idle has an old one. */
static inline bool DxgiRefreshIsCurrent(UINT refreshes, LONGLONG vblank, LONGLONG period, LONGLONG now)
{
    return refreshes && now - vblank <= 4 * period;
}

/* The number of the refresh at or before time, counted from the last one reported */
static inline LONGLONG DxgiRefreshNumber(UINT refreshes, LONGLONG vblank, LONGLONG period, LONGLONG time)
{
    assert(period > 0);
    return refreshes + (time - vblank) / period - ((time - vblank) % period < 0);
}

/* A flip frame keeps the display for its own interval, unless the next one has none. A copied frame waits for its
 * own interval. The time says whether the last frame stayed long enough, and the wait counts the interrupts still
 * to come, which can arrive later than their refreshes. Without a current sample, count whole periods since the
 * last frame. The last frame came after the interrupt of refresh known, whatever the clock says. */
static inline UINT DxgiRefreshesToWait(bool flip, UINT held, UINT interval, UINT refreshes, LONGLONG vblank, LONGLONG period,
                                       LONGLONG then, LONGLONG now, UINT known)
{
    assert(held <= 4);
    assert(interval <= 4);
    UINT hold = !interval ? 0 : flip ? held : interval;

    if (!hold) return 0;
    if (!DxgiRefreshIsCurrent(refreshes, vblank, period, now))
    {
        UINT passed = DxgiRefreshesBetween(then, period, then, now);
        return passed < hold ? hold - passed : 0;
    }
    LONGLONG at = DxgiRefreshNumber(refreshes, vblank, period, then);
    LONGLONG current = DxgiRefreshNumber(refreshes, vblank, period, now);
    LONGLONG done = current < refreshes ? current : refreshes;
    if (known <= refreshes && at < known) at = known;
    if (known <= refreshes && done < known) done = known;
    LONGLONG last = at + hold;
    if (current >= last) return 0;
    LONGLONG count = last - done;
    assert(count > 0);
    assert(count <= hold + 4);
    return static_cast<UINT>(count);
}

/* The intervals of the frames that still have refreshes to come, the one on the display first. */
class DxgiFrameQueue
{
public:
    enum { CAPACITY = 40 };

private:
    UINT count, left[CAPACITY];
    bool indexed;
    LONGLONG index, at;

public:
    explicit DxgiFrameQueue(LONGLONG now = 0) : count(0), left(), indexed(false), index(0), at(now) {}

    UINT Count() const { return count; }

    void Pass(UINT refreshes)
    {
        UINT done = 0;

        while (done < count && refreshes >= left[done]) refreshes -= left[done++];
        if (done < count) left[done] -= refreshes;
        for (UINT i = done; i < count; ++i) left[i - done] = left[i];
        count -= done;
        assert(!count || left[0]);
    }

    /* A refresh keeps its number when its sample arrives later than expected, so it passes only once. A display
     * that went idle stopped counting, and the time since the last call replaces the numbers. */
    void Advance(UINT refreshes, LONGLONG vblank, LONGLONG period, LONGLONG now)
    {
        assert(period > 0);
        assert(now >= at);
        bool current = DxgiRefreshIsCurrent(refreshes, vblank, period, now);
        LONGLONG number = DxgiRefreshNumber(refreshes, vblank, period, now);
        LONGLONG passed = (now - at) / period;

        if (current && indexed)
        {
            if (number < index) number = index;
            if (passed <= number - index + 1) passed = number - index;
        }
        Pass(passed > UINT_MAX ? UINT_MAX : static_cast<UINT>(passed));
        indexed = current;
        index = number;
        at = now;
    }

    /* A frame without an interval cancels the ones before it. */
    void Add(UINT interval)
    {
        if (!interval)
        {
            count = 0;
            return;
        }
        assert(count < CAPACITY);
        left[count++] = interval;
    }
};

/* The owner serializes the calls. */
class DxgiFrameStatistics
{
    enum { HISTORY = 64 };
    volatile LONG64 latch = 0;
    LONGLONG presents[HISTORY];
    UINT known[HISTORY], known_opening[HISTORY];
    UINT last, held, opening;
    DxgiFrameQueue queue, next;
    bool reserved, disjoint;
    HMONITOR monitor;
    D3DKMT_HANDLE adapter, device;
    D3DDDI_VIDEO_PRESENT_SOURCE_ID source;
    LONGLONG period;
    WCHAR name[CCHDEVICENAME];

    DxgiFrameStatistics(const DxgiFrameStatistics &);
    DxgiFrameStatistics &operator=(const DxgiFrameStatistics &);

    void Close()
    {
        if (device)
        {
            D3DKMT_DESTROYDEVICE destroy = {};
            destroy.hDevice = device;
            D3DKMTDestroyDevice(&destroy);
        }
        if (adapter)
        {
            D3DKMT_CLOSEADAPTER close = {};
            close.hAdapter = adapter;
            D3DKMTCloseAdapter(&close);
        }
        device = adapter = 0;
        monitor = NULL;
    }

    /* The mode of the display can change while the chain lives. */
    void ReadPeriod()
    {
        LARGE_INTEGER frequency;
        DEVMODEW mode = {};

        mode.dmSize = sizeof(mode);
        QueryPerformanceFrequency(&frequency);
        period = frequency.QuadPart / 60;
        if (EnumDisplaySettingsW(name, ENUM_CURRENT_SETTINGS, &mode) && mode.dmDisplayFrequency > 1)
            period = frequency.QuadPart / mode.dmDisplayFrequency;
        assert(period > 0);
    }

    bool Open(HMONITOR wanted)
    {
        MONITORINFOEXW info = {};
        D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME open = {};
        D3DKMT_CREATEDEVICE create = {};

        if (wanted && monitor == wanted)
        {
            if (device) ReadPeriod();
            return device != 0;
        }
        Close();
        ++opening;
        info.cbSize = sizeof(info);
        if (!wanted || !GetMonitorInfoW(wanted, reinterpret_cast<MONITORINFO *>(&info))) return false;
        monitor = wanted;
        lstrcpynW(name, info.szDevice, ARRAYSIZE(name));
        ReadPeriod();
        lstrcpynW(open.DeviceName, info.szDevice, ARRAYSIZE(open.DeviceName));
        if (D3DKMTOpenAdapterFromGdiDisplayName(&open) < 0) return false;
        adapter = open.hAdapter;
        source = open.VidPnSourceId;
        create.hAdapter = adapter;
        if (D3DKMTCreateDevice(&create) >= 0) device = create.hDevice;
        return device != 0;
    }

    void LastRefresh(UINT *refreshes, LONGLONG *vblank)
    {
        D3DKMT_GETDEVICESTATE state = {};

        assert(device);
        state.hDevice = device;
        state.StateType = D3DKMT_DEVICESTATE_PRESENT;
        state.PresentState.VidPnSourceId = source;
        if (D3DKMTGetDeviceState(&state) < 0) return;
        *refreshes = state.PresentState.PresentStats.SyncRefreshCount;
        *vblank = state.PresentState.PresentStats.SyncQPCTime.QuadPart;
    }

    /* A refresh count belongs to the display that reported it. */
    UINT Known(UINT count) const
    {
        return known_opening[count % HISTORY] == opening ? known[count % HISTORY] : 0;
    }

public:
    DxgiFrameStatistics() : presents(), known(), known_opening(), last(0), held(0), opening(0), reserved(false), disjoint(false), monitor(NULL), adapter(0), device(0), source(0), period(0), name() {}
    ~DxgiFrameStatistics() { Close(); }

    void Latched(UINT count, D3DKMT_HANDLE producer)
    {
        D3DKMT_GETDEVICESTATE state = {};
        state.hDevice = producer;
        state.StateType = D3DKMT_DEVICESTATE_PRESENT;
        UINT refresh = D3DKMTGetDeviceState(&state) < 0 ? 0 : state.PresentState.PresentStats.PresentRefreshCount;
        InterlockedExchange64(&latch, (static_cast<ULONGLONG>(refresh) << 32) | count);
    }

    void ClearLatch() { InterlockedExchange64(&latch, 0); }
    UINT LatchedCount() { return static_cast<UINT>(InterlockedCompareExchange64(&latch, 0, 0)); }

    void Start(bool flip) { disjoint = flip; }

    void Presented(UINT count, bool flip, UINT interval)
    {
        LARGE_INTEGER now;

        LONGLONG vblank = 0;
        UINT refreshes = 0;

        if (device) LastRefresh(&refreshes, &vblank);
        QueryPerformanceCounter(&now);
        presents[count % HISTORY] = now.QuadPart;
        known[count % HISTORY] = refreshes;
        known_opening[count % HISTORY] = opening;
        if (!flip || !last) disjoint = true;
        last = count;
        held = interval;
        queue = reserved ? next : DxgiFrameQueue(now.QuadPart);
        queue.Add(interval);
        reserved = false;
    }

    /* Whether a frame that may not wait finds limit frames before it. */
    bool QueueFull(HWND window, UINT interval, UINT limit)
    {
        LONGLONG vblank = 0;
        UINT refreshes = 0;
        LARGE_INTEGER now;

        assert(limit);
        assert(limit <= DxgiFrameQueue::CAPACITY);
        reserved = false;
        if (!last || !interval || !Open(MonitorFromWindow(window, MONITOR_DEFAULTTOPRIMARY))) return false;
        LastRefresh(&refreshes, &vblank);
        QueryPerformanceCounter(&now);
        next = queue;
        next.Advance(refreshes, vblank, period, now.QuadPart);
        reserved = next.Count() < limit;
        return !reserved;
    }

    UINT RefreshesToWait(HWND window, bool flip, UINT interval)
    {
        LONGLONG vblank = 0;
        UINT refreshes = 0;
        LARGE_INTEGER now;

        reserved = false;
        if (!last || !interval || !Open(MonitorFromWindow(window, MONITOR_DEFAULTTOPRIMARY))) return 0;
        LastRefresh(&refreshes, &vblank);
        QueryPerformanceCounter(&now);
        return DxgiRefreshesToWait(flip, held, interval, refreshes, vblank, period, presents[last % HISTORY], now.QuadPart,
                                   Known(last));
    }

    HRESULT Query(HWND window, bool tracked, DXGI_FRAME_STATISTICS *out)
    {
        LONGLONG vblank = 0;
        UINT refreshes = 0;
        LARGE_INTEGER now;
        HRESULT hr = disjoint ? DXGI_ERROR_FRAME_STATISTICS_DISJOINT : S_OK;

        ZeroMemory(out, sizeof(*out));
        if (!tracked && hr == S_OK) return DXGI_ERROR_UNSUPPORTED;
        disjoint = false;
        if (!tracked || !last) return hr;
        if (Open(MonitorFromWindow(window, MONITOR_DEFAULTTOPRIMARY))) LastRefresh(&refreshes, &vblank);
        ULONGLONG snapshot = InterlockedCompareExchange64(&latch, 0, 0);
        if (static_cast<UINT>(snapshot) == last)
        {
            out->PresentCount = last;
            out->PresentRefreshCount = min(refreshes, static_cast<UINT>(snapshot >> 32));
            out->SyncRefreshCount = refreshes;
            out->SyncQPCTime.QuadPart = vblank;
            return hr;
        }
        QueryPerformanceCounter(&now);
        /* A display that stopped signalling vertical blanks holds no frame back. */
        if (!DxgiRefreshIsCurrent(refreshes, vblank, period, now.QuadPart))
        {
            out->PresentCount = last;
            out->PresentRefreshCount = out->SyncRefreshCount = refreshes;
            out->SyncQPCTime.QuadPart = vblank > presents[last % HISTORY] ? vblank : presents[last % HISTORY];
            return hr;
        }
        out->SyncRefreshCount = refreshes;
        out->SyncQPCTime.QuadPart = vblank;
        for (UINT i = 0; i < HISTORY && i < last; ++i)
        {
            LONGLONG presented = presents[(last - i) % HISTORY];
            UINT before = Known(last - i);
            if (presented > vblank || before >= refreshes) continue;
            out->PresentCount = last - i;
            out->PresentRefreshCount = DxgiShownRefresh(refreshes, vblank, period, presented, before);
            break;
        }
        assert(out->PresentCount <= last && out->PresentRefreshCount <= out->SyncRefreshCount);
        return hr;
    }
};
