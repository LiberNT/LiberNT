/*
 * PROJECT:     LiberNT Remote Desktop client
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Warn about a connection file whose publisher cannot be identified
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <freerdp/config.h>
#include <freerdp/channels/audin.h>
#include <freerdp/channels/location.h>
#include <freerdp/channels/rdpdr.h>
#include <freerdp/channels/rdpecam.h>
#include <freerdp/channels/rdpewa.h>
#include <commctrl.h>
#include <cryptuiapi.h>
#include "certificate.h"
#include "client.h"
#include "dialog.h"
#include "publisher.h"
#include "resource.h"
#include "store.h"

#define PUBLISHER_KEY L"Software\\Microsoft\\Terminal Server Client\\LocalDevices"
#define BYPASS_KEY L"Software\\Microsoft\\Terminal Server Client\\PublisherBypassList"
#define THUMBPRINT_SIZE 20
#define PUBLISHER_COLUMNS 2

static const struct
{
    DWORD Resource;
    int Id;
} Resources[] = {
    { RDPCLIENT_RESOURCE_DRIVES, IDC_PUB_DRIVES },         { RDPCLIENT_RESOURCE_PORTS, IDC_PUB_PORTS },
    { RDPCLIENT_RESOURCE_CLIPBOARD, IDC_PUB_CLIPBOARD },   { RDPCLIENT_RESOURCE_DEVICES, IDC_PUB_DEVICES },
    { RDPCLIENT_RESOURCE_PRINTERS, IDC_PUB_PRINTERS },     { RDPCLIENT_RESOURCE_MICROPHONE, IDC_PUB_MICROPHONE },
    { RDPCLIENT_RESOURCE_LOCATION, IDC_PUB_LOCATION },
};

#define PUBLISHER_BANNER_HEIGHT 31

static const int Details[] = { IDC_PUB_TOP_LINE, IDC_PUB_LABEL, IDC_PUB_NOTE, IDC_PUB_BOTTOM_LINE };
static const int Footer[] = { IDC_PUB_DETAILS, IDOK, IDCANCEL };

typedef struct PUBLISHER_PROMPT
{
    HINSTANCE Instance;
    const char *Host;
    PCCERT_CONTEXT Signer;
    DWORD Resources;
    BOOL Remember;
    BOOL Expanded;
    int Delta;
    HICON Icons[2];
    HIMAGELIST Chevrons;
} PUBLISHER_PROMPT;

static BOOL Asked(const rdpFile *file, const char *name, int fallback)
{
    int value = freerdp_client_rdp_file_get_integer_option(file, name);
    return (value == -1 ? fallback : value) != 0;
}

static BOOL Listed(const rdpFile *file, const char *name)
{
    const char *value = freerdp_client_rdp_file_get_string_option(file, name);
    return value && value[0];
}

static BOOL Named(const char *entry, size_t length, const char *name)
{
    return length == strlen(name) && !_strnicmp(entry, name, length);
}

static BOOL DriveEntry(const char *entry, size_t length)
{
    if (Named(entry, length, "*") || Named(entry, length, "DynamicDrives"))
        return TRUE;
    if (length < 2 || entry[1] != ':' || !isalpha((unsigned char)entry[0]))
        return FALSE;
    return (GetLogicalDrives() & (1UL << (toupper((unsigned char)entry[0]) - 'A'))) != 0;
}

static BOOL DeviceEntry(const char *entry, size_t length)
{
    /* TODO: list a device instance path once Plug and Play device redirection exists */
    return Named(entry, length, "*") || Named(entry, length, "DynamicDevices");
}

static BOOL ListsEntry(const rdpFile *file, const char *name, BOOL (*match)(const char *entry, size_t length))
{
    const char *value = freerdp_client_rdp_file_get_string_option(file, name);
    const char *end;
    size_t length;
    while (value && *value)
    {
        end = strchr(value, ';');
        length = end ? (size_t)(end - value) : strlen(value);
        while (length && isspace((unsigned char)value[0]))
        {
            value++;
            length--;
        }
        while (length && isspace((unsigned char)value[length - 1]))
            length--;
        if (match(value, length))
            return TRUE;
        value = end ? end + 1 : NULL;
    }
    return FALSE;
}

DWORD RdpClientFileResources(const rdpFile *file)
{
    DWORD resources = 0;
    assert(file);
    if (Asked(file, "redirectsmartcards", 1))
        resources |= RDPCLIENT_RESOURCE_SMARTCARDS;
    if (Asked(file, "redirectwebauthn", 1))
        resources |= RDPCLIENT_RESOURCE_WEBAUTHN;
    if (ListsEntry(file, "drivestoredirect", DriveEntry) || Asked(file, "redirectdrives", 0))
        resources |= RDPCLIENT_RESOURCE_DRIVES;
    if (Asked(file, "redirectcomports", 0))
        resources |= RDPCLIENT_RESOURCE_PORTS;
    if (Asked(file, "redirectclipboard", 1))
        resources |= RDPCLIENT_RESOURCE_CLIPBOARD;
    if (ListsEntry(file, "devicestoredirect", DeviceEntry))
        resources |= RDPCLIENT_RESOURCE_DEVICES;
    if (Asked(file, "redirectprinters", 1))
        resources |= RDPCLIENT_RESOURCE_PRINTERS;
    if (Asked(file, "audiocapturemode", 0))
        resources |= RDPCLIENT_RESOURCE_MICROPHONE;
    if (Asked(file, "redirectlocation", 0))
        resources |= RDPCLIENT_RESOURCE_LOCATION;
    if (Listed(file, "camerastoredirect"))
        resources |= RDPCLIENT_RESOURCE_CAMERAS;
    if (Asked(file, "redirectposdevices", 0))
        resources |= RDPCLIENT_RESOURCE_POS_DEVICES;
    return resources;
}

static BOOL StoredCovers(const WCHAR *path, const WCHAR *name, DWORD resources)
{
    HKEY key;
    DWORD stored = 0, type = REG_NONE, size = sizeof(stored);
    LSTATUS error = RegOpenKeyExW(HKEY_CURRENT_USER, path, 0, KEY_QUERY_VALUE, &key);
    if (error == ERROR_SUCCESS)
    {
        error = RegQueryValueExW(key, name, NULL, &type, (BYTE *)&stored, &size);
        RegCloseKey(key);
    }
    return error == ERROR_SUCCESS && type == REG_DWORD && size == sizeof(stored) && !(resources & ~stored);
}

static BOOL Store(const WCHAR *path, const WCHAR *name, DWORD resources)
{
    HKEY key;
    LSTATUS error = RegCreateKeyExW(HKEY_CURRENT_USER, path, 0, NULL, 0, KEY_SET_VALUE, NULL, &key, NULL);
    if (error == ERROR_SUCCESS)
    {
        error = RegSetValueExW(key, name, 0, REG_DWORD, (const BYTE *)&resources, sizeof(resources));
        RegCloseKey(key);
    }
    return error == ERROR_SUCCESS;
}

BOOL RdpClientFileTrusted(const char *host, DWORD resources)
{
    WCHAR *name;
    BOOL trusted;
    assert(host);
    name = RdpClientWide(host);
    if (!name)
        return FALSE;
    trusted = StoredCovers(PUBLISHER_KEY, name, resources);
    free(name);
    return trusted;
}

BOOL RdpClientTrustFile(const char *host, DWORD resources)
{
    WCHAR *name;
    BOOL stored;
    assert(host);
    name = RdpClientWide(host);
    if (!name)
        return FALSE;
    stored = Store(PUBLISHER_KEY, name, resources);
    free(name);
    return stored;
}

static BOOL BypassName(PCCERT_CONTEXT signer, WCHAR *name, size_t count)
{
    BYTE hash[THUMBPRINT_SIZE];
    DWORD size = sizeof(hash);
    size_t i;
    assert(signer);
    assert(count >= THUMBPRINT_SIZE * 2 + 3);
    if (!CertGetCertificateContextProperty(signer, CERT_SHA1_HASH_PROP_ID, hash, &size) || size != sizeof(hash))
        return FALSE;
    for (i = 0; i < sizeof(hash); ++i)
        _snwprintf(name + i * 2, 3, L"%02X", hash[i]);
    wcscpy(name + sizeof(hash) * 2, L"00");
    return TRUE;
}

BOOL RdpClientPublisherTrusted(PCCERT_CONTEXT signer, DWORD resources)
{
    WCHAR name[THUMBPRINT_SIZE * 2 + 3];
    return BypassName(signer, name, ARRAYSIZE(name)) && StoredCovers(BYPASS_KEY, name, resources);
}

BOOL RdpClientTrustPublisher(PCCERT_CONTEXT signer, DWORD resources)
{
    WCHAR name[THUMBPRINT_SIZE * 2 + 3];
    return BypassName(signer, name, ARRAYSIZE(name)) && Store(BYPASS_KEY, name, resources);
}

static RECT ChildRect(HWND window, int id)
{
    RECT rect;
    GetWindowRect(GetDlgItem(window, id), &rect);
    MapWindowPoints(NULL, window, (POINT *)&rect, 2);
    return rect;
}

static void MoveChild(HWND window, int id, int x, int y)
{
    SetWindowPos(GetDlgItem(window, id), NULL, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

static void Grow(HWND window, int delta)
{
    RECT rect;
    GetWindowRect(window, &rect);
    SetWindowPos(window, NULL, 0, 0, rect.right - rect.left, rect.bottom - rect.top + delta,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

static void Show(HWND window, int id, BOOL show)
{
    ShowWindow(GetDlgItem(window, id), show ? SW_SHOW : SW_HIDE);
    EnableWindow(GetDlgItem(window, id), show);
}

static void SetIcon(HWND window, int id, HICON icon)
{
    if (icon)
        SendDlgItemMessageW(window, id, STM_SETICON, (WPARAM)icon, 0);
}

static void LayoutResources(HWND window, PUBLISHER_PROMPT *prompt)
{
    const RECT first = ChildRect(window, IDC_PUB_DRIVES);
    const RECT second = ChildRect(window, IDC_PUB_PORTS);
    const int pitch = ChildRect(window, IDC_PUB_CLIPBOARD).top - first.top;
    const int rows = (ARRAYSIZE(Resources) + PUBLISHER_COLUMNS - 1) / PUBLISHER_COLUMNS;
    const int bottom = first.top + rows * pitch;
    HWND child;
    RECT rect;
    int used = 0, unused;
    size_t i;
    assert(pitch > 0);
    assert(second.left > first.left);
    for (i = 0; i < ARRAYSIZE(Resources); ++i)
    {
        if (!(prompt->Resources & Resources[i].Resource))
            continue;
        MoveChild(window, Resources[i].Id, used % PUBLISHER_COLUMNS ? second.left : first.left,
                  first.top + used / PUBLISHER_COLUMNS * pitch);
        CheckDlgButton(window, Resources[i].Id, BST_CHECKED);
        used++;
    }
    unused = rows - (used + PUBLISHER_COLUMNS - 1) / PUBLISHER_COLUMNS;
    assert(unused >= 0 && unused <= rows);
    if (!unused)
        return;
    for (child = GetWindow(window, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT))
    {
        GetWindowRect(child, &rect);
        MapWindowPoints(NULL, window, (POINT *)&rect, 2);
        if (rect.top >= bottom)
            SetWindowPos(child, NULL, rect.left, rect.top - unused * pitch, 0, 0,
                         SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    Grow(window, -unused * pitch);
}

static void ShowDetails(HWND window, PUBLISHER_PROMPT *prompt, BOOL expanded)
{
    WCHAR text[64];
    const int delta = expanded ? prompt->Delta : -prompt->Delta;
    RECT rect;
    size_t i;
    assert(prompt->Delta > 0);
    assert(prompt->Expanded != expanded);
    prompt->Expanded = expanded;
    for (i = 0; i < ARRAYSIZE(Details); ++i)
        ShowWindow(GetDlgItem(window, Details[i]), expanded ? SW_SHOW : SW_HIDE);
    for (i = 0; i < ARRAYSIZE(Resources); ++i)
        Show(window, Resources[i].Id, expanded && (prompt->Resources & Resources[i].Resource));
    for (i = 0; i < ARRAYSIZE(Footer); ++i)
    {
        rect = ChildRect(window, Footer[i]);
        MoveChild(window, Footer[i], rect.left, rect.top + delta);
    }
    Grow(window, delta);
    if (LoadStringW(prompt->Instance, expanded ? IDS_PUB_HIDE : IDS_PUB_SHOW, text, ARRAYSIZE(text)))
    {
        TBBUTTONINFOW info = { sizeof(info), TBIF_TEXT | TBIF_IMAGE };
        info.iImage = ImageList_GetImageCount(prompt->Chevrons) == 2 ? expanded : I_IMAGENONE;
        info.pszText = text;
        SendDlgItemMessageW(window, IDC_PUB_DETAILS, TB_SETBUTTONINFOW, IDC_PUB_DETAILS, (LPARAM)&info);
    }
    InvalidateRect(window, NULL, TRUE);
}

static void InitDetails(HWND window, PUBLISHER_PROMPT *prompt, int size)
{
    static const LPCWSTR Chevrons[] = { L"chevron_circle_down_16_regular", L"chevron_circle_up_16_regular" };
    HWND details = GetDlgItem(window, IDC_PUB_DETAILS);
    TBBUTTON button = { 0 };
    size_t i;
    assert(details);
    assert(!prompt->Chevrons);
    prompt->Chevrons = ImageList_Create(size, size, ILC_COLOR32, ARRAYSIZE(Chevrons), 0);
    for (i = 0; prompt->Chevrons && i < ARRAYSIZE(Chevrons); ++i)
    {
        HICON icon = RdpClientGlyph(Chevrons[i], size);
        if (!icon)
            break;
        ImageList_AddIcon(prompt->Chevrons, icon);
        DestroyIcon(icon);
    }
    SendMessageW(details, TB_BUTTONSTRUCTSIZE, sizeof(button), 0);
    SendMessageW(details, TB_SETIMAGELIST, 0, (LPARAM)prompt->Chevrons);
    button.iBitmap = I_IMAGENONE;
    button.idCommand = IDC_PUB_DETAILS;
    button.fsState = TBSTATE_ENABLED;
    button.fsStyle = BTNS_BUTTON | BTNS_AUTOSIZE | BTNS_SHOWTEXT;
    button.iString = -1;
    SendMessageW(details, TB_ADDBUTTONSW, 1, (LPARAM)&button);
}

static void InitSigner(HWND window, PUBLISHER_PROMPT *prompt)
{
    static const struct
    {
        int Control;
        UINT Text;
    } Texts[] = {
        { IDC_PUB_HEADER, IDS_PUB_SIGNED_HEADER },
        { IDC_PUB_TEXT, IDS_PUB_SIGNED_TEXT },
        { IDC_PUB_REMEMBER, IDS_PUB_SIGNED_REMEMBER },
    };
    WCHAR text[512], name[256], link[ARRAYSIZE(name) + 8];
    size_t i;
    assert(prompt->Signer);
    for (i = 0; i < ARRAYSIZE(Texts); ++i)
    {
        if (LoadStringW(prompt->Instance, Texts[i].Text, text, ARRAYSIZE(text)))
            SetDlgItemTextW(window, Texts[i].Control, text);
    }
    if (!CertGetNameStringW(prompt->Signer, CERT_NAME_SIMPLE_DISPLAY_TYPE, 0, NULL, name, ARRAYSIZE(name)))
        name[0] = L'\0';
    _snwprintf(link, ARRAYSIZE(link), L"<a>%ls</a>", name);
    link[ARRAYSIZE(link) - 1] = L'\0';
    SetDlgItemTextW(window, IDC_PUB_PUBLISHER_LINK, link);
    Show(window, IDC_PUB_PUBLISHER, FALSE);
    Show(window, IDC_PUB_PUBLISHER_LINK, TRUE);
}

static void InitPrompt(HWND window, PUBLISHER_PROMPT *prompt)
{
    RECT before, after;
    HDC dc = GetDC(window);
    int dpi = dc ? GetDeviceCaps(dc, LOGPIXELSY) : USER_DEFAULT_SCREEN_DPI;
    int size = MulDiv(32, dpi, USER_DEFAULT_SCREEN_DPI);
    WCHAR *host = RdpClientWide(prompt->Host);
    HICON icon = LoadIconW(prompt->Instance, MAKEINTRESOURCEW(IDI_RDPCLIENT));
    if (dc)
        ReleaseDC(window, dc);
    if (icon)
    {
        SendMessageW(window, WM_SETICON, ICON_BIG, (LPARAM)icon);
        SendMessageW(window, WM_SETICON, ICON_SMALL, (LPARAM)icon);
    }
    prompt->Icons[0] = prompt->Signer ? RdpClientGlyphColor(L"shield_20_filled", size, RGB(0xFF, 0xFF, 0xFF))
                                      : RdpClientGlyph(L"shield_error_24_regular", size);
    prompt->Icons[1] = (HICON)LoadImageW(prompt->Instance, MAKEINTRESOURCEW(IDI_RDPCLIENT), IMAGE_ICON, size, size, 0);
    SetIcon(window, IDC_PUB_BANNER, prompt->Icons[0]);
    SetIcon(window, IDC_PUB_ICON, prompt->Icons[1]);
    InitDetails(window, prompt, MulDiv(16, dpi, USER_DEFAULT_SCREEN_DPI));
    if (host)
        SetDlgItemTextW(window, IDC_PUB_HOST, host);
    free(host);
    if (prompt->Signer)
        InitSigner(window, prompt);
    GetWindowRect(window, &before);
    LayoutResources(window, prompt);
    prompt->Delta = ChildRect(window, IDC_PUB_DETAILS).top - ChildRect(window, IDC_PUB_TOP_LINE).top;
    prompt->Expanded = TRUE;
    ShowDetails(window, prompt, FALSE);
    if (!prompt->Resources)
        Show(window, IDC_PUB_DETAILS, FALSE);
    GetWindowRect(window, &after);
    assert(after.bottom - after.top <= before.bottom - before.top);
    SetWindowPos(window, NULL, after.left, after.top + (before.bottom - before.top - (after.bottom - after.top)) / 2, 0, 0,
                 SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    SendMessageW(window, WM_NEXTDLGCTL, (WPARAM)GetDlgItem(window, IDCANCEL), TRUE);
}

static void Accept(HWND window, PUBLISHER_PROMPT *prompt)
{
    size_t i;
    for (i = 0; i < ARRAYSIZE(Resources); ++i)
    {
        if (IsDlgButtonChecked(window, Resources[i].Id) != BST_CHECKED)
            prompt->Resources &= ~Resources[i].Resource;
    }
    prompt->Remember = IsDlgButtonChecked(window, IDC_PUB_REMEMBER) == BST_CHECKED;
    EndDialog(window, IDOK);
}

static INT_PTR CALLBACK PromptProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    PUBLISHER_PROMPT *prompt = (PUBLISHER_PROMPT *)GetWindowLongPtrW(window, DWLP_USER);
    int id;
    switch (message)
    {
    case WM_INITDIALOG:
        prompt = (PUBLISHER_PROMPT *)lParam;
        assert(prompt);
        SetWindowLongPtrW(window, DWLP_USER, (LONG_PTR)prompt);
        InitPrompt(window, prompt);
        return FALSE;
    case WM_PAINT:
        if (prompt && prompt->Signer)
            RdpClientPaintBanner(window, IDC_PUB_BANNER, PUBLISHER_BANNER_HEIGHT, RDPCLIENT_BANNER_TRUSTED_LEFT,
                                 RDPCLIENT_BANNER_TRUSTED_RIGHT);
        else
            RdpClientPaintBanner(window, IDC_PUB_BANNER, PUBLISHER_BANNER_HEIGHT, RDPCLIENT_BANNER_WARNING_LEFT,
                                 RDPCLIENT_BANNER_WARNING_RIGHT);
        return TRUE;
    case WM_CTLCOLORSTATIC:
        id = GetDlgCtrlID((HWND)lParam);
        if (id != IDC_PUB_BANNER && id != IDC_PUB_HEADER)
            return FALSE;
        SetBkMode((HDC)wParam, TRANSPARENT);
        SetTextColor((HDC)wParam, prompt && prompt->Signer ? RGB(0xFF, 0xFF, 0xFF) : RGB(0, 0, 0));
        return (INT_PTR)GetStockObject(NULL_BRUSH);
    case WM_NOTIFY:
        if (prompt && prompt->Signer && ((NMHDR *)lParam)->idFrom == IDC_PUB_PUBLISHER_LINK &&
            (((NMHDR *)lParam)->code == NM_CLICK || ((NMHDR *)lParam)->code == NM_RETURN))
        {
            CryptUIDlgViewContext(CERT_STORE_CERTIFICATE_CONTEXT, (void *)prompt->Signer, window, NULL, 0, NULL);
            return TRUE;
        }
        break;
    case WM_COMMAND:
        if (!prompt)
            break;
        switch (LOWORD(wParam))
        {
        case IDC_PUB_DETAILS:
            ShowDetails(window, prompt, !prompt->Expanded);
            SendMessageW(window, WM_NEXTDLGCTL, (WPARAM)GetDlgItem(window, IDC_PUB_DETAILS), TRUE);
            return TRUE;
        case IDOK:
            Accept(window, prompt);
            return TRUE;
        case IDCANCEL:
            EndDialog(window, IDCANCEL);
            return TRUE;
        }
        break;
    }
    return FALSE;
}

BOOL RdpClientPublisherPrompt(HINSTANCE instance, HWND owner, const char *host, PCCERT_CONTEXT signer, DWORD *resources,
                              BOOL *remember)
{
    INITCOMMONCONTROLSEX controls = { sizeof(controls), ICC_LINK_CLASS | ICC_BAR_CLASSES };
    PUBLISHER_PROMPT prompt;
    INT_PTR result = -1;
    size_t i;
    assert(host);
    assert(resources);
    assert(remember);
    ZeroMemory(&prompt, sizeof(prompt));
    prompt.Instance = instance;
    prompt.Host = host;
    prompt.Signer = signer;
    prompt.Resources = *resources;
    InitCommonControlsEx(&controls);
    if (RdpClientGlyphsStart())
    {
        result = DialogBoxParamW(instance, MAKEINTRESOURCEW(IDD_PUBLISHER), owner, PromptProc, (LPARAM)&prompt);
        for (i = 0; i < ARRAYSIZE(prompt.Icons); ++i)
        {
            if (prompt.Icons[i])
                DestroyIcon(prompt.Icons[i]);
        }
        if (prompt.Chevrons)
            ImageList_Destroy(prompt.Chevrons);
        RdpClientGlyphsStop();
    }
    if (result != IDOK)
        return FALSE;
    assert(!(prompt.Resources & ~*resources));
    *resources = prompt.Resources;
    *remember = prompt.Remember;
    return TRUE;
}

static BOOL DropChannel(rdpSettings *settings, const char *name)
{
    return !freerdp_dynamic_channel_collection_find(settings, name) ||
           freerdp_dynamic_channel_collection_del(settings, name);
}

BOOL RdpClientDropResources(rdpSettings *settings, DWORD resources)
{
    assert(settings);
    if ((resources & RDPCLIENT_RESOURCE_DRIVES) &&
        (!freerdp_settings_set_bool(settings, FreeRDP_RedirectDrives, FALSE) ||
         !freerdp_settings_set_string(settings, FreeRDP_DrivesToRedirect, NULL) ||
         !RdpClientDropDevices(settings, RDPDR_DTYP_FILESYSTEM)))
        return FALSE;
    if ((resources & RDPCLIENT_RESOURCE_PORTS) &&
        (!freerdp_settings_set_bool(settings, FreeRDP_RedirectSerialPorts, FALSE) ||
         !freerdp_settings_set_bool(settings, FreeRDP_RedirectParallelPorts, FALSE) ||
         !RdpClientDropDevices(settings, RDPDR_DTYP_SERIAL) || !RdpClientDropDevices(settings, RDPDR_DTYP_PARALLEL)))
        return FALSE;
    if ((resources & RDPCLIENT_RESOURCE_CLIPBOARD) &&
        !freerdp_settings_set_bool(settings, FreeRDP_RedirectClipboard, FALSE))
        return FALSE;
    if ((resources & RDPCLIENT_RESOURCE_PRINTERS) &&
        (!freerdp_settings_set_bool(settings, FreeRDP_RedirectPrinters, FALSE) ||
         !RdpClientDropDevices(settings, RDPDR_DTYP_PRINT)))
        return FALSE;
    if ((resources & RDPCLIENT_RESOURCE_MICROPHONE) &&
        (!freerdp_settings_set_bool(settings, FreeRDP_AudioCapture, FALSE) ||
         !DropChannel(settings, AUDIN_CHANNEL_NAME)))
        return FALSE;
    if ((resources & RDPCLIENT_RESOURCE_SMARTCARDS) &&
        (!freerdp_settings_set_bool(settings, FreeRDP_RedirectSmartCards, FALSE) ||
         !RdpClientDropDevices(settings, RDPDR_DTYP_SMARTCARD)))
        return FALSE;
    if ((resources & RDPCLIENT_RESOURCE_WEBAUTHN) &&
        (!freerdp_settings_set_bool(settings, FreeRDP_RedirectWebAuthN, FALSE) ||
         !DropChannel(settings, RDPEWA_CHANNEL_NAME)))
        return FALSE;
    if ((resources & RDPCLIENT_RESOURCE_CAMERAS) && !DropChannel(settings, RDPECAM_DVC_CHANNEL_NAME))
        return FALSE;
    return !(resources & RDPCLIENT_RESOURCE_LOCATION) || DropChannel(settings, LOCATION_CHANNEL_NAME);
}

RDPCLIENT_SIGNATURE RdpClientReadSignature(const WCHAR *path, PCCERT_CONTEXT *signer)
{
    RDPCLIENT_SIGNATURE result = RdpClientUnsigned;
    LARGE_INTEGER size;
    DWORD read = 0;
    BYTE *data = NULL;
    HANDLE handle;
    assert(path);
    assert(signer);
    *signer = NULL;
    handle = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (handle == INVALID_HANDLE_VALUE)
        return RdpClientUnsigned;
    if (GetFileSizeEx(handle, &size) && size.QuadPart >= 0 && size.QuadPart <= MAXDWORD)
    {
        data = malloc(size.QuadPart ? (size_t)size.QuadPart : 1);
        if (data && ReadFile(handle, data, (DWORD)size.QuadPart, &read, NULL) && read == (DWORD)size.QuadPart)
            result = RdpClientFileSignature(data, read, NULL, NULL, signer);
    }
    CloseHandle(handle);
    free(data);
    return result;
}

void RdpClientShowCorrupt(HINSTANCE instance, HWND owner)
{
    WCHAR text[256], title[256];
    if (!LoadStringW(instance, IDS_PUB_CORRUPT, text, ARRAYSIZE(text)) ||
        !LoadStringW(instance, IDS_TITLE, title, ARRAYSIZE(title)))
        return;
    MessageBoxW(owner, text, title, MB_OK | MB_ICONERROR);
}

BOOL RdpClientCheckLegacyPublisher(HINSTANCE instance, rdpSettings *settings, const rdpFile *file,
                                   PCCERT_CONTEXT signer)
{
    const char *host;
    DWORD asked, allowed;
    BOOL remember = FALSE;
    assert(settings);
    assert(file);
    host = freerdp_settings_get_string(settings, FreeRDP_ServerHostname);
    if (!host)
        return FALSE;
    asked = RdpClientFileResources(file) & RDPCLIENT_RESOURCE_LEGACY;
    if (signer ? RdpClientPublisherTrusted(signer, asked) : RdpClientFileTrusted(host, asked))
        return TRUE;
    allowed = asked;
    if (!RdpClientPublisherPrompt(instance, NULL, host, signer, &allowed, &remember))
        return FALSE;
    assert(!(allowed & ~asked));
    if (remember)
    {
        if (signer)
            RdpClientTrustPublisher(signer, allowed);
        else
            RdpClientTrustFile(host, allowed);
    }
    return RdpClientDropResources(settings, asked & ~allowed);
}
