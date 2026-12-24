/*
 * PROJECT:     LiberNT Sound Control Panel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Page that plays a recording device on a playback device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sound.h"

static const PROPERTYKEY ListenTarget = { { 0x24dbb0fc, 0x9311, 0x4b3d, { 0x9c, 0xf0, 0x18, 0xff, 0x15, 0x56, 0x39, 0xd4 } }, 0 };
static const PROPERTYKEY ListenEnabled = { { 0x24dbb0fc, 0x9311, 0x4b3d, { 0x9c, 0xf0, 0x18, 0xff, 0x15, 0x56, 0x39, 0xd4 } }, 1 };
static const PROPERTYKEY ListenSavesPower = { { 0x24dbb0fc, 0x9311, 0x4b3d, { 0x9c, 0xf0, 0x18, 0xff, 0x15, 0x56, 0x39, 0xd4 } }, 2 };

static std::vector<std::wstring> Targets;

static
void
FillTargets(
    _In_ HWND List,
    _In_ const std::wstring &Selected)
{
    Reference<IMMDeviceEnumerator> Enumerator;
    Reference<IMMDeviceCollection> Devices;
    UINT Count = 0, i;

    Targets.clear();
    ComboBox_AddString(List, LoadText(IDS_DEFAULT_PLAYBACK).c_str());
    ComboBox_SetCurSel(List, 0);
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), NULL, CLSCTX_INPROC_SERVER, __uuidof(IMMDeviceEnumerator), Enumerator.ReceiveVoid())) ||
        FAILED(Enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, Devices.Receive())))
    {
        return;
    }
    Devices->GetCount(&Count);
    for (i = 0; i < Count; i++)
    {
        Reference<IPropertyStore> Store;
        Reference<IMMDevice> Device;
        LPWSTR Id = NULL;

        if (FAILED(Devices->Item(i, Device.Receive())) || FAILED(Device->GetId(&Id)))
            continue;
        Targets.push_back(Id);
        CoTaskMemFree(Id);
        Device->OpenPropertyStore(STGM_READ, Store.Receive());
        ComboBox_AddString(List, ReadText(Store, PKEY_Device_FriendlyName).c_str());
        if (Targets.back() == Selected)
            ComboBox_SetCurSel(List, static_cast<int>(Targets.size()));
    }
}

static
HRESULT
SaveListen(
    _In_ HWND Dialog,
    _In_ IMMDevice *Device)
{
    const int Target = ComboBox_GetCurSel(GetDlgItem(Dialog, IDC_LISTEN_TARGET));
    HRESULT Result;

    Result = WriteText(Device, ListenTarget, Target > 0 && static_cast<size_t>(Target) <= Targets.size() ? Targets[Target - 1].c_str() : L"");
    if (SUCCEEDED(Result))
        Result = WriteBool(Device, ListenSavesPower, IsDlgButtonChecked(Dialog, IDC_LISTEN_SAVE_POWER) == BST_CHECKED);
    return SUCCEEDED(Result) ? WriteBool(Device, ListenEnabled, IsDlgButtonChecked(Dialog, IDC_LISTEN) == BST_CHECKED) : Result;
}

INT_PTR
CALLBACK
ListenPage(
    _In_ HWND Dialog,
    _In_ UINT Message,
    _In_ WPARAM Parameter,
    _In_ LPARAM Data)
{
    PROPERTIES *Properties = PropertiesOf(Dialog, Message, Data);
    Reference<IPropertyStore> Store;
    HRESULT Result;
    int IconSize;

    if (Properties == NULL)
        return FALSE;
    switch (Message)
    {
        case WM_INITDIALOG:
            Properties->Device->OpenPropertyStore(STGM_READ, Store.Receive());
            IconSize = MulDiv(32, GetDpiForWindow(Dialog), USER_DEFAULT_SCREEN_DPI);
            SendDlgItemMessageW(Dialog, IDC_LISTEN_FROM, STM_SETICON, reinterpret_cast<WPARAM>(ShellFrame::CreateGlyphIcon(L"mic_32_regular", IconSize, GetSysColor(COLOR_WINDOWTEXT))), 0);
            SendDlgItemMessageW(Dialog, IDC_LISTEN_ARROW, STM_SETICON, reinterpret_cast<WPARAM>(ShellFrame::CreateGlyphIcon(L"arrow_right_16_regular", IconSize / 2, GetSysColor(COLOR_WINDOWTEXT))), 0);
            SendDlgItemMessageW(Dialog, IDC_LISTEN_TO, STM_SETICON, reinterpret_cast<WPARAM>(ShellFrame::CreateGlyphIcon(L"speaker_2_32_regular", IconSize, GetSysColor(COLOR_WINDOWTEXT))), 0);
            CheckDlgButton(Dialog, IDC_LISTEN, ReadNumber(Store, ListenEnabled, FALSE) ? BST_CHECKED : BST_UNCHECKED);
            CheckRadioButton(Dialog, IDC_LISTEN_KEEP, IDC_LISTEN_SAVE_POWER, ReadNumber(Store, ListenSavesPower, FALSE) ? IDC_LISTEN_SAVE_POWER : IDC_LISTEN_KEEP);
            FillTargets(GetDlgItem(Dialog, IDC_LISTEN_TARGET), ReadText(Store, ListenTarget));
            return TRUE;

        case WM_COMMAND:
            if (HIWORD(Parameter) == (LOWORD(Parameter) == IDC_LISTEN_TARGET ? CBN_SELCHANGE : BN_CLICKED))
                PropSheet_Changed(GetParent(Dialog), Dialog);
            return TRUE;

        case WM_NOTIFY:
            if (reinterpret_cast<const NMHDR *>(Data)->code != PSN_APPLY)
                return FALSE;
            Result = SaveListen(Dialog, Properties->Device);
            ReportFailure(Dialog, Result);
            SetWindowLongPtrW(Dialog, DWLP_MSGRESULT, SUCCEEDED(Result) ? PSNRET_NOERROR : PSNRET_INVALID);
            return TRUE;

        case WM_DESTROY:
            for (const int Id : { IDC_LISTEN_FROM, IDC_LISTEN_ARROW, IDC_LISTEN_TO })
                DestroyIcon(reinterpret_cast<HICON>(SendDlgItemMessageW(Dialog, Id, STM_SETICON, 0, 0)));
            return TRUE;
    }
    return FALSE;
}
