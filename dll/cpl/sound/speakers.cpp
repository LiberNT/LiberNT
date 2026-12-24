/*
 * PROJECT:     LiberNT Sound Control Panel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Lets the user choose how many speakers a device has
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sound.h"

static const WORD Setups[] = { 1, 2, 4, 6, 8 };

typedef struct _SETUP
{
    IMMDevice *Device;
    std::wstring Id;
    WAVEFORMATEXTENSIBLE Current;
    std::vector<WAVEFORMATEXTENSIBLE> Formats[ARRAYSIZE(Setups)];
} SETUP;

DWORD
SpeakerMask(
    _In_ WORD Channels)
{
    switch (Channels)
    {
        case 1: return KSAUDIO_SPEAKER_MONO;
        case 2: return KSAUDIO_SPEAKER_STEREO;
        case 4: return KSAUDIO_SPEAKER_QUAD;
        case 6: return KSAUDIO_SPEAKER_5POINT1_SURROUND;
        case 8: return KSAUDIO_SPEAKER_7POINT1_SURROUND;
        default: return KSAUDIO_SPEAKER_DIRECTOUT;
    }
}

static
const WAVEFORMATEXTENSIBLE &
SameQuality(
    _In_ const std::vector<WAVEFORMATEXTENSIBLE> &Formats,
    _In_ const WAVEFORMATEXTENSIBLE &Current)
{
    for (const WAVEFORMATEXTENSIBLE &Format : Formats)
    {
        if (Format.Format.nSamplesPerSec == Current.Format.nSamplesPerSec && Format.Samples.wValidBitsPerSample == Current.Samples.wValidBitsPerSample)
            return Format;
    }
    return Formats[0];
}

static
INT_PTR
CALLBACK
SpeakersDialog(
    _In_ HWND Dialog,
    _In_ UINT Message,
    _In_ WPARAM Parameter,
    _In_ LPARAM Data)
{
    SETUP *Setup = reinterpret_cast<SETUP *>(GetWindowLongPtrW(Dialog, DWLP_USER));
    const HWND List = GetDlgItem(Dialog, IDC_SPEAKERS);
    HRESULT Result;
    UINT i;
    int Row;

    switch (Message)
    {
        case WM_INITDIALOG:
            Setup = reinterpret_cast<SETUP *>(Data);
            SetWindowLongPtrW(Dialog, DWLP_USER, Data);
            for (i = 0; i < ARRAYSIZE(Setups); i++)
            {
                if (Setup->Formats[i].empty())
                    continue;
                Row = ListBox_AddString(List, LoadText(IDS_SPEAKERS + i).c_str());
                ListBox_SetItemData(List, Row, i);
                if (Setups[i] == Setup->Current.Format.nChannels)
                    ListBox_SetCurSel(List, Row);
            }
            return TRUE;

        case WM_COMMAND:
            Row = ListBox_GetCurSel(List);
            if (LOWORD(Parameter) == IDC_TEST && !PlayTest(Setup->Device))
                MessageBoxW(Dialog, LoadText(IDS_CANNOT_PLAY).c_str(), LoadText(IDS_NAME).c_str(), MB_OK | MB_ICONERROR);
            if (LOWORD(Parameter) == IDOK && Row >= 0)
            {
                i = static_cast<UINT>(ListBox_GetItemData(List, Row));
                if (Setups[i] != Setup->Current.Format.nChannels)
                {
                    Result = HRESULT_FROM_WIN32(MMDevSetDeviceFormat(Setup->Id.c_str(), &SameQuality(Setup->Formats[i], Setup->Current)));
                    if (SUCCEEDED(Result))
                        Result = WriteNumber(Setup->Device, PKEY_AudioEndpoint_PhysicalSpeakers, SpeakerMask(Setups[i]));
                    ReportFailure(Dialog, Result);
                    if (FAILED(Result))
                        return TRUE;
                }
            }
            if (LOWORD(Parameter) == IDOK || LOWORD(Parameter) == IDCANCEL)
            {
                StopTest();
                EndDialog(Dialog, LOWORD(Parameter));
            }
            return TRUE;
    }
    return FALSE;
}

void
ConfigureSpeakers(
    _In_ HWND Parent,
    _In_ IMMDevice *Device)
{
    LPWSTR Id = NULL;
    SETUP Setup;
    UINT i;

    if (FAILED(Device->GetId(&Id)))
        return;
    Setup.Device = Device;
    Setup.Id = Id;
    CoTaskMemFree(Id);
    ReadDeviceFormat(Device, Setup.Id.c_str(), &Setup.Current);
    for (i = 0; i < ARRAYSIZE(Setups); i++)
        ReadFormats(Device, Setups[i], &Setup.Formats[i]);
    DialogBoxParamW(Instance, MAKEINTRESOURCEW(IDD_SPEAKERS), Parent, SpeakersDialog, reinterpret_cast<LPARAM>(&Setup));
}
