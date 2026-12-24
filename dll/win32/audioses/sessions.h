/*
 * PROJECT:     LiberNT Core Audio
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Audio sessions as the streams see them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

struct audio_session;
struct session_control;

/* Opens the session of this process, or makes it. Each call takes a reference. */
HRESULT session_open(IMMDevice *device, const GUID *guid, UINT32 channels, DWORD flags, struct audio_session **session);
void session_release(struct audio_session *session);
HRESULT session_get_control(struct audio_session *session, REFIID iid, void **object);

/* The same control while a program holds it; it keeps the owner, the stream, alive. slot starts as NULL. */
HRESULT session_get_stream_control(struct audio_session *session, IUnknown *owner, struct session_control **slot, REFIID iid, void **object);

void session_stream_started(struct audio_session *session, BOOL call);
void session_stream_stopped(struct audio_session *session, BOOL call);

UINT32 session_get_slot(const struct audio_session *session);

/* S_FALSE if nothing changed since the generation that the last call returned */
HRESULT session_get_levels(struct audio_session *session, LONG *generation, float *master, BOOL *mute, float *channels, UINT32 count);
void session_report_peak(struct audio_session *session, float peak);
