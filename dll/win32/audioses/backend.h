/*
 * PROJECT:     LiberNT Core Audio
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the audio device layer offers to the public objects
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <audiopolicy.h>
#include <endpointvolume.h>

#define REACTOS_SOFTWARE_VOLUME_MAX_CHANNELS 8
#define REACTOS_SOFTWARE_VOLUME_MIN_DB -96.0f
#define REACTOS_SOFTWARE_VOLUME_MAX_DB 0.0f
#define REACTOS_SOFTWARE_VOLUME_STEP_DB 1.5f
#define REACTOS_SOFTWARE_VOLUME_DEFAULT_DB 0.0f

/* A volume control for endpoints without one, shared by every process */
struct reactos_software_volume;

HRESULT reactos_software_volume_open(const GUID *endpoint, struct reactos_software_volume **out);
void reactos_software_volume_close(struct reactos_software_volume *volume);
LONG reactos_software_volume_generation(const struct reactos_software_volume *volume);
HRESULT reactos_software_volume_get(const struct reactos_software_volume *volume, float *levels, UINT count, BOOL *mute);
HRESULT reactos_software_volume_set(struct reactos_software_volume *volume, const float *levels, UINT count, const BOOL *mute);

/* A device without a volume or mute control gets one in software */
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
    BOOL volume_supported;
    BOOL mute_supported;
    struct reactos_software_volume *software;
};

#define REACTOS_VOLUME_CHANGE_CHANNELS 32

struct reactos_volume_change
{
    GUID context;
    BOOL mute;
    UINT channels;
    float master;
    float levels[REACTOS_VOLUME_CHANGE_CHANNELS];
};

/* Tells the volume changes of an endpoint to the listeners in every process */
struct reactos_volume_notify;
typedef HRESULT (*reactos_volume_change_reader)(void *context, struct reactos_volume_change *change);

HRESULT reactos_volume_notify_open(const GUID *endpoint, struct reactos_volume_notify **notify);
void reactos_volume_notify_close(struct reactos_volume_notify *notify);
HRESULT reactos_volume_notify_register(struct reactos_volume_notify *notify, IAudioEndpointVolumeCallback *callback);
HRESULT reactos_volume_notify_unregister(struct reactos_volume_notify *notify, IAudioEndpointVolumeCallback *callback);
HRESULT reactos_volume_notify_announce(struct reactos_volume_notify *notify, reactos_volume_change_reader read, void *context,
                                       const GUID *event_context);

HRESULT reactos_endpoint_volume_initialize(const GUID *guid, struct reactos_endpoint_volume_state *state);
void reactos_endpoint_volume_release(struct reactos_endpoint_volume_state *state);
HRESULT reactos_endpoint_volume_get(const struct reactos_endpoint_volume_state *state, float *levels, UINT count);
HRESULT reactos_endpoint_volume_set(struct reactos_endpoint_volume_state *state, const float *levels, UINT count);
HRESULT reactos_endpoint_mute_get(const struct reactos_endpoint_volume_state *state, BOOL *mute);
HRESULT reactos_endpoint_mute_set(const struct reactos_endpoint_volume_state *state, BOOL mute);

#define REACTOS_AUDIO_SESSION_MAX_CHANNELS 32

struct reactos_audio_session_id
{
    UINT32 slot;
    GUID instance_guid;
};

struct reactos_audio_session_snapshot
{
    GUID session_guid;
    GUID grouping_param;
    DWORD process_id;
    AudioSessionState state;
    UINT32 channel_count;
    LONG generation;
    float master_volume;
    BOOL mute;
    float channel_volumes[REACTOS_AUDIO_SESSION_MAX_CHANNELS];
    WCHAR process_path[MAX_PATH];
    WCHAR display_name[128];
    WCHAR icon_path[MAX_PATH];
    float peak;
    DWORD peak_tick;
    BOOL fresh;
};

HRESULT reactos_audio_session_register(IMMDevice *device, const GUID *session_guid, UINT32 channels,
                                       struct reactos_audio_session_id *id, struct reactos_audio_session_snapshot *snapshot);
HRESULT reactos_audio_session_register_flags(IMMDevice *device, const GUID *session_guid, UINT32 channels, DWORD flags,
                                             struct reactos_audio_session_id *id, struct reactos_audio_session_snapshot *snapshot);
HRESULT reactos_audio_session_enumerate(IMMDevice *device, struct reactos_audio_session_id **ids, int *count);
HRESULT reactos_audio_session_read(const struct reactos_audio_session_id *id, LONG known_generation,
                                   struct reactos_audio_session_snapshot *snapshot);
HRESULT reactos_audio_session_set_strings(const struct reactos_audio_session_id *id, const WCHAR *display_name, const WCHAR *icon_path);
HRESULT reactos_audio_session_set_grouping(const struct reactos_audio_session_id *id, const GUID *grouping);
HRESULT reactos_audio_session_set_master(const struct reactos_audio_session_id *id, float level);
HRESULT reactos_audio_session_set_mute(const struct reactos_audio_session_id *id, BOOL mute);
HRESULT reactos_audio_session_set_channel(const struct reactos_audio_session_id *id, UINT32 channel, float level);
HRESULT reactos_audio_session_set_channels(const struct reactos_audio_session_id *id, UINT32 count, const float *levels);
HRESULT reactos_audio_session_set_peak(const struct reactos_audio_session_id *id, float peak);
HRESULT reactos_audio_session_read_peak(const struct reactos_audio_session_id *id, float *peak, DWORD *tick);
HRESULT reactos_audio_session_max_peak(IMMDevice *device, float *peak);
HRESULT reactos_audio_session_set_state(const struct reactos_audio_session_id *id, AudioSessionState state);
HRESULT reactos_audio_session_set_call(const struct reactos_audio_session_id *id, BOOL in_call, float level, UINT32 *call_count);
void reactos_audio_sessions_shutdown(void);

enum session_event_kind
{
    SESSION_CREATED, NAME_CHANGED, ICON_CHANGED, VOLUME_CHANGED, CHANNELS_CHANGED, GROUPING_CHANGED, STATE_CHANGED
};

struct shared_session_event
{
    enum session_event_kind kind;
    struct reactos_audio_session_id id;
    WCHAR endpoint[64];
    WCHAR text[MAX_PATH];
    float master;
    BOOL mute;
    UINT32 levels;
    float channel_levels[REACTOS_AUDIO_SESSION_MAX_CHANNELS];
    DWORD channel;
    AudioSessionState state;
    GUID grouping;
    GUID context;
    BOOL has_context;
};

void session_deliver_event(const struct shared_session_event *event);

HRESULT duck_notify_register(void *owner, IAudioVolumeDuckNotification *notification);
HRESULT duck_notify_unregister(void *owner, IAudioVolumeDuckNotification *notification);
void duck_notify_unregister_all(void *owner);
void duck_notify_announce(const WCHAR *session, UINT32 call_count);
HRESULT session_notify_listen(void);
void session_notify_announce(const struct shared_session_event *event);
