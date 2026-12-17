/*
 * PROJECT:     LiberNT Core Audio
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Objects that IMMDevice::Activate makes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

HRESULT AudioClient_Create(GUID *guid, IMMDevice *device, IAudioClient **client);
HRESULT AudioEndpointVolume_Create(MMDevice *device, IAudioEndpointVolumeEx **volume);
HRESULT AudioEndpointMeter_Create(IMMDevice *device, void **meter);
HRESULT AudioSessionManager_Create(IMMDevice *device, IAudioSessionManager2 **manager);
HRESULT SpatialAudioClient_Create(IMMDevice *device, ISpatialAudioClient **client);
HRESULT reactos_device_topology_create(MMDevice *device, IDeviceTopology **topology);
HRESULT reactos_filter_device_get(const WCHAR *id, IMMDevice **device);

/* A property bag with one GUID, for IPersistPropertyBag::Load */
HRESULT guid_bag_create(const WCHAR *name, const GUID *guid, IPropertyBag **bag);
