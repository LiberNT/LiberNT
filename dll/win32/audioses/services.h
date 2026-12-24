/*
 * PROJECT:     LiberNT Core Audio
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Objects of an audio endpoint
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

HRESULT AudioClient_Create(const struct endpoint *endpoint, IMMDevice *device, IAudioClient **client);
HRESULT AudioEndpointVolume_Create(const struct endpoint *endpoint, IAudioEndpointVolumeEx **volume);
HRESULT AudioEndpointMeter_Create(IMMDevice *device, void **meter);
HRESULT AudioSessionManager_Create(IMMDevice *device, IAudioSessionManager2 **manager);
HRESULT SpatialAudioClient_Create(const struct endpoint *endpoint, IMMDevice *device, ISpatialAudioClient **client);
