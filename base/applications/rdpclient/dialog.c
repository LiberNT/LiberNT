/*
 * PROJECT:     LiberNT Remote Desktop client
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The connection dialog shown when the client starts without a connection
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stdlib.h>
#include <wchar.h>
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <uxtheme.h>
#include <freerdp/settings.h>
#include <freerdp/client/cmdline.h>
#include <freerdp/channels/rdpdr.h>
#include "client.h"
#include "openh264.h"
#include "dialog.h"
#include "resource.h"
#include "store.h"

#define PAGE_COUNT 5
#define SIZE_COUNT 64
#define ICON_COUNT 32
#define TEXT_MAX 1024
#define COLLAPSED_HEIGHT 120
#define EXPANDED_HEIGHT 318
#define COLLAPSED_BUTTONS 100
#define EXPANDED_BUTTONS 298
#define BANNER_HEIGHT 36

typedef struct SCREEN_SIZE
{
    DWORD Width;
    DWORD Height;
} SCREEN_SIZE;

typedef struct DIALOG
{
    HINSTANCE Instance;
    rdpFile *File;
    WCHAR *Path;
    size_t PathCount;
    HWND Window;
    HWND Tabs;
    HWND Pages[PAGE_COUNT];
    BOOL Expanded;
    HFONT TopFont;
    HFONT BottomFont;
    HICON Banner;
    HICON Icons[ICON_COUNT];
    UINT IconCount;
    SCREEN_SIZE Sizes[SIZE_COUNT];
    int SizeCount;
    HANDLE H264Worker;
    BOOL H264Enable;
    const RDPCLIENT_DISCONNECT *Disconnect;
} DIALOG;

static const struct
{
    UINT Id;
    LPCWSTR Glyph;
} Glyphs[] = {
    { IDI_LOGON, L"desktop_20_regular" },
    { IDI_CONNECTION, L"folder_open_20_regular" },
    { IDI_DISPLAY, L"resize_20_regular" },
    { IDI_COLORS, L"color_20_regular" },
    { IDI_AUDIO, L"speaker_2_32_regular" },
    { IDI_RECORD, L"mic_32_regular" },
    { IDI_KEYBOARD, L"keyboard_24_regular" },
    { IDI_DEVICES, L"plug_connected_20_regular" },
    { IDI_PERFORMANCE, L"gauge_32_regular" },
    { IDI_SECURITY, L"shield_20_regular" },
    { IDI_GATEWAY, L"globe_20_regular" },
    { IDI_USERS, L"people_20_regular" },
};

static const UINT PageDialogs[PAGE_COUNT] = { IDD_GENERAL, IDD_DISPLAY, IDD_LOCAL, IDD_EXPERIENCE, IDD_ADVANCED };
static const UINT PageNames[PAGE_COUNT] = { IDS_TAB_GENERAL, IDS_TAB_DISPLAY, IDS_TAB_LOCAL, IDS_TAB_EXPERIENCE,
                                            IDS_TAB_ADVANCED };
static const int Depths[] = { 15, 16, 24, 32 };
static const UINT DepthNames[] = { IDS_COLORS_15, IDS_COLORS_16, IDS_COLORS_24, IDS_COLORS_32 };
static const UINT KeyNames[] = { IDS_KEYS_LOCAL, IDS_KEYS_REMOTE, IDS_KEYS_FULL_SCREEN };
static const UINT SpeedNames[] = { IDS_SPEED_MODEM, IDS_SPEED_LOW, IDS_SPEED_SATELLITE, IDS_SPEED_HIGH,
                                   IDS_SPEED_WAN, IDS_SPEED_LAN, IDS_SPEED_AUTO };
static const int AuthenticationLevels[] = { 0, 2, 1 };
static const UINT AuthenticationNames[] = { IDS_AUTH_CONNECT, IDS_AUTH_WARN, IDS_AUTH_REFUSE };
static const int GatewayMethods[] = { 0, 4 };
static const UINT GatewayMethodNames[] = { IDS_GATEWAY_ASK, IDS_GATEWAY_LATER };
static const UINT Features[] = { IDC_WALLPAPER, IDC_SMOOTHING, IDC_COMPOSITION, IDC_DRAG, IDC_ANIMATION, IDC_THEMES };
static const char *const FeatureKeys[] = { "disable wallpaper", "allow font smoothing", "allow desktop composition",
                                           "disable full window drag", "disable menu anims", "disable themes" };
static const BOOL FeatureInverted[] = { TRUE, FALSE, FALSE, TRUE, TRUE, TRUE };
static const FreeRDP_Settings_Keys_Bool FeatureSettings[] = {
    FreeRDP_DisableWallpaper, FreeRDP_AllowFontSmoothing, FreeRDP_AllowDesktopComposition,
    FreeRDP_DisableFullWindowDrag, FreeRDP_DisableMenuAnims, FreeRDP_DisableThemes,
};

static int GetInt(const rdpFile *file, const char *name, int fallback)
{
    int value = freerdp_client_rdp_file_get_integer_option(file, name);
    return value < 0 ? fallback : value;
}

static BOOL SetInt(rdpFile *file, const char *name, int value)
{
    return freerdp_client_rdp_file_set_integer_option(file, name, value) != 0;
}

static void LoadText(HWND window, UINT id, const rdpFile *file, const char *name)
{
    const char *value = freerdp_client_rdp_file_get_string_option(file, name);
    WCHAR *wide = value ? RdpClientWide(value) : NULL;
    SetDlgItemTextW(window, id, wide ? wide : L"");
    free(wide);
}

static BOOL StoreText(HWND window, UINT id, rdpFile *file, const char *name)
{
    WCHAR text[TEXT_MAX];
    char *utf8;
    BOOL result;
    GetDlgItemTextW(window, id, text, ARRAYSIZE(text));
    utf8 = RdpClientUtf8(text);
    result = utf8 && freerdp_client_rdp_file_set_string_option(file, name, utf8) != 0;
    free(utf8);
    return result;
}

static void FillCombo(DIALOG *dialog, HWND window, UINT id, const UINT *names, size_t count)
{
    WCHAR text[TEXT_MAX];
    size_t i;
    SendDlgItemMessageW(window, id, CB_RESETCONTENT, 0, 0);
    for (i = 0; i < count; ++i)
    {
        LoadStringW(dialog->Instance, names[i], text, ARRAYSIZE(text));
        SendDlgItemMessageW(window, id, CB_ADDSTRING, 0, (LPARAM)text);
    }
}

static int IndexOf(const int *values, size_t count, int value, int fallback)
{
    size_t i;
    for (i = 0; i < count; ++i)
    {
        if (values[i] == value)
            return (int)i;
    }
    return fallback;
}

static int Selected(HWND window, UINT id)
{
    LRESULT index = SendDlgItemMessageW(window, id, CB_GETCURSEL, 0, 0);
    return index == CB_ERR ? 0 : (int)index;
}

static void CheckItem(HWND window, UINT id, BOOL checked)
{
    CheckDlgButton(window, id, checked ? BST_CHECKED : BST_UNCHECKED);
}

static BOOL Checked(HWND window, UINT id)
{
    return IsDlgButtonChecked(window, id) == BST_CHECKED;
}

static int DialogUnits(HWND window, int units, BOOL vertical)
{
    RECT rect = { 0, 0, units, units };
    MapDialogRect(window, &rect);
    return vertical ? rect.bottom : rect.right;
}

static int Dpi(HWND window)
{
    HDC dc = GetDC(window);
    int dpi = dc ? GetDeviceCaps(dc, LOGPIXELSY) : USER_DEFAULT_SCREEN_DPI;
    if (dc)
        ReleaseDC(window, dc);
    return dpi;
}

static void SetGlyphs(DIALOG *dialog, HWND window)
{
    size_t i;
    HICON icon;
    int size = MulDiv(32, Dpi(window), USER_DEFAULT_SCREEN_DPI);
    for (i = 0; i < ARRAYSIZE(Glyphs) && dialog->IconCount < ICON_COUNT; ++i)
    {
        if (!GetDlgItem(window, Glyphs[i].Id))
            continue;
        icon = RdpClientGlyph(Glyphs[i].Glyph, size);
        if (!icon)
            continue;
        dialog->Icons[dialog->IconCount++] = icon;
        SendDlgItemMessageW(window, Glyphs[i].Id, STM_SETICON, (WPARAM)icon, 0);
    }
}

static void PaintBanner(DIALOG *dialog, HWND window)
{
    PAINTSTRUCT paint;
    RECT client, banner, text;
    TEXTMETRICW topMetrics, bottomMetrics;
    WCHAR top[TEXT_MAX], bottom[TEXT_MAX];
    HDC dc = BeginPaint(window, &paint);
    HGDIOBJ font;
    int margin = DialogUnits(window, 8, FALSE), size = MulDiv(48, Dpi(window), USER_DEFAULT_SCREEN_DPI);
    if (!dc)
        return;
    GetClientRect(window, &client);
    SetRect(&banner, 0, 0, client.right, DialogUnits(window, BANNER_HEIGHT, TRUE));
    FillRect(dc, &banner, GetSysColorBrush(COLOR_WINDOW));
    DrawEdge(dc, &banner, EDGE_ETCHED, BF_BOTTOM);
    if (dialog->Banner)
        DrawIconEx(dc, margin, (banner.bottom - size) / 2, dialog->Banner, size, size, 0, NULL, DI_NORMAL);
    LoadStringW(dialog->Instance, IDS_BANNER_TOP, top, ARRAYSIZE(top));
    LoadStringW(dialog->Instance, IDS_BANNER_BOTTOM, bottom, ARRAYSIZE(bottom));
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, GetSysColor(COLOR_HOTLIGHT));
    font = SelectObject(dc, dialog->TopFont ? dialog->TopFont : GetStockObject(DEFAULT_GUI_FONT));
    GetTextMetricsW(dc, &topMetrics);
    SelectObject(dc, dialog->BottomFont ? dialog->BottomFont : GetStockObject(DEFAULT_GUI_FONT));
    GetTextMetricsW(dc, &bottomMetrics);
    SetRect(&text, margin * 2 + size, 0, banner.right - margin, 0);
    text.top = max(0, (banner.bottom - topMetrics.tmHeight - bottomMetrics.tmHeight) / 2);
    text.bottom = text.top + topMetrics.tmHeight;
    SelectObject(dc, dialog->TopFont ? dialog->TopFont : GetStockObject(DEFAULT_GUI_FONT));
    DrawTextW(dc, top, -1, &text, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    SetRect(&text, text.left, text.bottom, text.right, min(banner.bottom, text.bottom + bottomMetrics.tmHeight));
    SelectObject(dc, dialog->BottomFont ? dialog->BottomFont : GetStockObject(DEFAULT_GUI_FONT));
    DrawTextW(dc, bottom, -1, &text, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    SelectObject(dc, font);
    EndPaint(window, &paint);
}

static void SetDialog(HWND window, DIALOG *dialog)
{
    SetWindowLongPtrW(window, DWLP_USER, (LONG_PTR)dialog);
}

static DIALOG *GetDialog(HWND window)
{
    return (DIALOG *)GetWindowLongPtrW(window, DWLP_USER);
}

static BOOL ComputerText(DIALOG *dialog, WCHAR *text, size_t count)
{
    HWND source = dialog->Expanded ? dialog->Pages[0] : dialog->Window;
    GetDlgItemTextW(source, IDC_COMPUTER, text, (int)count);
    return text[0] != L'\0';
}

static void UpdateHint(DIALOG *dialog)
{
    WCHAR computer[RDPCLIENT_NAME_MAX], user[TEXT_MAX], text[TEXT_MAX];
    BOOL named = ComputerText(dialog, computer, ARRAYSIZE(computer));
    GetDlgItemTextW(dialog->Pages[0], IDC_USER, user, ARRAYSIZE(user));
    LoadStringW(dialog->Instance, named ? IDS_ASKED_LATER : IDS_NO_COMPUTER, text, ARRAYSIZE(text));
    SetDlgItemTextW(dialog->Window, IDC_HINT, text);
    SetDlgItemTextW(dialog->Pages[0], IDC_HINT, text);
    if (!user[0])
        LoadStringW(dialog->Instance, IDS_NO_USER, user, ARRAYSIZE(user));
    SetDlgItemTextW(dialog->Window, IDC_USER_TEXT, user);
    EnableWindow(GetDlgItem(dialog->Window, IDOK), named);
}

static void FillComputers(DIALOG *dialog, HWND window)
{
    WCHAR names[RDPCLIENT_RECENT_MAX][RDPCLIENT_NAME_MAX], example[TEXT_MAX];
    DWORD count = RdpClientRecent(names, RDPCLIENT_RECENT_MAX), i;
    SendDlgItemMessageW(window, IDC_COMPUTER, CB_RESETCONTENT, 0, 0);
    for (i = 0; i < count; ++i)
        SendDlgItemMessageW(window, IDC_COMPUTER, CB_ADDSTRING, 0, (LPARAM)names[i]);
    LoadStringW(dialog->Instance, IDS_EXAMPLE, example, ARRAYSIZE(example));
    SendDlgItemMessageW(window, IDC_COMPUTER, CB_SETCUEBANNER, 0, (LPARAM)example);
    LoadText(window, IDC_COMPUTER, dialog->File, "full address");
}

static void LoadSizes(DIALOG *dialog)
{
    DEVMODEW mode;
    DWORD i, width = (DWORD)GetSystemMetrics(SM_CXSCREEN), height = (DWORD)GetSystemMetrics(SM_CYSCREEN);
    int j, k;
    dialog->SizeCount = 0;
    ZeroMemory(&mode, sizeof(mode));
    mode.dmSize = sizeof(mode);
    for (i = 0; EnumDisplaySettingsW(NULL, i, &mode) && dialog->SizeCount < SIZE_COUNT; ++i)
    {
        if (mode.dmPelsWidth < 640 || mode.dmPelsHeight < 480 || mode.dmPelsWidth > width ||
            mode.dmPelsHeight > height)
            continue;
        for (j = 0; j < dialog->SizeCount; ++j)
        {
            if (dialog->Sizes[j].Width == mode.dmPelsWidth && dialog->Sizes[j].Height == mode.dmPelsHeight)
                break;
        }
        if (j < dialog->SizeCount)
            continue;
        for (k = dialog->SizeCount; k > 0; --k)
        {
            const SCREEN_SIZE *previous = &dialog->Sizes[k - 1];
            if (previous->Width < mode.dmPelsWidth ||
                (previous->Width == mode.dmPelsWidth && previous->Height < mode.dmPelsHeight))
                break;
            dialog->Sizes[k] = *previous;
        }
        dialog->Sizes[k].Width = mode.dmPelsWidth;
        dialog->Sizes[k].Height = mode.dmPelsHeight;
        ++dialog->SizeCount;
    }
    if (!dialog->SizeCount)
    {
        dialog->Sizes[0].Width = width;
        dialog->Sizes[0].Height = height;
        dialog->SizeCount = 1;
    }
}

static int SizeIndex(DIALOG *dialog, DWORD width, DWORD height)
{
    int i, k;
    for (i = 0; i < dialog->SizeCount; ++i)
    {
        if (dialog->Sizes[i].Width == width && dialog->Sizes[i].Height == height)
            return i;
    }
    if (dialog->SizeCount >= SIZE_COUNT)
        return 0;
    for (k = dialog->SizeCount; k > 0; --k)
    {
        const SCREEN_SIZE *previous = &dialog->Sizes[k - 1];
        if (previous->Width < width || (previous->Width == width && previous->Height < height))
            break;
        dialog->Sizes[k] = *previous;
    }
    dialog->Sizes[k].Width = width;
    dialog->Sizes[k].Height = height;
    ++dialog->SizeCount;
    return k;
}

static void UpdateSizeText(DIALOG *dialog, HWND page)
{
    WCHAR format[TEXT_MAX], text[TEXT_MAX];
    int position = (int)SendDlgItemMessageW(page, IDC_SCREEN, TBM_GETPOS, 0, 0);
    if (position >= dialog->SizeCount)
        LoadStringW(dialog->Instance, IDS_FULL_SCREEN, text, ARRAYSIZE(text));
    else
    {
        LoadStringW(dialog->Instance, IDS_PIXELS, format, ARRAYSIZE(format));
        _snwprintf(text, ARRAYSIZE(text), format, dialog->Sizes[position].Width, dialog->Sizes[position].Height);
        text[ARRAYSIZE(text) - 1] = L'\0';
    }
    SetDlgItemTextW(page, IDC_SCREEN_TEXT, text);
}

static void FeatureDefaults(int type, BOOL enabled[ARRAYSIZE(Features)])
{
    rdpSettings *settings = freerdp_settings_new(0);
    size_t i;
    BOOL known = settings && freerdp_set_connection_type(settings, (UINT32)type);
    for (i = 0; i < ARRAYSIZE(Features); ++i)
    {
        BOOL value = known && freerdp_settings_get_bool(settings, FeatureSettings[i]);
        enabled[i] = known && (FeatureInverted[i] ? !value : value);
    }
    freerdp_settings_free(settings);
}

static void UpdateFeatures(DIALOG *dialog, HWND page, BOOL defaults)
{
    WCHAR text[TEXT_MAX];
    BOOL enabled[ARRAYSIZE(Features)];
    int type = Selected(page, IDC_SPEED) + 1;
    BOOL automatic = type == CONNECTION_TYPE_AUTODETECT;
    size_t i;
    LoadStringW(dialog->Instance, automatic ? IDS_FEATURES_AUTO : IDS_FEATURES_ALLOW, text, ARRAYSIZE(text));
    SetDlgItemTextW(page, IDC_FEATURES, text);
    FeatureDefaults(type, enabled);
    for (i = 0; i < ARRAYSIZE(Features); ++i)
    {
        if (defaults)
            CheckItem(page, Features[i], enabled[i]);
        EnableWindow(GetDlgItem(page, Features[i]), !automatic);
    }
}

static void LoadPages(DIALOG *dialog)
{
    HWND general = dialog->Pages[0], display = dialog->Pages[1], local = dialog->Pages[2];
    HWND experience = dialog->Pages[3], advanced = dialog->Pages[4];
    rdpFile *file = dialog->File;
    BOOL printers = RdpClientHasDeviceService(RDPDR_DTYP_PRINT), defaults[ARRAYSIZE(Features)];
    int mode, type, position;
    size_t i;

    FillComputers(dialog, dialog->Window);
    FillComputers(dialog, general);
    LoadText(general, IDC_USER, file, "username");

    LoadSizes(dialog);
    mode = GetInt(file, "screen mode id", 2);
    position = mode == 2 ? -1
                         : SizeIndex(dialog, (DWORD)GetInt(file, "desktopwidth", 1024),
                                     (DWORD)GetInt(file, "desktopheight", 768));
    SendDlgItemMessageW(display, IDC_SCREEN, TBM_SETRANGE, TRUE, MAKELPARAM(0, dialog->SizeCount));
    SendDlgItemMessageW(display, IDC_SCREEN, TBM_SETPOS, TRUE, position < 0 ? dialog->SizeCount : position);
    UpdateSizeText(dialog, display);
    CheckItem(display, IDC_MULTIMON, GetInt(file, "use multimon", 0));
    FillCombo(dialog, display, IDC_COLORS, DepthNames, ARRAYSIZE(DepthNames));
    SendDlgItemMessageW(display, IDC_COLORS, CB_SETCURSEL,
                        IndexOf(Depths, ARRAYSIZE(Depths), GetInt(file, "session bpp", 32), 3), 0);
    CheckItem(display, IDC_BAR, GetInt(file, "displayconnectionbar", 1));

    FillCombo(dialog, local, IDC_KEYBOARD, KeyNames, ARRAYSIZE(KeyNames));
    SendDlgItemMessageW(local, IDC_KEYBOARD, CB_SETCURSEL, (WPARAM)min(max(GetInt(file, "keyboardhook", 2), 0), 2),
                        0);
    EnableWindow(GetDlgItem(local, IDC_PRINTERS), printers);
    CheckItem(local, IDC_PRINTERS, printers && GetInt(file, "redirectprinters", 1));
    CheckItem(local, IDC_CLIPBOARD, GetInt(file, "redirectclipboard", 1));

    FillCombo(dialog, experience, IDC_SPEED, SpeedNames, ARRAYSIZE(SpeedNames));
    type = GetInt(file, "connection type", CONNECTION_TYPE_AUTODETECT);
    if (type < CONNECTION_TYPE_MODEM || type > CONNECTION_TYPE_AUTODETECT)
        type = CONNECTION_TYPE_AUTODETECT;
    SendDlgItemMessageW(experience, IDC_SPEED, CB_SETCURSEL, (WPARAM)(type - 1), 0);
    FeatureDefaults(type, defaults);
    for (i = 0; i < ARRAYSIZE(Features); ++i)
    {
        int value = GetInt(file, FeatureKeys[i], -1);
        CheckItem(experience, Features[i], value < 0 ? defaults[i] : FeatureInverted[i] ? !value : value);
    }
    UpdateFeatures(dialog, experience, FALSE);
    CheckItem(experience, IDC_BITMAPCACHE, GetInt(file, "bitmapcachepersistenable", 1));
    CheckItem(experience, IDC_RECONNECT, GetInt(file, "autoreconnection enabled", 1));
    CheckItem(experience, IDC_H264, OpenH264ClientEnabled());
    EnableWindow(GetDlgItem(experience, IDC_H264), RdpClientIsAdmin());

    FillCombo(dialog, advanced, IDC_AUTHENTICATION, AuthenticationNames, ARRAYSIZE(AuthenticationNames));
    SendDlgItemMessageW(advanced, IDC_AUTHENTICATION, CB_SETCURSEL,
                        IndexOf(AuthenticationLevels, ARRAYSIZE(AuthenticationLevels),
                                GetInt(file, "authentication level", 2), 1),
                        0);
    EnableWindow(GetDlgItem(advanced, IDC_WEBACCOUNT), RdpClientHasWebAccount());
    CheckItem(advanced, IDC_WEBACCOUNT, RdpClientHasWebAccount() && GetInt(file, "enablerdsaadauth", 0));
    UpdateHint(dialog);
}

static BOOL StorePages(DIALOG *dialog)
{
    HWND general = dialog->Pages[0], display = dialog->Pages[1], local = dialog->Pages[2];
    HWND experience = dialog->Pages[3], advanced = dialog->Pages[4];
    rdpFile *file = dialog->File;
    int position = (int)SendDlgItemMessageW(display, IDC_SCREEN, TBM_GETPOS, 0, 0);
    int type = Selected(experience, IDC_SPEED) + 1;
    BOOL full = position >= dialog->SizeCount, result;
    size_t i;

    result = StoreText(dialog->Expanded ? general : dialog->Window, IDC_COMPUTER, file, "full address") &&
             StoreText(general, IDC_USER, file, "username") &&
             SetInt(file, "screen mode id", full ? 2 : 1) &&
             SetInt(file, "desktopwidth", full ? GetSystemMetrics(SM_CXSCREEN) : (int)dialog->Sizes[position].Width) &&
             SetInt(file, "desktopheight",
                    full ? GetSystemMetrics(SM_CYSCREEN) : (int)dialog->Sizes[position].Height) &&
             SetInt(file, "use multimon", Checked(display, IDC_MULTIMON)) &&
             SetInt(file, "session bpp", Depths[Selected(display, IDC_COLORS)]) &&
             SetInt(file, "displayconnectionbar", Checked(display, IDC_BAR)) &&
             SetInt(file, "keyboardhook", Selected(local, IDC_KEYBOARD)) &&
             SetInt(file, "redirectprinters", Checked(local, IDC_PRINTERS)) &&
             SetInt(file, "redirectclipboard", Checked(local, IDC_CLIPBOARD)) &&
             SetInt(file, "connection type", type) &&
             SetInt(file, "networkautodetect", type == CONNECTION_TYPE_AUTODETECT) &&
             SetInt(file, "bandwidthautodetect", type == CONNECTION_TYPE_AUTODETECT) &&
             SetInt(file, "bitmapcachepersistenable", Checked(experience, IDC_BITMAPCACHE)) &&
             SetInt(file, "autoreconnection enabled", Checked(experience, IDC_RECONNECT)) &&
             SetInt(file, "authentication level", AuthenticationLevels[Selected(advanced, IDC_AUTHENTICATION)]) &&
             SetInt(file, "enablerdsaadauth", Checked(advanced, IDC_WEBACCOUNT));
    for (i = 0; result && i < ARRAYSIZE(Features); ++i)
    {
        BOOL checked = Checked(experience, Features[i]);
        result = SetInt(file, FeatureKeys[i], FeatureInverted[i] ? !checked : checked);
    }
    return result;
}

static void ShowMessage(DIALOG *dialog, HWND owner, UINT id, const WCHAR *argument, UINT type)
{
    WCHAR format[TEXT_MAX], text[TEXT_MAX + MAX_PATH], title[TEXT_MAX];
    LoadStringW(dialog->Instance, id, format, ARRAYSIZE(format));
    LoadStringW(dialog->Instance, IDS_TITLE, title, ARRAYSIZE(title));
    _snwprintf(text, ARRAYSIZE(text), format, argument ? argument : L"");
    text[ARRAYSIZE(text) - 1] = L'\0';
    MessageBoxW(owner, text, title, type);
}

static void ShowPage(DIALOG *dialog)
{
    int current = TabCtrl_GetCurSel(dialog->Tabs), i;
    for (i = 0; i < PAGE_COUNT; ++i)
        ShowWindow(dialog->Pages[i], dialog->Expanded && i == current ? SW_SHOW : SW_HIDE);
}

static void Layout(DIALOG *dialog)
{
    static const UINT Collapsed[] = { IDC_COMPUTER_LABEL, IDC_COMPUTER, IDC_USER_LABEL, IDC_USER_TEXT, IDC_HINT };
    static const UINT Buttons[] = { IDC_OPTIONS, IDOK, IDC_HELPBUTTON };
    HWND window = dialog->Window;
    WCHAR text[TEXT_MAX];
    RECT outer, client, rect;
    size_t i;
    int height = DialogUnits(window, dialog->Expanded ? EXPANDED_HEIGHT : COLLAPSED_HEIGHT, TRUE);
    int top = DialogUnits(window, dialog->Expanded ? EXPANDED_BUTTONS : COLLAPSED_BUTTONS, TRUE);

    for (i = 0; i < ARRAYSIZE(Collapsed); ++i)
        ShowWindow(GetDlgItem(window, Collapsed[i]), dialog->Expanded ? SW_HIDE : SW_SHOW);
    ShowWindow(dialog->Tabs, dialog->Expanded ? SW_SHOW : SW_HIDE);
    ShowPage(dialog);
    for (i = 0; i < ARRAYSIZE(Buttons); ++i)
    {
        HWND button = GetDlgItem(window, Buttons[i]);
        GetWindowRect(button, &rect);
        MapWindowPoints(NULL, window, (POINT *)&rect, 2);
        SetWindowPos(button, NULL, rect.left, top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    GetWindowRect(window, &outer);
    GetClientRect(window, &client);
    SetWindowPos(window, NULL, 0, 0, outer.right - outer.left, height + (outer.bottom - outer.top) - client.bottom,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    SendMessageW(window, DM_REPOSITION, 0, 0);
    LoadStringW(dialog->Instance, dialog->Expanded ? IDS_HIDE_OPTIONS : IDS_SHOW_OPTIONS, text, ARRAYSIZE(text));
    SetDlgItemTextW(window, IDC_OPTIONS, text);
    InvalidateRect(window, NULL, TRUE);
}

static void ToggleOptions(DIALOG *dialog)
{
    WCHAR computer[RDPCLIENT_NAME_MAX];
    ComputerText(dialog, computer, ARRAYSIZE(computer));
    dialog->Expanded = !dialog->Expanded;
    SetDlgItemTextW(dialog->Expanded ? dialog->Pages[0] : dialog->Window, IDC_COMPUTER, computer);
    Layout(dialog);
    UpdateHint(dialog);
}

static BOOL ChooseFile(DIALOG *dialog, BOOL save, WCHAR *path, size_t count)
{
    OPENFILENAMEW open;
    WCHAR filter[TEXT_MAX], *bar;
    LoadStringW(dialog->Instance, IDS_FILTER, filter, ARRAYSIZE(filter) - 1);
    filter[ARRAYSIZE(filter) - 1] = L'\0';
    while ((bar = wcschr(filter, L'|')))
        *bar = L'\0';
    ZeroMemory(&open, sizeof(open));
    open.lStructSize = sizeof(open);
    open.hwndOwner = dialog->Window;
    open.lpstrFilter = filter;
    open.lpstrFile = path;
    open.nMaxFile = (DWORD)count;
    open.lpstrDefExt = L"rdp";
    open.Flags = OFN_HIDEREADONLY | OFN_PATHMUSTEXIST | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    return save ? GetSaveFileNameW(&open) : GetOpenFileNameW(&open);
}

static void Remember(DIALOG *dialog)
{
    WCHAR computer[RDPCLIENT_NAME_MAX];
    if (ComputerText(dialog, computer, ARRAYSIZE(computer)))
        RdpClientRemember(computer);
}

static BOOL SaveTo(DIALOG *dialog, const WCHAR *path, BOOL hidden)
{
    if (StorePages(dialog) && RdpClientWriteFile(dialog->File, path, hidden))
    {
        Remember(dialog);
        return TRUE;
    }
    ShowMessage(dialog, dialog->Window, IDS_WRITE_FAILED, path, MB_OK | MB_ICONERROR);
    return FALSE;
}

static void Save(DIALOG *dialog, BOOL choose)
{
    WCHAR path[MAX_PATH];
    if (choose)
    {
        wcsncpy(path, dialog->Path, ARRAYSIZE(path) - 1);
        path[ARRAYSIZE(path) - 1] = L'\0';
        if (!ChooseFile(dialog, TRUE, path, ARRAYSIZE(path)))
            return;
    }
    else if (dialog->Path[0])
    {
        wcsncpy(path, dialog->Path, ARRAYSIZE(path) - 1);
        path[ARRAYSIZE(path) - 1] = L'\0';
    }
    else if (!RdpClientDefaultFile(path, ARRAYSIZE(path)))
        return;
    if (SaveTo(dialog, path, !choose && !dialog->Path[0]) && choose && wcslen(path) < dialog->PathCount)
        wcscpy(dialog->Path, path);
}

static void Open(DIALOG *dialog)
{
    WCHAR path[MAX_PATH] = L"";
    rdpFile *file;
    if (!ChooseFile(dialog, FALSE, path, ARRAYSIZE(path)))
        return;
    file = RdpClientReadFile(path);
    if (!file || wcslen(path) >= dialog->PathCount)
    {
        freerdp_client_rdp_file_free(file);
        ShowMessage(dialog, dialog->Window, IDS_READ_FAILED, path, MB_OK | MB_ICONERROR);
        return;
    }
    freerdp_client_rdp_file_free(dialog->File);
    dialog->File = file;
    wcscpy(dialog->Path, path);
    LoadPages(dialog);
}

static void Connect(DIALOG *dialog)
{
    WCHAR path[MAX_PATH];
    if (!StorePages(dialog))
    {
        ShowMessage(dialog, dialog->Window, IDS_WRITE_FAILED, dialog->Path, MB_OK | MB_ICONERROR);
        return;
    }
    if (!dialog->Path[0] && RdpClientDefaultFile(path, ARRAYSIZE(path)))
        (void)RdpClientWriteFile(dialog->File, path, TRUE);
    Remember(dialog);
    EndDialog(dialog->Window, IDOK);
}

static INT_PTR CALLBACK AudioProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    DIALOG *dialog = GetDialog(window);
    int mode;
    switch (message)
    {
    case WM_INITDIALOG:
        dialog = (DIALOG *)lParam;
        SetDialog(window, dialog);
        SetGlyphs(dialog, window);
        mode = GetInt(dialog->File, "audiomode", 0);
        CheckRadioButton(window, IDC_PLAY_HERE, IDC_PLAY_REMOTE,
                         mode == 1 ? IDC_PLAY_REMOTE : mode == 2 ? IDC_PLAY_NONE : IDC_PLAY_HERE);
        CheckRadioButton(window, IDC_RECORD_HERE, IDC_RECORD_NONE,
                         GetInt(dialog->File, "audiocapturemode", 0) ? IDC_RECORD_HERE : IDC_RECORD_NONE);
        return TRUE;
    case WM_PAINT:
        PaintBanner(dialog, window);
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wParam) == IDOK)
        {
            mode = Checked(window, IDC_PLAY_REMOTE) ? 1 : Checked(window, IDC_PLAY_NONE) ? 2 : 0;
            if (!SetInt(dialog->File, "audiomode", mode) ||
                !SetInt(dialog->File, "audiocapturemode", Checked(window, IDC_RECORD_HERE)))
                ShowMessage(dialog, window, IDS_WRITE_FAILED, dialog->Path, MB_OK | MB_ICONERROR);
            EndDialog(window, IDOK);
        }
        else if (LOWORD(wParam) == IDCANCEL)
            EndDialog(window, IDCANCEL);
        return TRUE;
    }
    return FALSE;
}

static HTREEITEM AddDevice(HWND tree, HTREEITEM parent, const WCHAR *text, LPARAM value, BOOL checked)
{
    TVINSERTSTRUCTW insert;
    HTREEITEM item;
    ZeroMemory(&insert, sizeof(insert));
    insert.hParent = parent;
    insert.hInsertAfter = TVI_LAST;
    insert.item.mask = TVIF_TEXT | TVIF_PARAM;
    insert.item.pszText = (WCHAR *)text;
    insert.item.lParam = value;
    item = (HTREEITEM)SendMessageW(tree, TVM_INSERTITEMW, 0, (LPARAM)&insert);
    if (item)
        TreeView_SetCheckState(tree, item, checked);
    return item;
}

static BOOL HasDrive(const char *list, const WCHAR *root)
{
    char letter[4];
    const char *found;
    if (!list)
        return FALSE;
    if (!strcmp(list, "*"))
        return TRUE;
    letter[0] = (char)root[0];
    letter[1] = ':';
    letter[2] = '\0';
    for (found = list; (found = strstr(found, letter)); found += 2)
    {
        if (found == list || found[-1] == ';')
            return TRUE;
    }
    return FALSE;
}

static void FillDevices(DIALOG *dialog, HWND tree)
{
    WCHAR text[TEXT_MAX], root[4] = L"A:\\";
    const char *drives = freerdp_client_rdp_file_get_string_option(dialog->File, "drivestoredirect");
    DWORD mask = GetLogicalDrives();
    HTREEITEM parent;
    SHFILEINFOW info;
    int i;
    if (RdpClientHasDeviceService(RDPDR_DTYP_SMARTCARD))
    {
        LoadStringW(dialog->Instance, IDS_DEVICE_SMARTCARDS, text, ARRAYSIZE(text));
        AddDevice(tree, TVI_ROOT, text, IDS_DEVICE_SMARTCARDS, GetInt(dialog->File, "redirectsmartcards", 1));
    }
    if (RdpClientHasDeviceService(RDPDR_DTYP_SERIAL))
    {
        LoadStringW(dialog->Instance, IDS_DEVICE_PORTS, text, ARRAYSIZE(text));
        AddDevice(tree, TVI_ROOT, text, IDS_DEVICE_PORTS, GetInt(dialog->File, "redirectcomports", 0));
    }
    if (!RdpClientHasDeviceService(RDPDR_DTYP_FILESYSTEM))
        return;
    LoadStringW(dialog->Instance, IDS_DEVICE_DRIVES, text, ARRAYSIZE(text));
    parent = AddDevice(tree, TVI_ROOT, text, IDS_DEVICE_DRIVES, drives && !strcmp(drives, "*"));
    for (i = 0; i < 26; ++i)
    {
        if (!(mask & (1u << i)))
            continue;
        root[0] = (WCHAR)(L'A' + i);
        ZeroMemory(&info, sizeof(info));
        if (!SHGetFileInfoW(root, 0, &info, sizeof(info), SHGFI_DISPLAYNAME) || !info.szDisplayName[0])
            wcscpy(info.szDisplayName, root);
        AddDevice(tree, parent, info.szDisplayName, (LPARAM)(L'A' + i), HasDrive(drives, root));
    }
    LoadStringW(dialog->Instance, IDS_DEVICE_LATER, text, ARRAYSIZE(text));
    AddDevice(tree, parent, text, IDS_DEVICE_LATER,
              drives && (!strcmp(drives, "*") || strstr(drives, "DynamicDrives") != NULL));
}

static BOOL StoreDevices(DIALOG *dialog, HWND tree)
{
    char drives[26 * 4 + sizeof("DynamicDrives")] = "";
    HTREEITEM item = TreeView_GetRoot(tree), child;
    TVITEMW data;
    BOOL result = TRUE;
    for (; item && result; item = TreeView_GetNextSibling(tree, item))
    {
        ZeroMemory(&data, sizeof(data));
        data.mask = TVIF_PARAM;
        data.hItem = item;
        SendMessageW(tree, TVM_GETITEMW, 0, (LPARAM)&data);
        if (data.lParam == IDS_DEVICE_SMARTCARDS)
            result = SetInt(dialog->File, "redirectsmartcards", TreeView_GetCheckState(tree, item) == 1);
        else if (data.lParam == IDS_DEVICE_PORTS)
            result = SetInt(dialog->File, "redirectcomports", TreeView_GetCheckState(tree, item) == 1);
        else if (data.lParam == IDS_DEVICE_DRIVES && TreeView_GetCheckState(tree, item) == 1)
            strcpy(drives, "*");
        else if (data.lParam == IDS_DEVICE_DRIVES)
        {
            for (child = TreeView_GetChild(tree, item); child; child = TreeView_GetNextSibling(tree, child))
            {
                if (TreeView_GetCheckState(tree, child) != 1)
                    continue;
                data.hItem = child;
                SendMessageW(tree, TVM_GETITEMW, 0, (LPARAM)&data);
                if (data.lParam == IDS_DEVICE_LATER)
                    strcat(drives, "DynamicDrives;");
                else
                {
                    char letter[5] = { (char)data.lParam, ':', '\\', ';', '\0' };
                    strcat(drives, letter);
                }
            }
        }
    }
    return result && freerdp_client_rdp_file_set_string_option(dialog->File, "drivestoredirect", drives) != 0;
}

static INT_PTR CALLBACK DevicesProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    DIALOG *dialog = GetDialog(window);
    switch (message)
    {
    case WM_INITDIALOG:
        dialog = (DIALOG *)lParam;
        SetDialog(window, dialog);
        FillDevices(dialog, GetDlgItem(window, IDC_DEVICES));
        return TRUE;
    case WM_PAINT:
        PaintBanner(dialog, window);
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wParam) == IDOK)
        {
            if (!StoreDevices(dialog, GetDlgItem(window, IDC_DEVICES)))
                ShowMessage(dialog, window, IDS_WRITE_FAILED, dialog->Path, MB_OK | MB_ICONERROR);
            EndDialog(window, IDOK);
        }
        else if (LOWORD(wParam) == IDCANCEL)
            EndDialog(window, IDCANCEL);
        return TRUE;
    }
    return FALSE;
}

static void UpdateGateway(DIALOG *dialog, HWND window)
{
    WCHAR text[TEXT_MAX];
    BOOL use = Checked(window, IDC_GATEWAY_USE);
    UINT state = use ? IDS_GATEWAY_USED : Checked(window, IDC_GATEWAY_AUTO) ? IDS_GATEWAY_DETECTED : IDS_GATEWAY_UNUSED;
    EnableWindow(GetDlgItem(window, IDC_GATEWAY_SERVER), use);
    EnableWindow(GetDlgItem(window, IDC_GATEWAY_METHOD), use);
    EnableWindow(GetDlgItem(window, IDC_GATEWAY_BYPASS), use);
    EnableWindow(GetDlgItem(window, IDC_GATEWAY_SAME), use);
    LoadStringW(dialog->Instance, state, text, ARRAYSIZE(text));
    SetDlgItemTextW(window, IDC_GATEWAY_STATE, text);
}

static INT_PTR CALLBACK GatewayProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    DIALOG *dialog = GetDialog(window);
    WCHAR text[TEXT_MAX];
    int profile, method;
    switch (message)
    {
    case WM_INITDIALOG:
        dialog = (DIALOG *)lParam;
        SetDialog(window, dialog);
        profile = GetInt(dialog->File, "gatewayprofileusagemethod", 0);
        method = GetInt(dialog->File, "gatewayusagemethod", 4);
        CheckRadioButton(window, IDC_GATEWAY_AUTO, IDC_GATEWAY_NONE,
                         !profile ? IDC_GATEWAY_AUTO
                         : method == 1 || method == 2 ? IDC_GATEWAY_USE
                                                      : IDC_GATEWAY_NONE);
        LoadText(window, IDC_GATEWAY_SERVER, dialog->File, "gatewayhostname");
        FillCombo(dialog, window, IDC_GATEWAY_METHOD, GatewayMethodNames, ARRAYSIZE(GatewayMethodNames));
        SendDlgItemMessageW(window, IDC_GATEWAY_METHOD, CB_SETCURSEL,
                            IndexOf(GatewayMethods, ARRAYSIZE(GatewayMethods),
                                    GetInt(dialog->File, "gatewaycredentialssource", 4), 1),
                            0);
        CheckItem(window, IDC_GATEWAY_BYPASS, !profile || method != 1);
        CheckItem(window, IDC_GATEWAY_SAME, GetInt(dialog->File, "promptcredentialonce", 0));
        LoadStringW(dialog->Instance, IDS_NO_USER, text, ARRAYSIZE(text));
        SetDlgItemTextW(window, IDC_GATEWAY_USER, text);
        UpdateGateway(dialog, window);
        return TRUE;
    case WM_PAINT:
        PaintBanner(dialog, window);
        return TRUE;
    case WM_COMMAND:
        switch (LOWORD(wParam))
        {
        case IDC_GATEWAY_AUTO:
        case IDC_GATEWAY_USE:
        case IDC_GATEWAY_NONE:
            UpdateGateway(dialog, window);
            return TRUE;
        case IDOK:
            profile = !Checked(window, IDC_GATEWAY_AUTO);
            method = !profile ? 4 : !Checked(window, IDC_GATEWAY_USE) ? 0 : Checked(window, IDC_GATEWAY_BYPASS) ? 2 : 1;
            if (!SetInt(dialog->File, "gatewayprofileusagemethod", profile) ||
                !SetInt(dialog->File, "gatewayusagemethod", method) ||
                !StoreText(window, IDC_GATEWAY_SERVER, dialog->File, "gatewayhostname") ||
                !SetInt(dialog->File, "gatewaycredentialssource",
                        GatewayMethods[Selected(window, IDC_GATEWAY_METHOD)]) ||
                !SetInt(dialog->File, "promptcredentialonce", Checked(window, IDC_GATEWAY_SAME)))
                ShowMessage(dialog, window, IDS_WRITE_FAILED, dialog->Path, MB_OK | MB_ICONERROR);
            EndDialog(window, IDOK);
            return TRUE;
        case IDCANCEL:
            EndDialog(window, IDCANCEL);
            return TRUE;
        }
        break;
    }
    return FALSE;
}

static DWORD WINAPI H264Worker(void *parameter)
{
    DIALOG *dialog = parameter;
    DWORD error = dialog->H264Enable ? OpenH264ClientInstall() : OpenH264ClientRemove();
    PostMessageW(dialog->Window, WM_APP + 1, error, 0);
    return error;
}

static void ChangeH264(DIALOG *dialog, HWND page)
{
    BOOL enable = Checked(page, IDC_H264);
    WCHAR text[TEXT_MAX], title[TEXT_MAX];
    if (dialog->H264Worker)
        return;
    if (enable)
    {
        LoadStringW(dialog->Instance, IDS_H264_CONFIRM, text, ARRAYSIZE(text));
        LoadStringW(dialog->Instance, IDS_TITLE, title, ARRAYSIZE(title));
        if (MessageBoxW(dialog->Window, text, title, MB_OKCANCEL | MB_ICONQUESTION) != IDOK)
        {
            CheckItem(page, IDC_H264, FALSE);
            return;
        }
    }
    dialog->H264Enable = enable;
    dialog->H264Worker = CreateThread(NULL, 0, H264Worker, dialog, 0, NULL);
    if (!dialog->H264Worker)
    {
        CheckItem(page, IDC_H264, OpenH264ClientEnabled());
        return;
    }
    if (GetFocus() == GetDlgItem(page, IDC_H264))
        SendMessageW(dialog->Window, WM_NEXTDLGCTL, 0, FALSE);
    EnableWindow(GetDlgItem(page, IDC_H264), FALSE);
}

static void H264Changed(DIALOG *dialog, DWORD error)
{
    HWND page = dialog->Pages[3];
    WCHAR message[TEXT_MAX];
    assert(dialog->H264Worker);
    WaitForSingleObject(dialog->H264Worker, INFINITE);
    CloseHandle(dialog->H264Worker);
    dialog->H264Worker = NULL;
    CheckItem(page, IDC_H264, OpenH264ClientEnabled());
    EnableWindow(GetDlgItem(page, IDC_H264), RdpClientIsAdmin());
    if (error == ERROR_SUCCESS)
        return;
    if (!FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, error, 0, message,
                        ARRAYSIZE(message), NULL))
        _snwprintf(message, ARRAYSIZE(message), L"%lu", error);
    message[ARRAYSIZE(message) - 1] = L'\0';
    ShowMessage(dialog, dialog->Window, IDS_H264_FAILED, message, MB_OK | MB_ICONERROR);
}

static void ShowH264License(DIALOG *dialog)
{
    HRSRC resource = FindResourceW(dialog->Instance, MAKEINTRESOURCEW(IDR_OPENH264_LICENSE), (LPCWSTR)RT_RCDATA);
    const char *text = resource ? LockResource(LoadResource(dialog->Instance, resource)) : NULL;
    int length = text ? (int)SizeofResource(dialog->Instance, resource) : 0;
    WCHAR *license, title[TEXT_MAX];
    if (!length)
        return;
    license = calloc((size_t)length + 1, sizeof(WCHAR));
    if (!license)
        return;
    MultiByteToWideChar(CP_UTF8, 0, text, length, license, length);
    LoadStringW(dialog->Instance, IDS_H264_LICENSE, title, ARRAYSIZE(title));
    MessageBoxW(dialog->Window, license, title, MB_OK | MB_ICONINFORMATION);
    free(license);
}

static INT_PTR CALLBACK PageProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    DIALOG *dialog = GetDialog(window);
    switch (message)
    {
    case WM_INITDIALOG:
        dialog = (DIALOG *)lParam;
        SetDialog(window, dialog);
        EnableThemeDialogTexture(window, ETDT_ENABLETAB);
        SetGlyphs(dialog, window);
        return FALSE;
    case WM_HSCROLL:
        if ((HWND)lParam == GetDlgItem(window, IDC_SCREEN))
            UpdateSizeText(dialog, window);
        return TRUE;
    case WM_COMMAND:
        switch (LOWORD(wParam))
        {
        case IDC_COMPUTER:
            if (HIWORD(wParam) == CBN_EDITCHANGE || HIWORD(wParam) == CBN_SELCHANGE)
                PostMessageW(dialog->Window, WM_APP, 0, 0);
            return TRUE;
        case IDC_USER:
            if (HIWORD(wParam) == EN_CHANGE)
                UpdateHint(dialog);
            return TRUE;
        case IDC_SAVE:
            Save(dialog, FALSE);
            return TRUE;
        case IDC_SAVEAS:
            Save(dialog, TRUE);
            return TRUE;
        case IDC_OPEN:
            Open(dialog);
            return TRUE;
        case IDC_AUDIO:
            DialogBoxParamW(dialog->Instance, MAKEINTRESOURCEW(IDD_AUDIO), dialog->Window, AudioProc, (LPARAM)dialog);
            return TRUE;
        case IDC_MORE:
            DialogBoxParamW(dialog->Instance, MAKEINTRESOURCEW(IDD_DEVICES), dialog->Window, DevicesProc,
                            (LPARAM)dialog);
            return TRUE;
        case IDC_GATEWAY:
            DialogBoxParamW(dialog->Instance, MAKEINTRESOURCEW(IDD_GATEWAY), dialog->Window, GatewayProc,
                            (LPARAM)dialog);
            return TRUE;
        case IDC_SPEED:
            if (HIWORD(wParam) == CBN_SELCHANGE)
                UpdateFeatures(dialog, window, TRUE);
            return TRUE;
        case IDC_H264:
            if (HIWORD(wParam) == BN_CLICKED)
                ChangeH264(dialog, window);
            return TRUE;
        }
        break;
    case WM_NOTIFY:
        if (((NMHDR *)lParam)->idFrom == IDC_H264_LICENSE &&
            (((NMHDR *)lParam)->code == NM_CLICK || ((NMHDR *)lParam)->code == NM_RETURN))
        {
            ShowH264License(dialog);
            return TRUE;
        }
        break;
    }
    return FALSE;
}

static BOOL CreatePages(DIALOG *dialog)
{
    WCHAR text[TEXT_MAX];
    TCITEMW item;
    RECT rect;
    int i;
    for (i = 0; i < PAGE_COUNT; ++i)
    {
        LoadStringW(dialog->Instance, PageNames[i], text, ARRAYSIZE(text));
        ZeroMemory(&item, sizeof(item));
        item.mask = TCIF_TEXT;
        item.pszText = text;
        if (SendMessageW(dialog->Tabs, TCM_INSERTITEMW, (WPARAM)i, (LPARAM)&item) < 0)
            return FALSE;
    }
    GetWindowRect(dialog->Tabs, &rect);
    MapWindowPoints(NULL, dialog->Window, (POINT *)&rect, 2);
    TabCtrl_AdjustRect(dialog->Tabs, FALSE, &rect);
    for (i = 0; i < PAGE_COUNT; ++i)
    {
        dialog->Pages[i] = CreateDialogParamW(dialog->Instance, MAKEINTRESOURCEW(PageDialogs[i]), dialog->Window,
                                              PageProc, (LPARAM)dialog);
        if (!dialog->Pages[i])
            return FALSE;
        SetWindowPos(dialog->Pages[i], i ? dialog->Pages[i - 1] : dialog->Tabs, rect.left, rect.top,
                     rect.right - rect.left, rect.bottom - rect.top, SWP_NOACTIVATE);
    }
    return TRUE;
}

static void CreateBanner(DIALOG *dialog)
{
    LOGFONTW font;
    int dpi = Dpi(dialog->Window);
    NONCLIENTMETRICSW metrics;
    ZeroMemory(&metrics, sizeof(metrics));
    metrics.cbSize = sizeof(metrics);
    if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0))
        font = metrics.lfMessageFont;
    else
        GetObjectW(GetStockObject(DEFAULT_GUI_FONT), sizeof(font), &font);
    font.lfHeight = -MulDiv(14, dpi, 72);
    font.lfWeight = FW_NORMAL;
    dialog->TopFont = CreateFontIndirectW(&font);
    font.lfHeight = -MulDiv(18, dpi, 72);
    font.lfWeight = FW_BOLD;
    dialog->BottomFont = CreateFontIndirectW(&font);
    dialog->Banner = RdpClientGlyph(L"desktop_48_regular", MulDiv(48, dpi, USER_DEFAULT_SCREEN_DPI));
}

static DIALOG *TabDialog;
static HHOOK TabHook;

static LRESULT CALLBACK TabFilter(int code, WPARAM wParam, LPARAM lParam)
{
    MSG *msg = (MSG *)lParam;
    DIALOG *dialog = TabDialog;
    int count, current;
    if (code == MSGF_DIALOGBOX && msg && msg->message == WM_KEYDOWN && msg->wParam == VK_TAB &&
        GetKeyState(VK_CONTROL) < 0 && dialog && dialog->Window && dialog->Expanded &&
        (msg->hwnd == dialog->Window || IsChild(dialog->Window, msg->hwnd)))
    {
        count = TabCtrl_GetItemCount(dialog->Tabs);
        current = TabCtrl_GetCurSel(dialog->Tabs);
        if (count > 0)
        {
            TabCtrl_SetCurSel(dialog->Tabs, (current + (GetKeyState(VK_SHIFT) < 0 ? count - 1 : 1)) % count);
            ShowPage(dialog);
            SetFocus(dialog->Tabs);
            return TRUE;
        }
    }
    return CallNextHookEx(TabHook, code, wParam, lParam);
}

static INT_PTR CALLBACK ConnectProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    DIALOG *dialog = GetDialog(window);
    HICON icon;
    UINT i;
    switch (message)
    {
    case WM_INITDIALOG:
        dialog = (DIALOG *)lParam;
        dialog->Window = window;
        dialog->Tabs = GetDlgItem(window, IDC_TABS);
        SetDialog(window, dialog);
        icon = LoadIconW(dialog->Instance, MAKEINTRESOURCEW(IDI_RDPCLIENT));
        if (icon)
        {
            SendMessageW(window, WM_SETICON, ICON_BIG, (LPARAM)icon);
            SendMessageW(window, WM_SETICON, ICON_SMALL, (LPARAM)icon);
        }
        CreateBanner(dialog);
        if (!CreatePages(dialog))
        {
            EndDialog(window, -1);
            return TRUE;
        }
        dialog->Expanded = dialog->Path[0] != L'\0';
        LoadPages(dialog);
        Layout(dialog);
        if (dialog->Disconnect)
            PostMessageW(window, WM_APP + 2, 0, 0);
        return TRUE;
    case WM_PAINT:
        PaintBanner(dialog, window);
        return TRUE;
    case WM_APP:
        UpdateHint(dialog);
        return TRUE;
    case WM_APP + 1:
        H264Changed(dialog, (DWORD)wParam);
        return TRUE;
    case WM_APP + 2:
        ShowWindow(window, SW_SHOW);
        UpdateWindow(window);
        RdpClientShowDisconnect(dialog->Instance, window, dialog->Disconnect);
        return TRUE;
    case WM_NOTIFY:
        if (((NMHDR *)lParam)->idFrom == IDC_TABS && ((NMHDR *)lParam)->code == TCN_SELCHANGE)
            ShowPage(dialog);
        return TRUE;
    case WM_COMMAND:
        switch (LOWORD(wParam))
        {
        case IDC_COMPUTER:
            if (HIWORD(wParam) == CBN_EDITCHANGE || HIWORD(wParam) == CBN_SELCHANGE)
                PostMessageW(window, WM_APP, 0, 0);
            return TRUE;
        case IDC_OPTIONS:
            ToggleOptions(dialog);
            return TRUE;
        case IDC_HELPBUTTON:
            ShowMessage(dialog, window, IDS_USAGE, NULL, MB_OK | MB_ICONINFORMATION);
            return TRUE;
        case IDOK:
            Connect(dialog);
            return TRUE;
        case IDCANCEL:
            EndDialog(window, IDCANCEL);
            return TRUE;
        }
        break;
    case WM_DESTROY:
        if (dialog->H264Worker)
        {
            WaitForSingleObject(dialog->H264Worker, INFINITE);
            CloseHandle(dialog->H264Worker);
            dialog->H264Worker = NULL;
        }
        for (i = 0; i < dialog->IconCount; ++i)
            DestroyIcon(dialog->Icons[i]);
        dialog->IconCount = 0;
        if (dialog->Banner)
            DestroyIcon(dialog->Banner);
        if (dialog->TopFont)
            DeleteObject(dialog->TopFont);
        if (dialog->BottomFont)
            DeleteObject(dialog->BottomFont);
        return FALSE;
    }
    return FALSE;
}

INT_PTR RdpClientConnectDialog(HINSTANCE instance, rdpFile **file, WCHAR *path, size_t count,
                               const RDPCLIENT_DISCONNECT *disconnect)
{
    INITCOMMONCONTROLSEX controls = { sizeof(controls), ICC_TAB_CLASSES | ICC_BAR_CLASSES | ICC_TREEVIEW_CLASSES |
                                                                 ICC_LINK_CLASS };
    DIALOG dialog;
    INT_PTR result;
    assert(file && *file);
    assert(path && count);
    ZeroMemory(&dialog, sizeof(dialog));
    dialog.Instance = instance;
    dialog.File = *file;
    dialog.Path = path;
    dialog.PathCount = count;
    dialog.Disconnect = disconnect;
    InitCommonControlsEx(&controls);
    if (!RdpClientGlyphsStart())
        return -1;
    TabDialog = &dialog;
    TabHook = SetWindowsHookExW(WH_MSGFILTER, TabFilter, NULL, GetCurrentThreadId());
    result = DialogBoxParamW(instance, MAKEINTRESOURCEW(IDD_CONNECT), NULL, ConnectProc, (LPARAM)&dialog);
    if (TabHook)
        UnhookWindowsHookEx(TabHook);
    TabHook = NULL;
    TabDialog = NULL;
    RdpClientGlyphsStop();
    *file = dialog.File;
    return result;
}
