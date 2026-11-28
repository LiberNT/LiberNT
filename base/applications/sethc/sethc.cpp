/*
 * PROJECT:     LiberNT accessibility hotkey helper
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Confirms, saves and announces accessibility features switched by their keyboard shortcuts
 * COPYRIGHT:   Copyright 2026 Prashanth Kamath <prashanth_kamath_2001@hotmail.com>
 */

#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <strsafe.h>
#include <shellframe.h>
#include "resource.h"

typedef union _ACCESS_SETTINGS
{
    STICKYKEYS Sticky;
    MOUSEKEYS Mouse;
    FILTERKEYS Filter;
    TOGGLEKEYS Toggle;
} ACCESS_SETTINGS;

typedef struct _FEATURE
{
    UINT SpiSet;
    UINT SpiGet;
    UINT cbSize;
    DWORD OnFlag;
    DWORD AvailableFlag;
    UINT TitleId;
    UINT QuestionId;
    UINT TextId;
    LPCWSTR Glyph;
    LPCWSTR SettingsUri;
} FEATURE;

static const FEATURE g_Features[] =
{
    { SPI_SETSTICKYKEYS, SPI_GETSTICKYKEYS, sizeof(STICKYKEYS), SKF_STICKYKEYSON, SKF_AVAILABLE,
      IDS_STICKY_TITLE, IDS_STICKY_QUESTION, IDS_STICKY_TEXT, L"keyboard_shift_20_regular",
      L"ms-settings:easeofaccess-keyboard" },
    { SPI_SETMOUSEKEYS, SPI_GETMOUSEKEYS, sizeof(MOUSEKEYS), MKF_MOUSEKEYSON, MKF_AVAILABLE,
      IDS_MOUSE_TITLE, IDS_MOUSE_QUESTION, IDS_MOUSE_TEXT, L"cursor_20_regular",
      L"ms-settings:easeofaccess-mouse" },
    { SPI_SETFILTERKEYS, SPI_GETFILTERKEYS, sizeof(FILTERKEYS), FKF_FILTERKEYSON, FKF_AVAILABLE,
      IDS_FILTER_TITLE, IDS_FILTER_QUESTION, IDS_FILTER_TEXT, L"filter_20_regular",
      L"ms-settings:easeofaccess-keyboard" },
    { SPI_SETTOGGLEKEYS, SPI_GETTOGGLEKEYS, sizeof(TOGGLEKEYS), TKF_TOGGLEKEYSON, TKF_AVAILABLE,
      IDS_TOGGLE_TITLE, IDS_TOGGLE_QUESTION, IDS_TOGGLE_TEXT, L"speaker_2_20_regular",
      L"ms-settings:easeofaccess-keyboard" },
};

static DWORD *
SettingsFlags(ACCESS_SETTINGS *Settings, const FEATURE *Feature)
{
    switch (Feature->SpiSet)
    {
        case SPI_SETSTICKYKEYS: return &Settings->Sticky.dwFlags;
        case SPI_SETMOUSEKEYS:  return &Settings->Mouse.dwFlags;
        case SPI_SETFILTERKEYS: return &Settings->Filter.dwFlags;
        default:                return &Settings->Toggle.dwFlags;
    }
}

static BOOL
GetSettings(const FEATURE *Feature, ACCESS_SETTINGS *Settings)
{
    ZeroMemory(Settings, sizeof(*Settings));
    Settings->Sticky.cbSize = Feature->cbSize;
    return SystemParametersInfoW(Feature->SpiGet, Feature->cbSize, Settings, 0);
}

static BOOL
SetSettings(const FEATURE *Feature, ACCESS_SETTINGS *Settings)
{
    return SystemParametersInfoW(Feature->SpiSet, Feature->cbSize, Settings, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
}

static int
Save(const FEATURE *Feature)
{
    ACCESS_SETTINGS Settings;

    if (!GetSettings(Feature, &Settings) || !SetSettings(Feature, &Settings))
        return 1;
    return 0;
}

static BOOL
DesktopNameIs(HDESK hDesktop, LPCWSTR Name)
{
    WCHAR Buffer[64];
    DWORD Needed;

    return hDesktop && GetUserObjectInformationW(hDesktop, UOI_NAME, Buffer, sizeof(Buffer), &Needed) &&
           !_wcsicmp(Buffer, Name);
}

static BOOL
WinlogonDesktopIsInput(void)
{
    HDESK hInput = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);
    BOOL bWinlogon;

    if (!hInput)
        return FALSE;
    bWinlogon = DesktopNameIs(hInput, L"Winlogon");
    CloseDesktop(hInput);
    return bWinlogon;
}

typedef struct _DIALOG_CONTEXT
{
    const FEATURE *Feature;
    BOOL bSecure;
} DIALOG_CONTEXT;

static HRESULT CALLBACK
DialogCallback(HWND hwnd, UINT uNotification, WPARAM wParam, LPARAM lParam, LONG_PTR lpRefData)
{
    const DIALOG_CONTEXT *Context = (const DIALOG_CONTEXT *)lpRefData;

    switch (uNotification)
    {
        case TDN_CREATED:
            SetForegroundWindow(hwnd);
            break;

        case TDN_HYPERLINK_CLICKED:
            /* Never start anything from the Winlogon desktop */
            if (!Context->bSecure)
                ShellExecuteW(NULL, NULL, Context->Feature->SettingsUri, NULL, NULL, SW_SHOWNORMAL);
            SendMessageW(hwnd, TDM_CLICK_BUTTON, IDNO, 0);
            break;

        case TDN_TIMER:
            if (Context->bSecure && !WinlogonDesktopIsInput())
                SendMessageW(hwnd, TDM_CLICK_BUTTON, IDNO, 0);
            break;
    }
    return S_OK;
}

static int
Confirm(const FEATURE *Feature, BOOL bSecure)
{
    WCHAR szMutex[64];
    HANDLE hMutex;
    ACCESS_SETTINGS Settings;
    TASKDIALOGCONFIG Config = { sizeof(Config) };
    HICON hIcon = NULL;
    DIALOG_CONTEXT Context = { Feature, bSecure };
    BOOL bFrameStarted;
    int Pressed = IDNO;
    int Ret = 0;

    StringCchPrintfW(szMutex, _countof(szMutex), L"Local\\LiberNT.sethc.%u", Feature->SpiSet);
    hMutex = CreateMutexW(NULL, TRUE, szMutex);
    if (!hMutex)
        return 1;
    if (GetLastError() == ERROR_ALREADY_EXISTS)
    {
        CloseHandle(hMutex);
        return 0;
    }

    if (!GetSettings(Feature, &Settings) ||
        (*SettingsFlags(&Settings, Feature) & Feature->OnFlag) ||
        !(*SettingsFlags(&Settings, Feature) & Feature->AvailableFlag))
    {
        CloseHandle(hMutex);
        return 0;
    }

    bFrameStarted = ShellFrame::Startup();
    if (bFrameStarted)
        hIcon = ShellFrame::CreateGlyphIcon(Feature->Glyph, GetSystemMetrics(SM_CXICON), GetSysColor(COLOR_WINDOWTEXT));

    Config.hInstance = GetModuleHandleW(NULL);
    Config.dwFlags = (bSecure ? TDF_CALLBACK_TIMER : TDF_ENABLE_HYPERLINKS) | (hIcon ? TDF_USE_HICON_MAIN : 0);
    Config.dwCommonButtons = TDCBF_YES_BUTTON | TDCBF_NO_BUTTON;
    Config.nDefaultButton = IDYES;
    Config.pszWindowTitle = MAKEINTRESOURCEW(Feature->TitleId);
    Config.pszMainInstruction = MAKEINTRESOURCEW(Feature->QuestionId);
    Config.pszContent = MAKEINTRESOURCEW(Feature->TextId);
    Config.pszFooter = bSecure ? NULL : MAKEINTRESOURCEW(IDS_SETTINGS_LINK);
    Config.hMainIcon = hIcon;
    Config.pfCallback = DialogCallback;
    Config.lpCallbackData = (LONG_PTR)&Context;

    if (SUCCEEDED(TaskDialogIndirect(&Config, &Pressed, NULL, NULL)) && Pressed == IDYES)
    {
        if (GetSettings(Feature, &Settings))
        {
            *SettingsFlags(&Settings, Feature) |= Feature->OnFlag;
            if (bSecure ? !SystemParametersInfoW(Feature->SpiSet, Feature->cbSize, &Settings, SPIF_SENDCHANGE)
                        : !SetSettings(Feature, &Settings))
            {
                Ret = 1;
            }
        }
        else
        {
            Ret = 1;
        }
    }

    if (hIcon)
        DestroyIcon(hIcon);
    if (bFrameStarted)
        ShellFrame::Shutdown();
    CloseHandle(hMutex);
    return Ret;
}

int WINAPI
wWinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPWSTR lpCmdLine, int nShowCmd)
{
    LPWSTR *Argv;
    int Argc, Ret = 1;
    UINT Spi, i;
    const FEATURE *Feature = NULL;

    Argv = CommandLineToArgvW(GetCommandLineW(), &Argc);
    if (!Argv)
        return 1;
    if (Argc != 3)
        goto Done;

    Spi = (UINT)wcstoul(Argv[2], NULL, 10);
    for (i = 0; i < _countof(g_Features); i++)
    {
        if (g_Features[i].SpiSet == Spi)
            Feature = &g_Features[i];
    }
    if (!Feature)
        goto Done;

    /* FIXME: LiberNT's own command line; the Windows 11 sethc.exe arguments are unmeasured */
    if (!_wcsicmp(Argv[1], L"confirm"))
    {
        Ret = Confirm(Feature, FALSE);
    }
    else if (!_wcsicmp(Argv[1], L"save"))
    {
        Ret = Save(Feature);
    }
    else if (!_wcsicmp(Argv[1], L"secure"))
    {
        /* Only where winlogon starts it: on the Winlogon desktop while it is shown */
        if (DesktopNameIs(GetThreadDesktop(GetCurrentThreadId()), L"Winlogon") && WinlogonDesktopIsInput())
            Ret = Confirm(Feature, TRUE);
    }

Done:
    LocalFree(Argv);
    return Ret;
}
