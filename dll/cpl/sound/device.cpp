/*
 * PROJECT:     LiberNT Sound Control Panel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Properties of one device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sound.h"

#define WM_VOLUME_CHANGED (WM_APP + 1)
#define SIDES 2

#define TEST_RATE 48000
#define TEST_MILLISECONDS 700
#define TEST_TAIL 500
#define TEST_FREQUENCY 660
#define TEST_AMPLITUDE 8000
#define HUNDRED_NANOSECONDS_PER_MILLISECOND 10000

static Reference<IAudioClient> Playing;
static UINT_PTR PlayingTimer;
static UINT PlayingLength;

/* A change that comes from this panel needs no answer */
static const GUID OwnChange = { 0x7d1b5a52, 0x9f2e, 0x4c1a, { 0x8b, 0x60, 0x2d, 0x94, 0xe1, 0x5c, 0x37, 0x0a } };

void
StopTest(void)
{
    if (PlayingTimer != 0)
        KillTimer(NULL, PlayingTimer);
    PlayingTimer = 0;
    if (Playing != NULL)
        Playing->Stop();
    Playing.Release();
}

UINT
TestLength(void)
{
    return PlayingLength;
}

static
void
CALLBACK
EndTest(
    _In_ HWND Window,
    _In_ UINT Message,
    _In_ UINT_PTR Timer,
    _In_ DWORD Time)
{
    UNREFERENCED_PARAMETER(Window);
    UNREFERENCED_PARAMETER(Message);
    UNREFERENCED_PARAMETER(Timer);
    UNREFERENCED_PARAMETER(Time);
    StopTest();
}

BOOL
PlayTest(
    _In_ IMMDevice *Device)
{
    static const UINT Frames = TEST_RATE * TEST_MILLISECONDS / 1000, Soft = TEST_RATE / 50;
    Reference<IAudioRenderClient> Render;
    WAVEFORMATEXTENSIBLE Format;
    WAVEFORMATEX *Mix = NULL;
    UINT i, Side, Level, Channels;
    BYTE *Data;

    StopTest();
    if (FAILED(Device->Activate(__uuidof(IAudioClient), CLSCTX_INPROC_SERVER, NULL, Playing.ReceiveVoid())))
        return FALSE;
    if (FAILED(Playing->GetMixFormat(&Mix)))
    {
        Playing.Release();
        return FALSE;
    }
    Channels = Mix->nChannels;
    ZeroMemory(&Format, sizeof(Format));
    Format.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    Format.Format.nChannels = Mix->nChannels;
    Format.Format.nSamplesPerSec = TEST_RATE;
    Format.Format.wBitsPerSample = 16;
    Format.Format.nBlockAlign = static_cast<WORD>(2 * Channels);
    Format.Format.nAvgBytesPerSec = TEST_RATE * Format.Format.nBlockAlign;
    Format.Format.cbSize = sizeof(Format) - sizeof(Format.Format);
    Format.Samples.wValidBitsPerSample = 16;
    Format.dwChannelMask = Mix->wFormatTag == WAVE_FORMAT_EXTENSIBLE ? reinterpret_cast<const WAVEFORMATEXTENSIBLE *>(Mix)->dwChannelMask : 0;
    Format.SubFormat = KSDATAFORMAT_SUBTYPE_PCM;
    CoTaskMemFree(Mix);
    if (FAILED(Playing->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
                                   static_cast<REFERENCE_TIME>(Channels) * TEST_MILLISECONDS * HUNDRED_NANOSECONDS_PER_MILLISECOND, 0, &Format.Format, NULL)) ||
        FAILED(Playing->GetService(__uuidof(IAudioRenderClient), Render.ReceiveVoid())) || FAILED(Render->GetBuffer(Channels * Frames, &Data)))
    {
        Playing.Release();
        return FALSE;
    }
    ZeroMemory(Data, static_cast<SIZE_T>(Channels) * Frames * Format.Format.nBlockAlign);
    for (Side = 0; Side < Channels; Side++)
    {
        for (i = 0; i < Frames; i++)
        {
            /* A triangle wave needs no table and no mathematics library */
            const int Phase = static_cast<int>(static_cast<ULONGLONG>(i) * TEST_FREQUENCY * 4 * TEST_AMPLITUDE / TEST_RATE % (4 * TEST_AMPLITUDE));
            const int Wave = Phase < 2 * TEST_AMPLITUDE ? Phase - TEST_AMPLITUDE : 3 * TEST_AMPLITUDE - Phase;

            Level = std::min(std::min(i, Frames - i), Soft);
            reinterpret_cast<SHORT *>(Data)[Channels * (Side * Frames + i) + Side] = static_cast<SHORT>(Wave * static_cast<int>(Level) / static_cast<int>(Soft));
        }
    }
    if (FAILED(Render->ReleaseBuffer(Channels * Frames, 0)) || FAILED(Playing->Start()))
    {
        Playing.Release();
        return FALSE;
    }
    PlayingLength = Channels * TEST_MILLISECONDS + TEST_TAIL;
    PlayingTimer = SetTimer(NULL, 0, PlayingLength, EndTest);
    return TRUE;
}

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

static const PROPERTYKEY ExclusiveAllowed = { { 0xb3f8fa53, 0x0004, 0x438e, { 0x90, 0x03, 0x51, 0xa4, 0x6e, 0x13, 0x9b, 0xfc } }, 3 };
static const PROPERTYKEY ExclusivePriority = { { 0xb3f8fa53, 0x0004, 0x438e, { 0x90, 0x03, 0x51, 0xa4, 0x6e, 0x13, 0x9b, 0xfc } }, 4 };
static const PROPERTYKEY SpatialFormat = { { 0x8a845654, 0xd6c3, 0x4cd7, { 0xb4, 0xeb, 0x24, 0x3d, 0x4b, 0xd9, 0x90, 0x32 } }, 2 };
typedef struct _SPATIAL_FORMAT
{
    ULONGLONG Reserved;
    GUID Format;
} SPATIAL_FORMAT;
C_ASSERT(sizeof(SPATIAL_FORMAT) == 24);

static const GUID SpatialHeadphones = { 0xb53d940c, 0xb846, 0x4831, { 0x9f, 0x76, 0xd1, 0x02, 0xb9, 0xb7, 0x25, 0xa0 } };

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
std::wstring
FindAdapter(
    _In_ IMMDevice *Device,
    _Out_ std::wstring *Maker)
{
    Reference<IDeviceTopology> Topology;
    Reference<IConnector> Connector;
    SP_DEVICE_INTERFACE_DATA Interface = { sizeof(Interface) };
    SP_DEVINFO_DATA Information = { sizeof(Information) };
    WCHAR Instance[MAX_DEVICE_ID_LEN], Text[256];
    std::wstring Result;
    LPWSTR Id = NULL;
    LPCWSTR Path;
    HDEVINFO Set;

    Maker->clear();
    if (FAILED(Device->Activate(__uuidof(IDeviceTopology), CLSCTX_INPROC_SERVER, NULL, Topology.ReceiveVoid())) ||
        FAILED(Topology->GetConnector(0, Connector.Receive())) || FAILED(Connector->GetDeviceIdConnectedTo(&Id)))
    {
        return Result;
    }
    Path = StrStrW(Id, L"\\\\?\\");
    Set = SetupDiCreateDeviceInfoList(NULL, NULL);
    if (Set != INVALID_HANDLE_VALUE)
    {
        if (Path != NULL && SetupDiOpenDeviceInterfaceW(Set, Path, 0, &Interface) &&
            (SetupDiGetDeviceInterfaceDetailW(Set, &Interface, NULL, 0, NULL, &Information) || GetLastError() == ERROR_INSUFFICIENT_BUFFER) &&
            SetupDiGetDeviceInstanceIdW(Set, &Information, Instance, ARRAYSIZE(Instance), NULL))
        {
            Result = Instance;
            if (SetupDiGetDeviceRegistryPropertyW(Set, &Information, SPDRP_MFG, NULL, reinterpret_cast<BYTE *>(Text), sizeof(Text), NULL))
                *Maker = Text;
        }
        SetupDiDestroyDeviceInfoList(Set);
    }
    CoTaskMemFree(Id);
    return Result;
}

static
void
ShowAdapter(
    _In_ HWND Dialog,
    _In_ IMMDevice *Device)
{
    typedef INT (WINAPI *DEVICE_PROPERTIES)(HWND, LPCWSTR, LPCWSTR, BOOL);
    const HMODULE Module = LoadLibraryExW(L"devmgr.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    const DEVICE_PROPERTIES Show = Module != NULL ? reinterpret_cast<DEVICE_PROPERTIES>(GetProcAddress(Module, "DevicePropertiesW")) : NULL;
    std::wstring Maker;
    const std::wstring Id = FindAdapter(Device, &Maker);

    if (Show != NULL && !Id.empty())
        Show(GetParent(Dialog), NULL, Id.c_str(), FALSE);
    if (Module != NULL)
        FreeLibrary(Module);
}

static
void
ChooseIcon(
    _In_ HWND Dialog,
    _Inout_ PROPERTIES *Properties)
{
    WCHAR Path[MAX_PATH] = L"%SystemRoot%\\system32\\shell32.dll", File[MAX_PATH];
    int Index = 0;
    HICON Icon;

    if (!Properties->IconPath.empty())
    {
        StringCchCopyW(Path, ARRAYSIZE(Path), Properties->IconPath.c_str());
        Index = PathParseIconLocationW(Path);
    }
    if (!PickIconDlg(GetParent(Dialog), Path, ARRAYSIZE(Path), &Index))
        return;
    if (ExpandEnvironmentStringsW(Path, File, ARRAYSIZE(File)) == 0 || FAILED(SHDefExtractIconW(File, Index, 0, &Icon, NULL, GetSystemMetricsForDpi(SM_CXICON, GetDpiForWindow(Dialog)))))
        return;
    Properties->IconPath = std::wstring(Path) + L"," + std::to_wstring(Index);
    if (Properties->Icon != NULL)
        DestroyIcon(Properties->Icon);
    Properties->Icon = Icon;
    SendDlgItemMessageW(Dialog, IDC_DEVICE_ICON, STM_SETICON, reinterpret_cast<WPARAM>(Icon), 0);
    PropSheet_Changed(GetParent(Dialog), Dialog);
}

static
HRESULT
SaveGeneral(
    _In_ HWND Dialog,
    _Inout_ PROPERTIES *Properties)
{
    const BOOL Enable = ComboBox_GetCurSel(GetDlgItem(Dialog, IDC_USAGE)) == 0;
    Reference<IPropertyStore> Store;
    HRESULT Result = S_OK;
    WCHAR Name[128];

    GetDlgItemTextW(Dialog, IDC_DEVICE_NAME, Name, ARRAYSIZE(Name));
    if (Properties->Name != Name && SUCCEEDED(Result = WriteText(Properties->Device, PKEY_Device_DeviceDesc, Name)))
        Properties->Name = Name;
    if (SUCCEEDED(Result) && !Properties->IconPath.empty() && SUCCEEDED(Properties->Device->OpenPropertyStore(STGM_READ, Store.Receive())) &&
        ReadText(Store, PKEY_DeviceClass_IconPath) != Properties->IconPath)
    {
        Result = WriteText(Properties->Device, PKEY_DeviceClass_IconPath, Properties->IconPath.c_str());
    }
    if (SUCCEEDED(Result) && Enable != (Properties->State != DEVICE_STATE_DISABLED) &&
        SUCCEEDED(Result = EnableDevice(Properties->Id.c_str(), Properties->Flow, Enable)))
    {
        Properties->State = Enable ? DEVICE_STATE_ACTIVE : DEVICE_STATE_DISABLED;
    }
    return Result;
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
    std::wstring Maker;
    HRESULT Result;

    if (Properties == NULL)
        return FALSE;
    switch (Message)
    {
        case WM_INITDIALOG:
            SendDlgItemMessageW(Dialog, IDC_DEVICE_ICON, STM_SETICON, reinterpret_cast<WPARAM>(Properties->Icon), 0);
            Edit_LimitText(GetDlgItem(Dialog, IDC_DEVICE_NAME), 127);
            SetDlgItemTextW(Dialog, IDC_DEVICE_NAME, Properties->Name.c_str());
            SetDlgItemTextW(Dialog, IDC_CONTROLLER, Properties->Adapter.c_str());
            EnableWindow(GetDlgItem(Dialog, IDC_CONTROLLER_PROPERTIES), !FindAdapter(Properties->Device, &Maker).empty());
            SetDlgItemTextW(Dialog, IDC_CONTROLLER_MAKER, Maker.c_str());
            SetDlgItemTextW(Dialog, IDC_JACKS, DescribeJacks(Properties->Device).c_str());
            ComboBox_AddString(GetDlgItem(Dialog, IDC_USAGE), LoadText(IDS_USE_DEVICE).c_str());
            ComboBox_AddString(GetDlgItem(Dialog, IDC_USAGE), LoadText(IDS_DO_NOT_USE_DEVICE).c_str());
            ComboBox_SetCurSel(GetDlgItem(Dialog, IDC_USAGE), Properties->State == DEVICE_STATE_DISABLED ? 1 : 0);
            SetWindowLongPtrW(Dialog, GWLP_USERDATA, TRUE);
            return TRUE;

        case WM_COMMAND:
            if (LOWORD(Parameter) == IDC_CONTROLLER_PROPERTIES)
                ShowAdapter(Dialog, Properties->Device);
            else if (LOWORD(Parameter) == IDC_CHANGE_ICON)
                ChooseIcon(Dialog, Properties);
            else if (GetWindowLongPtrW(Dialog, GWLP_USERDATA) &&
                     ((LOWORD(Parameter) == IDC_DEVICE_NAME && HIWORD(Parameter) == EN_CHANGE) || (LOWORD(Parameter) == IDC_USAGE && HIWORD(Parameter) == CBN_SELCHANGE)))
                PropSheet_Changed(GetParent(Dialog), Dialog);
            return TRUE;

        case WM_NOTIFY:
            if (reinterpret_cast<const NMHDR *>(Data)->code != PSN_APPLY)
                return FALSE;
            Result = SaveGeneral(Dialog, Properties);
            ReportFailure(Dialog, Result);
            SetWindowLongPtrW(Dialog, DWLP_MSGRESULT, SUCCEEDED(Result) ? PSNRET_NOERROR : PSNRET_INVALID);
            return TRUE;
    }
    return FALSE;
}

static
int
Percent(
    _In_ float Level)
{
    return static_cast<int>(Level * 100 + 0.5f);
}

static
void
ShowMute(
    _In_ HWND Button,
    _In_ BOOL Mute)
{
    const HICON Icon = ShellFrame::CreateGlyphIcon(Mute ? L"speaker_mute_16_regular" : L"speaker_2_16_regular", GetSystemMetricsForDpi(SM_CXSMICON, GetDpiForWindow(Button)), GetSysColor(COLOR_BTNTEXT));
    const HICON Old = reinterpret_cast<HICON>(SendMessageW(Button, BM_SETIMAGE, IMAGE_ICON, reinterpret_cast<LPARAM>(Icon)));

    if (Old != NULL)
        DestroyIcon(Old);
    Button_SetCheck(Button, Mute ? BST_CHECKED : BST_UNCHECKED);
}

static
void
ShowVolume(
    _In_ HWND Dialog,
    _In_ const PROPERTIES *Properties)
{
    float Level = 0;
    UINT Channels = 0;
    BOOL Mute = FALSE;

    Properties->Volume->GetMasterVolumeLevelScalar(&Level);
    Properties->Volume->GetMute(&Mute);
    Properties->Volume->GetChannelCount(&Channels);
    SendDlgItemMessageW(Dialog, IDC_LEVEL, TBM_SETPOS, TRUE, Percent(Level));
    SetDlgItemInt(Dialog, IDC_LEVEL_TEXT, Percent(Level), FALSE);
    ShowMute(GetDlgItem(Dialog, IDC_MUTE), Mute);
    EnableWindow(GetDlgItem(Dialog, IDC_BALANCE), Channels >= SIDES);
}

/* TODO: a row for each channel of a device with more than two */
static
INT_PTR
CALLBACK
BalanceDialog(
    _In_ HWND Dialog,
    _In_ UINT Message,
    _In_ WPARAM Parameter,
    _In_ LPARAM Data)
{
    const PROPERTIES *Properties = reinterpret_cast<const PROPERTIES *>(GetWindowLongPtrW(Dialog, DWLP_USER));
    float Level = 0;
    int Side, Position;

    switch (Message)
    {
        case WM_INITDIALOG:
            SetWindowLongPtrW(Dialog, DWLP_USER, Data);
            Properties = reinterpret_cast<const PROPERTIES *>(Data);
            for (Side = 0; Side < SIDES; Side++)
            {
                Properties->Volume->GetChannelVolumeLevelScalar(static_cast<UINT>(Side), &Level);
                SendDlgItemMessageW(Dialog, IDC_SIDE_LEVEL + Side, TBM_SETRANGE, FALSE, MAKELPARAM(0, 100));
                SendDlgItemMessageW(Dialog, IDC_SIDE_LEVEL + Side, TBM_SETPAGESIZE, 0, 10);
                SendDlgItemMessageW(Dialog, IDC_SIDE_LEVEL + Side, TBM_SETPOS, TRUE, Percent(Level));
                SetDlgItemInt(Dialog, IDC_SIDE_TEXT + Side, static_cast<UINT>(Percent(Level)), FALSE);
                if (Properties->Flow == eCapture)
                    SetDlgItemInt(Dialog, IDC_SIDE_NAME + Side, static_cast<UINT>(Side + 1), FALSE);
            }
            return TRUE;

        case WM_HSCROLL:
            Side = GetDlgCtrlID(reinterpret_cast<HWND>(Data)) - IDC_SIDE_LEVEL;
            if (Side < 0 || Side >= SIDES)
                return FALSE;
            Position = static_cast<int>(SendMessageW(reinterpret_cast<HWND>(Data), TBM_GETPOS, 0, 0));
            SetDlgItemInt(Dialog, IDC_SIDE_TEXT + Side, static_cast<UINT>(Position), FALSE);
            Properties->Volume->SetChannelVolumeLevelScalar(static_cast<UINT>(Side), static_cast<float>(Position) / 100, &OwnChange);
            return TRUE;

        case WM_COMMAND:
            if (LOWORD(Parameter) == IDOK || LOWORD(Parameter) == IDCANCEL)
                EndDialog(Dialog, IDOK);
            return TRUE;
    }
    return FALSE;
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
    int Position;
    BOOL Mute;

    if (Properties == NULL)
        return FALSE;
    switch (Message)
    {
        case WM_INITDIALOG:
            SendDlgItemMessageW(Dialog, IDC_LEVEL, TBM_SETRANGE, FALSE, MAKELPARAM(0, 100));
            SendDlgItemMessageW(Dialog, IDC_LEVEL, TBM_SETPAGESIZE, 0, 10);
            *Properties->Sink.Receive() = new VolumeSink(Dialog);
            Properties->Volume->RegisterControlChangeNotify(Properties->Sink);
            ShowVolume(Dialog, Properties);
            return TRUE;

        case WM_VOLUME_CHANGED:
            ShowVolume(Dialog, Properties);
            return TRUE;

        case WM_HSCROLL:
            Position = static_cast<int>(SendDlgItemMessageW(Dialog, IDC_LEVEL, TBM_GETPOS, 0, 0));
            SetDlgItemInt(Dialog, IDC_LEVEL_TEXT, static_cast<UINT>(Position), FALSE);
            Properties->Volume->SetMasterVolumeLevelScalar(static_cast<float>(Position) / 100, &OwnChange);
            return TRUE;

        case WM_COMMAND:
            if (LOWORD(Parameter) == IDC_MUTE)
            {
                Mute = IsDlgButtonChecked(Dialog, IDC_MUTE) == BST_CHECKED;
                Properties->Volume->SetMute(Mute, &OwnChange);
                ShowMute(GetDlgItem(Dialog, IDC_MUTE), Mute);
            }
            else if (LOWORD(Parameter) == IDC_BALANCE)
            {
                DialogBoxParamW(Instance, MAKEINTRESOURCEW(IDD_BALANCE), GetParent(Dialog), BalanceDialog, reinterpret_cast<LPARAM>(Properties));
                ShowVolume(Dialog, Properties);
            }
            return TRUE;

        case WM_DESTROY:
            DestroyIcon(reinterpret_cast<HICON>(SendDlgItemMessageW(Dialog, IDC_MUTE, BM_SETIMAGE, IMAGE_ICON, 0)));
            Properties->Volume->UnregisterControlChangeNotify(Properties->Sink);
            Properties->Sink.Release();
            return TRUE;
    }
    return FALSE;
}

void
ReadFormats(
    _In_ IMMDevice *Device,
    _In_ WORD Channels,
    _Out_ std::vector<WAVEFORMATEXTENSIBLE> *Formats)
{
    static const DWORD Rates[] = { 16000, 22050, 32000, 44100, 48000, 88200, 96000, 176400, 192000 };
    static const WORD Sizes[][2] = { { 16, 16 }, { 24, 24 }, { 24, 32 }, { 32, 32 } };
    Reference<IAudioClient> Client;
    WAVEFORMATEXTENSIBLE Format;
    UINT i, j;

    Formats->clear();
    if (FAILED(Device->Activate(__uuidof(IAudioClient), CLSCTX_INPROC_SERVER, NULL, Client.ReceiveVoid())))
        return;
    for (i = 0; i < ARRAYSIZE(Sizes); i++)
    {
        for (j = 0; j < ARRAYSIZE(Rates); j++)
        {
            ZeroMemory(&Format, sizeof(Format));
            Format.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
            Format.Format.nChannels = Channels;
            Format.Format.nSamplesPerSec = Rates[j];
            Format.Format.wBitsPerSample = Sizes[i][1];
            Format.Format.nBlockAlign = static_cast<WORD>(Channels * Sizes[i][1] / 8);
            Format.Format.nAvgBytesPerSec = Rates[j] * Format.Format.nBlockAlign;
            Format.Format.cbSize = sizeof(Format) - sizeof(Format.Format);
            Format.Samples.wValidBitsPerSample = Sizes[i][0];
            Format.dwChannelMask = SpeakerMask(Channels);
            Format.SubFormat = KSDATAFORMAT_SUBTYPE_PCM;
            if (!Formats->empty() && i == 2 && std::any_of(Formats->begin(), Formats->end(), [&](const WAVEFORMATEXTENSIBLE &Other)
                { return Other.Samples.wValidBitsPerSample == Sizes[i][0] && Other.Format.nSamplesPerSec == Rates[j]; }))
            {
                continue;
            }
            if (Client->IsFormatSupported(AUDCLNT_SHAREMODE_EXCLUSIVE, &Format.Format, NULL) == S_OK)
                Formats->push_back(Format);
        }
    }
}

BOOL
ReadDeviceFormat(
    _In_ IMMDevice *Device,
    _In_ LPCWSTR Id,
    _Out_ WAVEFORMATEXTENSIBLE *Format)
{
    Reference<IPropertyStore> Store;
    BOOL Found = TRUE;
    PROPVARIANT Value;

    ZeroMemory(Format, sizeof(*Format));
    PropVariantInit(&Value);
    if (MMDevGetDeviceFormat(Id, Format) != ERROR_SUCCESS)
    {
        Found = SUCCEEDED(Device->OpenPropertyStore(STGM_READ, Store.Receive())) && SUCCEEDED(Store->GetValue(PKEY_AudioEngine_DeviceFormat, &Value)) &&
                Value.vt == VT_BLOB && Value.blob.cbSize >= sizeof(*Format);
        if (Found)
            CopyMemory(Format, Value.blob.pBlobData, sizeof(*Format));
    }
    PropVariantClear(&Value);
    return Found;
}

static
std::wstring
FormatName(
    _In_ const WAVEFORMATEXTENSIBLE &Format,
    _In_ EDataFlow Flow)
{
    static const struct
    {
        DWORD Rate;
        UINT Name;
    } Qualities[] =
    {
        { 16000, IDS_TAPE }, { 22050, IDS_AM_RADIO }, { 32000, IDS_FM_RADIO }, { 44100, IDS_CD }, { 48000, IDS_DVD }
    };
    const WORD Bits = Format.Samples.wValidBitsPerSample;
    UINT Quality = IDS_STUDIO, i;
    WCHAR Text[160];

    for (i = 0; i < ARRAYSIZE(Qualities) && Bits == 16; i++)
    {
        if (Qualities[i].Rate == Format.Format.nSamplesPerSec)
            Quality = Qualities[i].Name;
    }
    if (Flow == eRender)
        StringCchPrintfW(Text, ARRAYSIZE(Text), LoadText(IDS_FORMAT).c_str(), Bits, Format.Format.nSamplesPerSec, LoadText(Quality).c_str());
    else
        StringCchPrintfW(Text, ARRAYSIZE(Text), LoadText(IDS_FORMAT_CHANNELS).c_str(), Format.Format.nChannels, Bits, Format.Format.nSamplesPerSec, LoadText(Quality).c_str());
    return Text;
}

static
void
SelectFormat(
    _In_ HWND Dialog,
    _In_ const PROPERTIES *Properties)
{
    const HWND List = GetDlgItem(Dialog, IDC_FORMATS);
    WAVEFORMATEXTENSIBLE Current;
    size_t i;

    ReadDeviceFormat(Properties->Device, Properties->Id.c_str(), &Current);
    ComboBox_SetCurSel(List, -1);
    for (i = 0; i < Properties->Formats.size(); i++)
    {
        if (Properties->Formats[i].Format.nSamplesPerSec == Current.Format.nSamplesPerSec && Properties->Formats[i].Samples.wValidBitsPerSample == Current.Samples.wValidBitsPerSample)
            ComboBox_SetCurSel(List, static_cast<int>(i));
    }
}

static
void
ShowExclusive(
    _In_ HWND Dialog,
    _In_ BOOL Allow,
    _In_ BOOL Priority)
{
    CheckDlgButton(Dialog, IDC_EXCLUSIVE, Allow ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(Dialog, IDC_EXCLUSIVE_PRIORITY, Allow && Priority ? BST_CHECKED : BST_UNCHECKED);
    EnableWindow(GetDlgItem(Dialog, IDC_EXCLUSIVE_PRIORITY), Allow);
}

static
HRESULT
SaveAdvanced(
    _In_ HWND Dialog,
    _In_ const PROPERTIES *Properties)
{
    const int Index = ComboBox_GetCurSel(GetDlgItem(Dialog, IDC_FORMATS));
    HRESULT Result = S_OK;
    WAVEFORMATEXTENSIBLE Current;

    if (Index >= 0 && static_cast<size_t>(Index) < Properties->Formats.size())
    {
        const WAVEFORMATEXTENSIBLE &Chosen = Properties->Formats[Index];

        if (!ReadDeviceFormat(Properties->Device, Properties->Id.c_str(), &Current) || Current.Format.nSamplesPerSec != Chosen.Format.nSamplesPerSec ||
            Current.Samples.wValidBitsPerSample != Chosen.Samples.wValidBitsPerSample)
        {
            Result = HRESULT_FROM_WIN32(MMDevSetDeviceFormat(Properties->Id.c_str(), &Chosen));
        }
    }
    if (SUCCEEDED(Result))
        Result = WriteNumber(Properties->Device, ExclusiveAllowed, IsDlgButtonChecked(Dialog, IDC_EXCLUSIVE) == BST_CHECKED);
    return SUCCEEDED(Result) ? WriteNumber(Properties->Device, ExclusivePriority, IsDlgButtonChecked(Dialog, IDC_EXCLUSIVE_PRIORITY) == BST_CHECKED) : Result;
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
    Reference<IPropertyStore> Store;
    WAVEFORMATEXTENSIBLE Current;
    HRESULT Result;

    if (Properties == NULL)
        return FALSE;
    switch (Message)
    {
        case WM_INITDIALOG:
            if (ReadDeviceFormat(Properties->Device, Properties->Id.c_str(), &Current))
                ReadFormats(Properties->Device, Current.Format.nChannels, &Properties->Formats);
            for (const WAVEFORMATEXTENSIBLE &Format : Properties->Formats)
                ComboBox_AddString(List, FormatName(Format, Properties->Flow).c_str());
            SelectFormat(Dialog, Properties);
            EnableWindow(List, !Properties->Formats.empty());
            ShowWindow(GetDlgItem(Dialog, IDC_TEST), Properties->Flow == eRender ? SW_SHOW : SW_HIDE);
            Properties->Device->OpenPropertyStore(STGM_READ, Store.Receive());
            ShowExclusive(Dialog, ReadNumber(Store, ExclusiveAllowed, TRUE) != 0, ReadNumber(Store, ExclusivePriority, TRUE) != 0);
            return TRUE;

        case WM_COMMAND:
            if (LOWORD(Parameter) == IDC_TEST)
            {
                if (!PlayTest(Properties->Device))
                    MessageBoxW(Dialog, LoadText(IDS_CANNOT_PLAY).c_str(), Properties->Name.c_str(), MB_OK | MB_ICONERROR);
                return TRUE;
            }
            if (LOWORD(Parameter) == IDC_FORMATS && HIWORD(Parameter) != CBN_SELCHANGE)
                return TRUE;
            if (LOWORD(Parameter) == IDC_EXCLUSIVE)
                ShowExclusive(Dialog, IsDlgButtonChecked(Dialog, IDC_EXCLUSIVE) == BST_CHECKED, FALSE);
            if (LOWORD(Parameter) == IDC_RESTORE)
            {
                MMDevSetDeviceFormat(Properties->Id.c_str(), NULL);
                SelectFormat(Dialog, Properties);
                ShowExclusive(Dialog, TRUE, TRUE);
            }
            PropSheet_Changed(GetParent(Dialog), Dialog);
            return TRUE;

        case WM_NOTIFY:
            if (reinterpret_cast<const NMHDR *>(Data)->code != PSN_APPLY)
                return FALSE;
            Result = SaveAdvanced(Dialog, Properties);
            ReportFailure(Dialog, Result);
            SetWindowLongPtrW(Dialog, DWLP_MSGRESULT, SUCCEEDED(Result) ? PSNRET_NOERROR : PSNRET_INVALID);
            return TRUE;
    }
    return FALSE;
}

static
INT_PTR
CALLBACK
SpatialPage(
    _In_ HWND Dialog,
    _In_ UINT Message,
    _In_ WPARAM Parameter,
    _In_ LPARAM Data)
{
    PROPERTIES *Properties = PropertiesOf(Dialog, Message, Data);
    const HWND List = GetDlgItem(Dialog, IDC_SPATIAL);
    Reference<IPropertyStore> Store;
    PROPVARIANT Value;
    SPATIAL_FORMAT Format;
    HRESULT Result;

    if (Properties == NULL)
        return FALSE;
    switch (Message)
    {
        case WM_INITDIALOG:
            ComboBox_AddString(List, LoadText(IDS_SPATIAL_OFF).c_str());
            ComboBox_AddString(List, LoadText(IDS_SPATIAL_HEADPHONES).c_str());
            PropVariantInit(&Value);
            if (SUCCEEDED(Properties->Device->OpenPropertyStore(STGM_READ, Store.Receive())) && SUCCEEDED(Store->GetValue(SpatialFormat, &Value)) &&
                Value.vt == VT_BLOB && Value.blob.cbSize >= sizeof(Format) &&
                IsEqualGUID(reinterpret_cast<const SPATIAL_FORMAT *>(Value.blob.pBlobData)->Format, SpatialHeadphones))
            {
                ComboBox_SetCurSel(List, 1);
            }
            else
                ComboBox_SetCurSel(List, 0);
            PropVariantClear(&Value);
            return TRUE;

        case WM_COMMAND:
            if (LOWORD(Parameter) == IDC_RESTORE)
                ComboBox_SetCurSel(List, 0);
            else if (LOWORD(Parameter) != IDC_SPATIAL || HIWORD(Parameter) != CBN_SELCHANGE)
                return TRUE;
            PropSheet_Changed(GetParent(Dialog), Dialog);
            return TRUE;

        case WM_NOTIFY:
            if (reinterpret_cast<const NMHDR *>(Data)->code != PSN_APPLY)
                return FALSE;
            ZeroMemory(&Format, sizeof(Format));
            if (ComboBox_GetCurSel(List) == 1)
                Format.Format = SpatialHeadphones;
            PropVariantInit(&Value);
            Value.vt = VT_BLOB;
            Value.blob.cbSize = sizeof(Format);
            Value.blob.pBlobData = reinterpret_cast<BYTE *>(&Format);
            Result = WriteProperty(Properties->Device, SpatialFormat, Value);
            ReportFailure(Dialog, Result);
            SetWindowLongPtrW(Dialog, DWLP_MSGRESULT, SUCCEEDED(Result) ? PSNRET_NOERROR : PSNRET_INVALID);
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
    enum { PLAYBACK = 1, RECORDING = 2 };
    static const struct
    {
        UINT Dialog;
        UINT Title;
        DLGPROC Procedure;
        UINT Kinds;
    } Pages[] =
    {
        { IDD_DEVICE_GENERAL, IDS_GENERAL, GeneralPage, PLAYBACK | RECORDING },
        { IDD_DEVICE_LISTEN, IDS_LISTEN, ListenPage, RECORDING },
        { IDD_DEVICE_LEVELS, IDS_LEVELS, LevelsPage, PLAYBACK | RECORDING },
        { IDD_DEVICE_EFFECTS, IDS_ENHANCEMENTS, EffectsPage, PLAYBACK },
        { IDD_DEVICE_ADVANCED, IDS_ADVANCED, AdvancedPage, PLAYBACK | RECORDING },
        { IDD_DEVICE_SPATIAL, IDS_SPATIAL, SpatialPage, PLAYBACK }
    };
    PROPSHEETPAGEW Sheets[ARRAYSIZE(Pages)];
    Reference<IPropertyStore> Store;
    PROPSHEETHEADERW Header;
    PROPERTIES Properties;
    std::wstring Title;
    LPWSTR Id = NULL;
    UINT i, Count = 0;
    BOOL Active;

    if (FAILED(Device->GetId(&Id)))
        return;
    Properties.Id = Id;
    CoTaskMemFree(Id);
    Device->AddRef();
    *Properties.Device.Receive() = Device;
    Properties.Flow = Flow;
    Properties.State = 0;
    Device->GetState(&Properties.State);
    if (SUCCEEDED(Device->OpenPropertyStore(STGM_READ, Store.Receive())))
    {
        Properties.Name = ReadText(Store, PKEY_Device_DeviceDesc);
        Properties.Adapter = ReadText(Store, PKEY_DeviceInterface_FriendlyName);
        Properties.IconPath = ReadText(Store, PKEY_DeviceClass_IconPath);
    }
    Properties.Icon = DeviceIcon(Store, Flow, MulDiv(32, GetDpiForWindow(Parent), USER_DEFAULT_SCREEN_DPI), GetSysColor(COLOR_WINDOWTEXT));

    /* A device that is not there has nothing but its name */
    Active = Properties.State == DEVICE_STATE_ACTIVE && SUCCEEDED(Device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_INPROC_SERVER, NULL, Properties.Volume.ReceiveVoid()));
    ZeroMemory(Sheets, sizeof(Sheets));
    for (i = 0; i < ARRAYSIZE(Pages); i++)
    {
        if (!(Pages[i].Kinds & (Flow == eRender ? PLAYBACK : RECORDING)) || (Pages[i].Dialog != IDD_DEVICE_GENERAL && !Active))
            continue;
        Sheets[Count].dwSize = sizeof(Sheets[Count]);
        Sheets[Count].dwFlags = PSP_USETITLE;
        Sheets[Count].hInstance = Instance;
        Sheets[Count].pszTemplate = MAKEINTRESOURCEW(Pages[i].Dialog);
        Sheets[Count].pszTitle = MAKEINTRESOURCEW(Pages[i].Title);
        Sheets[Count].pfnDlgProc = Pages[i].Procedure;
        Sheets[Count].lParam = reinterpret_cast<LPARAM>(&Properties);
        Count++;
    }
    Title = Properties.Name;
    ZeroMemory(&Header, sizeof(Header));
    Header.dwSize = sizeof(Header);
    Header.dwFlags = PSH_PROPSHEETPAGE | PSH_PROPTITLE;
    Header.hwndParent = Parent;
    Header.hInstance = Instance;
    Header.pszCaption = Title.c_str();
    Header.ppsp = Sheets;
    Header.nPages = Count;
    PropertySheetW(&Header);
    StopTest();
    if (Properties.Icon != NULL)
        DestroyIcon(Properties.Icon);
}
