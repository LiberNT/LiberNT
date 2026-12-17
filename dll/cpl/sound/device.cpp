/*
 * PROJECT:     LiberNT Sound Control Panel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Properties of one device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sound.h"

#define WM_VOLUME_CHANGED (WM_APP + 1)
#define BALANCE_RANGE 100

#define TEST_RATE 48000
#define TEST_MILLISECONDS 700
#define TEST_FREQUENCY 660
#define TEST_AMPLITUDE 8000
#define HUNDRED_NANOSECONDS_PER_MILLISECOND 10000

static Reference<IAudioClient> Playing;

/* A change that comes from this panel needs no answer */
static const GUID OwnChange = { 0x7d1b5a52, 0x9f2e, 0x4c1a, { 0x8b, 0x60, 0x2d, 0x94, 0xe1, 0x5c, 0x37, 0x0a } };

static
void
CALLBACK
EndTest(
    _In_ HWND Window,
    _In_ UINT Message,
    _In_ UINT_PTR Timer,
    _In_ DWORD Time)
{
    UNREFERENCED_PARAMETER(Message);
    UNREFERENCED_PARAMETER(Time);
    KillTimer(Window, Timer);
    if (Playing != NULL)
        Playing->Stop();
    Playing.Release();
}

/* A tone on the left side and then one on the right side, both with soft ends */
BOOL
PlayTest(
    _In_ IMMDevice *Device)
{
    static const UINT Frames = TEST_RATE * TEST_MILLISECONDS / 1000, Soft = TEST_RATE / 50;
    static const REFERENCE_TIME Duration = 2LL * TEST_MILLISECONDS * HUNDRED_NANOSECONDS_PER_MILLISECOND;
    const WAVEFORMATEX Format = { WAVE_FORMAT_PCM, 2, TEST_RATE, TEST_RATE * 4, 4, 16, 0 };
    Reference<IAudioRenderClient> Render;
    UINT i, Side, Level;
    BYTE *Data;

    if (Playing != NULL)
        Playing->Stop();
    if (FAILED(Device->Activate(__uuidof(IAudioClient), CLSCTX_INPROC_SERVER, NULL, Playing.ReceiveVoid())))
        return FALSE;
    if (FAILED(Playing->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY, Duration, 0, &Format, NULL)) ||
        FAILED(Playing->GetService(__uuidof(IAudioRenderClient), Render.ReceiveVoid())) || FAILED(Render->GetBuffer(2 * Frames, &Data)))
    {
        Playing.Release();
        return FALSE;
    }
    ZeroMemory(Data, 2 * Frames * Format.nBlockAlign);
    for (Side = 0; Side < 2; Side++)
    {
        for (i = 0; i < Frames; i++)
        {
            /* A triangle wave needs no table and no mathematics library */
            const int Phase = static_cast<int>(static_cast<ULONGLONG>(i) * TEST_FREQUENCY * 4 * TEST_AMPLITUDE / TEST_RATE % (4 * TEST_AMPLITUDE));
            const int Wave = Phase < 2 * TEST_AMPLITUDE ? Phase - TEST_AMPLITUDE : 3 * TEST_AMPLITUDE - Phase;

            Level = std::min(std::min(i, Frames - i), Soft);
            reinterpret_cast<SHORT *>(Data)[2 * (Side * Frames + i) + Side] = static_cast<SHORT>(Wave * static_cast<int>(Level) / static_cast<int>(Soft));
        }
    }
    if (FAILED(Render->ReleaseBuffer(2 * Frames, 0)) || FAILED(Playing->Start()))
    {
        Playing.Release();
        return FALSE;
    }
    SetTimer(NULL, 0, 2 * TEST_MILLISECONDS + 500, EndTest);
    return TRUE;
}

typedef struct _PROPERTIES
{
    Reference<IMMDevice> Device;
    EDataFlow Flow;
    std::wstring Id;
    std::wstring Name;
    std::wstring Adapter;
    HICON Icon;
    Reference<IAudioEndpointVolume> Volume;
    Reference<IAudioEndpointVolumeCallback> Sink;
    std::vector<WAVEFORMATEXTENSIBLE> Formats;
} PROPERTIES;

class VolumeSink : public IAudioEndpointVolumeCallback
{
public:
    explicit VolumeSink(HWND Window) : m_References(1), m_Window(Window) {}
    virtual ~VolumeSink() {}

    STDMETHODIMP QueryInterface(REFIID Id, void **Object)
    {
        *Object = IsEqualIID(Id, IID_IUnknown) || IsEqualIID(Id, __uuidof(IAudioEndpointVolumeCallback)) ? this : NULL;
        if (*Object == NULL)
            return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() { return InterlockedIncrement(&m_References); }
    STDMETHODIMP_(ULONG) Release()
    {
        const LONG References = InterlockedDecrement(&m_References);

        if (References == 0)
            delete this;
        return References;
    }
    STDMETHODIMP OnNotify(PAUDIO_VOLUME_NOTIFICATION_DATA Data)
    {
        if (Data != NULL && !IsEqualGUID(Data->guidEventContext, OwnChange))
            PostMessageW(m_Window, WM_VOLUME_CHANGED, 0, 0);
        return S_OK;
    }

private:
    LONG m_References;
    HWND m_Window;
};

static
PROPERTIES *
PropertiesOf(
    _In_ HWND Dialog,
    _In_ UINT Message,
    _In_ LPARAM Data)
{
    if (Message == WM_INITDIALOG)
        SetWindowLongPtrW(Dialog, DWLP_USER, reinterpret_cast<const PROPSHEETPAGEW *>(Data)->lParam);
    return reinterpret_cast<PROPERTIES *>(GetWindowLongPtrW(Dialog, DWLP_USER));
}

/* The place and the kind of every plug, such as "Rear panel 3.5 mm jack" */
static
std::wstring
DescribeJacks(
    _In_ IMMDevice *Device)
{
    Reference<IDeviceTopology> Topology;
    Reference<IConnector> Connector, Other;
    Reference<IPart> Part;
    Reference<IKsJackDescription> Jacks;
    KSJACK_DESCRIPTION Jack;
    std::wstring Result;
    UINT Count = 0, i;

    if (SUCCEEDED(Device->Activate(__uuidof(IDeviceTopology), CLSCTX_INPROC_SERVER, NULL, Topology.ReceiveVoid())) &&
        SUCCEEDED(Topology->GetConnector(0, Connector.Receive())) && SUCCEEDED(Connector->GetConnectedTo(Other.Receive())) &&
        SUCCEEDED(Other->QueryInterface(__uuidof(IPart), Part.ReceiveVoid())) &&
        SUCCEEDED(Part->Activate(CLSCTX_INPROC_SERVER, __uuidof(IKsJackDescription), Jacks.ReceiveVoid())))
    {
        Jacks->GetJackCount(&Count);
    }
    for (i = 0; i < Count; i++)
    {
        std::wstring Place, Kind;
        WCHAR Text[256];

        if (FAILED(Jacks->GetJackDescription(i, &Jack)))
            continue;
        Place = LoadText(IDS_JACK_PLACE + static_cast<UINT>(Jack.GeoLocation));
        Kind = LoadText(IDS_JACK_KIND + static_cast<UINT>(Jack.ConnectionType));
        if (Kind.empty())
            continue;
        StringCchPrintfW(Text, ARRAYSIZE(Text), LoadText(IDS_JACK).c_str(), Place.c_str(), Kind.c_str());
        StrTrimW(Text, L" ");
        if (!Result.empty())
            Result += L"\r\n";
        Result += Text;
    }
    return Result.empty() ? LoadText(IDS_NO_JACK) : Result;
}

static
INT_PTR
CALLBACK
GeneralPage(
    _In_ HWND Dialog,
    _In_ UINT Message,
    _In_ WPARAM Parameter,
    _In_ LPARAM Data)
{
    PROPERTIES *Properties = PropertiesOf(Dialog, Message, Data);

    UNREFERENCED_PARAMETER(Parameter);
    if (Message != WM_INITDIALOG)
        return FALSE;

    /* TODO: let the user rename the device, switch it off and choose another icon */
    SendDlgItemMessageW(Dialog, IDC_DEVICE_ICON, STM_SETICON, reinterpret_cast<WPARAM>(Properties->Icon), 0);
    SetDlgItemTextW(Dialog, IDC_DEVICE_NAME, Properties->Name.c_str());
    SetDlgItemTextW(Dialog, IDC_CONTROLLER, Properties->Adapter.c_str());
    SetDlgItemTextW(Dialog, IDC_JACKS, DescribeJacks(Properties->Device).c_str());
    return TRUE;
}

/* The balance is the difference between the two sides, as a part of the louder one */
static
void
ShowVolume(
    _In_ HWND Dialog,
    _In_ const PROPERTIES *Properties)
{
    float Level = 0, Left = 0, Right = 0;
    UINT Channels = 0;
    BOOL Mute = FALSE;
    int Percent, Balance = 0;

    Properties->Volume->GetMasterVolumeLevelScalar(&Level);
    Properties->Volume->GetMute(&Mute);
    Properties->Volume->GetChannelCount(&Channels);
    if (Channels >= 2 && SUCCEEDED(Properties->Volume->GetChannelVolumeLevelScalar(0, &Left)) &&
        SUCCEEDED(Properties->Volume->GetChannelVolumeLevelScalar(1, &Right)) && std::max(Left, Right) > 0)
    {
        Balance = static_cast<int>((Right - Left) / std::max(Left, Right) * BALANCE_RANGE + (Right >= Left ? 0.5f : -0.5f));
    }
    Percent = static_cast<int>(Level * 100 + 0.5f);
    SendDlgItemMessageW(Dialog, IDC_LEVEL, TBM_SETPOS, TRUE, Percent);
    SetDlgItemInt(Dialog, IDC_LEVEL_TEXT, Percent, FALSE);
    CheckDlgButton(Dialog, IDC_MUTE, Mute ? BST_CHECKED : BST_UNCHECKED);
    SendDlgItemMessageW(Dialog, IDC_BALANCE, TBM_SETPOS, TRUE, Balance);
    EnableWindow(GetDlgItem(Dialog, IDC_BALANCE), Channels >= 2);
}

static
void
SetBalance(
    _In_ HWND Dialog,
    _In_ const PROPERTIES *Properties)
{
    const int Balance = static_cast<int>(SendDlgItemMessageW(Dialog, IDC_BALANCE, TBM_GETPOS, 0, 0));
    float Level = 0;

    if (FAILED(Properties->Volume->GetMasterVolumeLevelScalar(&Level)))
        return;
    Properties->Volume->SetChannelVolumeLevelScalar(0, Balance > 0 ? Level * static_cast<float>(BALANCE_RANGE - Balance) / BALANCE_RANGE : Level, &OwnChange);
    Properties->Volume->SetChannelVolumeLevelScalar(1, Balance < 0 ? Level * static_cast<float>(BALANCE_RANGE + Balance) / BALANCE_RANGE : Level, &OwnChange);
}

static
INT_PTR
CALLBACK
LevelsPage(
    _In_ HWND Dialog,
    _In_ UINT Message,
    _In_ WPARAM Parameter,
    _In_ LPARAM Data)
{
    PROPERTIES *Properties = PropertiesOf(Dialog, Message, Data);
    int Percent;

    if (Properties == NULL)
        return FALSE;
    switch (Message)
    {
        case WM_INITDIALOG:
            SendDlgItemMessageW(Dialog, IDC_LEVEL, TBM_SETRANGE, FALSE, MAKELPARAM(0, 100));
            SendDlgItemMessageW(Dialog, IDC_LEVEL, TBM_SETPAGESIZE, 0, 10);
            SendDlgItemMessageW(Dialog, IDC_BALANCE, TBM_SETRANGEMIN, FALSE, -BALANCE_RANGE);
            SendDlgItemMessageW(Dialog, IDC_BALANCE, TBM_SETRANGEMAX, FALSE, BALANCE_RANGE);
            SendDlgItemMessageW(Dialog, IDC_BALANCE, TBM_SETTICFREQ, BALANCE_RANGE, 0);
            *Properties->Sink.Receive() = new VolumeSink(Dialog);
            Properties->Volume->RegisterControlChangeNotify(Properties->Sink);
            ShowVolume(Dialog, Properties);
            return TRUE;

        case WM_VOLUME_CHANGED:
            ShowVolume(Dialog, Properties);
            return TRUE;

        case WM_HSCROLL:
            if (reinterpret_cast<HWND>(Data) == GetDlgItem(Dialog, IDC_BALANCE))
            {
                SetBalance(Dialog, Properties);
                return TRUE;
            }
            Percent = static_cast<int>(SendDlgItemMessageW(Dialog, IDC_LEVEL, TBM_GETPOS, 0, 0));
            SetDlgItemInt(Dialog, IDC_LEVEL_TEXT, Percent, FALSE);
            Properties->Volume->SetMasterVolumeLevelScalar(static_cast<float>(Percent) / 100, &OwnChange);
            return TRUE;

        case WM_COMMAND:
            if (LOWORD(Parameter) == IDC_MUTE)
                Properties->Volume->SetMute(IsDlgButtonChecked(Dialog, IDC_MUTE) == BST_CHECKED, &OwnChange);
            return TRUE;

        case WM_DESTROY:
            Properties->Volume->UnregisterControlChangeNotify(Properties->Sink);
            Properties->Sink.Release();
            return TRUE;
    }
    return FALSE;
}

static
BOOL
IsSameFormat(
    _In_ const WAVEFORMATEXTENSIBLE &First,
    _In_ const WAVEFORMATEXTENSIBLE &Second)
{
    return First.Format.nChannels == Second.Format.nChannels && First.Format.nSamplesPerSec == Second.Format.nSamplesPerSec &&
           First.Format.wBitsPerSample == Second.Format.wBitsPerSample && First.Samples.wValidBitsPerSample == Second.Samples.wValidBitsPerSample;
}

/* The formats that the device itself takes */
static
void
ReadFormats(
    _Inout_ PROPERTIES *Properties)
{
    static const DWORD Rates[] = { 44100, 48000, 88200, 96000, 176400, 192000 };
    static const WORD Sizes[][2] = { { 16, 16 }, { 24, 24 }, { 24, 32 }, { 32, 32 } };
    Reference<IAudioClient> Client;
    WAVEFORMATEXTENSIBLE Format;
    WAVEFORMATEX *Mix = NULL;
    UINT i, j;

    if (FAILED(Properties->Device->Activate(__uuidof(IAudioClient), CLSCTX_INPROC_SERVER, NULL, Client.ReceiveVoid())) || FAILED(Client->GetMixFormat(&Mix)))
        return;
    for (i = 0; i < ARRAYSIZE(Sizes); i++)
    {
        for (j = 0; j < ARRAYSIZE(Rates); j++)
        {
            ZeroMemory(&Format, sizeof(Format));
            Format.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
            Format.Format.nChannels = Mix->nChannels;
            Format.Format.nSamplesPerSec = Rates[j];
            Format.Format.wBitsPerSample = Sizes[i][1];
            Format.Format.nBlockAlign = static_cast<WORD>(Mix->nChannels * Sizes[i][1] / 8);
            Format.Format.nAvgBytesPerSec = Rates[j] * Format.Format.nBlockAlign;
            Format.Format.cbSize = sizeof(Format) - sizeof(Format.Format);
            Format.Samples.wValidBitsPerSample = Sizes[i][0];
            Format.dwChannelMask = Mix->wFormatTag == WAVE_FORMAT_EXTENSIBLE ? reinterpret_cast<const WAVEFORMATEXTENSIBLE *>(Mix)->dwChannelMask :
                                   Mix->nChannels == 1 ? KSAUDIO_SPEAKER_MONO : KSAUDIO_SPEAKER_STEREO;
            Format.SubFormat = KSDATAFORMAT_SUBTYPE_PCM;
            if (Client->IsFormatSupported(AUDCLNT_SHAREMODE_EXCLUSIVE, &Format.Format, NULL) == S_OK)
                Properties->Formats.push_back(Format);
        }
    }
    CoTaskMemFree(Mix);
}

static
void
SelectFormat(
    _In_ HWND Dialog,
    _In_ const PROPERTIES *Properties)
{
    const HWND List = GetDlgItem(Dialog, IDC_FORMATS);
    Reference<IPropertyStore> Store;
    WAVEFORMATEXTENSIBLE Current;
    PROPVARIANT Value;
    size_t i;

    ZeroMemory(&Current, sizeof(Current));
    PropVariantInit(&Value);
    if (MMDevGetDeviceFormat(Properties->Id.c_str(), &Current) != ERROR_SUCCESS && SUCCEEDED(Properties->Device->OpenPropertyStore(STGM_READ, Store.Receive())) &&
        SUCCEEDED(Store->GetValue(PKEY_AudioEngine_DeviceFormat, &Value)) && Value.vt == VT_BLOB && Value.blob.cbSize >= sizeof(Current))
    {
        CopyMemory(&Current, Value.blob.pBlobData, sizeof(Current));
    }
    PropVariantClear(&Value);
    ComboBox_SetCurSel(List, -1);
    for (i = 0; i < Properties->Formats.size(); i++)
    {
        if (IsSameFormat(Properties->Formats[i], Current))
            ComboBox_SetCurSel(List, static_cast<int>(i));
    }
}

static
INT_PTR
CALLBACK
AdvancedPage(
    _In_ HWND Dialog,
    _In_ UINT Message,
    _In_ WPARAM Parameter,
    _In_ LPARAM Data)
{
    PROPERTIES *Properties = PropertiesOf(Dialog, Message, Data);
    const HWND List = GetDlgItem(Dialog, IDC_FORMATS);
    WCHAR Text[128];
    int Index;

    if (Properties == NULL)
        return FALSE;
    switch (Message)
    {
        case WM_INITDIALOG:
            ReadFormats(Properties);
            for (const WAVEFORMATEXTENSIBLE &Format : Properties->Formats)
            {
                StringCchPrintfW(Text, ARRAYSIZE(Text), LoadText(IDS_FORMAT).c_str(), Format.Format.nChannels, Format.Samples.wValidBitsPerSample, Format.Format.nSamplesPerSec);
                ComboBox_AddString(List, Text);
            }
            SelectFormat(Dialog, Properties);
            EnableWindow(List, !Properties->Formats.empty());
            ShowWindow(GetDlgItem(Dialog, IDC_TEST), Properties->Flow == eRender ? SW_SHOW : SW_HIDE);
            return TRUE;

        case WM_COMMAND:
            if (LOWORD(Parameter) == IDC_FORMATS && HIWORD(Parameter) == CBN_SELCHANGE)
                PropSheet_Changed(GetParent(Dialog), Dialog);
            if (LOWORD(Parameter) == IDC_RESTORE)
            {
                MMDevSetDeviceFormat(Properties->Id.c_str(), NULL);
                SelectFormat(Dialog, Properties);
            }
            if (LOWORD(Parameter) == IDC_TEST && !PlayTest(Properties->Device))
                MessageBoxW(Dialog, LoadText(IDS_CANNOT_PLAY).c_str(), Properties->Name.c_str(), MB_OK | MB_ICONERROR);
            return TRUE;

        case WM_NOTIFY:
            if (reinterpret_cast<const NMHDR *>(Data)->code != PSN_APPLY)
                return FALSE;
            Index = ComboBox_GetCurSel(List);
            if (Index >= 0 && static_cast<size_t>(Index) < Properties->Formats.size())
                MMDevSetDeviceFormat(Properties->Id.c_str(), &Properties->Formats[Index]);
            SetWindowLongPtrW(Dialog, DWLP_MSGRESULT, PSNRET_NOERROR);
            return TRUE;
    }
    return FALSE;
}

void
ShowDevice(
    _In_ HWND Parent,
    _In_ IMMDevice *Device,
    _In_ EDataFlow Flow)
{
    static const struct
    {
        UINT Dialog;
        UINT Title;
        DLGPROC Procedure;
    } Pages[] =
    {
        { IDD_DEVICE_GENERAL, IDS_GENERAL, GeneralPage },
        { IDD_DEVICE_LEVELS, IDS_LEVELS, LevelsPage },
        { IDD_DEVICE_ADVANCED, IDS_ADVANCED, AdvancedPage }
    };
    PROPSHEETPAGEW Sheets[ARRAYSIZE(Pages)];
    Reference<IPropertyStore> Store;
    PROPSHEETHEADERW Header;
    PROPERTIES Properties;
    DWORD State = 0;
    LPWSTR Id = NULL;
    UINT i;

    if (FAILED(Device->GetId(&Id)))
        return;
    Properties.Id = Id;
    CoTaskMemFree(Id);
    Device->AddRef();
    *Properties.Device.Receive() = Device;
    Properties.Flow = Flow;
    Device->GetState(&State);
    if (SUCCEEDED(Device->OpenPropertyStore(STGM_READ, Store.Receive())))
    {
        Properties.Name = ReadText(Store, PKEY_Device_DeviceDesc);
        Properties.Adapter = ReadText(Store, PKEY_DeviceInterface_FriendlyName);
    }
    Properties.Icon = ShellFrame::CreateGlyphIcon(DeviceGlyph(Store, Flow), MulDiv(32, GetDpiForWindow(Parent), USER_DEFAULT_SCREEN_DPI), GetSysColor(COLOR_WINDOWTEXT));
    ZeroMemory(Sheets, sizeof(Sheets));
    for (i = 0; i < ARRAYSIZE(Pages); i++)
    {
        Sheets[i].dwSize = sizeof(Sheets[i]);
        Sheets[i].dwFlags = PSP_USETITLE;
        Sheets[i].hInstance = Instance;
        Sheets[i].pszTemplate = MAKEINTRESOURCEW(Pages[i].Dialog);
        Sheets[i].pszTitle = MAKEINTRESOURCEW(Pages[i].Title);
        Sheets[i].pfnDlgProc = Pages[i].Procedure;
        Sheets[i].lParam = reinterpret_cast<LPARAM>(&Properties);
    }
    ZeroMemory(&Header, sizeof(Header));
    Header.dwSize = sizeof(Header);
    Header.dwFlags = PSH_PROPSHEETPAGE | PSH_PROPTITLE;
    Header.hwndParent = Parent;
    Header.hInstance = Instance;
    Header.pszCaption = Properties.Name.c_str();
    Header.ppsp = Sheets;

    /* A device that is not there has nothing but its name */
    Header.nPages = State == DEVICE_STATE_ACTIVE && SUCCEEDED(Device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_INPROC_SERVER, NULL, Properties.Volume.ReceiveVoid())) ?
                    ARRAYSIZE(Sheets) : 1;
    PropertySheetW(&Header);
    if (Properties.Icon != NULL)
        DestroyIcon(Properties.Icon);
}
