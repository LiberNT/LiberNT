/*
 * PROJECT:     LiberNT Sound Control Panel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Page with the enhancements of a playback device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sound.h"

#define BASS_BOOST 2
#define VIRTUAL_SURROUND 4
#define DEFAULT_FREQUENCY 80
#define FIRST_FREQUENCY 50
#define LAST_FREQUENCY 600
#define FREQUENCY_STEP 25
#define LEVELS 8
#define DECIBELS_PER_LEVEL 3
#define DEFAULT_LEVEL 1
#define DEFAULT_RELEASE 4
#define LAST_RELEASE 7
#define PREVIEW_TIMER 1

static const GUID EffectsContext = { 0xb13412ee, 0x07af, 0x4c57, { 0xb0, 0x8b, 0xe3, 0x27, 0xf8, 0xdb, 0x08, 0x5b } };
static const PROPERTYKEY BassMode = { { 0x1864a4e0, 0xefc1, 0x45e6, { 0xa6, 0x75, 0x57, 0x86, 0xcb, 0xf3, 0xb9, 0xf0 } }, 4 };
static const PROPERTYKEY BassFrequency = { { 0x61e8acb9, 0xf04f, 0x4f40, { 0xa6, 0x5f, 0x8f, 0x49, 0xfa, 0xb3, 0xba, 0x10 } }, 4 };
static const PROPERTYKEY BassLevel = { { 0xae7f0b2a, 0x96fc, 0x493a, { 0x92, 0x47, 0xa0, 0x19, 0xf1, 0xf7, 0x01, 0xe1 } }, 3 };
static const PROPERTYKEY Surround = { { 0x1b5c2483, 0x0839, 0x4523, { 0xba, 0x87, 0x95, 0xf8, 0x9d, 0x27, 0xbd, 0x8c } }, 3 };
static const PROPERTYKEY Loudness = { { 0xfc52a749, 0x4be9, 0x4510, { 0x89, 0x6e, 0x96, 0x6b, 0xa6, 0x52, 0x59, 0x80 } }, 3 };
static const PROPERTYKEY LoudnessRelease = { { 0x9c00eeed, 0xedce, 0x4cd8, { 0xae, 0x08, 0xcb, 0x05, 0xe8, 0xef, 0x57, 0xa0 } }, 3 };

/* TODO: Room Correction, which Windows measures with a microphone */
enum
{
    EFFECT_BASS,
    EFFECT_SURROUND,
    EFFECT_LOUDNESS,
    EFFECTS
};

typedef struct _SETTINGS
{
    BOOL On[EFFECTS];
    ULONG Frequency;
    int Level;
    ULONG Release;
} SETTINGS;

typedef struct _EFFECTS_PAGE
{
    PROPERTIES *Device;
    Reference<IAudioSystemEffectsPropertyStore> Effects;
    SETTINGS Settings;
    SETTINGS Saved;
    BOOL Filling;
    BOOL Previewing;
} EFFECTS_PAGE;

static
void
DefaultSettings(
    _Out_ SETTINGS *Settings)
{
    ZeroMemory(Settings, sizeof(*Settings));
    Settings->Frequency = DEFAULT_FREQUENCY;
    Settings->Level = DEFAULT_LEVEL;
    Settings->Release = DEFAULT_RELEASE;
}

static
void
ReadSettings(
    _In_ IAudioSystemEffectsPropertyStore *Effects,
    _Out_ SETTINGS *Settings)
{
    Reference<IPropertyStore> Store;
    ULONG Level;

    DefaultSettings(Settings);
    if (FAILED(Effects->OpenUserPropertyStore(STGM_READ, Store.Receive())))
        return;
    Settings->On[EFFECT_BASS] = ReadNumber(Store, BassMode, 0) == BASS_BOOST;
    Settings->On[EFFECT_SURROUND] = ReadNumber(Store, Surround, 0) == VIRTUAL_SURROUND;
    Settings->On[EFFECT_LOUDNESS] = ReadNumber(Store, Loudness, FALSE) != 0;
    Settings->Frequency = ReadNumber(Store, BassFrequency, DEFAULT_FREQUENCY);
    Level = ReadNumber(Store, BassLevel, DEFAULT_LEVEL);
    Settings->Level = Level < LEVELS ? static_cast<int>(Level) : DEFAULT_LEVEL;
    Settings->Release = std::min<ULONG>(ReadNumber(Store, LoudnessRelease, DEFAULT_RELEASE), LAST_RELEASE);
}

static
HRESULT
SetSetting(
    _In_ IPropertyStore *Store,
    _In_ const PROPERTYKEY &Key,
    _In_ VARTYPE Type,
    _In_ LONG Number)
{
    PROPVARIANT Value;

    PropVariantInit(&Value);
    Value.vt = Type;
    if (Type == VT_BOOL)
        Value.boolVal = Number ? VARIANT_TRUE : VARIANT_FALSE;
    else
        Value.lVal = Number;
    return Store->SetValue(Key, Value);
}

static
HRESULT
WriteSettings(
    _In_ IAudioSystemEffectsPropertyStore *Effects,
    _In_ const SETTINGS &Settings)
{
    Reference<IPropertyStore> Store;
    HRESULT Result = Effects->OpenUserPropertyStore(STGM_READWRITE, Store.Receive());

    if (FAILED(Result) ||
        FAILED(Result = SetSetting(Store, BassMode, VT_I4, Settings.On[EFFECT_BASS] && Settings.Level >= 0 ? BASS_BOOST : 0)) ||
        FAILED(Result = SetSetting(Store, BassFrequency, VT_I4, static_cast<LONG>(Settings.Frequency))) ||
        FAILED(Result = SetSetting(Store, BassLevel, VT_I4, Settings.Level >= 0 ? Settings.Level : DEFAULT_LEVEL)) ||
        FAILED(Result = SetSetting(Store, Surround, VT_I4, Settings.On[EFFECT_SURROUND] ? VIRTUAL_SURROUND : 0)) ||
        FAILED(Result = SetSetting(Store, Loudness, VT_BOOL, Settings.On[EFFECT_LOUDNESS])) ||
        FAILED(Result = SetSetting(Store, LoudnessRelease, VT_I4, static_cast<LONG>(Settings.Release))))
    {
        return Result;
    }
    return Store->Commit();
}

static
INT_PTR
CALLBACK
BassDialog(
    _In_ HWND Dialog,
    _In_ UINT Message,
    _In_ WPARAM Parameter,
    _In_ LPARAM Data)
{
    SETTINGS *Settings = reinterpret_cast<SETTINGS *>(GetWindowLongPtrW(Dialog, DWLP_USER));
    const HWND Frequencies = GetDlgItem(Dialog, IDC_BASS_FREQUENCY), Levels = GetDlgItem(Dialog, IDC_BASS_LEVEL);
    WCHAR Text[32];
    int i;

    if (Message == WM_INITDIALOG)
    {
        Settings = reinterpret_cast<SETTINGS *>(Data);
        SetWindowLongPtrW(Dialog, DWLP_USER, Data);
        for (i = FIRST_FREQUENCY; i <= LAST_FREQUENCY; i += FREQUENCY_STEP)
        {
            StringCchPrintfW(Text, ARRAYSIZE(Text), LoadText(IDS_HERTZ).c_str(), i);
            ComboBox_AddString(Frequencies, Text);
        }
        StringCchPrintfW(Text, ARRAYSIZE(Text), LoadText(IDS_HERTZ).c_str(), Settings->Frequency);
        SetWindowTextW(Frequencies, Text);
        ComboBox_AddString(Levels, LoadText(IDS_NO_BOOST).c_str());
        for (i = 1; i <= LEVELS; i++)
        {
            StringCchPrintfW(Text, ARRAYSIZE(Text), LoadText(IDS_DECIBELS).c_str(), i * DECIBELS_PER_LEVEL);
            ComboBox_AddString(Levels, Text);
        }
        ComboBox_SetCurSel(Levels, Settings->Level + 1);
        return TRUE;
    }
    if (Message != WM_COMMAND)
        return FALSE;
    if (LOWORD(Parameter) == IDOK)
    {
        GetWindowTextW(Frequencies, Text, ARRAYSIZE(Text));
        Settings->Frequency = static_cast<ULONG>(std::min(std::max(StrToIntW(Text), FIRST_FREQUENCY), LAST_FREQUENCY));
        Settings->Level = ComboBox_GetCurSel(Levels) - 1;
    }
    if (LOWORD(Parameter) == IDOK || LOWORD(Parameter) == IDCANCEL)
        EndDialog(Dialog, LOWORD(Parameter));
    return TRUE;
}

static
INT_PTR
CALLBACK
LoudnessDialog(
    _In_ HWND Dialog,
    _In_ UINT Message,
    _In_ WPARAM Parameter,
    _In_ LPARAM Data)
{
    SETTINGS *Settings = reinterpret_cast<SETTINGS *>(GetWindowLongPtrW(Dialog, DWLP_USER));

    if (Message == WM_INITDIALOG)
    {
        SetWindowLongPtrW(Dialog, DWLP_USER, Data);
        SendDlgItemMessageW(Dialog, IDC_RELEASE, TBM_SETRANGE, FALSE, MAKELPARAM(0, LAST_RELEASE));
        SendDlgItemMessageW(Dialog, IDC_RELEASE, TBM_SETPOS, TRUE, static_cast<LPARAM>(reinterpret_cast<const SETTINGS *>(Data)->Release));
        return TRUE;
    }
    if (Message != WM_COMMAND)
        return FALSE;
    if (LOWORD(Parameter) == IDOK)
        Settings->Release = static_cast<ULONG>(SendDlgItemMessageW(Dialog, IDC_RELEASE, TBM_GETPOS, 0, 0));
    if (LOWORD(Parameter) == IDOK || LOWORD(Parameter) == IDCANCEL)
        EndDialog(Dialog, LOWORD(Parameter));
    return TRUE;
}

static
void
ShowEffect(
    _In_ HWND Dialog,
    _In_ const EFFECTS_PAGE *Page)
{
    const int Index = ListView_GetNextItem(GetDlgItem(Dialog, IDC_EFFECTS), -1, LVNI_SELECTED);
    const BOOL Allowed = IsDlgButtonChecked(Dialog, IDC_NO_EFFECTS) != BST_CHECKED;

    SetDlgItemTextW(Dialog, IDC_EFFECT_TEXT, Index >= 0 ? LoadText(IDS_EFFECT_TEXT + static_cast<UINT>(Index)).c_str() : L"");
    SetDlgItemTextW(Dialog, IDC_EFFECT_MAKER, Index >= 0 ? LoadText(IDS_EFFECT_MAKER).c_str() : L"");
    SetDlgItemTextW(Dialog, IDC_EFFECT_STATUS, Index >= 0 ? LoadText(Allowed && Page->Settings.On[Index] ? IDS_ENABLED : IDS_DISABLED).c_str() : L"");
    EnableWindow(GetDlgItem(Dialog, IDC_EFFECT_SETTINGS), Allowed && (Index == EFFECT_BASS || Index == EFFECT_LOUDNESS));
    EnableWindow(GetDlgItem(Dialog, IDC_EFFECTS), Allowed);
}

static
void
ShowChecks(
    _In_ HWND Dialog,
    _Inout_ EFFECTS_PAGE *Page)
{
    int i;

    Page->Filling = TRUE;
    for (i = 0; i < EFFECTS; i++)
        ListView_SetCheckState(GetDlgItem(Dialog, IDC_EFFECTS), i, Page->Settings.On[i]);
    Page->Filling = FALSE;
    ShowEffect(Dialog, Page);
}

static
SETTINGS
ChosenSettings(
    _In_ HWND Dialog,
    _In_ const EFFECTS_PAGE *Page)
{
    SETTINGS Settings = Page->Settings;

    if (IsDlgButtonChecked(Dialog, IDC_NO_EFFECTS) == BST_CHECKED)
        ZeroMemory(Settings.On, sizeof(Settings.On));
    return Settings;
}

static
void
EndPreview(
    _In_ HWND Dialog,
    _Inout_ EFFECTS_PAGE *Page)
{
    if (!Page->Previewing)
        return;
    KillTimer(Dialog, PREVIEW_TIMER);
    Page->Previewing = FALSE;
    StopTest();
    WriteSettings(Page->Effects, Page->Saved);
    CheckDlgButton(Dialog, IDC_PREVIEW, BST_UNCHECKED);
}

static
void
Preview(
    _In_ HWND Dialog,
    _Inout_ EFFECTS_PAGE *Page)
{
    HRESULT Result;

    if (Page->Previewing)
    {
        EndPreview(Dialog, Page);
        return;
    }
    if (FAILED(Result = WriteSettings(Page->Effects, ChosenSettings(Dialog, Page))))
    {
        CheckDlgButton(Dialog, IDC_PREVIEW, BST_UNCHECKED);
        ReportFailure(Dialog, Result);
        return;
    }
    Page->Previewing = TRUE;
    if (!PlayTest(Page->Device->Device))
    {
        EndPreview(Dialog, Page);
        MessageBoxW(Dialog, LoadText(IDS_CANNOT_PLAY).c_str(), LoadText(IDS_NAME).c_str(), MB_OK | MB_ICONERROR);
        return;
    }
    SetTimer(Dialog, PREVIEW_TIMER, TestLength(), NULL);
}

static
void
FillEffects(
    _In_ HWND Dialog,
    _Inout_ EFFECTS_PAGE *Page)
{
    const HWND List = GetDlgItem(Dialog, IDC_EFFECTS);
    LVCOLUMNW Column;
    LVITEMW Item;
    RECT Area;
    int i;

    GetClientRect(List, &Area);
    ZeroMemory(&Column, sizeof(Column));
    Column.mask = LVCF_WIDTH;
    Column.cx = Area.right - GetSystemMetricsForDpi(SM_CXVSCROLL, GetDpiForWindow(Dialog));
    ListView_InsertColumn(List, 0, &Column);
    ListView_SetExtendedListViewStyle(List, LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT);
    ZeroMemory(&Item, sizeof(Item));
    Item.mask = LVIF_TEXT;
    Page->Filling = TRUE;
    for (i = 0; i < EFFECTS; i++)
    {
        std::wstring Name = LoadText(IDS_EFFECT_NAME + static_cast<UINT>(i));

        Item.iItem = i;
        Item.pszText = &Name[0];
        ListView_InsertItem(List, &Item);
    }
    ListView_SetItemState(List, 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    ShowChecks(Dialog, Page);
}

static
void
EffectCommand(
    _In_ HWND Dialog,
    _Inout_ EFFECTS_PAGE *Page,
    _In_ UINT Id)
{
    const int Index = ListView_GetNextItem(GetDlgItem(Dialog, IDC_EFFECTS), -1, LVNI_SELECTED);
    INT_PTR Answer;

    switch (Id)
    {
        case IDC_NO_EFFECTS:
            ShowEffect(Dialog, Page);
            break;

        case IDC_EFFECT_SETTINGS:
            Answer = DialogBoxParamW(Instance, MAKEINTRESOURCEW(Index == EFFECT_BASS ? IDD_BASS : IDD_LOUDNESS), GetParent(Dialog),
                                     Index == EFFECT_BASS ? BassDialog : LoudnessDialog, reinterpret_cast<LPARAM>(&Page->Settings));
            if (Answer != IDOK)
                return;
            break;

        case IDC_RESTORE:
            DefaultSettings(&Page->Settings);
            CheckDlgButton(Dialog, IDC_NO_EFFECTS, BST_UNCHECKED);
            ShowChecks(Dialog, Page);
            break;

        case IDC_PREVIEW:
            Preview(Dialog, Page);
            return;

        default:
            return;
    }
    PropSheet_Changed(GetParent(Dialog), Dialog);
}

INT_PTR
CALLBACK
EffectsPage(
    _In_ HWND Dialog,
    _In_ UINT Message,
    _In_ WPARAM Parameter,
    _In_ LPARAM Data)
{
    EFFECTS_PAGE *Page = reinterpret_cast<EFFECTS_PAGE *>(GetWindowLongPtrW(Dialog, DWLP_USER));
    const NMHDR *Notification = reinterpret_cast<const NMHDR *>(Data);
    const NMLISTVIEW *Change = reinterpret_cast<const NMLISTVIEW *>(Data);
    PROPVARIANT Context;
    HRESULT Result;
    GUID Guid = EffectsContext;

    if (Message == WM_INITDIALOG)
    {
        Page = new EFFECTS_PAGE();
        Page->Device = reinterpret_cast<PROPERTIES *>(reinterpret_cast<const PROPSHEETPAGEW *>(Data)->lParam);
        Page->Filling = FALSE;
        Page->Previewing = FALSE;
        SetWindowLongPtrW(Dialog, DWLP_USER, reinterpret_cast<LONG_PTR>(Page));
        PropVariantInit(&Context);
        Context.vt = VT_CLSID;
        Context.puuid = &Guid;
        DefaultSettings(&Page->Settings);
        if (SUCCEEDED(Page->Device->Device->Activate(__uuidof(IAudioSystemEffectsPropertyStore), CLSCTX_INPROC_SERVER, &Context, Page->Effects.ReceiveVoid())))
            ReadSettings(Page->Effects, &Page->Settings);
        else
            EnableWindow(Dialog, FALSE);
        Page->Saved = Page->Settings;
        CheckDlgButton(Dialog, IDC_NO_EFFECTS, AreEffectsOff(Page->Device->Id.c_str(), Page->Device->Flow) ? BST_CHECKED : BST_UNCHECKED);
        FillEffects(Dialog, Page);
        return TRUE;
    }
    if (Page == NULL)
        return FALSE;
    switch (Message)
    {
        case WM_COMMAND:
            EffectCommand(Dialog, Page, LOWORD(Parameter));
            return TRUE;

        case WM_TIMER:
            EndPreview(Dialog, Page);
            return TRUE;

        case WM_NOTIFY:
            if (Notification->idFrom == IDC_EFFECTS && Notification->code == LVN_ITEMCHANGED && !Page->Filling && Change->iItem >= 0 && Change->iItem < EFFECTS)
            {
                const BOOL On = ListView_GetCheckState(Notification->hwndFrom, Change->iItem);

                if (On != Page->Settings.On[Change->iItem])
                {
                    Page->Settings.On[Change->iItem] = On;
                    PropSheet_Changed(GetParent(Dialog), Dialog);
                }
                ShowEffect(Dialog, Page);
            }
            if (Notification->code == PSN_KILLACTIVE)
                EndPreview(Dialog, Page);
            if (Notification->code != PSN_APPLY)
                return FALSE;
            EndPreview(Dialog, Page);
            Result = WriteSettings(Page->Effects, Page->Settings);
            if (SUCCEEDED(Result))
                Result = SetEffectsOff(Page->Device->Id.c_str(), Page->Device->Flow, IsDlgButtonChecked(Dialog, IDC_NO_EFFECTS) == BST_CHECKED);
            if (SUCCEEDED(Result))
                Page->Saved = Page->Settings;
            ReportFailure(Dialog, Result);
            SetWindowLongPtrW(Dialog, DWLP_MSGRESULT, SUCCEEDED(Result) ? PSNRET_NOERROR : PSNRET_INVALID);
            return TRUE;

        case WM_DESTROY:
            EndPreview(Dialog, Page);
            SetWindowLongPtrW(Dialog, DWLP_USER, 0);
            delete Page;
            return TRUE;
    }
    return FALSE;
}
