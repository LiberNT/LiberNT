/*
 * PROJECT:     LiberNT Core Audio
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the audio device layer offers to the public objects
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

struct reactos_endpoint_volume_state
{
    WCHAR *path;
    ULONG volume_node;
    ULONG mute_node;
    UINT channel_count;
    float min_db;
    float max_db;
    float increment_db;
    float *levels;
    BOOL mute_supported;
};

HRESULT reactos_endpoint_volume_initialize(const GUID *guid, struct reactos_endpoint_volume_state *state);
void reactos_endpoint_volume_release(struct reactos_endpoint_volume_state *state);
HRESULT reactos_endpoint_volume_get(const struct reactos_endpoint_volume_state *state, float *levels, UINT count);
HRESULT reactos_endpoint_volume_set(struct reactos_endpoint_volume_state *state, const float *levels, UINT count);
HRESULT reactos_endpoint_mute_get(const struct reactos_endpoint_volume_state *state, BOOL *mute);
HRESULT reactos_endpoint_mute_set(const struct reactos_endpoint_volume_state *state, BOOL mute);
HRESULT reactos_audio_session_max_peak(IMMDevice *device, float *peak);
