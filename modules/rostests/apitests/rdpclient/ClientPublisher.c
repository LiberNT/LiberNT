/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the warning the Remote Desktop client shows for a connection file from an unknown publisher
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <freerdp/client.h>
#include <freerdp/settings.h>
#include <freerdp/channels/location.h>
#include <wf_client.h>
#include <commctrl.h>
#include "banner.h"
#include "client.h"
#include "publisher.h"
#include "resource.h"
#include "store.h"

#define TEST_HOST "rdpclient-test.invalid"
#define TEST_VALUE L"rdpclient-test.invalid"
#define DEVICES_KEY L"Software\\Microsoft\\Terminal Server Client\\LocalDevices"
#define BYPASS_KEY L"Software\\Microsoft\\Terminal Server Client\\PublisherBypassList"
#define SIGNER_VALUE L"453006936D8BEA94B20F33810FFCC724E543B65900"
#define HEAD "full address:s:192.168.0.50:13390\r\nusername:s:rdpnla\r\n"
#define NONE                                                                                                           \
    "redirectclipboard:i:0\r\nredirectprinters:i:0\r\nredirectsmartcards:i:0\r\nredirectwebauthn:i:0\r\n"
#define ALL                                                                                                            \
    "redirectclipboard:i:1\r\nredirectprinters:i:1\r\ndrivestoredirect:s:*\r\nredirectcomports:i:1\r\n"                \
    "redirectsmartcards:i:1\r\ndevicestoredirect:s:*\r\naudiocapturemode:i:1\r\nredirectlocation:i:1\r\n"              \
    "redirectwebauthn:i:1\r\nredirectposdevices:i:1\r\ncamerastoredirect:s:*\r\nusbdevicestoredirect:s:*\r\n"

typedef enum ACTION
{
    ActionCancel,
    ActionConnect,
    ActionChoose
} ACTION;

typedef struct SEEN
{
    LONG Shown;
    WCHAR Host[128];
    WCHAR Header[128];
    WCHAR Remember[128];
    WCHAR Link[128];
    BOOL PublisherVisible;
    int FirstFocus;
    LRESULT FirstDefault;
    POINT Center;
    POINT AreaCenter;
    int AreaHeight;
    int ExpandedFocus;
    BOOL DetailsVisible;
    WCHAR DetailsClass[32];
    LRESULT DetailsButtons;
    int Fonts;
    int OtherFonts;
    WCHAR OtherFace[LF_FACESIZE];
    LONG OtherHeight;
    BOOL Captured;
    COLORREF IconCorner;
    COLORREF BesideIcon;
    BOOL LinkVisible;
    WCHAR Collapsed[64];
    WCHAR Expanded[64];
    BOOL CollapsedVisible[7];
    BOOL Visible[7];
    BOOL Checked[7];
    POINT Position[7];
    int CollapsedHeight;
    int ExpandedHeight;
    int HiddenHeight;
} SEEN;

static const int Boxes[] = { IDC_PUB_DRIVES,  IDC_PUB_PORTS,      IDC_PUB_CLIPBOARD, IDC_PUB_DEVICES,
                             IDC_PUB_PRINTERS, IDC_PUB_MICROPHONE, IDC_PUB_LOCATION };

extern const char RdpClientTestSigner[];

static ACTION Action;
static SEEN Seen;
static HHOOK Hook;


static BOOL Visible(HWND window, int id)
{
    return (GetWindowLongW(GetDlgItem(window, id), GWL_STYLE) & WS_VISIBLE) != 0;
}

static int Height(HWND window)
{
    RECT rect;
    GetWindowRect(window, &rect);
    return rect.bottom - rect.top;
}

static void Click(HWND window, int id)
{
    SendMessageW(window, WM_COMMAND, MAKEWPARAM(id, BN_CLICKED), (LPARAM)GetDlgItem(window, id));
}

static void DetailsText(HWND window, WCHAR *text, size_t count)
{
    HWND details = GetDlgItem(window, IDC_PUB_DETAILS);
    LRESULT length = SendMessageW(details, TB_GETBUTTONTEXTW, IDC_PUB_DETAILS, 0);
    text[0] = L'\0';
    if (length > 0 && (size_t)length < count)
        SendMessageW(details, TB_GETBUTTONTEXTW, IDC_PUB_DETAILS, (LPARAM)text);
}

static void RecordFonts(HWND window)
{
    NONCLIENTMETRICSW metrics = { sizeof(metrics) };
    HWND child;
    ok(SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0),
       "SystemParametersInfo failed: %lu\n", GetLastError());
    for (child = GetWindow(window, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT))
    {
        HFONT font = (HFONT)SendMessageW(child, WM_GETFONT, 0, 0);
        LOGFONTW logFont;
        if (!font || !GetObjectW(font, sizeof(logFont), &logFont))
            continue;
        Seen.Fonts++;
        if (!_wcsicmp(logFont.lfFaceName, metrics.lfMessageFont.lfFaceName) &&
            logFont.lfHeight == metrics.lfMessageFont.lfHeight)
            continue;
        if (!Seen.OtherFonts++)
        {
            wcscpy(Seen.OtherFace, logFont.lfFaceName);
            Seen.OtherHeight = logFont.lfHeight;
        }
    }
}

static void Record(HWND window)
{
    RECT rect;
    size_t i;
    GetClassNameW(GetDlgItem(window, IDC_PUB_DETAILS), Seen.DetailsClass, ARRAYSIZE(Seen.DetailsClass));
    Seen.DetailsButtons = SendDlgItemMessageW(window, IDC_PUB_DETAILS, TB_BUTTONCOUNT, 0, 0);
    RecordFonts(window);
    GetDlgItemTextW(window, IDC_PUB_HOST, Seen.Host, ARRAYSIZE(Seen.Host));
    GetDlgItemTextW(window, IDC_PUB_HEADER, Seen.Header, ARRAYSIZE(Seen.Header));
    GetDlgItemTextW(window, IDC_PUB_REMEMBER, Seen.Remember, ARRAYSIZE(Seen.Remember));
    GetDlgItemTextW(window, IDC_PUB_PUBLISHER_LINK, Seen.Link, ARRAYSIZE(Seen.Link));
    Seen.PublisherVisible = Visible(window, IDC_PUB_PUBLISHER);
    Seen.LinkVisible = Visible(window, IDC_PUB_PUBLISHER_LINK);
    DetailsText(window, Seen.Collapsed, ARRAYSIZE(Seen.Collapsed));
    Seen.CollapsedHeight = Height(window);
    for (i = 0; i < ARRAYSIZE(Boxes); ++i)
        Seen.CollapsedVisible[i] = Visible(window, Boxes[i]);
    Click(window, IDC_PUB_DETAILS);
    Seen.ExpandedFocus = GetDlgCtrlID(GetFocus());
    DetailsText(window, Seen.Expanded, ARRAYSIZE(Seen.Expanded));
    Seen.ExpandedHeight = Height(window);
    for (i = 0; i < ARRAYSIZE(Boxes); ++i)
    {
        Seen.Visible[i] = Visible(window, Boxes[i]);
        Seen.Checked[i] = IsDlgButtonChecked(window, Boxes[i]) == BST_CHECKED;
        GetWindowRect(GetDlgItem(window, Boxes[i]), &rect);
        MapWindowPoints(NULL, window, (POINT *)&rect, 2);
        Seen.Position[i].x = rect.left;
        Seen.Position[i].y = rect.top;
    }
    Click(window, IDC_PUB_DETAILS);
    Seen.HiddenHeight = Height(window);
}

static void RecordPlacement(HWND window)
{
    RECT rect, area;
    GetWindowRect(window, &rect);
    ok(SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0), "SystemParametersInfo failed: %lu\n", GetLastError());
    Seen.Center.x = (rect.left + rect.right) / 2;
    Seen.Center.y = (rect.top + rect.bottom) / 2;
    Seen.AreaCenter.x = (area.left + area.right) / 2;
    Seen.AreaCenter.y = (area.top + area.bottom) / 2;
    Seen.AreaHeight = area.bottom - area.top;
    Seen.FirstFocus = GetDlgCtrlID(GetFocus());
    Seen.FirstDefault = SendMessageW(window, DM_GETDEFID, 0, 0);
    Seen.DetailsVisible = Visible(window, IDC_PUB_DETAILS);
}

static void Act(HWND window)
{
    if (!Seen.Captured)
    {
        BannerPixels(window, IDC_PUB_BANNER, &Seen.IconCorner, &Seen.BesideIcon);
        RecordPlacement(window);
        Record(window);
    }
    Seen.Captured = TRUE;
    switch (Action)
    {
    case ActionChoose:
        CheckDlgButton(window, IDC_PUB_DRIVES, BST_UNCHECKED);
        CheckDlgButton(window, IDC_PUB_REMEMBER, BST_CHECKED);
        PostMessageW(window, WM_COMMAND, IDOK, 0);
        break;
    case ActionConnect:
        PostMessageW(window, WM_COMMAND, IDOK, 0);
        break;
    default:
        PostMessageW(window, WM_COMMAND, IDCANCEL, 0);
        break;
    }
}

static LRESULT CALLBACK CbtProc(int code, WPARAM wParam, LPARAM lParam)
{
    HWND window = (HWND)wParam;
    if (code == HCBT_ACTIVATE && GetDlgItem(window, IDC_PUB_REMEMBER) && GetDlgItem(window, IDC_PUB_DETAILS))
    {
        Seen.Shown++;
        BannerAfterPaint(window, Act);
    }
    return CallNextHookEx(Hook, code, wParam, lParam);
}

static PCCERT_CONTEXT Signer(void)
{
    BYTE certificate[1024];
    DWORD size = sizeof(certificate);
    if (!CryptStringToBinaryA(RdpClientTestSigner, 0, CRYPT_STRING_BASE64, certificate, &size, NULL, NULL))
        return NULL;
    return CertCreateCertificateContext(X509_ASN_ENCODING, certificate, size);
}

static void ForgetSigner(void)
{
    LSTATUS error = RegDeleteKeyValueW(HKEY_CURRENT_USER, BYPASS_KEY, SIGNER_VALUE);
    ok(error == ERROR_SUCCESS || error == ERROR_FILE_NOT_FOUND, "RegDeleteKeyValue failed %ld\n", error);
}

static LSTATUS StoredSigner(DWORD *value, DWORD *type)
{
    DWORD size = sizeof(*value);
    HKEY key;
    LSTATUS error = RegOpenKeyExW(HKEY_CURRENT_USER, BYPASS_KEY, 0, KEY_QUERY_VALUE, &key);
    if (error != ERROR_SUCCESS)
        return error;
    error = RegQueryValueExW(key, SIGNER_VALUE, NULL, type, (BYTE *)value, &size);
    RegCloseKey(key);
    return error;
}

static void Expect(ACTION action)
{
    Action = action;
    ZeroMemory(&Seen, sizeof(Seen));
}

static void ExpectString(const WCHAR *text, UINT id)
{
    WCHAR expected[256];
    ok(LoadStringW(GetModuleHandleW(NULL), id, expected, ARRAYSIZE(expected)) > 0, "String %u is missing\n", id);
    ok(!wcscmp(text, expected), "The dialog shows %ls, not %ls\n", text, expected);
}

static void Forget(void)
{
    LSTATUS error = RegDeleteKeyValueW(HKEY_CURRENT_USER, DEVICES_KEY, TEST_VALUE);
    ok(error == ERROR_SUCCESS || error == ERROR_FILE_NOT_FOUND, "RegDeleteKeyValue failed %ld\n", error);
}

static LSTATUS Stored(DWORD *value, DWORD *type)
{
    DWORD size = sizeof(*value);
    HKEY key;
    LSTATUS error = RegOpenKeyExW(HKEY_CURRENT_USER, DEVICES_KEY, 0, KEY_QUERY_VALUE, &key);
    if (error != ERROR_SUCCESS)
        return error;
    error = RegQueryValueExW(key, TEST_VALUE, NULL, type, (BYTE *)value, &size);
    RegCloseKey(key);
    return error;
}

static rdpFile *ReadText(const char *text)
{
    WCHAR directory[MAX_PATH], path[MAX_PATH];
    rdpFile *file = NULL;
    DWORD written;
    HANDLE handle;
    if (!GetTempPathW(ARRAYSIZE(directory), directory) || !GetTempFileNameW(directory, L"rdp", 0, path))
        return NULL;
    handle = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (handle != INVALID_HANDLE_VALUE)
    {
        if (WriteFile(handle, text, (DWORD)strlen(text), &written, NULL) && written == strlen(text))
        {
            CloseHandle(handle);
            file = RdpClientReadFile(path);
        }
        else
            CloseHandle(handle);
    }
    DeleteFileW(path);
    return file;
}

static void TestMissingDrive(void)
{
    char text[sizeof(HEAD NONE) + 64];
    DWORD drives = GetLogicalDrives();
    rdpFile *file;
    int letter;
    for (letter = 'Z'; letter >= 'D' && (drives & (1UL << (letter - 'A'))); --letter)
        ;
    if (letter < 'D')
    {
        skip("Every drive letter is in use\n");
        return;
    }
    sprintf(text, HEAD NONE "drivestoredirect:s:%c:\\\r\n", letter);
    file = ReadText(text);
    ok(file != NULL, "The file could not be read\n");
    if (!file)
        return;
    ok(RdpClientFileResources(file) == 0, "Missing drive %c: asks for 0x%lx\n", letter, RdpClientFileResources(file));
    freerdp_client_rdp_file_free(file);
}

static void TestResources(void)
{
    static const struct
    {
        const char *Text;
        DWORD Resources;
    } Files[] = {
        { HEAD "redirectclipboard:i:1\r\nredirectprinters:i:1\r\ndrivestoredirect:s:*\r\n", 0x30045 },
        { HEAD "redirectclipboard:i:1\r\nredirectprinters:i:0\r\n", 0x30004 },
        { HEAD NONE "drivestoredirect:s:*\r\n", 0x1 },
        { HEAD NONE, 0x0 },
        { HEAD NONE "redirectcomports:i:1\r\n", 0x2 },
        { HEAD NONE "devicestoredirect:s:*\r\n", 0x20 },
        { HEAD NONE "audiocapturemode:i:1\r\n", 0x80 },
        { HEAD NONE "redirectlocation:i:1\r\n", 0x800 },
        { HEAD ALL, 0xf08e7 },
        { HEAD, 0x30044 },
        { HEAD NONE "redirectdrives:i:1\r\n", 0x1 },
        { HEAD "redirectclipboard:i:2\r\nredirectprinters:i:0\r\naudiocapturemode:i:2\r\n", 0x30084 },
        { HEAD "redirectclipboard:i:0\r\nredirectprinters:i:0\r\n", 0x30000 },
        { HEAD NONE "redirectsmartcards:i:1\r\n", 0x10000 },
        { HEAD NONE "redirectwebauthn:i:1\r\n", 0x20000 },
        { HEAD NONE "drivestoredirect:s:x\r\n", 0x0 },
        { HEAD NONE "drivestoredirect:s:x;C:\\\r\n", 0x1 },
        { HEAD NONE "drivestoredirect:s:C:\r\n", 0x1 },
        { HEAD NONE "drivestoredirect:s:c:\\Windows\r\n", 0x1 },
        { HEAD NONE "drivestoredirect:s:dynamicdrives\r\n", 0x1 },
        { HEAD NONE "redirectdrives:i:0\r\ndrivestoredirect:s:*\r\n", 0x1 },
        { HEAD NONE "devicestoredirect:s:x\r\n", 0x0 },
        { HEAD NONE "devicestoredirect:s:DynamicDevices\r\n", 0x20 },
        { HEAD NONE "devicestoredirect:s:dynamicdevices\r\n", 0x20 },
        { HEAD NONE "devicestoredirect:s:HTREE\\ROOT\\0\r\n", 0x0 },
        { HEAD NONE "camerastoredirect:s:x\r\n", 0x40000 },
        { HEAD NONE "redirectposdevices:i:1\r\n", 0x80000 },
        { HEAD NONE "usbdevicestoredirect:s:*\r\n", 0x0 },
    };
    size_t i;
    for (i = 0; i < ARRAYSIZE(Files); ++i)
    {
        rdpFile *file = ReadText(Files[i].Text);
        ok(file != NULL, "File %Iu could not be read\n", i);
        if (!file)
            continue;
        ok(RdpClientFileResources(file) == Files[i].Resources, "File %Iu asks for 0x%lx, not 0x%lx\n", i,
           RdpClientFileResources(file), Files[i].Resources);
        freerdp_client_rdp_file_free(file);
    }
    TestMissingDrive();
}

static void TestTrust(void)
{
    DWORD value = 0, type = REG_NONE;
    Forget();
    ok(!RdpClientFileTrusted(TEST_HOST, 0), "A computer without a value is trusted\n");
    ok(RdpClientTrustFile(TEST_HOST, 0x8e6), "RdpClientTrustFile failed\n");
    ok(Stored(&value, &type) == ERROR_SUCCESS, "The value was not stored\n");
    ok(type == REG_DWORD, "The value has type %lu\n", type);
    ok(value == 0x8e6, "The value is 0x%lx\n", value);
    ok(RdpClientFileTrusted(TEST_HOST, 0), "Nothing asked is not trusted\n");
    ok(RdpClientFileTrusted(TEST_HOST, 0x4), "The clipboard is not trusted\n");
    ok(RdpClientFileTrusted(TEST_HOST, 0x8e6), "The stored resources are not trusted\n");
    ok(!RdpClientFileTrusted(TEST_HOST, 0x1), "Drives are trusted\n");
    ok(!RdpClientFileTrusted(TEST_HOST, 0x8e7), "More than the stored resources are trusted\n");
    ok(!RdpClientFileTrusted("other." TEST_HOST, 0x4), "Another computer is trusted\n");
    Forget();
}

static void TestPrompt(void)
{
    SEEN all, three, ports, two;
    DWORD resources;
    BOOL remember;
    int pitch;
    HINSTANCE instance = GetModuleHandleW(NULL);

    Expect(ActionChoose);
    resources = 0x8e7;
    remember = FALSE;
    ok(RdpClientPublisherPrompt(instance, NULL, "192.0.2.1", NULL, &resources, &remember), "Connect returned FALSE\n");
    ok(Seen.Shown == 1, "The dialog was shown %ld times\n", Seen.Shown);
    ok(resources == 0x8e6, "Unticking drives left 0x%lx\n", resources);
    ok(remember, "The check box was not returned\n");
    all = Seen;
    ok(!wcscmp(all.Host, L"192.0.2.1"), "The remote computer is %ls\n", all.Host);
    ok(LOWORD(all.FirstDefault) == IDOK, "The default button is %u\n", LOWORD(all.FirstDefault));
    ok(all.FirstFocus == IDCANCEL, "The focus starts on %d\n", all.FirstFocus);
    ok(all.ExpandedFocus == IDC_PUB_DETAILS, "The details leave the focus on %d\n", all.ExpandedFocus);
    if (all.ExpandedHeight > all.AreaHeight)
        skip("The whole dialog is %d high, the screen has only %d\n", all.ExpandedHeight, all.AreaHeight);
    ok(abs(all.Center.x - all.AreaCenter.x) <= 1 &&
       (all.ExpandedHeight > all.AreaHeight || abs(all.Center.y - all.AreaCenter.y) <= 1),
       "The dialog is centred on %ld,%ld, not %ld,%ld\n", all.Center.x, all.Center.y, all.AreaCenter.x,
       all.AreaCenter.y);
    ExpectBanner(all.IconCorner, all.BesideIcon);
    ok(!wcscmp(all.DetailsClass, TOOLBARCLASSNAMEW), "The details control is a %ls\n", all.DetailsClass);
    ok(all.DetailsButtons == 1, "The details toolbar has %ld buttons\n", (long)all.DetailsButtons);
    ok(all.Fonts > 0, "No control has a font\n");
    ok(all.OtherFonts == 0, "%d of %d controls use %ls %ld, not the message font\n", all.OtherFonts, all.Fonts,
       all.OtherFace, all.OtherHeight);
    ExpectString(all.Collapsed, IDS_PUB_SHOW);
    ExpectString(all.Expanded, IDS_PUB_HIDE);
    ok(all.HiddenHeight == all.CollapsedHeight, "Hiding the details left %d, not %d pixels\n", all.HiddenHeight,
       all.CollapsedHeight);
    ok(all.ExpandedHeight > all.CollapsedHeight, "The details did not grow the dialog\n");
    for (size_t i = 0; i < ARRAYSIZE(Boxes); ++i)
    {
        ok(!all.CollapsedVisible[i], "Resource %Iu is shown without the details\n", i);
        ok(all.Visible[i] && all.Checked[i], "Resource %Iu is %d %d\n", i, all.Visible[i], all.Checked[i]);
    }
    pitch = all.Position[2].y - all.Position[0].y;
    ok(pitch > 0, "The rows are %d pixels apart\n", pitch);
    for (size_t i = 0; i < ARRAYSIZE(Boxes); ++i)
    {
        ok(all.Position[i].x == all.Position[i % 2].x, "Resource %Iu is at x %ld\n", i, all.Position[i].x);
        ok(all.Position[i].y == all.Position[0].y + (LONG)(i / 2) * pitch, "Resource %Iu is at y %ld\n", i,
           all.Position[i].y);
    }
    ok(all.Position[1].x > all.Position[0].x, "The columns are at %ld and %ld\n", all.Position[0].x,
       all.Position[1].x);

    Expect(ActionConnect);
    resources = 0x45;
    remember = TRUE;
    ok(RdpClientPublisherPrompt(instance, NULL, "192.0.2.1", NULL, &resources, &remember), "Connect returned FALSE\n");
    ok(resources == 0x45, "Connect changed the resources to 0x%lx\n", resources);
    ok(!remember, "The check box was returned without being ticked\n");
    three = Seen;
    ok(three.Visible[0] && three.Visible[2] && three.Visible[4], "Drives, clipboard and printers are %d %d %d\n",
       three.Visible[0], three.Visible[2], three.Visible[4]);
    ok(!three.Visible[1] && !three.Visible[3] && !three.Visible[5] && !three.Visible[6],
       "Resources that were not asked are shown\n");
    ok(three.Position[0].x == all.Position[0].x && three.Position[0].y == all.Position[0].y, "Drives moved\n");
    ok(three.Position[2].x == all.Position[1].x && three.Position[2].y == all.Position[0].y,
       "The clipboard is at %ld,%ld\n", three.Position[2].x, three.Position[2].y);
    ok(three.Position[4].x == all.Position[0].x && three.Position[4].y == all.Position[0].y + pitch,
       "Printers are at %ld,%ld\n", three.Position[4].x, three.Position[4].y);
    ok(three.ExpandedHeight == all.ExpandedHeight - 2 * pitch, "Two rows are %d pixels high, not %d\n",
       three.ExpandedHeight, all.ExpandedHeight - 2 * pitch);
    ok(three.CollapsedHeight == all.CollapsedHeight, "Without the details the dialog is %d, not %d pixels high\n",
       three.CollapsedHeight, all.CollapsedHeight);

    Expect(ActionCancel);
    resources = 0x2;
    ok(!RdpClientPublisherPrompt(instance, NULL, "192.0.2.1", NULL, &resources, &remember), "Cancel returned TRUE\n");
    ports = Seen;
    ok(ports.Visible[1] && ports.Position[1].x == all.Position[0].x && ports.Position[1].y == all.Position[0].y,
       "Ports are %d at %ld,%ld\n", ports.Visible[1], ports.Position[1].x, ports.Position[1].y);
    ok(ports.ExpandedHeight == all.ExpandedHeight - 3 * pitch, "One row is %d pixels high, not %d\n",
       ports.ExpandedHeight, all.ExpandedHeight - 3 * pitch);

    Expect(ActionCancel);
    resources = 0x84;
    ok(!RdpClientPublisherPrompt(instance, NULL, "192.0.2.1", NULL, &resources, &remember), "Cancel returned TRUE\n");
    two = Seen;
    ok(two.Position[2].x == all.Position[0].x && two.Position[2].y == all.Position[0].y,
       "The clipboard is at %ld,%ld\n", two.Position[2].x, two.Position[2].y);
    ok(two.Position[5].x == all.Position[1].x && two.Position[5].y == all.Position[0].y,
       "Audio recording is at %ld,%ld\n", two.Position[5].x, two.Position[5].y);
    ok(all.DetailsVisible && two.DetailsVisible, "The details are hidden with resources: %d %d\n", all.DetailsVisible,
       two.DetailsVisible);

    Expect(ActionCancel);
    resources = 0;
    ok(!RdpClientPublisherPrompt(instance, NULL, "192.0.2.1", NULL, &resources, &remember), "Cancel returned TRUE\n");
    ok(Seen.Shown == 1, "The dialog was shown %ld times without resources\n", Seen.Shown);
    ok(!Seen.DetailsVisible, "The details are shown without resources\n");
}

static rdpContext *NewContext(const rdpFile *file)
{
    RDP_CLIENT_ENTRY_POINTS entryPoints = { 0 };
    rdpContext *context;
    RdpClientEntry(&entryPoints);
    context = freerdp_client_context_new(&entryPoints);
    if (!context)
        return NULL;
    if (!RdpClientPrepareSettings(context->settings) || !RdpClientApplyFile(context->settings, file) ||
        !freerdp_settings_set_string(context->settings, FreeRDP_ServerHostname, TEST_HOST))
    {
        freerdp_client_context_free(context);
        return NULL;
    }
    return context;
}

static void TestCheck(void)
{
    HINSTANCE instance = GetModuleHandleW(NULL);
    rdpFile *all = ReadText(HEAD ALL);
    rdpFile *clipboard = ReadText(HEAD "redirectclipboard:i:1\r\nredirectprinters:i:0\r\n");
    rdpContext *context;
    DWORD value = 0, type = REG_NONE;
    const char *drives;
    ok(all && clipboard, "The files could not be read\n");
    if (!all || !clipboard)
        goto done;
    Forget();

    context = NewContext(all);
    ok(context != NULL, "The settings could not be made\n");
    if (context)
    {
        Expect(ActionChoose);
        ok(RdpClientCheckLegacyPublisher(instance, context->settings, all, NULL), "Connect returned FALSE\n");
        ok(Seen.Shown == 1, "The dialog was shown %ld times\n", Seen.Shown);
        ok(!wcscmp(Seen.Host, TEST_VALUE), "The remote computer is %ls\n", Seen.Host);
        ok(Stored(&value, &type) == ERROR_SUCCESS && type == REG_DWORD && value == 0x8e6,
           "The stored value is 0x%lx of type %lu\n", value, type);
        drives = freerdp_settings_get_string(context->settings, FreeRDP_DrivesToRedirect);
        ok(!freerdp_settings_get_bool(context->settings, FreeRDP_RedirectDrives) && (!drives || !drives[0]),
           "Drives are still redirected: %s\n", drives ? drives : "(null)");
        ok(freerdp_settings_get_bool(context->settings, FreeRDP_RedirectClipboard), "The clipboard was dropped\n");
        ok(freerdp_settings_get_bool(context->settings, FreeRDP_RedirectPrinters), "Printers were dropped\n");
        ok(freerdp_settings_get_bool(context->settings, FreeRDP_RedirectSerialPorts), "Ports were dropped\n");
        ok(freerdp_settings_get_bool(context->settings, FreeRDP_AudioCapture), "Audio recording was dropped\n");
        ok(freerdp_dynamic_channel_collection_find(context->settings, LOCATION_CHANNEL_NAME) != NULL,
           "The location was dropped\n");
        freerdp_client_context_free(context);
    }

    context = NewContext(clipboard);
    if (context)
    {
        Expect(ActionCancel);
        ok(RdpClientCheckLegacyPublisher(instance, context->settings, clipboard, NULL),
           "A stored computer was refused\n");
        ok(Seen.Shown == 0, "The dialog was shown %ld times for a stored computer\n", Seen.Shown);
        freerdp_client_context_free(context);
    }

    ok(RdpClientTrustFile(TEST_HOST, 0x4), "RdpClientTrustFile failed\n");
    context = NewContext(all);
    if (context)
    {
        Expect(ActionConnect);
        ok(RdpClientCheckLegacyPublisher(instance, context->settings, all, NULL), "Connect returned FALSE\n");
        ok(Seen.Shown == 1, "The dialog was shown %ld times for more resources\n", Seen.Shown);
        ok(Stored(&value, &type) == ERROR_SUCCESS && value == 0x4, "Connect without the check box stored 0x%lx\n",
           value);
        ok(freerdp_settings_get_bool(context->settings, FreeRDP_RedirectDrives) ||
               freerdp_settings_get_string(context->settings, FreeRDP_DrivesToRedirect),
           "Connect dropped the drives\n");
        freerdp_client_context_free(context);
    }

    context = NewContext(all);
    if (context)
    {
        Expect(ActionCancel);
        ok(!RdpClientCheckLegacyPublisher(instance, context->settings, all, NULL), "Cancel returned TRUE\n");
        ok(Seen.Shown == 1, "The dialog was shown %ld times\n", Seen.Shown);
        freerdp_client_context_free(context);
    }
    Forget();

done:
    freerdp_client_rdp_file_free(all);
    freerdp_client_rdp_file_free(clipboard);
}

static BOOL WriteText(const WCHAR *path, const char *text)
{
    DWORD written = 0;
    HANDLE handle = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    BOOL result;
    if (handle == INVALID_HANDLE_VALUE)
        return FALSE;
    result = WriteFile(handle, text, (DWORD)strlen(text), &written, NULL) && written == strlen(text);
    CloseHandle(handle);
    return result;
}

static void TestReadSignature(void)
{
    static const struct
    {
        const char *Text;
        RDPCLIENT_SIGNATURE Expected;
    } Files[] = {
        { HEAD "redirectdrives:i:1\r\n", RdpClientUnsigned },
        { HEAD "redirectdrives:i:1\r\nsignscope:s:Full Address\r\nsignature:s:AQABAAEAAAA=\r\n", RdpClientCorruptFile },
        { HEAD "signscope:s:Full Address\r\nsignature:s:AQABAAEAAAA=\r\n", RdpClientUnsigned },
    };
    WCHAR directory[MAX_PATH], path[MAX_PATH];
    PCCERT_CONTEXT signer;
    size_t i;
    ok(GetTempPathW(ARRAYSIZE(directory), directory) && GetTempFileNameW(directory, L"rdp", 0, path),
       "No temporary file: %lu\n", GetLastError());
    for (i = 0; i < ARRAYSIZE(Files); ++i)
    {
        ok(WriteText(path, Files[i].Text), "File %Iu could not be written\n", i);
        signer = (PCCERT_CONTEXT)1;
        ok(RdpClientReadSignature(path, &signer) == Files[i].Expected, "File %Iu is not %d\n", i, Files[i].Expected);
        ok(signer == NULL, "File %Iu has signer %p\n", i, signer);
    }
    DeleteFileW(path);
    wcscat(path, L".missing");
    signer = (PCCERT_CONTEXT)1;
    ok(RdpClientReadSignature(path, &signer) == RdpClientUnsigned && !signer, "A missing file is not unsigned\n");
}

static void TestPublisherTrust(PCCERT_CONTEXT signer)
{
    DWORD value = 0, type = REG_NONE;
    ForgetSigner();
    ok(!RdpClientPublisherTrusted(signer, 0), "A publisher without a value is trusted\n");
    ok(RdpClientTrustPublisher(signer, 0x44), "RdpClientTrustPublisher failed\n");
    ok(StoredSigner(&value, &type) == ERROR_SUCCESS, "The value %ls was not stored\n", SIGNER_VALUE);
    ok(type == REG_DWORD && value == 0x44, "The value is 0x%lx of type %lu\n", value, type);
    ok(RdpClientPublisherTrusted(signer, 0x4), "The clipboard is not trusted\n");
    ok(RdpClientPublisherTrusted(signer, 0x44), "The stored resources are not trusted\n");
    ok(!RdpClientPublisherTrusted(signer, 0x45), "More than the stored resources are trusted\n");
    ok(!RdpClientFileTrusted(TEST_HOST, 0x4), "The publisher value trusts a computer\n");
    ForgetSigner();
}

static void TestSignedPrompt(PCCERT_CONTEXT signer)
{
    HINSTANCE instance = GetModuleHandleW(NULL);
    rdpFile *file = ReadText(HEAD "redirectclipboard:i:1\r\nredirectprinters:i:1\r\ndrivestoredirect:s:*\r\n");
    DWORD resources = 0x45, value = 0, type = REG_NONE;
    BOOL remember = FALSE;
    WCHAR signedHeader[128];
    rdpContext *context;

    Expect(ActionCancel);
    ok(!RdpClientPublisherPrompt(instance, NULL, "192.0.2.1", NULL, &resources, &remember), "Cancel returned TRUE\n");
    ok(LoadStringW(instance, IDS_PUB_SIGNED_HEADER, signedHeader, ARRAYSIZE(signedHeader)) > 0, "No signed header\n");
    ok(Seen.Header[0] && wcscmp(Seen.Header, signedHeader), "The unsigned header is %ls\n", Seen.Header);
    ok(Seen.PublisherVisible && !Seen.LinkVisible, "Unsigned: publisher %d, link %d\n", Seen.PublisherVisible,
       Seen.LinkVisible);

    Expect(ActionCancel);
    ok(!RdpClientPublisherPrompt(instance, NULL, "192.0.2.1", signer, &resources, &remember), "Cancel returned TRUE\n");
    ExpectString(Seen.Header, IDS_PUB_SIGNED_HEADER);
    ExpectString(Seen.Remember, IDS_PUB_SIGNED_REMEMBER);
    ok(!Seen.PublisherVisible && Seen.LinkVisible, "Signed: publisher %d, link %d\n", Seen.PublisherVisible,
       Seen.LinkVisible);
    ok(!wcscmp(Seen.Link, L"<a>LiberNT RDP Sign Test</a>"), "The publisher is %ls\n", Seen.Link);
    ExpectBanner(Seen.IconCorner, Seen.BesideIcon);
    ok(Seen.Visible[0] && Seen.Visible[2] && Seen.Visible[4], "The signed dialog lists %d %d %d\n", Seen.Visible[0],
       Seen.Visible[2], Seen.Visible[4]);

    ok(file != NULL, "The file could not be read\n");
    if (!file)
        return;
    ForgetSigner();
    Forget();
    context = NewContext(file);
    if (context)
    {
        Expect(ActionChoose);
        ok(RdpClientCheckLegacyPublisher(instance, context->settings, file, signer), "Connect returned FALSE\n");
        ok(Seen.Shown == 1, "The dialog was shown %ld times\n", Seen.Shown);
        ok(StoredSigner(&value, &type) == ERROR_SUCCESS && type == REG_DWORD && value == 0x44,
           "The publisher value is 0x%lx of type %lu\n", value, type);
        ok(Stored(&value, &type) == ERROR_FILE_NOT_FOUND, "The computer was stored for a signed file\n");
        freerdp_client_context_free(context);
    }
    freerdp_client_rdp_file_free(file);

    file = ReadText(HEAD "redirectclipboard:i:1\r\nredirectprinters:i:0\r\n");
    context = file ? NewContext(file) : NULL;
    if (context)
    {
        Expect(ActionCancel);
        ok(RdpClientCheckLegacyPublisher(instance, context->settings, file, signer),
           "A stored publisher was refused\n");
        ok(Seen.Shown == 0, "The dialog was shown %ld times for a stored publisher\n", Seen.Shown);
        freerdp_client_context_free(context);
    }
    freerdp_client_rdp_file_free(file);

    file = ReadText(HEAD "redirectclipboard:i:1\r\nredirectprinters:i:0\r\n");
    context = file ? NewContext(file) : NULL;
    if (context)
    {
        Expect(ActionCancel);
        ok(!RdpClientCheckLegacyPublisher(instance, context->settings, file, NULL), "Cancel returned TRUE\n");
        ok(Seen.Shown == 1, "The publisher value let an unsigned file through\n");
        freerdp_client_context_free(context);
    }
    freerdp_client_rdp_file_free(file);
    ForgetSigner();
}

START_TEST(ClientPublisher)
{
    PCCERT_CONTEXT signer = Signer();
    ok(signer != NULL, "The test signer could not be decoded\n");
    TestResources();
    TestTrust();
    TestReadSignature();
    if (signer)
        TestPublisherTrust(signer);
    Hook = SetWindowsHookExW(WH_CBT, CbtProc, NULL, GetCurrentThreadId());
    ok(Hook != NULL, "SetWindowsHookEx failed: %lu\n", GetLastError());
    if (Hook && BannerHooksStart())
    {
        TestPrompt();
        TestCheck();
        if (signer)
            TestSignedPrompt(signer);
    }
    if (Hook)
        UnhookWindowsHookEx(Hook);
    BannerHooksStop();
    if (signer)
        CertFreeCertificateContext(signer);
}
