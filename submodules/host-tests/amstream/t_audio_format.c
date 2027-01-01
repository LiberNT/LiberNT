/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An audio stream refuses a format without a block size and does not judge the other sizes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define INITGUID
#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <guiddef.h>

DEFINE_GUID(GUID_NULL, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);

#include "dll/directx/wine/amstream/audiostream.c"
#include <hostcheck.h>

void WINAPI EnterCriticalSection(LPCRITICAL_SECTION Section) { }
void WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Section) { }
const char *wine_dbg_sprintf(const char *Format, ...) { return ""; }
void strmbase_dump_media_type(const AM_MEDIA_TYPE *Type) { }
int ros_dbg_log(enum __wine_debug_class Class, struct __wine_debug_channel *Channel, const char *File,
                const char *Function, const int Line, const char *Format, ...) { return 0; }
HRESULT WINAPI CopyMediaType(AM_MEDIA_TYPE *Target, const AM_MEDIA_TYPE *Source) { *Target = *Source; return S_OK; }

static ULONG WINAPI Pin_AddRef(IPin *Pin) { return 2; }
static HRESULT WINAPI Pin_QueryDirection(IPin *Pin, PIN_DIRECTION *Direction) { *Direction = PINDIR_OUTPUT; return S_OK; }
static IPinVtbl PinVtbl = { .AddRef = Pin_AddRef, .QueryDirection = Pin_QueryDirection };
static IPin Peer = { &PinVtbl };

static void Check(const char *Name, WAVEFORMATEX Format, HRESULT Expected)
{
    AM_MEDIA_TYPE Type = { .majortype = MEDIATYPE_Audio, .subtype = MEDIASUBTYPE_PCM, .formattype = FORMAT_WaveFormatEx,
                           .cbFormat = sizeof(Format), .pbFormat = (BYTE *)&Format };
    struct audio_stream Stream = { .IPin_iface = { &audio_sink_vtbl },
                                   .IAudioMediaStream_iface = { &audio_IAudioMediaStream_vtbl } };
    HRESULT Result;

    Result = IPin_ReceiveConnection(&Stream.IPin_iface, &Peer, &Type);
    HOST_CHECK_MSG(Result == Expected, "%s: the connection returned %08x", Name, (unsigned)Result);
    HOST_CHECK_MSG((Stream.peer != NULL) == (Expected == S_OK), "%s: the peer is %p", Name, Stream.peer);

    Stream.peer = NULL;
    Result = IAudioMediaStream_SetFormat(&Stream.IAudioMediaStream_iface, &Format);
    HOST_CHECK_MSG(Result == Expected, "%s: the format returned %08x", Name, (unsigned)Result);
    HOST_CHECK_MSG((Stream.format.wFormatTag != 0) == (Expected == S_OK), "%s: the format has the tag %u", Name,
                   Stream.format.wFormatTag);
}

int main(void)
{
    static const WAVEFORMATEX Good = { WAVE_FORMAT_PCM, 2, 44100, 176400, 4, 16, 0 };
    WAVEFORMATEX Format;

    Check("a good format", Good, S_OK);
    Format = Good; Format.wFormatTag = WAVE_FORMAT_PCM + 1;
    Check("another tag", Format, E_INVALIDARG);
    Format = Good; Format.nBlockAlign = 0;
    Check("no block size", Format, E_INVALIDARG);
    Format = Good; Format.nBlockAlign = 3;
    Check("a wrong block size", Format, S_OK);
    Format = Good; Format.nChannels = 0;
    Check("no channels", Format, S_OK);
    Format = Good; Format.nSamplesPerSec = 0;
    Check("no rate", Format, S_OK);
    Format = Good; Format.nAvgBytesPerSec = 0;
    Check("no byte rate", Format, S_OK);
    Format = Good; Format.wBitsPerSample = 0;
    Check("no bits", Format, S_OK);
    Format = Good; Format.cbSize = 22;
    Check("extra bytes", Format, S_OK);
    return HOST_CHECK_DONE();
}
