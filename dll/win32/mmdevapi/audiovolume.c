/*
 * Copyright 2010 Maarten Lankhorst for CodeWeavers
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#define COBJMACROS

#include <stdarg.h>
#ifdef __REACTOS__
#include <math.h>
#endif

#include "windef.h"
#include "winbase.h"
#include "winnls.h"
#include "winreg.h"
#include "wine/debug.h"

#include "ole2.h"
#include "mmdeviceapi.h"
#include "mmsystem.h"
#include "dsound.h"
#include "audioclient.h"
#include "endpointvolume.h"
#include "audiopolicy.h"
#include "spatialaudioclient.h"

#include "mmdevapi_private.h"

WINE_DEFAULT_DEBUG_CHANNEL(mmdevapi);

typedef struct AEVImpl {
    IAudioEndpointVolumeEx IAudioEndpointVolumeEx_iface;
    LONG ref;
#ifdef __REACTOS__
    struct reactos_endpoint_volume_state endpoint;
    struct reactos_volume_notify *notify;
#else
    float master_vol;
    BOOL mute;
#endif
} AEVImpl;

#ifdef __REACTOS__

#define ENDPOINT_VOLUME_STEPS 51
#define ENDPOINT_VOLUME_TAPER_DB 35.0

static HRESULT endpoint_volume_get_levels(AEVImpl *This, float **levels)
{
    HRESULT hr;

    *levels = calloc(This->endpoint.channel_count, sizeof(**levels));
    if (!*levels)
        return E_OUTOFMEMORY;

    hr = reactos_endpoint_volume_get(&This->endpoint, *levels,
                                     This->endpoint.channel_count);
    if (FAILED(hr))
    {
        free(*levels);
        *levels = NULL;
    }
    return hr;
}

static float endpoint_volume_master(const float *levels, UINT count)
{
    float master = levels[0];
    UINT i;

    for (i = 1; i < count; ++i)
        master = max(master, levels[i]);
    return master;
}

/* Windows 11 maps the scalar to dB with 10^(dB/35) normalized over the node's range */
static float endpoint_volume_db_from_scalar(const AEVImpl *This, float level)
{
    double low = pow(10.0, This->endpoint.min_db / ENDPOINT_VOLUME_TAPER_DB);
    double high = pow(10.0, This->endpoint.max_db / ENDPOINT_VOLUME_TAPER_DB);
    float db = (float)(ENDPOINT_VOLUME_TAPER_DB * log10(level * (high - low) + low));

    return min(max(db, This->endpoint.min_db), This->endpoint.max_db);
}

static float endpoint_volume_scalar_from_db(const AEVImpl *This, float level)
{
    double low = pow(10.0, This->endpoint.min_db / ENDPOINT_VOLUME_TAPER_DB);
    double high = pow(10.0, This->endpoint.max_db / ENDPOINT_VOLUME_TAPER_DB);
    float scalar = (float)((pow(10.0, level / ENDPOINT_VOLUME_TAPER_DB) - low) / (high - low));

    return min(max(scalar, 0.0f), 1.0f);
}

static BOOL endpoint_volume_db_valid(const AEVImpl *This, float level)
{
    return level >= This->endpoint.min_db && level <= This->endpoint.max_db;
}

static HRESULT endpoint_volume_read_change(void *context, struct reactos_volume_change *change)
{
    AEVImpl *This = context;
    float *levels;
    HRESULT hr;
    UINT i;

    if (FAILED(hr = endpoint_volume_get_levels(This, &levels)))
        return hr;
    reactos_endpoint_mute_get(&This->endpoint, &change->mute);
    change->master = endpoint_volume_scalar_from_db(This, endpoint_volume_master(levels, This->endpoint.channel_count));
    change->channels = min(This->endpoint.channel_count, ARRAY_SIZE(change->levels));
    for (i = 0; i < change->channels; ++i)
        change->levels[i] = endpoint_volume_scalar_from_db(This, levels[i]);
    free(levels);
    return S_OK;
}

static void endpoint_volume_notify(AEVImpl *This, const GUID *ctx)
{
    HRESULT hr = reactos_volume_notify_announce(This->notify, endpoint_volume_read_change, This, ctx);

    if (FAILED(hr))
        WARN("a volume change was not announced, hr %#lx\n", hr);
}

static HRESULT endpoint_volume_set_levels(AEVImpl *This, float *levels, const GUID *ctx)
{
    HRESULT hr = reactos_endpoint_volume_set(&This->endpoint, levels,
                                             This->endpoint.channel_count);

    if (SUCCEEDED(hr))
        endpoint_volume_notify(This, ctx);
    return hr;
}

static HRESULT endpoint_volume_set_master(AEVImpl *This, float leveldb,
                                          const GUID *ctx)
{
    float *levels, delta;
    HRESULT hr;
    UINT i;

    if (!endpoint_volume_db_valid(This, leveldb))
        return E_INVALIDARG;
    if (FAILED(hr = endpoint_volume_get_levels(This, &levels)))
        return hr;

    delta = leveldb - endpoint_volume_master(levels, This->endpoint.channel_count);
    for (i = 0; i < This->endpoint.channel_count; ++i)
        levels[i] = min(max(levels[i] + delta, This->endpoint.min_db), This->endpoint.max_db);
    hr = endpoint_volume_set_levels(This, levels, ctx);
    free(levels);
    return hr;
}

static UINT endpoint_volume_step(float scalar)
{
    return min((UINT)(scalar * (ENDPOINT_VOLUME_STEPS - 1) + 0.5f), ENDPOINT_VOLUME_STEPS - 1);
}

#endif

static inline AEVImpl *impl_from_IAudioEndpointVolumeEx(IAudioEndpointVolumeEx *iface)
{
    return CONTAINING_RECORD(iface, AEVImpl, IAudioEndpointVolumeEx_iface);
}

static void AudioEndpointVolume_Destroy(AEVImpl *This)
{
#ifdef __REACTOS__
    reactos_volume_notify_close(This->notify);
    reactos_endpoint_volume_release(&This->endpoint);
#endif
    free(This);
}

static HRESULT WINAPI AEV_QueryInterface(IAudioEndpointVolumeEx *iface, REFIID riid, void **ppv)
{
    AEVImpl *This = impl_from_IAudioEndpointVolumeEx(iface);
    TRACE("(%p)->(%s,%p)\n", This, debugstr_guid(riid), ppv);
    if (!ppv)
        return E_POINTER;
    *ppv = NULL;
    if (IsEqualIID(riid, &IID_IUnknown) ||
        IsEqualIID(riid, &IID_IAudioEndpointVolume) ||
        IsEqualIID(riid, &IID_IAudioEndpointVolumeEx)) {
        *ppv = &This->IAudioEndpointVolumeEx_iface;
    }
    else
        return E_NOINTERFACE;
    IUnknown_AddRef((IUnknown *)*ppv);
    return S_OK;
}

static ULONG WINAPI AEV_AddRef(IAudioEndpointVolumeEx *iface)
{
    AEVImpl *This = impl_from_IAudioEndpointVolumeEx(iface);
    ULONG ref = InterlockedIncrement(&This->ref);
    TRACE("(%p) new ref %lu\n", This, ref);
    return ref;
}

static ULONG WINAPI AEV_Release(IAudioEndpointVolumeEx *iface)
{
    AEVImpl *This = impl_from_IAudioEndpointVolumeEx(iface);
    ULONG ref = InterlockedDecrement(&This->ref);
    TRACE("(%p) new ref %lu\n", This, ref);
    if (!ref)
        AudioEndpointVolume_Destroy(This);
    return ref;
}

static HRESULT WINAPI AEV_RegisterControlChangeNotify(IAudioEndpointVolumeEx *iface, IAudioEndpointVolumeCallback *notify)
{
    TRACE("(%p)->(%p)\n", iface, notify);
    if (!notify)
        return E_POINTER;
#ifdef __REACTOS__
    return reactos_volume_notify_register(impl_from_IAudioEndpointVolumeEx(iface)->notify, notify);
#else
    FIXME("stub\n");
    return S_OK;
#endif
}

static HRESULT WINAPI AEV_UnregisterControlChangeNotify(IAudioEndpointVolumeEx *iface, IAudioEndpointVolumeCallback *notify)
{
    TRACE("(%p)->(%p)\n", iface, notify);
    if (!notify)
        return E_POINTER;
#ifdef __REACTOS__
    return reactos_volume_notify_unregister(impl_from_IAudioEndpointVolumeEx(iface)->notify, notify);
#else
    FIXME("stub\n");
    return S_OK;
#endif
}

static HRESULT WINAPI AEV_GetChannelCount(IAudioEndpointVolumeEx *iface, UINT *count)
{
#ifdef __REACTOS__
    AEVImpl *This = impl_from_IAudioEndpointVolumeEx(iface);
#endif

    TRACE("(%p)->(%p)\n", iface, count);
    if (!count)
        return E_POINTER;
#ifdef __REACTOS__
    *count = This->endpoint.channel_count;
    return S_OK;
#else
    FIXME("stub\n");
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI AEV_SetMasterVolumeLevel(IAudioEndpointVolumeEx *iface, float leveldb, const GUID *ctx)
{
    AEVImpl *This = impl_from_IAudioEndpointVolumeEx(iface);

    TRACE("(%p)->(%f,%s)\n", iface, leveldb, debugstr_guid(ctx));

#ifdef __REACTOS__
    return endpoint_volume_set_master(This, leveldb, ctx);
#else
    if(leveldb < -100.f || leveldb > 0.f)
        return E_INVALIDARG;

    This->master_vol = leveldb;

    return S_OK;
#endif
}

static HRESULT WINAPI AEV_SetMasterVolumeLevelScalar(IAudioEndpointVolumeEx *iface, float level, const GUID *ctx)
{
    TRACE("(%p)->(%f,%s)\n", iface, level, debugstr_guid(ctx));
#ifdef __REACTOS__
    if (level < 0.0f || level > 1.0f)
        return E_INVALIDARG;
    return endpoint_volume_set_master(impl_from_IAudioEndpointVolumeEx(iface),
                                      endpoint_volume_db_from_scalar(impl_from_IAudioEndpointVolumeEx(iface), level),
                                      ctx);
#else
    FIXME("stub\n");
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI AEV_GetMasterVolumeLevel(IAudioEndpointVolumeEx *iface, float *leveldb)
{
    AEVImpl *This = impl_from_IAudioEndpointVolumeEx(iface);

    TRACE("(%p)->(%p)\n", iface, leveldb);

    if (!leveldb)
        return E_POINTER;

#ifdef __REACTOS__
    {
        float *levels;
        HRESULT hr;

        if (FAILED(hr = endpoint_volume_get_levels(This, &levels)))
            return hr;
        *leveldb = endpoint_volume_master(levels, This->endpoint.channel_count);
        free(levels);
    }
#else
    *leveldb = This->master_vol;
#endif

    return S_OK;
}

static HRESULT WINAPI AEV_GetMasterVolumeLevelScalar(IAudioEndpointVolumeEx *iface, float *level)
{
#ifdef __REACTOS__
    AEVImpl *This = impl_from_IAudioEndpointVolumeEx(iface);
    float *levels;
    HRESULT hr;
#endif

    TRACE("(%p)->(%p)\n", iface, level);
    if (!level)
        return E_POINTER;
#ifdef __REACTOS__
    if (FAILED(hr = endpoint_volume_get_levels(This, &levels)))
        return hr;
    *level = endpoint_volume_scalar_from_db(This, endpoint_volume_master(levels, This->endpoint.channel_count));
    free(levels);
#else
    FIXME("stub\n");
    *level = 1.0;
#endif
    return S_OK;
}

static HRESULT WINAPI AEV_SetChannelVolumeLevelScalar(IAudioEndpointVolumeEx *iface,
                                                       UINT chan, float level,
                                                       const GUID *ctx);
static HRESULT WINAPI AEV_GetChannelVolumeLevelScalar(IAudioEndpointVolumeEx *iface,
                                                       UINT chan, float *level);

static HRESULT WINAPI AEV_SetChannelVolumeLevel(IAudioEndpointVolumeEx *iface, UINT chan, float leveldb, const GUID *ctx)
{
    TRACE("(%p)->(%u,%f,%s)\n", iface, chan, leveldb, debugstr_guid(ctx));
#ifdef __REACTOS__
    {
        AEVImpl *This = impl_from_IAudioEndpointVolumeEx(iface);
        float *levels;
        HRESULT hr;

        if (chan >= This->endpoint.channel_count || !endpoint_volume_db_valid(This, leveldb))
            return E_INVALIDARG;
        if (FAILED(hr = endpoint_volume_get_levels(This, &levels)))
            return hr;
        levels[chan] = leveldb;
        hr = endpoint_volume_set_levels(This, levels, ctx);
        free(levels);
        return hr;
    }
#else
    FIXME("stub\n");
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI AEV_SetChannelVolumeLevelScalar(IAudioEndpointVolumeEx *iface, UINT chan, float level, const GUID *ctx)
{
#ifdef __REACTOS__
    AEVImpl *This = impl_from_IAudioEndpointVolumeEx(iface);
#endif

    TRACE("(%p)->(%u,%f,%s)\n", iface, chan, level, debugstr_guid(ctx));
#ifdef __REACTOS__
    if (chan >= This->endpoint.channel_count || level < 0.0f || level > 1.0f)
        return E_INVALIDARG;
    return AEV_SetChannelVolumeLevel(iface, chan, endpoint_volume_db_from_scalar(This, level), ctx);
#else
    FIXME("stub\n");
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI AEV_GetChannelVolumeLevel(IAudioEndpointVolumeEx *iface, UINT chan, float *leveldb)
{
    TRACE("(%p)->(%u,%p)\n", iface, chan, leveldb);
    if (!leveldb)
        return E_POINTER;
#ifdef __REACTOS__
    {
        AEVImpl *This = impl_from_IAudioEndpointVolumeEx(iface);
        float *levels;
        HRESULT hr;

        if (chan >= This->endpoint.channel_count)
            return E_INVALIDARG;
        if (FAILED(hr = endpoint_volume_get_levels(This, &levels)))
            return hr;
        *leveldb = levels[chan];
        free(levels);
        return S_OK;
    }
#else
    FIXME("stub\n");
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI AEV_GetChannelVolumeLevelScalar(IAudioEndpointVolumeEx *iface, UINT chan, float *level)
{
#ifdef __REACTOS__
    AEVImpl *This = impl_from_IAudioEndpointVolumeEx(iface);
    float leveldb;
    HRESULT hr;
#endif

    TRACE("(%p)->(%u,%p)\n", iface, chan, level);
    if (!level)
        return E_POINTER;
#ifdef __REACTOS__
    if (FAILED(hr = AEV_GetChannelVolumeLevel(iface, chan, &leveldb)))
        return hr;
    *level = endpoint_volume_scalar_from_db(This, leveldb);
    return S_OK;
#else
    FIXME("stub\n");
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI AEV_SetMute(IAudioEndpointVolumeEx *iface, BOOL mute, const GUID *ctx)
{
    AEVImpl *This = impl_from_IAudioEndpointVolumeEx(iface);
    HRESULT ret;

    TRACE("(%p)->(%u,%s)\n", iface, mute, debugstr_guid(ctx));

#ifdef __REACTOS__
    {
        BOOL current;

        if (!This->endpoint.mute_supported)
            return E_NOTIMPL;
        if (FAILED(ret = reactos_endpoint_mute_get(&This->endpoint, &current)))
            return ret;
        if (current == mute)
            return S_FALSE;
        ret = reactos_endpoint_mute_set(&This->endpoint, mute);
        if (SUCCEEDED(ret))
            endpoint_volume_notify(This, ctx);
        return ret;
    }
#else
    ret = This->mute == mute ? S_FALSE : S_OK;
    This->mute = mute;
    return ret;
#endif
}

static HRESULT WINAPI AEV_GetMute(IAudioEndpointVolumeEx *iface, BOOL *mute)
{
    AEVImpl *This = impl_from_IAudioEndpointVolumeEx(iface);

    TRACE("(%p)->(%p)\n", iface, mute);

    if (!mute)
        return E_POINTER;

#ifdef __REACTOS__
    return reactos_endpoint_mute_get(&This->endpoint, mute);
#else
    *mute = This->mute;

    return S_OK;
#endif
}

static HRESULT WINAPI AEV_GetVolumeStepInfo(IAudioEndpointVolumeEx *iface, UINT *stepsize, UINT *stepcount)
{
#ifdef __REACTOS__
    float level;
    HRESULT hr;
#endif

    TRACE("(%p)->(%p,%p)\n", iface, stepsize, stepcount);
    if (!stepsize || !stepcount)
        return E_POINTER;
#ifdef __REACTOS__
    if (FAILED(hr = AEV_GetMasterVolumeLevelScalar(iface, &level)))
        return hr;
    *stepcount = ENDPOINT_VOLUME_STEPS;
    *stepsize = endpoint_volume_step(level);
    return S_OK;
#else
    FIXME("stub\n");
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI AEV_VolumeStepUp(IAudioEndpointVolumeEx *iface, const GUID *ctx)
{
#ifdef __REACTOS__
    AEVImpl *This = impl_from_IAudioEndpointVolumeEx(iface);
    UINT step, count;
    HRESULT hr;
#endif

    TRACE("(%p)->(%s)\n", iface, debugstr_guid(ctx));
#ifdef __REACTOS__
    if (FAILED(hr = AEV_GetVolumeStepInfo(iface, &step, &count)))
        return hr;
    if (step + 1 < count)
        ++step;
    return endpoint_volume_set_master(This, endpoint_volume_db_from_scalar(This, (float)step / (count - 1)), ctx);
#else
    FIXME("stub\n");
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI AEV_VolumeStepDown(IAudioEndpointVolumeEx *iface, const GUID *ctx)
{
#ifdef __REACTOS__
    AEVImpl *This = impl_from_IAudioEndpointVolumeEx(iface);
    UINT step, count;
    HRESULT hr;
#endif

    TRACE("(%p)->(%s)\n", iface, debugstr_guid(ctx));
#ifdef __REACTOS__
    if (FAILED(hr = AEV_GetVolumeStepInfo(iface, &step, &count)))
        return hr;
    if (step)
        --step;
    return endpoint_volume_set_master(This, endpoint_volume_db_from_scalar(This, (float)step / (count - 1)), ctx);
#else
    FIXME("stub\n");
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI AEV_QueryHardwareSupport(IAudioEndpointVolumeEx *iface, DWORD *mask)
{
#ifdef __REACTOS__
    AEVImpl *This = impl_from_IAudioEndpointVolumeEx(iface);
#endif

    TRACE("(%p)->(%p)\n", iface, mask);
    if (!mask)
        return E_POINTER;
#ifdef __REACTOS__
    *mask = ENDPOINT_HARDWARE_SUPPORT_VOLUME;
    if (This->endpoint.mute_supported)
        *mask |= ENDPOINT_HARDWARE_SUPPORT_MUTE;
    return S_OK;
#else
    FIXME("stub\n");
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI AEV_GetVolumeRange(IAudioEndpointVolumeEx *iface, float *mindb, float *maxdb, float *inc)
{
#ifdef __REACTOS__
    AEVImpl *This = impl_from_IAudioEndpointVolumeEx(iface);
#endif

    TRACE("(%p)->(%p,%p,%p)\n", iface, mindb, maxdb, inc);

    if (!mindb || !maxdb || !inc)
        return E_POINTER;

#ifdef __REACTOS__
    *mindb = This->endpoint.min_db;
    *maxdb = This->endpoint.max_db;
    *inc = This->endpoint.increment_db;
#else
    *mindb = -100.f;
    *maxdb = 0.f;
    *inc = 1.f;
#endif

    return S_OK;
}

static HRESULT WINAPI AEV_GetVolumeRangeChannel(IAudioEndpointVolumeEx *iface, UINT chan, float *mindb, float *maxdb, float *inc)
{
#ifdef __REACTOS__
    AEVImpl *This = impl_from_IAudioEndpointVolumeEx(iface);
#endif

    TRACE("(%p)->(%p,%p,%p)\n", iface, mindb, maxdb, inc);
    if (!mindb || !maxdb || !inc)
        return E_POINTER;
#ifdef __REACTOS__
    if (chan >= This->endpoint.channel_count)
        return E_INVALIDARG;
    return AEV_GetVolumeRange(iface, mindb, maxdb, inc);
#else
    FIXME("stub\n");
    return E_NOTIMPL;
#endif
}

static const IAudioEndpointVolumeExVtbl AEVImpl_Vtbl = {
    AEV_QueryInterface,
    AEV_AddRef,
    AEV_Release,
    AEV_RegisterControlChangeNotify,
    AEV_UnregisterControlChangeNotify,
    AEV_GetChannelCount,
    AEV_SetMasterVolumeLevel,
    AEV_SetMasterVolumeLevelScalar,
    AEV_GetMasterVolumeLevel,
    AEV_GetMasterVolumeLevelScalar,
    AEV_SetChannelVolumeLevel,
    AEV_SetChannelVolumeLevelScalar,
    AEV_GetChannelVolumeLevel,
    AEV_GetChannelVolumeLevelScalar,
    AEV_SetMute,
    AEV_GetMute,
    AEV_GetVolumeStepInfo,
    AEV_VolumeStepUp,
    AEV_VolumeStepDown,
    AEV_QueryHardwareSupport,
    AEV_GetVolumeRange,
    AEV_GetVolumeRangeChannel
};

HRESULT AudioEndpointVolume_Create(MMDevice *parent, IAudioEndpointVolumeEx **ppv)
{
    AEVImpl *This;
#ifdef __REACTOS__
    HRESULT hr;
#endif

    if (!ppv)
        return E_POINTER;
    *ppv = NULL;
    This = calloc(1, sizeof(*This));
    if (!This)
        return E_OUTOFMEMORY;
    This->IAudioEndpointVolumeEx_iface.lpVtbl = &AEVImpl_Vtbl;
    This->ref = 1;
#ifdef __REACTOS__
    if (FAILED(hr = reactos_endpoint_volume_initialize(&parent->devguid,
                                                        &This->endpoint)))
    {
        free(This);
        return hr;
    }
    if (FAILED(hr = reactos_volume_notify_open(&parent->devguid, &This->notify)))
    {
        reactos_endpoint_volume_release(&This->endpoint);
        free(This);
        return hr;
    }
#endif

    *ppv = &This->IAudioEndpointVolumeEx_iface;
    return S_OK;
}

struct endpoint_meter
{
    IAudioMeterInformation IAudioMeterInformation_iface;
    LONG ref;
    IMMDevice *device;
};

static inline struct endpoint_meter *impl_from_meter(IAudioMeterInformation *iface)
{
    return CONTAINING_RECORD(iface, struct endpoint_meter, IAudioMeterInformation_iface);
}

static HRESULT WINAPI endpointmeter_QueryInterface(IAudioMeterInformation *iface, REFIID riid, void **ppv)
{
    if (!ppv)
        return E_POINTER;
    *ppv = NULL;
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IAudioMeterInformation))
        *ppv = iface;
    else
        return E_NOINTERFACE;
    IUnknown_AddRef((IUnknown *)*ppv);
    return S_OK;
}

static ULONG WINAPI endpointmeter_AddRef(IAudioMeterInformation *iface)
{
    struct endpoint_meter *This = impl_from_meter(iface);
    return InterlockedIncrement(&This->ref);
}

static ULONG WINAPI endpointmeter_Release(IAudioMeterInformation *iface)
{
    struct endpoint_meter *This = impl_from_meter(iface);
    ULONG ref = InterlockedDecrement(&This->ref);
    if (!ref)
    {
        IMMDevice_Release(This->device);
        free(This);
    }
    return ref;
}

static HRESULT WINAPI endpointmeter_GetPeakValue(IAudioMeterInformation *iface, float *peak)
{
    struct endpoint_meter *This = impl_from_meter(iface);
    if (!peak)
        return E_POINTER;
    return reactos_audio_session_max_peak(This->device, peak);
}

static HRESULT WINAPI endpointmeter_GetMeteringChannelCount(IAudioMeterInformation *iface, UINT *count)
{
    if (!count)
        return E_POINTER;
    *count = 1;
    return S_OK;
}

static HRESULT WINAPI endpointmeter_GetChannelsPeakValues(IAudioMeterInformation *iface, UINT32 count, float *peaks)
{
    struct endpoint_meter *This = impl_from_meter(iface);
    float peak = 0.0f;
    UINT32 i;
    if (!peaks)
        return E_POINTER;
    reactos_audio_session_max_peak(This->device, &peak);
    for (i = 0; i < count; i++)
        peaks[i] = peak;
    return S_OK;
}

static HRESULT WINAPI endpointmeter_QueryHardwareSupport(IAudioMeterInformation *iface, DWORD *mask)
{
    if (!mask)
        return E_POINTER;
    *mask = 0;
    return S_OK;
}

static const IAudioMeterInformationVtbl EndpointMeterInformation_Vtbl =
{
    endpointmeter_QueryInterface,
    endpointmeter_AddRef,
    endpointmeter_Release,
    endpointmeter_GetPeakValue,
    endpointmeter_GetMeteringChannelCount,
    endpointmeter_GetChannelsPeakValues,
    endpointmeter_QueryHardwareSupport
};

HRESULT AudioEndpointMeter_Create(IMMDevice *parent, void **ppv)
{
    struct endpoint_meter *This;
    if (!ppv)
        return E_POINTER;
    *ppv = NULL;
    This = calloc(1, sizeof(*This));
    if (!This)
        return E_OUTOFMEMORY;
    This->IAudioMeterInformation_iface.lpVtbl = &EndpointMeterInformation_Vtbl;
    This->ref = 1;
    This->device = parent;
    IMMDevice_AddRef(parent);
    *ppv = &This->IAudioMeterInformation_iface;
    return S_OK;
}
