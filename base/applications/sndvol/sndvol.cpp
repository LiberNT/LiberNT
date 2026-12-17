/*
 * PROJECT:     LiberNT Volume Mixer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Volume of a playback device and of the programs that use it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <mmdeviceapi.h>
#include <endpointvolume.h>
#include <audiopolicy.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <strsafe.h>
#define INITGUID
#include <initguid.h>
#include <functiondiscoverykeys_devpkey.h>
#include <string>
#include <vector>
#include <libernt/reference.h>
#include <shellframe.h>
#include "resource.h"

/* Another program has moved a volume; sessions or devices have come or gone */
#define WM_VALUES (WM_APP + 1)
#define WM_CONTENTS (WM_APP + 2)

#define METER_TIMER 1
#define METER_MILLISECONDS 50
#define METER_STEPS 20

/* TODO: rely on the notifications alone; those about programs of other processes do not come yet, so the list is compared this often */
#define CONTENTS_TIMER 2
#define CONTENTS_MILLISECONDS 1000

/* Measures at 96 dots per inch */
#define STRIP_WIDTH 96
#define STRIP_MARGIN 8
#define ICON_SIZE 32
#define NAME_HEIGHT 32
#define BUTTON_SIZE 28
#define METER_WIDTH 6

/* Icon, name, slider, button and meter */
#define CONTROLS_PER_STRIP 5
#define METER_CONTROL 4

static HINSTANCE Instance;

/* A change that comes from this window needs no answer */
static const GUID OwnChange = { 0x2f7e8c14, 0x51d3, 0x4b0f, { 0xa6, 0x19, 0x83, 0x3b, 0xc7, 0x42, 0x9e, 0x5d } };

/* The calls come on other threads */
class Sink : public IAudioEndpointVolumeCallback, public IAudioSessionEvents, public IAudioSessionNotification, public IMMNotificationClient
{
public:
    explicit Sink(HWND Window) : m_References(1), m_Window(Window) {}
    virtual ~Sink() {}

    STDMETHODIMP QueryInterface(REFIID Id, void **Object)
    {
        if (IsEqualIID(Id, IID_IUnknown) || IsEqualIID(Id, __uuidof(IAudioEndpointVolumeCallback)))
            *Object = static_cast<IAudioEndpointVolumeCallback *>(this);
        else if (IsEqualIID(Id, __uuidof(IAudioSessionEvents)))
            *Object = static_cast<IAudioSessionEvents *>(this);
        else if (IsEqualIID(Id, __uuidof(IAudioSessionNotification)))
            *Object = static_cast<IAudioSessionNotification *>(this);
        else if (IsEqualIID(Id, __uuidof(IMMNotificationClient)))
            *Object = static_cast<IMMNotificationClient *>(this);
        else
            *Object = NULL;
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

    STDMETHODIMP OnNotify(PAUDIO_VOLUME_NOTIFICATION_DATA Data) { return Tell(WM_VALUES, Data != NULL ? &Data->guidEventContext : NULL); }
    STDMETHODIMP OnDisplayNameChanged(LPCWSTR, LPCGUID) { return Tell(WM_CONTENTS, NULL); }
    STDMETHODIMP OnIconPathChanged(LPCWSTR, LPCGUID) { return Tell(WM_CONTENTS, NULL); }
    STDMETHODIMP OnSimpleVolumeChanged(float, BOOL, LPCGUID Context) { return Tell(WM_VALUES, Context); }
    STDMETHODIMP OnChannelVolumeChanged(DWORD, float *, DWORD, LPCGUID) { return S_OK; }
    STDMETHODIMP OnGroupingParamChanged(LPCGUID, LPCGUID) { return S_OK; }
    STDMETHODIMP OnStateChanged(AudioSessionState) { return Tell(WM_CONTENTS, NULL); }
    STDMETHODIMP OnSessionDisconnected(AudioSessionDisconnectReason) { return Tell(WM_CONTENTS, NULL); }
    STDMETHODIMP OnSessionCreated(IAudioSessionControl *) { return Tell(WM_CONTENTS, NULL); }
    STDMETHODIMP OnDeviceStateChanged(LPCWSTR, DWORD) { return Tell(WM_CONTENTS, NULL); }
    STDMETHODIMP OnDeviceAdded(LPCWSTR) { return Tell(WM_CONTENTS, NULL); }
    STDMETHODIMP OnDeviceRemoved(LPCWSTR) { return Tell(WM_CONTENTS, NULL); }
    STDMETHODIMP OnDefaultDeviceChanged(EDataFlow, ERole, LPCWSTR) { return Tell(WM_CONTENTS, NULL); }
    STDMETHODIMP OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) { return S_OK; }

private:
    HRESULT Tell(UINT Message, LPCGUID Context)
    {
        if (Context == NULL || !IsEqualGUID(*Context, OwnChange))
            PostMessageW(m_Window, Message, 0, 0);
        return S_OK;
    }

    LONG m_References;
    HWND m_Window;
};

/* One column: the device, or a program that plays on it */
typedef struct _STRIP
{
    Reference<IAudioEndpointVolume> Device;
    Reference<ISimpleAudioVolume> Program;
    Reference<IAudioSessionControl> Session;
    Reference<IAudioMeterInformation> Meter;
    std::wstring Name;
    HICON Icon;
    HWND IconWindow;
    HWND NameWindow;
    HWND Slider;
    HWND Button;
    HWND MeterWindow;
    int Steps;
} STRIP;

typedef struct _MIXER
{
    HWND Dialog;
    Reference<IMMDeviceEnumerator> Enumerator;
    Reference<IAudioSessionManager2> Manager;
    Sink *Notify;
    std::vector<std::wstring> Ids;
    std::wstring Selected;
    std::wstring Programs;
    std::vector<STRIP> Strips;
    HICON Speaker;
    HICON Mute;
    HFONT Font;
    int Scroll;
    UINT Dpi;
} MIXER;

static
std::wstring
LoadText(
    _In_ UINT Id)
{
    const WCHAR *Text = NULL;
    const int Length = LoadStringW(Instance, Id, reinterpret_cast<LPWSTR>(&Text), 0);

    return Length > 0 ? std::wstring(Text, Length) : std::wstring();
}

static
int
Scale(
    _In_ const MIXER *Mixer,
    _In_ int Value)
{
    return MulDiv(Value, Mixer->Dpi, USER_DEFAULT_SCREEN_DPI);
}

static
std::wstring
NameOfDevice(
    _In_ IMMDevice *Device)
{
    Reference<IPropertyStore> Store;
    std::wstring Name;
    PROPVARIANT Value;

    PropVariantInit(&Value);
    if (SUCCEEDED(Device->OpenPropertyStore(STGM_READ, Store.Receive())) && SUCCEEDED(Store->GetValue(PKEY_Device_FriendlyName, &Value)) && Value.vt == VT_LPWSTR)
        Name = Value.pwszVal;
    PropVariantClear(&Value);
    return Name;
}

/* The name that the program gives itself, or the description in its file, or the name of the file */
static
std::wstring
NameOfProgram(
    _In_ IAudioSessionControl *Session,
    _In_ LPCWSTR Path)
{
    std::wstring Name;
    LPWSTR Given = NULL;
    WCHAR Text[256];
    SHFILEINFOW Info;

    if (SUCCEEDED(Session->GetDisplayName(&Given)) && Given != NULL && Given[0] != UNICODE_NULL &&
        (Given[0] != L'@' || SUCCEEDED(SHLoadIndirectString(Given, Text, ARRAYSIZE(Text), NULL))))
    {
        Name = Given[0] != L'@' ? Given : Text;
    }
    CoTaskMemFree(Given);
    if (Name.empty() && Path[0] != UNICODE_NULL)
    {
        Name = SHGetFileInfoW(Path, 0, &Info, sizeof(Info), SHGFI_DISPLAYNAME) != 0 ? Info.szDisplayName : PathFindFileNameW(Path);
        if (lstrcmpiW(PathFindExtensionW(Name.c_str()), L".exe") == 0)
            Name.erase(Name.length() - 4);
    }
    return Name.empty() ? LoadText(IDS_UNKNOWN) : Name;
}

static
void
ReadProgram(
    _In_ const MIXER *Mixer,
    _In_ IAudioSessionControl *Session,
    _Inout_ STRIP *Strip)
{
    Reference<IAudioSessionControl2> Session2;
    WCHAR Path[MAX_PATH] = L"";
    DWORD Process = 0, Length = ARRAYSIZE(Path);
    HANDLE Handle;

    if (SUCCEEDED(Session->QueryInterface(__uuidof(IAudioSessionControl2), Session2.ReceiveVoid())) && Session2->IsSystemSoundsSession() == S_OK)
    {
        Strip->Name = LoadText(IDS_SYSTEM_SOUNDS);
        Strip->Icon = ShellFrame::CreateGlyphIcon(L"desktop_20_regular", Scale(Mixer, ICON_SIZE), GetSysColor(COLOR_BTNTEXT));
        return;
    }
    if (Session2 != NULL && SUCCEEDED(Session2->GetProcessId(&Process)) && Process != 0)
    {
        Handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, Process);
        if (Handle != NULL)
        {
            if (!QueryFullProcessImageNameW(Handle, 0, Path, &Length))
                Path[0] = UNICODE_NULL;
            CloseHandle(Handle);
        }
    }
    Strip->Name = NameOfProgram(Session, Path);
    if (Path[0] != UNICODE_NULL)
        SHDefExtractIconW(Path, 0, 0, &Strip->Icon, NULL, static_cast<UINT>(Scale(Mixer, ICON_SIZE)));
    if (Strip->Icon == NULL)
        Strip->Icon = LoadIconW(NULL, IDI_APPLICATION);
}

static
void
DropStrips(
    _Inout_ MIXER *Mixer)
{
    for (STRIP &Strip : Mixer->Strips)
    {
        if (Strip.Device != NULL)
            Strip.Device->UnregisterControlChangeNotify(Mixer->Notify);
        if (Strip.Session != NULL)
            Strip.Session->UnregisterAudioSessionNotification(Mixer->Notify);
        DestroyWindow(Strip.IconWindow);
        DestroyWindow(Strip.NameWindow);
        DestroyWindow(Strip.Slider);
        DestroyWindow(Strip.Button);
        DestroyWindow(Strip.MeterWindow);
        if (Strip.Icon != NULL)
            DestroyIcon(Strip.Icon);
    }
    Mixer->Strips.clear();
}

/* Shows what the volume is now */
static
void
ShowStrip(
    _In_ const MIXER *Mixer,
    _In_ const STRIP *Strip)
{
    float Level = 0;
    BOOL Mute = FALSE;

    if (Strip->Device != NULL)
    {
        Strip->Device->GetMasterVolumeLevelScalar(&Level);
        Strip->Device->GetMute(&Mute);
    }
    else
    {
        Strip->Program->GetMasterVolume(&Level);
        Strip->Program->GetMute(&Mute);
    }

    /* The top of a vertical slider is its smallest value */
    SendMessageW(Strip->Slider, TBM_SETPOS, TRUE, 100 - static_cast<int>(Level * 100 + 0.5f));
    SendMessageW(Strip->Button, BM_SETIMAGE, IMAGE_ICON, reinterpret_cast<LPARAM>(Mute ? Mixer->Mute : Mixer->Speaker));
    SetWindowTextW(Strip->Button, LoadText(Mute ? IDS_UNMUTE : IDS_MUTE).c_str());
}

static
HWND
AddWindow(
    _In_ const MIXER *Mixer,
    _In_ LPCWSTR Class,
    _In_ LPCWSTR Text,
    _In_ DWORD Style,
    _In_ UINT Id)
{
    const HWND Window = CreateWindowExW(0, Class, Text, WS_CHILD | WS_VISIBLE | Style, 0, 0, 0, 0, Mixer->Dialog, reinterpret_cast<HMENU>(static_cast<UINT_PTR>(Id)), Instance, NULL);

    SendMessageW(Window, WM_SETFONT, reinterpret_cast<WPARAM>(Mixer->Font), FALSE);
    return Window;
}

static
void
AddStrip(
    _Inout_ MIXER *Mixer,
    _Inout_ STRIP *Strip)
{
    const UINT Id = IDC_FIRST_STRIP + CONTROLS_PER_STRIP * static_cast<UINT>(Mixer->Strips.size());

    Strip->IconWindow = AddWindow(Mixer, WC_STATICW, NULL, SS_ICON | SS_CENTERIMAGE, Id);
    Strip->NameWindow = AddWindow(Mixer, WC_STATICW, Strip->Name.c_str(), SS_CENTER | SS_NOPREFIX | SS_ENDELLIPSIS | SS_EDITCONTROL, Id + 1);

    /* Screen readers take the name in front of a slider */
    Strip->Slider = AddWindow(Mixer, TRACKBAR_CLASSW, Strip->Name.c_str(), TBS_VERT | TBS_NOTICKS | TBS_BOTH | WS_TABSTOP, Id + 2);
    Strip->Button = AddWindow(Mixer, WC_BUTTONW, NULL, BS_ICON | BS_PUSHBUTTON | WS_TABSTOP, Id + 3);
    Strip->MeterWindow = AddWindow(Mixer, WC_STATICW, NULL, SS_OWNERDRAW, Id + METER_CONTROL);
    SendMessageW(Strip->IconWindow, STM_SETICON, reinterpret_cast<WPARAM>(Strip->Icon), 0);
    SendMessageW(Strip->Slider, TBM_SETRANGE, FALSE, MAKELPARAM(0, 100));
    SendMessageW(Strip->Slider, TBM_SETPAGESIZE, 0, 10);
    ShowStrip(Mixer, Strip);
    Mixer->Strips.push_back(*Strip);
}

static
void
Place(
    _Inout_ MIXER *Mixer)
{
    const int Margin = Scale(Mixer, STRIP_MARGIN), Width = Scale(Mixer, STRIP_WIDTH), Icon = Scale(Mixer, ICON_SIZE), Name = Scale(Mixer, NAME_HEIGHT);
    const int Button = Scale(Mixer, BUTTON_SIZE), Meter = Scale(Mixer, METER_WIDTH);
    const HWND DeviceGroup = GetDlgItem(Mixer->Dialog, IDC_DEVICE_GROUP), AppsGroup = GetDlgItem(Mixer->Dialog, IDC_APPS_GROUP);
    SCROLLINFO Scroll = { sizeof(Scroll), SIF_RANGE | SIF_PAGE | SIF_POS };
    RECT Client, List;
    int Top, Bottom, Left, Content;
    size_t i;

    GetClientRect(Mixer->Dialog, &Client);
    GetWindowRect(GetDlgItem(Mixer->Dialog, IDC_DEVICES), &List);
    MapWindowPoints(NULL, Mixer->Dialog, reinterpret_cast<POINT *>(&List), 2);
    Top = List.bottom + Margin;
    Bottom = Client.bottom - Margin;
    Content = 2 * Margin + static_cast<int>(max(Mixer->Strips.size(), static_cast<size_t>(2)) - 1) * Width + 2 * Margin;
    Scroll.nMax = 2 * Margin + Width + Content;
    Scroll.nPage = static_cast<UINT>(Client.right);
    Mixer->Scroll = max(0, min(Mixer->Scroll, Scroll.nMax - static_cast<int>(Scroll.nPage) + 1));
    Scroll.nPos = Mixer->Scroll;
    SetScrollInfo(Mixer->Dialog, SB_HORZ, &Scroll, TRUE);
    MoveWindow(DeviceGroup, Margin - Mixer->Scroll, Top, Width + Margin, Bottom - Top, TRUE);
    MoveWindow(AppsGroup, 3 * Margin + Width - Mixer->Scroll, Top, max(Content, static_cast<int>(Client.right)) - 4 * Margin + (Content > Client.right ? Margin : 0) -
               (Content > Client.right ? 0 : Width), Bottom - Top, TRUE);
    for (i = 0; i < Mixer->Strips.size(); i++)
    {
        STRIP *Strip = &Mixer->Strips[i];
        int Y = Top + 2 * Margin + Margin / 2;

        Left = (i == 0 ? Margin + Margin / 2 : 4 * Margin + static_cast<int>(i) * Width) - Mixer->Scroll;
        MoveWindow(Strip->IconWindow, Left + (Width - Icon) / 2, Y, Icon, Icon, TRUE);
        Y += Icon + Margin / 2;
        MoveWindow(Strip->NameWindow, Left, Y, Width, Name, TRUE);
        Y += Name + Margin / 2;
        MoveWindow(Strip->Slider, Left + (Width - Button) / 2, Y, Button, max(Bottom - Button - 2 * Margin - Y, 0), TRUE);
        MoveWindow(Strip->MeterWindow, Left + (Width + Button) / 2 + Margin / 2, Y + Margin, Meter, max(Bottom - Button - 4 * Margin - Y, 0), TRUE);
        MoveWindow(Strip->Button, Left + (Width - Button) / 2, Bottom - Button - Margin, Button, Button, TRUE);
    }
    InvalidateRect(Mixer->Dialog, NULL, TRUE);
}

static
void
DrawMeter(
    _In_ const DRAWITEMSTRUCT *Item,
    _In_ const STRIP *Strip)
{
    const int Height = Item->rcItem.bottom - Item->rcItem.top;
    const HBRUSH Background = reinterpret_cast<HBRUSH>(SendMessageW(GetParent(Item->hwndItem), WM_CTLCOLORSTATIC, reinterpret_cast<WPARAM>(Item->hDC),
                                                                    reinterpret_cast<LPARAM>(Item->hwndItem)));
    RECT Step = Item->rcItem;
    int i;

    FillRect(Item->hDC, &Item->rcItem, Background != NULL ? Background : GetSysColorBrush(COLOR_3DFACE));
    for (i = 0; i < METER_STEPS && Height > 0; i++)
    {
        Step.bottom = Item->rcItem.bottom - Height * i / METER_STEPS;
        Step.top = Item->rcItem.bottom - Height * (i + 1) / METER_STEPS + 1;
        FillRect(Item->hDC, &Step, GetSysColorBrush(i < Strip->Steps ? COLOR_HIGHLIGHT : COLOR_3DSHADOW));
    }
}

static
void
UpdateMeters(
    _Inout_ MIXER *Mixer)
{
    float Peak;
    int Steps;

    for (STRIP &Strip : Mixer->Strips)
    {
        if (Strip.Meter == NULL || FAILED(Strip.Meter->GetPeakValue(&Peak)))
            continue;
        Steps = static_cast<int>(Peak * METER_STEPS + 0.99f);
        if (Steps == Strip.Steps)
            continue;
        Strip.Steps = Steps;
        InvalidateRect(Strip.MeterWindow, NULL, FALSE);
    }
}

/* The sessions that have not ended, as one text to compare */
static
std::wstring
ListPrograms(
    _In_ const MIXER *Mixer)
{
    Reference<IAudioSessionEnumerator> Sessions;
    std::wstring List;
    int Count = 0, i;

    if (Mixer->Manager == NULL || FAILED(Mixer->Manager->GetSessionEnumerator(Sessions.Receive())) || FAILED(Sessions->GetCount(&Count)))
        return List;
    for (i = 0; i < Count; i++)
    {
        AudioSessionState State = AudioSessionStateExpired;
        Reference<IAudioSessionControl> Session;
        Reference<IAudioSessionControl2> Session2;
        LPWSTR Id = NULL;

        if (SUCCEEDED(Sessions->GetSession(i, Session.Receive())) && SUCCEEDED(Session->GetState(&State)) && State != AudioSessionStateExpired &&
            SUCCEEDED(Session->QueryInterface(__uuidof(IAudioSessionControl2), Session2.ReceiveVoid())) && SUCCEEDED(Session2->GetSessionInstanceIdentifier(&Id)))
        {
            List += Id;
            List += L'\n';
        }
        CoTaskMemFree(Id);
    }
    return List;
}

static
void
AddPrograms(
    _Inout_ MIXER *Mixer,
    _In_ IMMDevice *Device)
{
    Reference<IAudioSessionEnumerator> Sessions;
    int Count = 0, i;

    if (FAILED(Device->Activate(__uuidof(IAudioSessionManager2), CLSCTX_INPROC_SERVER, NULL, Mixer->Manager.ReceiveVoid())))
        return;
    Mixer->Manager->RegisterSessionNotification(Mixer->Notify);
    Mixer->Programs = ListPrograms(Mixer);
    if (FAILED(Mixer->Manager->GetSessionEnumerator(Sessions.Receive())) || FAILED(Sessions->GetCount(&Count)))
        return;
    for (i = 0; i < Count; i++)
    {
        AudioSessionState State = AudioSessionStateExpired;
        STRIP Strip = {};

        if (FAILED(Sessions->GetSession(i, Strip.Session.Receive())) || FAILED(Strip.Session->GetState(&State)) || State == AudioSessionStateExpired ||
            FAILED(Strip.Session->QueryInterface(__uuidof(ISimpleAudioVolume), Strip.Program.ReceiveVoid())))
        {
            continue;
        }
        Strip.Session->QueryInterface(__uuidof(IAudioMeterInformation), Strip.Meter.ReceiveVoid());
        ReadProgram(Mixer, Strip.Session, &Strip);
        Strip.Session->RegisterAudioSessionNotification(Mixer->Notify);
        AddStrip(Mixer, &Strip);
    }
}

/* Reads the devices and the programs on the selected one again */
static
void
Fill(
    _Inout_ MIXER *Mixer)
{
    const HWND List = GetDlgItem(Mixer->Dialog, IDC_DEVICES);
    Reference<IMMDeviceCollection> Collection;
    Reference<IMMDevice> Device, Default;
    std::wstring Name, DefaultId;
    WCHAR Title[256];
    LPWSTR Id = NULL;
    UINT Count = 0, i;
    int Index = -1;

    if (Mixer->Manager != NULL)
        Mixer->Manager->UnregisterSessionNotification(Mixer->Notify);
    Mixer->Manager.Release();
    Mixer->Programs.clear();
    DropStrips(Mixer);
    Mixer->Ids.clear();
    ComboBox_ResetContent(List);
    if (SUCCEEDED(Mixer->Enumerator->GetDefaultAudioEndpoint(eRender, eMultimedia, Default.Receive())) && SUCCEEDED(Default->GetId(&Id)))
        DefaultId = Id;
    CoTaskMemFree(Id);
    if (SUCCEEDED(Mixer->Enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, Collection.Receive())))
        Collection->GetCount(&Count);
    for (i = 0; i < Count; i++)
    {
        Reference<IMMDevice> Item;

        Id = NULL;
        if (FAILED(Collection->Item(i, Item.Receive())) || FAILED(Item->GetId(&Id)))
            continue;
        Mixer->Ids.push_back(Id);
        ComboBox_AddString(List, NameOfDevice(Item).c_str());
        if (Mixer->Selected == Id || (Index < 0 && DefaultId == Id))
        {
            Index = static_cast<int>(Mixer->Ids.size()) - 1;
            Device = Item;
        }
        CoTaskMemFree(Id);
    }
    ComboBox_SetCurSel(List, Index);
    EnableWindow(List, Index >= 0);
    if (Device == NULL)
    {
        SetWindowTextW(Mixer->Dialog, LoadText(IDS_NO_DEVICE).c_str());
    }
    else
    {
        STRIP Strip = {};

        Name = NameOfDevice(Device);
        StringCchPrintfW(Title, ARRAYSIZE(Title), LoadText(IDS_TITLE).c_str(), Name.c_str());
        SetWindowTextW(Mixer->Dialog, Title);
        if (SUCCEEDED(Device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_INPROC_SERVER, NULL, Strip.Device.ReceiveVoid())))
        {
            Device->Activate(__uuidof(IAudioMeterInformation), CLSCTX_INPROC_SERVER, NULL, Strip.Meter.ReceiveVoid());
            Strip.Name = Name;
            Strip.Icon = ShellFrame::CreateGlyphIcon(L"speaker_2_32_regular", Scale(Mixer, ICON_SIZE), GetSysColor(COLOR_BTNTEXT));
            Strip.Device->RegisterControlChangeNotify(Mixer->Notify);
            AddStrip(Mixer, &Strip);
            AddPrograms(Mixer, Device);
        }
    }
    Place(Mixer);
}

static
STRIP *
StripOf(
    _Inout_ MIXER *Mixer,
    _In_ HWND Window)
{
    for (STRIP &Strip : Mixer->Strips)
    {
        if (Strip.Slider == Window || Strip.Button == Window)
            return &Strip;
    }
    return NULL;
}

static
void
MoveVolume(
    _In_ const STRIP *Strip)
{
    const float Level = static_cast<float>(100 - SendMessageW(Strip->Slider, TBM_GETPOS, 0, 0)) / 100;

    if (Strip->Device != NULL)
        Strip->Device->SetMasterVolumeLevelScalar(Level, &OwnChange);
    else
        Strip->Program->SetMasterVolume(Level, &OwnChange);
}

static
void
SwitchMute(
    _In_ const MIXER *Mixer,
    _In_ const STRIP *Strip)
{
    BOOL Mute = FALSE;

    if (Strip->Device != NULL && SUCCEEDED(Strip->Device->GetMute(&Mute)))
        Strip->Device->SetMute(!Mute, &OwnChange);
    if (Strip->Program != NULL && SUCCEEDED(Strip->Program->GetMute(&Mute)))
        Strip->Program->SetMute(!Mute, &OwnChange);
    ShowStrip(Mixer, Strip);
}

static
void
Scrolled(
    _Inout_ MIXER *Mixer,
    _In_ UINT Code)
{
    SCROLLINFO Scroll = { sizeof(Scroll), SIF_ALL };

    GetScrollInfo(Mixer->Dialog, SB_HORZ, &Scroll);
    switch (Code)
    {
        case SB_LINELEFT: Mixer->Scroll -= Scale(Mixer, STRIP_WIDTH) / 2; break;
        case SB_LINERIGHT: Mixer->Scroll += Scale(Mixer, STRIP_WIDTH) / 2; break;
        case SB_PAGELEFT: Mixer->Scroll -= static_cast<int>(Scroll.nPage); break;
        case SB_PAGERIGHT: Mixer->Scroll += static_cast<int>(Scroll.nPage); break;
        case SB_THUMBTRACK: Mixer->Scroll = Scroll.nTrackPos; break;
    }
    Place(Mixer);
}

static
void
LoadGlyphs(
    _Inout_ MIXER *Mixer)
{
    if (Mixer->Speaker != NULL)
        DestroyIcon(Mixer->Speaker);
    if (Mixer->Mute != NULL)
        DestroyIcon(Mixer->Mute);
    Mixer->Dpi = GetDpiForWindow(Mixer->Dialog);
    Mixer->Font = GetWindowFont(GetDlgItem(Mixer->Dialog, IDC_DEVICES));
    Mixer->Speaker = ShellFrame::CreateGlyphIcon(L"speaker_2_16_regular", Scale(Mixer, 16), GetSysColor(COLOR_BTNTEXT));
    Mixer->Mute = ShellFrame::CreateGlyphIcon(L"speaker_mute_16_regular", Scale(Mixer, 16), GetSysColor(COLOR_BTNTEXT));
}

static
BOOL
StartMixer(
    _In_ HWND Dialog)
{
    MIXER *Mixer = new MIXER();

    Mixer->Dialog = Dialog;
    SetWindowLongPtrW(Dialog, DWLP_USER, reinterpret_cast<LONG_PTR>(Mixer));
    SendMessageW(Dialog, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(LoadIconW(Instance, MAKEINTRESOURCEW(IDI_SNDVOL))));
    LoadGlyphs(Mixer);
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), NULL, CLSCTX_INPROC_SERVER, __uuidof(IMMDeviceEnumerator), Mixer->Enumerator.ReceiveVoid())))
        return FALSE;
    Mixer->Notify = new Sink(Dialog);
    Mixer->Enumerator->RegisterEndpointNotificationCallback(Mixer->Notify);
    Fill(Mixer);
    SetTimer(Dialog, METER_TIMER, METER_MILLISECONDS, NULL);
    SetTimer(Dialog, CONTENTS_TIMER, CONTENTS_MILLISECONDS, NULL);
    return TRUE;
}

static
void
EndMixer(
    _In_ MIXER *Mixer)
{
    KillTimer(Mixer->Dialog, METER_TIMER);
    KillTimer(Mixer->Dialog, CONTENTS_TIMER);
    DropStrips(Mixer);
    if (Mixer->Manager != NULL)
        Mixer->Manager->UnregisterSessionNotification(Mixer->Notify);
    if (Mixer->Notify != NULL)
    {
        Mixer->Enumerator->UnregisterEndpointNotificationCallback(Mixer->Notify);
        Mixer->Notify->Release();
    }
    DestroyIcon(Mixer->Speaker);
    DestroyIcon(Mixer->Mute);
    SetWindowLongPtrW(Mixer->Dialog, DWLP_USER, 0);
    delete Mixer;
}

static
INT_PTR
CALLBACK
MixerDialog(
    _In_ HWND Dialog,
    _In_ UINT Message,
    _In_ WPARAM Parameter,
    _In_ LPARAM Data)
{
    MIXER *Mixer = reinterpret_cast<MIXER *>(GetWindowLongPtrW(Dialog, DWLP_USER));
    const STRIP *Strip;
    MSG Waiting;
    int Index;

    if (Message == WM_INITDIALOG)
    {
        if (!StartMixer(Dialog))
            EndDialog(Dialog, 1);
        return TRUE;
    }
    if (Mixer == NULL)
        return FALSE;
    switch (Message)
    {
        case WM_VALUES:
            for (const STRIP &Each : Mixer->Strips)
                ShowStrip(Mixer, &Each);
            return TRUE;

        case WM_CONTENTS:
            /* One program that starts or ends makes many of these */
            while (PeekMessageW(&Waiting, Dialog, WM_CONTENTS, WM_CONTENTS, PM_REMOVE))
                ;
            Fill(Mixer);
            return TRUE;

        case WM_DPICHANGED_AFTERPARENT:
        case WM_SYSCOLORCHANGE:
            LoadGlyphs(Mixer);
            Fill(Mixer);
            return TRUE;

        case WM_SIZE:
            Place(Mixer);
            return TRUE;

        case WM_GETMINMAXINFO:
            reinterpret_cast<MINMAXINFO *>(Data)->ptMinTrackSize.x = Scale(Mixer, 3 * STRIP_WIDTH);
            reinterpret_cast<MINMAXINFO *>(Data)->ptMinTrackSize.y = Scale(Mixer, 300);
            return TRUE;

        case WM_DRAWITEM:
            for (const STRIP &Each : Mixer->Strips)
            {
                if (Each.MeterWindow == reinterpret_cast<const DRAWITEMSTRUCT *>(Data)->hwndItem)
                    DrawMeter(reinterpret_cast<const DRAWITEMSTRUCT *>(Data), &Each);
            }
            return TRUE;

        case WM_TIMER:
            if (Parameter == METER_TIMER)
                UpdateMeters(Mixer);
            else if (ListPrograms(Mixer) != Mixer->Programs)
                Fill(Mixer);
            return TRUE;

        case WM_HSCROLL:
            if (Data == 0)
                Scrolled(Mixer, LOWORD(Parameter));
            return TRUE;

        case WM_VSCROLL:
            Strip = StripOf(Mixer, reinterpret_cast<HWND>(Data));
            if (Strip != NULL)
                MoveVolume(Strip);
            return TRUE;

        case WM_COMMAND:
            if (LOWORD(Parameter) == IDCANCEL)
                EndDialog(Dialog, 0);
            Index = ComboBox_GetCurSel(GetDlgItem(Dialog, IDC_DEVICES));
            if (LOWORD(Parameter) == IDC_DEVICES && HIWORD(Parameter) == CBN_SELCHANGE && Index >= 0 && static_cast<size_t>(Index) < Mixer->Ids.size())
            {
                Mixer->Selected = Mixer->Ids[Index];
                Fill(Mixer);
                return TRUE;
            }
            Strip = HIWORD(Parameter) == BN_CLICKED ? StripOf(Mixer, reinterpret_cast<HWND>(Data)) : NULL;
            if (Strip != NULL)
                SwitchMute(Mixer, Strip);
            return TRUE;

        case WM_DESTROY:
            EndMixer(Mixer);
            return TRUE;
    }
    return FALSE;
}

int
WINAPI
wWinMain(
    _In_ HINSTANCE Module,
    _In_opt_ HINSTANCE Previous,
    _In_ LPWSTR CommandLine,
    _In_ int Show)
{
    static const INITCOMMONCONTROLSEX Controls = { sizeof(Controls), ICC_STANDARD_CLASSES | ICC_BAR_CLASSES };
    INT_PTR Result = 1;

    UNREFERENCED_PARAMETER(Previous);
    UNREFERENCED_PARAMETER(CommandLine);
    UNREFERENCED_PARAMETER(Show);
    Instance = Module;
    if (FAILED(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED)))
        return 1;
    if (InitCommonControlsEx(&Controls) && ShellFrame::Startup())
    {
        Result = DialogBoxParamW(Module, MAKEINTRESOURCEW(IDD_MIXER), NULL, MixerDialog, 0);
        ShellFrame::Shutdown();
    }
    CoUninitialize();
    return static_cast<int>(Result);
}
