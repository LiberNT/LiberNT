/*
 * PROJECT:     LiberNT Sound Control Panel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The panel itself
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define INITGUID
#include "sound.h"

HINSTANCE Instance;

std::wstring
LoadText(
    _In_ UINT Id)
{
    const WCHAR *Text = NULL;
    const int Length = LoadStringW(Instance, Id, reinterpret_cast<LPWSTR>(&Text), 0);

    return Length > 0 ? std::wstring(Text, Length) : std::wstring();
}

std::wstring
ReadText(
    _In_ IPropertyStore *Store,
    _In_ const PROPERTYKEY &Key)
{
    std::wstring Text;
    PROPVARIANT Value;

    PropVariantInit(&Value);
    if (Store != NULL && SUCCEEDED(Store->GetValue(Key, &Value)) && Value.vt == VT_LPWSTR && Value.pwszVal != NULL)
        Text = Value.pwszVal;
    PropVariantClear(&Value);
    return Text;
}

/* What Windows does with other sounds while somebody is calling; without the value it makes them quieter by 80 % */
#define COMMUNICATIONS_KEY L"Software\\Microsoft\\Multimedia\\Audio"
#define COMMUNICATIONS_VALUE L"UserDuckingPreference"
#define REDUCE_BY_80 1

INT_PTR
CALLBACK
CommunicationsPage(
    _In_ HWND Dialog,
    _In_ UINT Message,
    _In_ WPARAM Parameter,
    _In_ LPARAM Data)
{
    DWORD Choice = REDUCE_BY_80, Size = sizeof(Choice);

    switch (Message)
    {
        case WM_INITDIALOG:
            if (RegGetValueW(HKEY_CURRENT_USER, COMMUNICATIONS_KEY, COMMUNICATIONS_VALUE, RRF_RT_REG_DWORD, NULL, &Choice, &Size) != ERROR_SUCCESS ||
                Choice > IDC_DO_NOTHING - IDC_MUTE_OTHERS)
            {
                Choice = REDUCE_BY_80;
            }
            SendDlgItemMessageW(Dialog, IDC_PHONE_ICON, STM_SETICON,
                                reinterpret_cast<WPARAM>(ShellFrame::CreateGlyphIcon(L"phone_32_regular", MulDiv(32, GetDpiForWindow(Dialog), USER_DEFAULT_SCREEN_DPI), GetSysColor(COLOR_WINDOWTEXT))), 0);
            CheckRadioButton(Dialog, IDC_MUTE_OTHERS, IDC_DO_NOTHING, static_cast<int>(IDC_MUTE_OTHERS + Choice));
            return TRUE;

        case WM_DESTROY:
            DestroyIcon(reinterpret_cast<HICON>(SendDlgItemMessageW(Dialog, IDC_PHONE_ICON, STM_SETICON, 0, 0)));
            return TRUE;

        case WM_COMMAND:
            if (HIWORD(Parameter) == BN_CLICKED)
                PropSheet_Changed(GetParent(Dialog), Dialog);
            return TRUE;

        case WM_NOTIFY:
            if (reinterpret_cast<const NMHDR *>(Data)->code != PSN_APPLY)
                return FALSE;
            for (Choice = 0; Choice < IDC_DO_NOTHING - IDC_MUTE_OTHERS && !IsDlgButtonChecked(Dialog, static_cast<int>(IDC_MUTE_OTHERS + Choice)); Choice++)
                ;
            RegSetKeyValueW(HKEY_CURRENT_USER, COMMUNICATIONS_KEY, COMMUNICATIONS_VALUE, REG_DWORD, &Choice, sizeof(Choice));
            SetWindowLongPtrW(Dialog, DWLP_MSGRESULT, PSNRET_NOERROR);
            return TRUE;
    }
    return FALSE;
}

static
void
ShowPanel(
    _In_opt_ HWND Parent,
    _In_ UINT Start)
{
    static const struct
    {
        UINT Dialog;
        UINT Title;
        DLGPROC Procedure;
    } Pages[] =
    {
        { IDD_DEVICES, IDS_PLAYBACK, PlaybackPage },
        { IDD_DEVICES, IDS_RECORDING, RecordingPage },
        { IDD_SCHEME, IDS_SOUNDS, SchemePage },
        { IDD_COMMUNICATIONS, IDS_COMMUNICATIONS, CommunicationsPage }
    };
    PROPSHEETPAGEW Sheets[ARRAYSIZE(Pages)];
    PROPSHEETHEADERW Header;
    const HRESULT Initialized = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    UINT i;

    ZeroMemory(Sheets, sizeof(Sheets));
    for (i = 0; i < ARRAYSIZE(Pages); i++)
    {
        Sheets[i].dwSize = sizeof(Sheets[i]);
        Sheets[i].dwFlags = PSP_USETITLE;
        Sheets[i].hInstance = Instance;
        Sheets[i].pszTemplate = MAKEINTRESOURCEW(Pages[i].Dialog);
        Sheets[i].pszTitle = MAKEINTRESOURCEW(Pages[i].Title);
        Sheets[i].pfnDlgProc = Pages[i].Procedure;
    }
    ZeroMemory(&Header, sizeof(Header));
    Header.dwSize = sizeof(Header);
    Header.dwFlags = PSH_PROPSHEETPAGE | PSH_USEICONID;
    Header.hwndParent = Parent;
    Header.hInstance = Instance;
    Header.pszIcon = MAKEINTRESOURCEW(IDI_SOUND);
    Header.pszCaption = MAKEINTRESOURCEW(IDS_NAME);
    Header.nPages = ARRAYSIZE(Sheets);
    Header.nStartPage = std::min<UINT>(Start, ARRAYSIZE(Sheets) - 1);
    Header.ppsp = Sheets;
    PropertySheetW(&Header);
    if (SUCCEEDED(Initialized))
        CoUninitialize();
}

EXTERN_C
LONG
CALLBACK
CPlApplet(
    _In_ HWND Parent,
    _In_ UINT Message,
    _In_ LPARAM First,
    _In_ LPARAM Second)
{
    static const INITCOMMONCONTROLSEX Controls = { sizeof(Controls), ICC_STANDARD_CLASSES | ICC_BAR_CLASSES | ICC_TREEVIEW_CLASSES | ICC_LISTVIEW_CLASSES };
    LPCPLINFO Information;

    UNREFERENCED_PARAMETER(First);
    switch (Message)
    {
        case CPL_INIT:
            return InitCommonControlsEx(&Controls) && ShellFrame::Startup();

        case CPL_GETCOUNT:
            return 1;

        case CPL_INQUIRE:
            Information = reinterpret_cast<LPCPLINFO>(Second);
            Information->idIcon = IDI_SOUND;
            Information->idName = IDS_NAME;
            Information->idInfo = IDS_DESCRIPTION;
            Information->lData = 0;
            return 0;

        case CPL_DBLCLK:
            ShowPanel(Parent, 0);
            return 0;

        /* The parameter is the number of the page */
        case CPL_STARTWPARMSW:
            ShowPanel(Parent, Second != 0 ? static_cast<UINT>(StrToIntW(reinterpret_cast<LPCWSTR>(Second))) : 0);
            return TRUE;

        case CPL_EXIT:
            ShellFrame::Shutdown();
            return 0;
    }
    return 0;
}

EXTERN_C
BOOL
WINAPI
DllMain(
    _In_ HINSTANCE Module,
    _In_ DWORD Reason,
    _In_opt_ LPVOID Reserved)
{
    UNREFERENCED_PARAMETER(Reserved);
    if (Reason == DLL_PROCESS_ATTACH)
    {
        Instance = Module;
        DisableThreadLibraryCalls(Module);
    }
    return TRUE;
}
