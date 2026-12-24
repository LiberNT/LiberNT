/*
 * PROJECT:     LiberNT Audio Services
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Requests a program sends the audio service to have a shared render endpoint played for it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define AUDIO_ENGINE_HOST_PIPE_NAME L"\\\\.\\pipe\\LiberNT.AudioEngineHost"
#define AUDIO_ENGINE_HOST_VERSION 1
#define AUDIO_ENGINE_HOST_WAIT_MS 5000
#define AUDIO_ENGINE_HOST_ENTRY "ReactOSAudioEngineHost"
#define AUDIO_LISTEN_ENTRY "ReactOSAudioListen"

typedef struct _AUDIO_ENGINE_HOST_REQUEST
{
    DWORD Version;
    DWORD EndpointIndex;
    ULONG64 EndpointId;
    WAVEFORMATEXTENSIBLE Format;
} AUDIO_ENGINE_HOST_REQUEST, *PAUDIO_ENGINE_HOST_REQUEST;

typedef struct _AUDIO_ENGINE_HOST_REPLY
{
    HRESULT Status;
} AUDIO_ENGINE_HOST_REPLY, *PAUDIO_ENGINE_HOST_REPLY;

typedef HRESULT (WINAPI *PAUDIO_ENGINE_HOST_ROUTINE)(DWORD SessionId, const AUDIO_ENGINE_HOST_REQUEST *Request, HANDLE ReadyEvent);
typedef HRESULT (WINAPI *PAUDIO_LISTEN_ROUTINE)(const GUID *Endpoint, const HANDLE Stop[2]);
