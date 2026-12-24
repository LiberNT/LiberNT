/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the capabilities and the buffer locations a software mixed device reports
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <wingdi.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <dsound.h>

static const struct
{
    DWORD Flags;
    HRESULT Mono, Stereo;
    DWORD Caps;
} Buffers[] =
{
    { DSBCAPS_LOCHARDWARE, DSERR_UNSUPPORTED, DSERR_UNSUPPORTED, 0 },
    { DSBCAPS_LOCHARDWARE | DSBCAPS_STATIC, DSERR_UNSUPPORTED, DSERR_UNSUPPORTED, 0 },
    { DSBCAPS_LOCHARDWARE | DSBCAPS_CTRL3D, DSERR_UNSUPPORTED, DSERR_INVALIDPARAM, 0 },
    { DSBCAPS_CTRL3D, DS_OK, DSERR_INVALIDPARAM, DSBCAPS_CTRL3D | DSBCAPS_LOCSOFTWARE },
    { DSBCAPS_CTRL3D | DSBCAPS_CTRLPAN, DSERR_INVALIDPARAM, DSERR_INVALIDPARAM, 0 },
    { DSBCAPS_CTRLVOLUME, DS_OK, DS_OK, DSBCAPS_CTRLVOLUME | DSBCAPS_LOCSOFTWARE },
    { DSBCAPS_LOCDEFER, DS_OK, DS_OK, DSBCAPS_LOCDEFER },
    { DSBCAPS_LOCDEFER | DSBCAPS_CTRLVOLUME, DS_OK, DS_OK, DSBCAPS_LOCDEFER | DSBCAPS_CTRLVOLUME },
    { DSBCAPS_LOCDEFER | DSBCAPS_CTRL3D, DS_OK, DSERR_INVALIDPARAM, DSBCAPS_LOCDEFER | DSBCAPS_CTRL3D },
    { DSBCAPS_LOCDEFER | DSBCAPS_LOCHARDWARE, DSERR_INVALIDPARAM, DSERR_INVALIDPARAM, 0 },
    { DSBCAPS_LOCDEFER | DSBCAPS_LOCSOFTWARE, DSERR_INVALIDPARAM, DSERR_INVALIDPARAM, 0 },
};

static void
InitFormat(WAVEFORMATEX *Format, WORD Channels, DWORD Rate)
{
    ZeroMemory(Format, sizeof(*Format));
    Format->wFormatTag = WAVE_FORMAT_PCM;
    Format->nChannels = Channels;
    Format->nSamplesPerSec = Rate;
    Format->wBitsPerSample = 16;
    Format->nBlockAlign = Channels * 2;
    Format->nAvgBytesPerSec = Rate * Format->nBlockAlign;
}

static void
CheckState_(unsigned int Line, IDirectSoundBuffer *Buffer, DWORD Caps, DWORD Expected)
{
    DSBCAPS BufferCaps = { sizeof(BufferCaps) };
    DWORD Status = 0xDEADBEEF;

    IDirectSoundBuffer_GetCaps(Buffer, &BufferCaps);
    IDirectSoundBuffer_GetStatus(Buffer, &Status);
    ok_(__FILE__, Line)(BufferCaps.dwFlags == Caps, "The caps are 0x%lx, expected 0x%lx\n", BufferCaps.dwFlags, Caps);
    ok_(__FILE__, Line)(Status == Expected, "The status is 0x%lx, expected 0x%lx\n", Status, Expected);
}
#define CheckState(Buffer, Caps, Expected) CheckState_(__LINE__, Buffer, Caps, Expected)

static void
TestSecondary(IDirectSound8 *Device)
{
    DWORD Located, Playing = DSBSTATUS_PLAYING | DSBSTATUS_LOOPING;
    IDirectSoundBuffer8 *Buffer8;
    IDirectSoundBuffer *Buffer;
    HRESULT hr, Expected;
    WAVEFORMATEX Format;
    DSBUFFERDESC Desc;
    unsigned int Index;
    WORD Channels;

    for (Index = 0; Index < ARRAYSIZE(Buffers); Index++)
    {
        for (Channels = 1; Channels <= 2; Channels++)
        {
            InitFormat(&Format, Channels, 22050);
            ZeroMemory(&Desc, sizeof(Desc));
            Desc.dwSize = sizeof(Desc);
            Desc.dwFlags = Buffers[Index].Flags;
            Desc.dwBufferBytes = 44100;
            Desc.lpwfxFormat = &Format;
            Buffer = NULL;
            hr = IDirectSound8_CreateSoundBuffer(Device, &Desc, &Buffer, NULL);
            Expected = Channels == 1 ? Buffers[Index].Mono : Buffers[Index].Stereo;
            ok(hr == Expected, "Flags 0x%lx, %u channels: 0x%lx, expected 0x%lx\n", Desc.dwFlags, Channels, hr, Expected);
            if (FAILED(hr))
                continue;

            Located = Desc.dwFlags & DSBCAPS_LOCDEFER ? DSBSTATUS_LOCSOFTWARE : 0;
            CheckState(Buffer, Buffers[Index].Caps, 0);
            ok_hex(IDirectSoundBuffer_Play(Buffer, 0, 0, DSBPLAY_LOOPING), DS_OK);
            CheckState(Buffer, Buffers[Index].Caps, Playing | Located);
            ok_hex(IDirectSoundBuffer_Stop(Buffer), DS_OK);
            CheckState(Buffer, Buffers[Index].Caps, 0);
            if (Located)
            {
                hr = IDirectSoundBuffer_QueryInterface(Buffer, &IID_IDirectSoundBuffer8, (void **)&Buffer8);
                ok_hex(hr, S_OK);
                hr = IDirectSoundBuffer8_AcquireResources(Buffer8, DSBPLAY_LOCSOFTWARE, 0, NULL);
                ok_hex(hr, DS_OK);
                CheckState(Buffer, Buffers[Index].Caps, Located);
                IDirectSoundBuffer8_Release(Buffer8);
            }
            IDirectSoundBuffer_Release(Buffer);
        }
    }
}

static void
TestPrimary(IDirectSound8 *Device)
{
    static const DWORD Rates[] = { 22050, 44100, 96000 };
    DSBUFFERDESC Desc = { sizeof(Desc), DSBCAPS_PRIMARYBUFFER };
    DSBCAPS Caps = { sizeof(Caps) };
    IDirectSoundBuffer *Buffer;
    WAVEFORMATEX Format;
    unsigned int Index;
    HRESULT hr;

    hr = IDirectSound8_CreateSoundBuffer(Device, &Desc, &Buffer, NULL);
    ok_hex(hr, DS_OK);
    if (FAILED(hr))
        return;
    for (Index = 0; Index < ARRAYSIZE(Rates); Index++)
    {
        InitFormat(&Format, 2, Rates[Index]);
        ok_hex(IDirectSoundBuffer_SetFormat(Buffer, &Format), DS_OK);
        ok_hex(IDirectSoundBuffer_GetCaps(Buffer, &Caps), DS_OK);
        ok(Caps.dwBufferBytes == 32768, "Rate %lu: the primary buffer has %lu bytes\n", Rates[Index], Caps.dwBufferBytes);
        ok(Caps.dwFlags == (DSBCAPS_PRIMARYBUFFER | DSBCAPS_LOCSOFTWARE), "The flags are 0x%lx\n", Caps.dwFlags);
    }
    IDirectSoundBuffer_Release(Buffer);
}

static void
TestDevice(void)
{
    const DWORD Expected = DSCAPS_PRIMARYMONO | DSCAPS_PRIMARYSTEREO | DSCAPS_PRIMARY8BIT | DSCAPS_PRIMARY16BIT |
                           DSCAPS_CONTINUOUSRATE | DSCAPS_SECONDARYMONO | DSCAPS_SECONDARYSTEREO |
                           DSCAPS_SECONDARY8BIT | DSCAPS_SECONDARY16BIT;
    DSCAPS Caps = { sizeof(Caps) };
    DWORD Certified = 0xDEADBEEF;
    IDirectSound8 *Device;
    HRESULT hr;

    hr = DirectSoundCreate8(NULL, &Device, NULL);
    if (hr == DSERR_NODRIVER)
    {
        skip("There is no playback device\n");
        return;
    }
    ok_hex(hr, DS_OK);
    ok_hex(IDirectSound8_SetCooperativeLevel(Device, GetDesktopWindow(), DSSCL_PRIORITY), DS_OK);
    ok_hex(IDirectSound8_GetCaps(Device, &Caps), DS_OK);
    ok(Caps.dwFlags == Expected, "The device caps are 0x%lx, expected 0x%lx\n", Caps.dwFlags, Expected);
    ok_hex(IDirectSound8_VerifyCertification(Device, &Certified), DS_OK);
    ok(Certified == DS_UNCERTIFIED, "Certified is %lu\n", Certified);
    TestSecondary(Device);
    TestPrimary(Device);
    IDirectSound8_Release(Device);
}

static void
TestCapture(BOOL Version8)
{
    DSCCAPS Caps = { sizeof(Caps) };
    IDirectSoundCaptureBuffer *Buffer;
    IDirectSoundCapture *Capture;
    DSCBCAPS BufferCaps;
    DSCBUFFERDESC Desc;
    WAVEFORMATEX Format;
    unsigned int Bit;
    HRESULT hr, Expected;

    if (Version8)
        hr = DirectSoundCaptureCreate8(NULL, (IDirectSoundCapture8 **)&Capture, NULL);
    else
        hr = DirectSoundCaptureCreate(NULL, &Capture, NULL);
    if (hr == DSERR_NODRIVER)
    {
        skip("There is no recording device\n");
        return;
    }
    ok_hex(hr, DS_OK);
    ok_hex(IDirectSoundCapture_GetCaps(Capture, &Caps), DS_OK);
    ok(Caps.dwFlags == DSCCAPS_MULTIPLECAPTURE && Caps.dwFormats == 0xFFFFF && Caps.dwChannels == 2,
       "The capture caps are 0x%lx 0x%lx %lu\n", Caps.dwFlags, Caps.dwFormats, Caps.dwChannels);

    InitFormat(&Format, 2, 44100);
    for (Bit = 0; Bit < 32; Bit++)
    {
        ZeroMemory(&Desc, sizeof(Desc));
        Desc.dwSize = sizeof(Desc);
        Desc.dwFlags = 1u << Bit;
        Desc.dwBufferBytes = 17640;
        Desc.lpwfxFormat = &Format;
        Expected = DSERR_INVALIDPARAM;
        if (Desc.dwFlags == DSCBCAPS_WAVEMAPPED)
            Expected = DS_OK;
        else if (Desc.dwFlags == DSCBCAPS_CTRLFX)
            Expected = Version8 ? DS_OK : DSERR_DS8_REQUIRED;
        hr = IDirectSoundCapture_CreateCaptureBuffer(Capture, &Desc, &Buffer, NULL);
        ok(hr == Expected, "Version 8 %d, capture flags 0x%lx: 0x%lx, expected 0x%lx\n",
           Version8, Desc.dwFlags, hr, Expected);
        if (FAILED(hr))
            continue;
        BufferCaps.dwSize = sizeof(BufferCaps);
        ok_hex(IDirectSoundCaptureBuffer_GetCaps(Buffer, &BufferCaps), DS_OK);
        ok(BufferCaps.dwFlags == Desc.dwFlags, "The capture buffer caps are 0x%lx\n", BufferCaps.dwFlags);
        IDirectSoundCaptureBuffer_Release(Buffer);
    }
    IDirectSoundCapture_Release(Capture);
}

START_TEST(caps)
{
    CoInitialize(NULL);
    TestDevice();
    TestCapture(FALSE);
    TestCapture(TRUE);
    CoUninitialize();
}
