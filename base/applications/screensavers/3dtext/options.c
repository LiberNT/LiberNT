/*
 * PROJECT:     LiberNT 3D Text Screen Saver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Stored options and the settings dialogs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "text3d.h"

#include <winreg.h>
#include <commctrl.h>
#include <commdlg.h>

#define OPTIONS_KEY     L"Software\\Microsoft\\Windows\\CurrentVersion\\Screensavers\\ssText3d"
#define SCREEN_KEY      OPTIONS_KEY L"\\Screen 1"
#define DEFAULT_COLOR   RGB(0x77, 0x77, 0x77)

static DWORD
ReadNumber(_In_opt_ HKEY Key, _In_ PCWSTR Name, _In_ DWORD Default, _In_ DWORD Minimum, _In_ DWORD Maximum)
{
    DWORD Value, Size = sizeof(Value);

    if (!Key || RegGetValueW(Key, NULL, Name, RRF_RT_REG_DWORD, NULL, &Value, &Size) != ERROR_SUCCESS)
        return Default;
    return min(max(Value, Minimum), Maximum);
}

static BYTE
ReadByte(_In_opt_ HKEY Key, _In_ PCWSTR Name, _In_ BYTE Default)
{
    return (BYTE)ReadNumber(Key, Name, Default, 0, MAXDWORD);
}

static BOOL
ReadString(_In_opt_ HKEY Key, _In_ PCWSTR Name, _Out_writes_z_(Length) PWSTR Value, _In_ ULONG Length)
{
    DWORD Size = Length * sizeof(WCHAR);

    if (Key && RegGetValueW(Key, NULL, Name, RRF_RT_REG_SZ, NULL, Value, &Size) == ERROR_SUCCESS && *Value)
        return TRUE;
    *Value = UNICODE_NULL;
    return FALSE;
}

VOID
LoadOptions(_In_ HINSTANCE Instance, _Out_ OPTIONS *Options)
{
    HKEY Key = NULL, Screen = NULL;

    ZeroMemory(Options, sizeof(*Options));
    if (RegOpenKeyExW(HKEY_CURRENT_USER, OPTIONS_KEY, 0, KEY_QUERY_VALUE, &Key) != ERROR_SUCCESS)
        Key = NULL;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, SCREEN_KEY, 0, KEY_QUERY_VALUE, &Screen) != ERROR_SUCCESS)
        Screen = NULL;
    Options->Surface = ReadNumber(Key, L"SurfaceType", SurfaceReflection, 0, SurfaceCount - 1);
    Options->Specular = ReadNumber(Key, L"Specular", TRUE, FALSE, TRUE);
    Options->UseColor = ReadNumber(Key, L"UseCustomColor", FALSE, FALSE, TRUE);
    Options->UseTexture = ReadNumber(Key, L"UseCustomTexture", FALSE, FALSE, TRUE);
    Options->UseReflection = ReadNumber(Key, L"UseCustomEnvironment", FALSE, FALSE, TRUE);
    Options->Color = ReadNumber(Key, L"SurfaceColor", DEFAULT_COLOR, 0, RGB(0xff, 0xff, 0xff));
    Options->Quality = ReadNumber(Key, L"MeshQuality", 500, MINIMUM_QUALITY, MAXIMUM_QUALITY);
    Options->Size = ReadNumber(Key, L"Size", MAXIMUM_SIZE, 1, MAXIMUM_SIZE);
    Options->Speed = ReadNumber(Key, L"RotationSpeed", 10, 1, MAXIMUM_SPEED);
    Options->Motion = ReadNumber(Key, L"RotationStyle", MotionSpin, 0, MotionCount - 1);
    Options->ShowTime = ReadNumber(Key, L"DisplayTime", FALSE, FALSE, TRUE);
    Options->DisableHardware = ReadNumber(Screen, L"Disable Hardware", FALSE, FALSE, TRUE);
    Options->Font.lfHeight = (LONG)ReadNumber(Key, L"FontHeight", 96, 0, MAXDWORD);
    Options->Font.lfWeight = ReadNumber(Key, L"FontWeight", FW_NORMAL, FW_DONTCARE, FW_HEAVY);
    Options->Font.lfItalic = ReadByte(Key, L"FontItalic", FALSE);
    Options->Font.lfCharSet = ReadByte(Key, L"FontCharSet", DEFAULT_CHARSET);
    Options->Font.lfPitchAndFamily = ReadByte(Key, L"FontPitchFamily", DEFAULT_PITCH | FF_DONTCARE);
    Options->Font.lfOutPrecision = OUT_TT_ONLY_PRECIS;
    if (!ReadString(Key, L"FontFace", Options->Font.lfFaceName, ARRAYSIZE(Options->Font.lfFaceName)))
        lstrcpynW(Options->Font.lfFaceName, L"Tahoma", ARRAYSIZE(Options->Font.lfFaceName));
    if (!ReadString(Key, L"DisplayString", Options->Text, ARRAYSIZE(Options->Text)))
        LoadStringW(Instance, IDS_DEFAULT_TEXT, Options->Text, ARRAYSIZE(Options->Text));
    ReadString(Key, L"CustomTexture", Options->Texture, ARRAYSIZE(Options->Texture));
    ReadString(Key, L"CustomEnvironment", Options->Reflection, ARRAYSIZE(Options->Reflection));
    if (Screen)
        RegCloseKey(Screen);
    if (Key)
        RegCloseKey(Key);
}

static LSTATUS
SaveOptions(_In_ const OPTIONS *Options)
{
    const struct
    {
        PCWSTR Name;
        DWORD Value;
    } Numbers[] =
    {
        { L"SurfaceType", Options->Surface },
        { L"Specular", Options->Specular },
        { L"UseCustomColor", Options->UseColor },
        { L"UseCustomTexture", Options->UseTexture },
        { L"UseCustomEnvironment", Options->UseReflection },
        { L"SurfaceColor", Options->Color },
        { L"MeshQuality", Options->Quality },
        { L"Size", Options->Size },
        { L"RotationSpeed", Options->Speed },
        { L"RotationStyle", Options->Motion },
        { L"DisplayTime", Options->ShowTime },
        { L"FontHeight", (DWORD)Options->Font.lfHeight },
        { L"FontWeight", (DWORD)Options->Font.lfWeight },
        { L"FontItalic", Options->Font.lfItalic },
        { L"FontCharSet", Options->Font.lfCharSet },
        { L"FontPitchFamily", Options->Font.lfPitchAndFamily },
    };
    const struct
    {
        PCWSTR Name;
        PCWSTR Value;
    } Strings[] =
    {
        { L"DisplayString", Options->Text },
        { L"FontFace", Options->Font.lfFaceName },
        { L"CustomTexture", Options->Texture },
        { L"CustomEnvironment", Options->Reflection },
    };
    LSTATUS Status;
    ULONG Index;
    HKEY Key;

    Status = RegCreateKeyExW(HKEY_CURRENT_USER, OPTIONS_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL);
    if (Status != ERROR_SUCCESS)
        return Status;
    for (Index = 0; Status == ERROR_SUCCESS && Index < ARRAYSIZE(Numbers); ++Index)
    {
        Status = RegSetValueExW(Key, Numbers[Index].Name, 0, REG_DWORD, (const BYTE *)&Numbers[Index].Value, sizeof(DWORD));
    }
    for (Index = 0; Status == ERROR_SUCCESS && Index < ARRAYSIZE(Strings); ++Index)
    {
        Status = RegSetValueExW(Key, Strings[Index].Name, 0, REG_SZ, (const BYTE *)Strings[Index].Value,
                                (lstrlenW(Strings[Index].Value) + 1) * sizeof(WCHAR));
    }
    RegCloseKey(Key);
    if (Status != ERROR_SUCCESS)
        return Status;
    Status = RegCreateKeyExW(HKEY_CURRENT_USER, SCREEN_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL);
    if (Status != ERROR_SUCCESS)
        return Status;
    Status = RegSetValueExW(Key, L"Disable Hardware", 0, REG_DWORD, (const BYTE *)&Options->DisableHardware, sizeof(DWORD));
    RegCloseKey(Key);
    return Status;
}

static VOID
ShowError(_In_ HWND Dialog, _In_ DWORD Error)
{
    WCHAR Title[64], Message[512];

    GetWindowTextW(Dialog, Title, ARRAYSIZE(Title));
    if (FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, Error, 0, Message,
                       ARRAYSIZE(Message), NULL))
    {
        MessageBoxW(Dialog, Message, Title, MB_OK | MB_ICONERROR);
    }
}

static VOID
ShowRenderer(_In_ HWND Dialog)
{
    WCHAR Name[128];

    GetRendererName(IsDlgButtonChecked(Dialog, IDC_DISABLE_HARDWARE) == BST_CHECKED, Name, ARRAYSIZE(Name));
    SetDlgItemTextW(Dialog, IDC_RENDERING, Name);
}

static INT_PTR CALLBACK
DisplayProcedure(HWND Dialog, UINT Message, WPARAM WParam, LPARAM LParam)
{
    DISPLAY_DEVICEW Device = { sizeof(Device) };
    OPTIONS *Options;
    DWORD Index;

    switch (Message)
    {
        case WM_INITDIALOG:
            Options = (OPTIONS *)LParam;
            SetWindowLongPtrW(Dialog, DWLP_USER, LParam);
            for (Index = 0; EnumDisplayDevicesW(NULL, Index, &Device, 0); ++Index)
            {
                if (Device.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE)
                {
                    SetDlgItemTextW(Dialog, IDC_ADAPTER, Device.DeviceString);
                    break;
                }
            }
            CheckDlgButton(Dialog, IDC_DISABLE_HARDWARE, Options->DisableHardware ? BST_CHECKED : BST_UNCHECKED);
            ShowRenderer(Dialog);
            return TRUE;
        case WM_COMMAND:
            Options = (OPTIONS *)GetWindowLongPtrW(Dialog, DWLP_USER);
            switch (LOWORD(WParam))
            {
                case IDC_DISABLE_HARDWARE:
                    ShowRenderer(Dialog);
                    return TRUE;
                case IDOK:
                    Options->DisableHardware = IsDlgButtonChecked(Dialog, IDC_DISABLE_HARDWARE) == BST_CHECKED;
                    EndDialog(Dialog, IDOK);
                    return TRUE;
                case IDCANCEL:
                    EndDialog(Dialog, IDCANCEL);
                    return TRUE;
            }
            break;
    }
    return FALSE;
}

static VOID
UpdateControls(_In_ HWND Dialog)
{
    static const struct
    {
        int Surface, Custom, Choose;
    } Rows[] =
    {
        { IDC_SOLID, IDC_CUSTOM_COLOR, IDC_CHOOSE_COLOR },
        { IDC_TEXTURE, IDC_CUSTOM_TEXTURE, IDC_CHOOSE_TEXTURE },
        { IDC_REFLECTION, IDC_CUSTOM_REFLECTION, IDC_CHOOSE_REFLECTION },
    };
    ULONG Index;

    EnableWindow(GetDlgItem(Dialog, IDC_TEXT), IsDlgButtonChecked(Dialog, IDC_CUSTOM_TEXT) == BST_CHECKED);
    for (Index = 0; Index < ARRAYSIZE(Rows); ++Index)
    {
        BOOL Chosen = IsDlgButtonChecked(Dialog, Rows[Index].Surface) == BST_CHECKED;
        BOOL Custom = IsDlgButtonChecked(Dialog, Rows[Index].Custom) == BST_CHECKED;

        EnableWindow(GetDlgItem(Dialog, Rows[Index].Custom), Chosen);
        EnableWindow(GetDlgItem(Dialog, Rows[Index].Choose), Chosen && Custom);
    }
}

static VOID
SetSlider(_In_ HWND Dialog, _In_ int Control, _In_ DWORD Maximum, _In_ DWORD Page, _In_ DWORD Position)
{
    SendDlgItemMessageW(Dialog, Control, TBM_SETRANGE, FALSE, MAKELPARAM(1, Maximum));
    SendDlgItemMessageW(Dialog, Control, TBM_SETPAGESIZE, 0, Page);
    SendDlgItemMessageW(Dialog, Control, TBM_SETPOS, TRUE, Position);
}

static VOID
FillDialog(_In_ HWND Dialog, _In_ const OPTIONS *Options)
{
    static const int Surfaces[SurfaceCount] = { IDC_SOLID, IDC_REFLECTION, IDC_TEXTURE };
    HINSTANCE Instance = (HINSTANCE)GetWindowLongPtrW(Dialog, GWLP_HINSTANCE);
    HICON Icon = LoadIconW(Instance, MAKEINTRESOURCEW(IDI_SAVER));
    WCHAR Name[64];
    ULONG Index;

    SendMessageW(Dialog, WM_SETICON, ICON_BIG, (LPARAM)Icon);
    SendMessageW(Dialog, WM_SETICON, ICON_SMALL, (LPARAM)Icon);
    for (Index = 0; Index < MotionCount; ++Index)
    {
        LoadStringW(Instance, IDS_STYLE_FIRST + Index, Name, ARRAYSIZE(Name));
        SendDlgItemMessageW(Dialog, IDC_STYLE, CB_ADDSTRING, 0, (LPARAM)Name);
    }
    SendDlgItemMessageW(Dialog, IDC_STYLE, CB_SETCURSEL, Options->Motion, 0);
    SendDlgItemMessageW(Dialog, IDC_TEXT, EM_LIMITTEXT, TEXT_LENGTH, 0);
    SetDlgItemTextW(Dialog, IDC_TEXT, Options->Text);
    SetSlider(Dialog, IDC_RESOLUTION, MAXIMUM_QUALITY / MINIMUM_QUALITY, 1, Options->Quality / MINIMUM_QUALITY);
    SetSlider(Dialog, IDC_TEXT_SIZE, MAXIMUM_SIZE, 1, Options->Size);
    SetSlider(Dialog, IDC_SPEED, MAXIMUM_SPEED, 3, Options->Speed);
    CheckDlgButton(Dialog, Options->ShowTime ? IDC_TIME : IDC_CUSTOM_TEXT, BST_CHECKED);
    CheckDlgButton(Dialog, Surfaces[Options->Surface], BST_CHECKED);
    CheckDlgButton(Dialog, IDC_CUSTOM_COLOR, Options->UseColor ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(Dialog, IDC_CUSTOM_TEXTURE, Options->UseTexture ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(Dialog, IDC_CUSTOM_REFLECTION, Options->UseReflection ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(Dialog, IDC_SPECULAR, Options->Specular ? BST_CHECKED : BST_UNCHECKED);
    UpdateControls(Dialog);
}

static VOID
ReadDialog(_In_ HWND Dialog, _Inout_ OPTIONS *Options)
{
    if (IsDlgButtonChecked(Dialog, IDC_SOLID) == BST_CHECKED)
        Options->Surface = SurfaceSolid;
    else if (IsDlgButtonChecked(Dialog, IDC_TEXTURE) == BST_CHECKED)
        Options->Surface = SurfaceTexture;
    else
        Options->Surface = SurfaceReflection;
    Options->ShowTime = IsDlgButtonChecked(Dialog, IDC_TIME) == BST_CHECKED;
    Options->UseColor = IsDlgButtonChecked(Dialog, IDC_CUSTOM_COLOR) == BST_CHECKED;
    Options->UseTexture = IsDlgButtonChecked(Dialog, IDC_CUSTOM_TEXTURE) == BST_CHECKED;
    Options->UseReflection = IsDlgButtonChecked(Dialog, IDC_CUSTOM_REFLECTION) == BST_CHECKED;
    Options->Specular = IsDlgButtonChecked(Dialog, IDC_SPECULAR) == BST_CHECKED;
    Options->Quality = (DWORD)SendDlgItemMessageW(Dialog, IDC_RESOLUTION, TBM_GETPOS, 0, 0) * MINIMUM_QUALITY;
    Options->Size = (DWORD)SendDlgItemMessageW(Dialog, IDC_TEXT_SIZE, TBM_GETPOS, 0, 0);
    Options->Speed = (DWORD)SendDlgItemMessageW(Dialog, IDC_SPEED, TBM_GETPOS, 0, 0);
    Options->Motion = (DWORD)SendDlgItemMessageW(Dialog, IDC_STYLE, CB_GETCURSEL, 0, 0);
    GetDlgItemTextW(Dialog, IDC_TEXT, Options->Text, ARRAYSIZE(Options->Text));
}

static VOID
ChooseTextFont(_In_ HWND Dialog, _Inout_ OPTIONS *Options)
{
    CHOOSEFONTW Choice = { sizeof(Choice) };
    LOGFONTW Font = Options->Font;

    Choice.hwndOwner = Dialog;
    Choice.lpLogFont = &Font;
    Choice.Flags = CF_SCREENFONTS | CF_TTONLY | CF_INITTOLOGFONTSTRUCT | CF_FORCEFONTEXIST;
    if (ChooseFontW(&Choice))
        Options->Font = Font;
}

static VOID
ChooseTextColor(_In_ HWND Dialog, _Inout_ OPTIONS *Options)
{
    static COLORREF CustomColors[16];
    CHOOSECOLORW Choice = { sizeof(Choice) };

    Choice.hwndOwner = Dialog;
    Choice.rgbResult = Options->Color;
    Choice.lpCustColors = CustomColors;
    Choice.Flags = CC_RGBINIT | CC_FULLOPEN;
    if (ChooseColorW(&Choice))
        Options->Color = Choice.rgbResult;
}

static VOID
ChoosePicture(_In_ HWND Dialog, _In_ UINT Title, _Inout_updates_z_(MAX_PATH) PWSTR Picture)
{
    HINSTANCE Instance = (HINSTANCE)GetWindowLongPtrW(Dialog, GWLP_HINSTANCE);
    OPENFILENAMEW Choice = { sizeof(Choice) };
    WCHAR Path[MAX_PATH], Filter[64], TitleText[64];
    PWSTR Character;

    lstrcpynW(Path, Picture, ARRAYSIZE(Path));
    LoadStringW(Instance, IDS_BITMAP_FILTER, Filter, ARRAYSIZE(Filter));
    LoadStringW(Instance, Title, TitleText, ARRAYSIZE(TitleText));
    for (Character = Filter; *Character; ++Character)
    {
        if (*Character == L'|')
            *Character = UNICODE_NULL;
    }
    Choice.hwndOwner = Dialog;
    Choice.lpstrFilter = Filter;
    Choice.lpstrFile = Path;
    Choice.nMaxFile = ARRAYSIZE(Path);
    Choice.lpstrTitle = TitleText;
    Choice.Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&Choice))
        lstrcpynW(Picture, Path, MAX_PATH);
}

static INT_PTR CALLBACK
SettingsProcedure(HWND Dialog, UINT Message, WPARAM WParam, LPARAM LParam)
{
    OPTIONS *Options;
    LSTATUS Status;

    if (Message == WM_INITDIALOG)
    {
        SetWindowLongPtrW(Dialog, DWLP_USER, LParam);
        FillDialog(Dialog, (const OPTIONS *)LParam);
        return TRUE;
    }
    if (Message != WM_COMMAND)
        return FALSE;
    Options = (OPTIONS *)GetWindowLongPtrW(Dialog, DWLP_USER);
    switch (LOWORD(WParam))
    {
        case IDOK:
            ReadDialog(Dialog, Options);
            Status = SaveOptions(Options);
            if (Status == ERROR_SUCCESS)
                EndDialog(Dialog, IDOK);
            else
                ShowError(Dialog, Status);
            return TRUE;
        case IDCANCEL:
            EndDialog(Dialog, IDCANCEL);
            return TRUE;
        case IDC_DISPLAY:
            DialogBoxParamW((HINSTANCE)GetWindowLongPtrW(Dialog, GWLP_HINSTANCE), MAKEINTRESOURCEW(IDD_DISPLAY), Dialog,
                            DisplayProcedure, (LPARAM)Options);
            return TRUE;
        case IDC_TIME:
        case IDC_CUSTOM_TEXT:
        case IDC_SOLID:
        case IDC_TEXTURE:
        case IDC_REFLECTION:
        case IDC_CUSTOM_COLOR:
        case IDC_CUSTOM_TEXTURE:
        case IDC_CUSTOM_REFLECTION:
            UpdateControls(Dialog);
            return TRUE;
        case IDC_CHOOSE_FONT:
            ChooseTextFont(Dialog, Options);
            return TRUE;
        case IDC_CHOOSE_COLOR:
            ChooseTextColor(Dialog, Options);
            return TRUE;
        case IDC_CHOOSE_TEXTURE:
            ChoosePicture(Dialog, IDS_CHOOSE_TEXTURE, Options->Texture);
            return TRUE;
        case IDC_CHOOSE_REFLECTION:
            ChoosePicture(Dialog, IDS_CHOOSE_REFLECTION, Options->Reflection);
            return TRUE;
    }
    return FALSE;
}

VOID
EditOptions(_In_ HINSTANCE Instance, _In_opt_ HWND Owner)
{
    INITCOMMONCONTROLSEX Controls = { sizeof(Controls), ICC_BAR_CLASSES | ICC_STANDARD_CLASSES };
    OPTIONS Options;

    InitCommonControlsEx(&Controls);
    LoadOptions(Instance, &Options);
    DialogBoxParamW(Instance, MAKEINTRESOURCEW(IDD_SETTINGS), Owner, SettingsProcedure, (LPARAM)&Options);
}
