/*
 * PROJECT:     LiberNT Sound Control Panel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pages with the devices for playback and for recording
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sound.h"

#define WM_DEVICES_CHANGED (WM_APP + 1)
#define METER_TIMER 1
#define METER_MILLISECONDS 50
#define METER_STEPS 10

#define DEVICES_KEY L"Software\\Wine\\Drivers\\wdmaud.drv"
#define VIEW_KEY L"Software\\Microsoft\\Multimedia\\Audio\\DeviceCpl"
#define SHOW_DISABLED L"ShowHiddenDevices"
#define SHOW_DISCONNECTED L"ShowDisconnectedDevices"

static const PROPERTYKEY FormFactorKey = { { 0x1da5d803, 0xd492, 0x4edd, { 0x8c, 0x23, 0xe0, 0xc0, 0xff, 0xee, 0x7f, 0x0e } }, 0 };

typedef struct _DEVICE
{
    Reference<IMMDevice> Device;
    Reference<IAudioMeterInformation> Meter;
    std::wstring Id;
    std::wstring Name;
    std::wstring Adapter;
    DWORD State;
    BOOL Default;
    BOOL Calls;
    HICON Icon;
    int Steps;
} DEVICE;

/* Tells the page about devices that come, go or become the default; the calls come on other threads */
class ChangeSink : public IMMNotificationClient
{
public:
    explicit ChangeSink(HWND Window) : m_References(1), m_Window(Window) {}
    virtual ~ChangeSink() {}

    STDMETHODIMP QueryInterface(REFIID Id, void **Object)
    {
        *Object = IsEqualIID(Id, IID_IUnknown) || IsEqualIID(Id, __uuidof(IMMNotificationClient)) ? this : NULL;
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
    STDMETHODIMP OnDeviceStateChanged(LPCWSTR, DWORD) { return Tell(); }
    STDMETHODIMP OnDeviceAdded(LPCWSTR) { return Tell(); }
    STDMETHODIMP OnDeviceRemoved(LPCWSTR) { return Tell(); }
    STDMETHODIMP OnDefaultDeviceChanged(EDataFlow, ERole, LPCWSTR) { return Tell(); }
    STDMETHODIMP OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) { return Tell(); }

private:
    HRESULT Tell()
    {
        PostMessageW(m_Window, WM_DEVICES_CHANGED, 0, 0);
        return S_OK;
    }

    LONG m_References;
    HWND m_Window;
};

typedef struct _PAGE
{
    EDataFlow Flow;
    Reference<IMMDeviceEnumerator> Enumerator;
    Reference<IMMNotificationClient> Sink;
    std::vector<DEVICE> Devices;
    BOOL ShowDisabled;
    BOOL ShowDisconnected;
} PAGE;

BOOL
SetDefaultDevice(
    _In_ EDataFlow Flow,
    _In_ BOOL Communications,
    _In_ LPCWSTR Id)
{
    LPCWSTR Value = Flow == eRender ? (Communications ? L"DefaultVoiceOutput" : L"DefaultOutput") : (Communications ? L"DefaultVoiceInput" : L"DefaultInput");

    return RegSetKeyValueW(HKEY_CURRENT_USER, DEVICES_KEY, Value, REG_SZ, Id, static_cast<DWORD>((wcslen(Id) + 1) * sizeof(WCHAR))) == ERROR_SUCCESS;
}

static
LPCWSTR
DeviceGlyph(
    _In_ IPropertyStore *Store,
    _In_ EDataFlow Flow)
{
    ULONG FormFactor = UnknownFormFactor;
    PROPVARIANT Value;

    PropVariantInit(&Value);
    if (Store != NULL && SUCCEEDED(Store->GetValue(FormFactorKey, &Value)) && Value.vt == VT_UI4)
        FormFactor = Value.ulVal;
    PropVariantClear(&Value);
    switch (FormFactor)
    {
        case Headphones: return L"headphones_32_regular";
        case Headset: return L"headset_32_regular";
        default: return Flow == eRender ? L"speaker_2_32_regular" : L"mic_32_regular";
    }
}

HICON
DeviceIcon(
    _In_opt_ IPropertyStore *Store,
    _In_ EDataFlow Flow,
    _In_ int Size,
    _In_ COLORREF Color)
{
    const std::wstring Path = ReadText(Store, PKEY_DeviceClass_IconPath);
    WCHAR File[MAX_PATH];
    HICON Icon = NULL;
    int Index;

    if (!Path.empty() && ExpandEnvironmentStringsW(Path.c_str(), File, ARRAYSIZE(File)) - 1 < ARRAYSIZE(File))
    {
        Index = PathParseIconLocationW(File);
        if (SHDefExtractIconW(File, Index, 0, &Icon, NULL, static_cast<UINT>(Size)) == S_OK && Icon != NULL)
            return Icon;
    }
    return ShellFrame::CreateGlyphIcon(DeviceGlyph(Store, Flow), Size, Color);
}

static
BOOL
ReadView(
    _In_ LPCWSTR Name)
{
    DWORD Show = TRUE, Size = sizeof(Show);

    return RegGetValueW(HKEY_CURRENT_USER, VIEW_KEY, Name, RRF_RT_REG_DWORD, NULL, &Show, &Size) != ERROR_SUCCESS || Show != 0;
}

static
std::wstring
DefaultId(
    _In_ IMMDeviceEnumerator *Enumerator,
    _In_ EDataFlow Flow,
    _In_ ERole Role)
{
    Reference<IMMDevice> Device;
    std::wstring Result;
    LPWSTR Id = NULL;

    if (SUCCEEDED(Enumerator->GetDefaultAudioEndpoint(Flow, Role, Device.Receive())) && SUCCEEDED(Device->GetId(&Id)))
        Result = Id;
    CoTaskMemFree(Id);
    return Result;
}

static
void
DropDevices(
    _Inout_ PAGE *Page)
{
    for (DEVICE &Device : Page->Devices)
    {
        if (Device.Icon != NULL)
            DestroyIcon(Device.Icon);
    }
    Page->Devices.clear();
}

static
BOOL
ReadDevice(
    _In_ PAGE *Page,
    _In_ IMMDeviceCollection *Collection,
    _In_ UINT Index,
    _In_ int IconSize,
    _Out_ DEVICE *Device)
{
    Reference<IPropertyStore> Store;
    LPWSTR Id = NULL;

    Device->Icon = NULL;
    Device->Steps = 0;
    Device->Default = FALSE;
    Device->Calls = FALSE;
    if (FAILED(Collection->Item(Index, Device->Device.Receive())) || FAILED(Device->Device->GetState(&Device->State)) || FAILED(Device->Device->GetId(&Id)))
        return FALSE;
    Device->Id = Id;
    CoTaskMemFree(Id);
    if (SUCCEEDED(Device->Device->OpenPropertyStore(STGM_READ, Store.Receive())))
    {
        Device->Name = ReadText(Store, PKEY_Device_DeviceDesc);
        Device->Adapter = ReadText(Store, PKEY_DeviceInterface_FriendlyName);
        if (Device->Name.empty())
            Device->Name = ReadText(Store, PKEY_Device_FriendlyName);
    }
    Device->Icon = DeviceIcon(Store, Page->Flow, IconSize, GetSysColor(Device->State == DEVICE_STATE_ACTIVE ? COLOR_WINDOWTEXT : COLOR_GRAYTEXT));
    if (Device->State == DEVICE_STATE_ACTIVE)
        Device->Device->Activate(__uuidof(IAudioMeterInformation), CLSCTX_INPROC_SERVER, NULL, Device->Meter.ReceiveVoid());
    return TRUE;
}

static
int
SelectedDevice(
    _In_ HWND Dialog,
    _In_ const PAGE *Page)
{
    const int Index = ListBox_GetCurSel(GetDlgItem(Dialog, IDC_DEVICE_LIST));

    return Index >= 0 && static_cast<size_t>(Index) < Page->Devices.size() ? Index : -1;
}

static
void
UpdateButtons(
    _In_ HWND Dialog,
    _In_ const PAGE *Page)
{
    const int Index = SelectedDevice(Dialog, Page);
    const BOOL Active = Index >= 0 && Page->Devices[Index].State == DEVICE_STATE_ACTIVE;

    EnableWindow(GetDlgItem(Dialog, IDC_SET_DEFAULT), Active && !(Page->Devices[Index].Default && Page->Devices[Index].Calls));
    EnableWindow(GetDlgItem(Dialog, IDC_CONFIGURE), Active && Page->Flow == eRender);
    EnableWindow(GetDlgItem(Dialog, IDC_PROPERTIES), Index >= 0);
}

/* Reads all devices again and keeps the selection */
static
void
FillDevices(
    _In_ HWND Dialog,
    _Inout_ PAGE *Page)
{
    const HWND List = GetDlgItem(Dialog, IDC_DEVICE_LIST);
    const int Selected = SelectedDevice(Dialog, Page), IconSize = MulDiv(32, GetDpiForWindow(Dialog), USER_DEFAULT_SCREEN_DPI);
    const std::wstring SelectedId = Selected >= 0 ? Page->Devices[Selected].Id : std::wstring();
    Reference<IMMDeviceCollection> Collection;
    std::wstring Default, Calls;
    UINT Count = 0, i;

    DropDevices(Page);
    if (Page->Enumerator != NULL)
    {
        Default = DefaultId(Page->Enumerator, Page->Flow, eMultimedia);
        Calls = DefaultId(Page->Enumerator, Page->Flow, eCommunications);
        if (SUCCEEDED(Page->Enumerator->EnumAudioEndpoints(Page->Flow, DEVICE_STATE_ACTIVE | (Page->ShowDisabled ? DEVICE_STATE_DISABLED : 0) | (Page->ShowDisconnected ? DEVICE_STATE_UNPLUGGED : 0),
                                                           Collection.Receive())))
        {
            Collection->GetCount(&Count);
        }
    }
    SetWindowRedraw(List, FALSE);
    ListBox_ResetContent(List);
    for (i = 0; i < Count; i++)
    {
        DEVICE Device;

        if (!ReadDevice(Page, Collection, i, IconSize, &Device))
            continue;
        Device.Default = Device.Id == Default;
        Device.Calls = Device.Id == Calls;
        Page->Devices.push_back(Device);
        ListBox_AddString(List, (Device.Name + L", " + Device.Adapter).c_str());
        if (Device.Id == SelectedId)
            ListBox_SetCurSel(List, static_cast<int>(Page->Devices.size()) - 1);
    }
    SetWindowRedraw(List, TRUE);
    InvalidateRect(List, NULL, TRUE);
    SetDlgItemTextW(Dialog, IDC_DEVICE_HINT, LoadText(Page->Flow == eRender ? (Page->Devices.empty() ? IDS_NO_PLAYBACK : IDS_PLAYBACK_HINT) :
                                                      (Page->Devices.empty() ? IDS_NO_RECORDING : IDS_RECORDING_HINT)).c_str());
    UpdateButtons(Dialog, Page);
}

/* The bar with the level at the right edge of a row */
static
RECT
MeterOf(
    _In_ const RECT &Row,
    _In_ UINT Dpi)
{
    const int Width = MulDiv(6, Dpi, USER_DEFAULT_SCREEN_DPI), Margin = MulDiv(8, Dpi, USER_DEFAULT_SCREEN_DPI);
    const RECT Meter = { Row.right - Margin - Width, Row.top + Margin, Row.right - Margin, Row.bottom - Margin };

    return Meter;
}

static
void
DrawMeter(
    _In_ HDC Context,
    _In_ const RECT &Meter,
    _In_ int Steps)
{
    const int Height = Meter.bottom - Meter.top;
    RECT Step = Meter;
    int i;

    for (i = 0; i < METER_STEPS; i++)
    {
        Step.bottom = Meter.bottom - Height * i / METER_STEPS;
        Step.top = Meter.bottom - Height * (i + 1) / METER_STEPS + 1;
        FillRect(Context, &Step, GetSysColorBrush(i < Steps ? COLOR_HIGHLIGHT : COLOR_3DSHADOW));
    }
}

static
void
DrawDevice(
    _In_ const DRAWITEMSTRUCT *Item,
    _In_ const DEVICE *Device)
{
    const UINT Dpi = GetDpiForWindow(Item->hwndItem);
    const int Margin = MulDiv(8, Dpi, USER_DEFAULT_SCREEN_DPI), IconSize = MulDiv(32, Dpi, USER_DEFAULT_SCREEN_DPI), Height = Item->rcItem.bottom - Item->rcItem.top;
    const int Line = (Height - Margin) / 3;
    const BOOL Selected = (Item->itemState & ODS_SELECTED) != 0, Active = Device->State == DEVICE_STATE_ACTIVE;
    const COLORREF Plain = GetSysColor(Active ? COLOR_WINDOWTEXT : COLOR_GRAYTEXT);
    const UINT State = Device->State == DEVICE_STATE_UNPLUGGED ? IDS_UNPLUGGED : Device->State == DEVICE_STATE_DISABLED ? IDS_DISABLED :
                       Device->Default ? IDS_DEFAULT_DEVICE : Device->Calls ? IDS_DEFAULT_CALLS : IDS_READY;
    const std::wstring Texts[] = { Device->Name, Device->Adapter, LoadText(State) };
    const int Saved = SaveDC(Item->hDC);
    RECT Row = Item->rcItem, Text;
    UINT i;

    FillRect(Item->hDC, &Row, GetSysColorBrush(COLOR_WINDOW));
    if (Selected)
    {
        InflateRect(&Row, -MulDiv(2, Dpi, USER_DEFAULT_SCREEN_DPI), -MulDiv(1, Dpi, USER_DEFAULT_SCREEN_DPI));
        FillRect(Item->hDC, &Row, GetSysColorBrush(COLOR_HIGHLIGHT));
    }
    if (Device->Icon != NULL)
        DrawIconEx(Item->hDC, Item->rcItem.left + Margin, Item->rcItem.top + (Height - IconSize) / 2, Device->Icon, IconSize, IconSize, 0, NULL, DI_NORMAL);
    SetBkMode(Item->hDC, TRANSPARENT);
    SetTextColor(Item->hDC, Selected ? GetSysColor(COLOR_HIGHLIGHTTEXT) : Plain);
    Text.left = Item->rcItem.left + 2 * Margin + IconSize;
    Text.right = MeterOf(Item->rcItem, Dpi).left - Margin;
    for (i = 0; i < ARRAYSIZE(Texts); i++)
    {
        Text.top = Item->rcItem.top + Margin / 2 + static_cast<int>(i) * Line;
        Text.bottom = Text.top + Line;
        DrawTextW(Item->hDC, Texts[i].c_str(), -1, &Text, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    }
    if (Active)
        DrawMeter(Item->hDC, MeterOf(Item->rcItem, Dpi), Device->Steps);
    RestoreDC(Item->hDC, Saved);
    if (Item->itemState & ODS_FOCUS && !(Item->itemState & ODS_NOFOCUSRECT))
        DrawFocusRect(Item->hDC, &Item->rcItem);
}

/* Draws only the bars that have moved */
static
void
UpdateMeters(
    _In_ HWND Dialog,
    _Inout_ PAGE *Page)
{
    const HWND List = GetDlgItem(Dialog, IDC_DEVICE_LIST);
    const UINT Dpi = GetDpiForWindow(List);
    RECT Row;
    size_t i;
    HDC Context;

    for (i = 0; i < Page->Devices.size(); i++)
    {
        DEVICE *Device = &Page->Devices[i];
        float Peak = 0;
        int Steps;

        if (Device->Meter == NULL || FAILED(Device->Meter->GetPeakValue(&Peak)))
            continue;
        Steps = static_cast<int>(Peak * METER_STEPS + 0.99f);
        if (Steps == Device->Steps)
            continue;
        Device->Steps = Steps;
        if (ListBox_GetItemRect(List, static_cast<int>(i), &Row) == LB_ERR)
            continue;
        Context = GetDC(List);
        DrawMeter(Context, MeterOf(Row, Dpi), Steps);
        ReleaseDC(List, Context);
    }
}

static
void
MakeDefault(
    _In_ HWND Dialog,
    _Inout_ PAGE *Page,
    _In_ BOOL Multimedia,
    _In_ BOOL Calls)
{
    const int Index = SelectedDevice(Dialog, Page);

    if (Index < 0)
        return;
    if (Multimedia)
        SetDefaultDevice(Page->Flow, FALSE, Page->Devices[Index].Id.c_str());
    if (Calls)
        SetDefaultDevice(Page->Flow, TRUE, Page->Devices[Index].Id.c_str());
    FillDevices(Dialog, Page);
}

static
void
AddItem(
    _In_ HMENU Menu,
    _In_ UINT Flags,
    _In_ UINT Id,
    _In_ UINT Text)
{
    AppendMenuW(Menu, MF_STRING | Flags, Id, LoadText(Text).c_str());
}

static
void
ShowDefaultMenu(
    _In_ HWND Dialog,
    _In_ const PAGE *Page)
{
    const int Index = SelectedDevice(Dialog, Page);
    const HMENU Menu = CreatePopupMenu();
    RECT Button;

    if (Menu == NULL || Index < 0)
        return;
    GetWindowRect(GetDlgItem(Dialog, IDC_SET_DEFAULT), &Button);
    AddItem(Menu, Page->Devices[Index].Default ? MF_CHECKED | MF_GRAYED : 0, IDM_DEFAULT, IDS_BUTTON_DEFAULT);
    AddItem(Menu, Page->Devices[Index].Calls ? MF_CHECKED | MF_GRAYED : 0, IDM_DEFAULT_CALLS, IDS_BUTTON_CALLS);
    TrackPopupMenu(Menu, TPM_LEFTALIGN | TPM_TOPALIGN, Button.left, Button.bottom, 0, Dialog, NULL);
    DestroyMenu(Menu);
}

static
void
ShowMenu(
    _In_ HWND Dialog,
    _Inout_ PAGE *Page,
    _In_ LPARAM Place)
{
    const HWND List = GetDlgItem(Dialog, IDC_DEVICE_LIST);
    const HMENU Menu = CreatePopupMenu();
    const int Index = SelectedDevice(Dialog, Page);
    const DWORD State = Index >= 0 ? Page->Devices[Index].State : 0;
    POINT Point = { GET_X_LPARAM(Place), GET_Y_LPARAM(Place) };
    RECT Row = { 0, 0, 0, 0 };

    if (Menu == NULL)
        return;
    if (Place == -1)
    {
        if (Index >= 0)
            ListBox_GetItemRect(List, Index, &Row);
        Point.x = Row.left + (Row.right - Row.left) / 2;
        Point.y = Row.top + (Row.bottom - Row.top) / 2;
        ClientToScreen(List, &Point);
    }
    if (State == DEVICE_STATE_ACTIVE && Page->Flow == eRender)
    {
        AddItem(Menu, 0, IDC_CONFIGURE, IDS_MENU_CONFIGURE);
        AddItem(Menu, 0, IDC_TEST, IDS_MENU_TEST);
    }
    if (State == DEVICE_STATE_DISABLED)
        AddItem(Menu, 0, IDM_ENABLE, IDS_MENU_ENABLE);
    else if (State != 0)
        AddItem(Menu, 0, IDM_DISABLE, IDS_MENU_DISABLE);
    if (State == DEVICE_STATE_ACTIVE && !(Page->Devices[Index].Default && Page->Devices[Index].Calls))
    {
        AppendMenuW(Menu, MF_SEPARATOR, 0, NULL);
        if (!Page->Devices[Index].Default)
            AddItem(Menu, 0, IDM_DEFAULT, IDS_MENU_DEFAULT);
        if (!Page->Devices[Index].Calls)
            AddItem(Menu, 0, IDM_DEFAULT_CALLS, IDS_MENU_CALLS);
    }
    if (State != 0)
        AppendMenuW(Menu, MF_SEPARATOR, 0, NULL);
    AddItem(Menu, Page->ShowDisabled ? MF_CHECKED : 0, IDM_SHOW_DISABLED, IDS_MENU_DISABLED);
    AddItem(Menu, Page->ShowDisconnected ? MF_CHECKED : 0, IDM_SHOW_DISCONNECTED, IDS_MENU_DISCONNECTED);
    if (State != 0)
    {
        AppendMenuW(Menu, MF_SEPARATOR, 0, NULL);
        if (Page->Flow == eRender)
            AddItem(Menu, 0, IDM_ABOUT_MIDI, IDS_MENU_ABOUT_MIDI);
        AddItem(Menu, 0, IDC_PROPERTIES, IDS_MENU_PROPERTIES);
        SetMenuDefaultItem(Menu, IDC_PROPERTIES, FALSE);
    }
    TrackPopupMenu(Menu, TPM_RIGHTBUTTON, Point.x, Point.y, 0, Dialog, NULL);
    DestroyMenu(Menu);
}

static
void
ToggleView(
    _In_ HWND Dialog,
    _Inout_ PAGE *Page,
    _Inout_ BOOL *Show,
    _In_ LPCWSTR Name)
{
    *Show = !*Show;
    RegSetKeyValueW(HKEY_CURRENT_USER, VIEW_KEY, Name, REG_DWORD, Show, sizeof(*Show));
    FillDevices(Dialog, Page);
}

static
void
Command(
    _In_ HWND Dialog,
    _Inout_ PAGE *Page,
    _In_ UINT Id,
    _In_ UINT Code)
{
    const int Index = SelectedDevice(Dialog, Page);

    switch (Id)
    {
        case IDC_DEVICE_LIST:
            if (Code == LBN_SELCHANGE)
                UpdateButtons(Dialog, Page);
            if (Code != LBN_DBLCLK)
                break;
            __fallthrough;

        case IDC_PROPERTIES:
            if (Index >= 0)
            {
                ShowDevice(GetParent(Dialog), Page->Devices[Index].Device, Page->Flow);
                FillDevices(Dialog, Page);
            }
            break;

        case IDC_CONFIGURE:
            if (Index >= 0)
                ConfigureSpeakers(GetParent(Dialog), Page->Devices[Index].Device);
            break;

        case IDC_SET_DEFAULT:
            MakeDefault(Dialog, Page, TRUE, TRUE);
            break;

        case IDM_DEFAULT:
            MakeDefault(Dialog, Page, TRUE, FALSE);
            break;

        case IDM_DEFAULT_CALLS:
            MakeDefault(Dialog, Page, FALSE, TRUE);
            break;

        case IDM_ENABLE:
        case IDM_DISABLE:
            if (Index >= 0)
                ReportFailure(Dialog, EnableDevice(Page->Devices[Index].Id.c_str(), Page->Flow, Id == IDM_ENABLE));
            FillDevices(Dialog, Page);
            break;

        case IDM_SHOW_DISABLED:
            ToggleView(Dialog, Page, &Page->ShowDisabled, SHOW_DISABLED);
            break;

        case IDM_SHOW_DISCONNECTED:
            ToggleView(Dialog, Page, &Page->ShowDisconnected, SHOW_DISCONNECTED);
            break;

        case IDM_ABOUT_MIDI:
            ShellAboutW(GetParent(Dialog), LoadText(IDS_MIDI_NAME).c_str(), LoadText(IDS_MIDI_TEXT).c_str(), NULL);
            break;

        case IDC_TEST:
            if (Index >= 0 && !PlayTest(Page->Devices[Index].Device))
                MessageBoxW(Dialog, LoadText(IDS_CANNOT_PLAY).c_str(), LoadText(IDS_NAME).c_str(), MB_OK | MB_ICONERROR);
            break;
    }
}

static
INT_PTR
DevicesPage(
    _In_ HWND Dialog,
    _In_ UINT Message,
    _In_ WPARAM Parameter,
    _In_ LPARAM Data,
    _In_ EDataFlow Flow)
{
    PAGE *Page = reinterpret_cast<PAGE *>(GetWindowLongPtrW(Dialog, DWLP_USER));
    const NMHDR *Notification = reinterpret_cast<const NMHDR *>(Data);
    const DRAWITEMSTRUCT *Item = reinterpret_cast<const DRAWITEMSTRUCT *>(Data);

    if (Message == WM_INITDIALOG)
    {
        Page = new PAGE();
        Page->Flow = Flow;
        Page->ShowDisabled = ReadView(SHOW_DISABLED);
        Page->ShowDisconnected = ReadView(SHOW_DISCONNECTED);
        SetWindowLongPtrW(Dialog, DWLP_USER, reinterpret_cast<LONG_PTR>(Page));
        ListBox_SetItemHeight(GetDlgItem(Dialog, IDC_DEVICE_LIST), 0, MulDiv(60, GetDpiForWindow(Dialog), USER_DEFAULT_SCREEN_DPI));
        if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), NULL, CLSCTX_INPROC_SERVER, __uuidof(IMMDeviceEnumerator), Page->Enumerator.ReceiveVoid())))
        {
            *Page->Sink.Receive() = new ChangeSink(Dialog);
            Page->Enumerator->RegisterEndpointNotificationCallback(Page->Sink);
        }
        FillDevices(Dialog, Page);
        return TRUE;
    }
    if (Page == NULL)
        return FALSE;
    switch (Message)
    {
        case WM_DEVICES_CHANGED:
        {
            MSG Waiting;

            /* One device that comes or goes makes many of these */
            while (PeekMessageW(&Waiting, Dialog, WM_DEVICES_CHANGED, WM_DEVICES_CHANGED, PM_REMOVE))
                ;
            FillDevices(Dialog, Page);
            return TRUE;
        }

        case WM_DPICHANGED_AFTERPARENT:
            ListBox_SetItemHeight(GetDlgItem(Dialog, IDC_DEVICE_LIST), 0, MulDiv(60, GetDpiForWindow(Dialog), USER_DEFAULT_SCREEN_DPI));
            FillDevices(Dialog, Page);
            return TRUE;

        case WM_DRAWITEM:
            if (Item->CtlID == IDC_DEVICE_LIST && Item->itemID < Page->Devices.size())
                DrawDevice(Item, &Page->Devices[Item->itemID]);
            return TRUE;

        case WM_TIMER:
            UpdateMeters(Dialog, Page);
            return TRUE;

        case WM_CONTEXTMENU:
            if (reinterpret_cast<HWND>(Parameter) != GetDlgItem(Dialog, IDC_DEVICE_LIST))
                return FALSE;
            if (Data != -1)
            {
                POINT Point = { GET_X_LPARAM(Data), GET_Y_LPARAM(Data) };
                DWORD Hit;

                ScreenToClient(GetDlgItem(Dialog, IDC_DEVICE_LIST), &Point);
                Hit = static_cast<DWORD>(SendDlgItemMessageW(Dialog, IDC_DEVICE_LIST, LB_ITEMFROMPOINT, 0, MAKELPARAM(Point.x, Point.y)));
                ListBox_SetCurSel(GetDlgItem(Dialog, IDC_DEVICE_LIST), HIWORD(Hit) == 0 ? LOWORD(Hit) : -1);
                UpdateButtons(Dialog, Page);
            }
            ShowMenu(Dialog, Page, Data);
            return TRUE;

        case WM_COMMAND:
            Command(Dialog, Page, LOWORD(Parameter), HIWORD(Parameter));
            return TRUE;

        case WM_NOTIFY:
            if (Notification->code == PSN_SETACTIVE)
                SetTimer(Dialog, METER_TIMER, METER_MILLISECONDS, NULL);
            else if (Notification->code == PSN_KILLACTIVE)
                KillTimer(Dialog, METER_TIMER);
            else if (Notification->idFrom == IDC_SET_DEFAULT && Notification->code == BCN_DROPDOWN)
                ShowDefaultMenu(Dialog, Page);
            else
                return FALSE;
            SetWindowLongPtrW(Dialog, DWLP_MSGRESULT, 0);
            return TRUE;

        case WM_DESTROY:
            KillTimer(Dialog, METER_TIMER);
            StopTest();
            if (Page->Sink != NULL)
                Page->Enumerator->UnregisterEndpointNotificationCallback(Page->Sink);
            DropDevices(Page);
            SetWindowLongPtrW(Dialog, DWLP_USER, 0);
            delete Page;
            return TRUE;
    }
    return FALSE;
}

INT_PTR
CALLBACK
PlaybackPage(
    _In_ HWND Dialog,
    _In_ UINT Message,
    _In_ WPARAM Parameter,
    _In_ LPARAM Data)
{
    return DevicesPage(Dialog, Message, Parameter, Data, eRender);
}

INT_PTR
CALLBACK
RecordingPage(
    _In_ HWND Dialog,
    _In_ UINT Message,
    _In_ WPARAM Parameter,
    _In_ LPARAM Data)
{
    return DevicesPage(Dialog, Message, Parameter, Data, eCapture);
}
