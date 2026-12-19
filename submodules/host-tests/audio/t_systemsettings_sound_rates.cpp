/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Sound page offers every sample rate the device takes, not only the one in use
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <algorithm>
#include <set>
#include <utility>
#include <vector>
#include <windows.h>
#include <initguid.h>
#include "base/applications/systemsettings/soundformats.h"
#include <hostcheck.h>

struct CLIENT : public IAudioClient
{
    std::set<DWORD> Rates;
    std::set<WORD> Depths;

    STDMETHODIMP QueryInterface(REFIID, void **) override { return E_NOINTERFACE; }
    STDMETHODIMP_(ULONG) AddRef() override { return 1; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP Initialize(AUDCLNT_SHAREMODE, DWORD, REFERENCE_TIME, REFERENCE_TIME, const WAVEFORMATEX *, LPCGUID) override { return E_NOTIMPL; }
    STDMETHODIMP GetBufferSize(UINT32 *) override { return E_NOTIMPL; }
    STDMETHODIMP GetStreamLatency(REFERENCE_TIME *) override { return E_NOTIMPL; }
    STDMETHODIMP GetCurrentPadding(UINT32 *) override { return E_NOTIMPL; }
    STDMETHODIMP GetMixFormat(WAVEFORMATEX **) override { return E_NOTIMPL; }
    STDMETHODIMP GetDevicePeriod(REFERENCE_TIME *, REFERENCE_TIME *) override { return E_NOTIMPL; }
    STDMETHODIMP Start() override { return E_NOTIMPL; }
    STDMETHODIMP Stop() override { return E_NOTIMPL; }
    STDMETHODIMP Reset() override { return E_NOTIMPL; }
    STDMETHODIMP SetEventHandle(HANDLE) override { return E_NOTIMPL; }
    STDMETHODIMP GetService(REFIID, void **) override { return E_NOTIMPL; }

    STDMETHODIMP IsFormatSupported(AUDCLNT_SHAREMODE Mode, const WAVEFORMATEX *Format, WAVEFORMATEX **Closest) override
    {
        const WAVEFORMATEXTENSIBLE *Full = (const WAVEFORMATEXTENSIBLE *)Format;

        HOST_CHECK(Mode == AUDCLNT_SHAREMODE_EXCLUSIVE && !Closest);
        HOST_CHECK(Format->wFormatTag == WAVE_FORMAT_EXTENSIBLE && Format->nChannels == 2);
        return Rates.count(Format->nSamplesPerSec) && Depths.count(Full->Samples.wValidBitsPerSample) ?
               S_OK : AUDCLNT_E_UNSUPPORTED_FORMAT;
    }
};

static void Check(const std::set<DWORD> &Rates, const std::set<WORD> &Depths, DWORD MixRate)
{
    std::set<std::pair<DWORD, WORD>> Expected, Found;
    CLIENT Client;
    WAVEFORMATEX Mix = {};

    Client.Rates = Rates;
    Client.Depths = Depths;
    Mix.nChannels = 2;
    Mix.nSamplesPerSec = MixRate;
    for (DWORD Rate : Rates)
    {
        for (WORD Depth : Depths)
            Expected.insert({ Rate, Depth });
    }
    std::vector<WAVEFORMATEXTENSIBLE> Formats = AudioFormats(&Client, &Mix);
    for (const WAVEFORMATEXTENSIBLE &Format : Formats)
        Found.insert({ Format.Format.nSamplesPerSec, Format.Samples.wValidBitsPerSample });
    HOST_CHECK(Found == Expected);
    HOST_CHECK(Formats.size() == Expected.size());
}

int main(void)
{
    static const std::set<DWORD> Hdmi = { 32000, 44100, 48000, 88200, 96000, 176400, 192000 };

    Check(Hdmi, { 16, 24 }, 192000);
    Check(Hdmi, { 16, 24 }, 48000);
    Check({ 48000 }, { 16 }, 48000);
    /* A rate outside the list is offered when the device runs at it */
    Check({ 37800, 48000 }, { 16 }, 37800);
    Check({}, {}, 48000);
    return HOST_CHECK_DONE();
}
