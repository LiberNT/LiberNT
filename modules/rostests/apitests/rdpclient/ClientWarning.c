/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the consent and the security warning the Remote Desktop client shows for a connection file
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <freerdp/client.h>
#include <freerdp/settings.h>
#include <wf_client.h>
#include <commctrl.h>
#include "banner.h"
#include "client.h"
#include "publisher.h"
#include "resource.h"
#include "store.h"

#define TEST_HOST "rdpclient-test.invalid"
#define CLIENT_KEY L"Software\\Microsoft\\Terminal Server Client"
#define CONSENT_VALUE L"RdpLaunchConsentAccepted"
#define POLICY_KEY L"Software\\Policies\\Microsoft\\Windows NT\\Terminal Services\\Client"
#define SIGNER_KEY                                                                                                     \
    CLIENT_KEY L"\\PublisherPermissions\\51AF50A8BBE046C520C7D407F01CDCE35EE1DB20DFEB21760AFE5930F7B1A30000"
#define HEAD "full address:s:192.168.0.50:13390\r\nusername:s:rdpnla\r\n"
#define MAX_ROWS 11
#define WARNING_DPI 96

typedef enum MODE
{
    ModeCancel,
    ModeConnect,
    ModeConsentCancel,
    ModeConsentUnchecked,
    ModeConsentAccept,
    ModeMessage
} MODE;

typedef struct SEEN
{
    LONG Shown;
    LONG Consents;
    LONG Messages;
    BOOL Captured;
    WCHAR Title[128];
    int Dpi;
    SIZE Client;
    RECT Banner;
    WCHAR Header[128];
    COLORREF BannerColor;
    HWND Panel;
    RECT PanelRect;
    LONG PanelStyle;
    LONG PanelExStyle;
    BOOL Scroll;
    int Rows;
    WCHAR Labels[MAX_ROWS][128];
    RECT RowRects[MAX_ROWS];
    BOOL Checked[MAX_ROWS];
    LONG RowStyle;
    BOOL Revealed;
    BOOL LabelVisible;
    BOOL TopLineVisible;
    BOOL NoteVisible;
    BOOL RememberVisible;
    BOOL PublisherVisible;
    BOOL LinkVisible;
    WCHAR Link[128];
    RECT Rects[8];
    RECT BottomLine;
    RECT Ok;
    RECT Cancel;
    int FirstFocus;
    LRESULT FirstDefault;
    LONG Top;
    LONG ExpectedTop;
    LONG Left;
    LONG ExpectedLeft;
    int Fonts;
    int OtherFonts;
    WCHAR Face[LF_FACESIZE];
    LONG FontHeight;
} SEEN;

static const DWORD Order[MAX_ROWS] = {
    RDPCLIENT_RESOURCE_SMARTCARDS, RDPCLIENT_RESOURCE_WEBAUTHN,    RDPCLIENT_RESOURCE_DRIVES,
    RDPCLIENT_RESOURCE_DEVICES,    RDPCLIENT_RESOURCE_CLIPBOARD,   RDPCLIENT_RESOURCE_CAMERAS,
    RDPCLIENT_RESOURCE_MICROPHONE, RDPCLIENT_RESOURCE_LOCATION,    RDPCLIENT_RESOURCE_PORTS,
    RDPCLIENT_RESOURCE_PRINTERS,   RDPCLIENT_RESOURCE_POS_DEVICES,
};

static const UINT Labels[MAX_ROWS] = {
    IDS_SEC_SMARTCARDS, IDS_SEC_WEBAUTHN, IDS_SEC_DRIVES, IDS_SEC_DEVICES, IDS_SEC_CLIPBOARD,   IDS_SEC_CAMERAS,
    IDS_SEC_MICROPHONES, IDS_SEC_LOCATION, IDS_SEC_PORTS, IDS_SEC_PRINTERS, IDS_SEC_POS_DEVICES,
};

static const struct
{
    int Id;
    RECT Rect;
} Fixed[] = {
    { IDC_SEC_TEXT, { 11, 59, 515, 113 } },
    { IDC_SEC_ICON, { 11, 112, 43, 144 } },
    { IDC_SEC_PUBLISHER_LABEL, { 66, 114, 179, 135 } },
    { IDC_SEC_PUBLISHER_LINK, { 179, 114, 439, 135 } },
    { IDC_SEC_TYPE_LABEL, { 66, 135, 179, 156 } },
    { IDC_SEC_HOST, { 179, 156, 439, 177 } },
    { IDC_SEC_TOP_LINE, { 0, 197, 542, 199 } },
    { IDC_SEC_LABEL, { 11, 210, 440, 231 } },
};

extern const char RdpClientTestSigner[];

static MODE Mode;
static DWORD Ticks;
static BOOL TickRemember;
static SEEN Seen;
static HHOOK Hook;

static BOOL Visible(HWND window, int id)
{
    return (GetWindowLongW(GetDlgItem(window, id), GWL_STYLE) & WS_VISIBLE) != 0;
}

static RECT ChildRect(HWND window, HWND child)
{
    RECT rect = { 0 };
    if (child)
    {
        GetWindowRect(child, &rect);
        MapWindowPoints(NULL, window, (POINT *)&rect, 2);
    }
    return rect;
}

static void CountFont(HWND child, const LOGFONTW *expected)
{
    HFONT font = (HFONT)SendMessageW(child, WM_GETFONT, 0, 0);
    LOGFONTW logFont;
    if (!font || !GetObjectW(font, sizeof(logFont), &logFont))
        return;
    Seen.Fonts++;
    if (_wcsicmp(logFont.lfFaceName, expected->lfFaceName) || logFont.lfHeight != expected->lfHeight)
        Seen.OtherFonts++;
}

static BOOL CALLBACK FontProc(HWND child, LPARAM lParam)
{
    CountFont(child, (const LOGFONTW *)lParam);
    return TRUE;
}

static void RecordFonts(HWND window)
{
    HFONT font = (HFONT)SendMessageW(window, WM_GETFONT, 0, 0);
    LOGFONTW logFont;
    if (!font || !GetObjectW(font, sizeof(logFont), &logFont))
        return;
    wcscpy(Seen.Face, logFont.lfFaceName);
    Seen.FontHeight = logFont.lfHeight;
    EnumChildWindows(window, FontProc, (LPARAM)&logFont);
}

static void RecordPlacement(HWND window)
{
    MONITORINFO monitor = { sizeof(monitor) };
    RECT rect;
    LONG full;
    GetWindowRect(window, &rect);
    GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTOPRIMARY), &monitor);
    full = rect.bottom - rect.top - Seen.Client.cy + MulDiv(531, Seen.Dpi, USER_DEFAULT_SCREEN_DPI);
    Seen.Top = rect.top;
    Seen.ExpectedTop = monitor.rcWork.top + (monitor.rcWork.bottom - monitor.rcWork.top - full) / 2;
    Seen.Left = rect.left;
    Seen.ExpectedLeft =
        monitor.rcWork.left + (monitor.rcWork.right - monitor.rcWork.left - (rect.right - rect.left)) / 2;
}

static void RecordRows(HWND window)
{
    HWND scroll, last = NULL;
    RECT client;
    int i;
    Seen.Panel = GetDlgItem(window, IDC_SEC_PANEL);
    if (!Seen.Panel)
        return;
    Seen.PanelRect = ChildRect(window, Seen.Panel);
    Seen.PanelStyle = GetWindowLongW(Seen.Panel, GWL_STYLE);
    Seen.PanelExStyle = GetWindowLongW(Seen.Panel, GWL_EXSTYLE);
    scroll = GetDlgItem(Seen.Panel, IDC_SEC_SCROLL);
    Seen.Scroll = scroll && (GetWindowLongW(scroll, GWL_STYLE) & WS_VISIBLE);
    for (i = 0; i < MAX_ROWS; ++i)
    {
        HWND row = GetDlgItem(Seen.Panel, IDC_SEC_ROW + i);
        if (!row)
            break;
        Seen.Rows++;
        GetWindowTextW(row, Seen.Labels[i], ARRAYSIZE(Seen.Labels[i]));
        Seen.RowRects[i] = ChildRect(window, row);
        Seen.Checked[i] = SendMessageW(row, BM_GETCHECK, 0, 0) == BST_CHECKED;
        Seen.RowStyle = GetWindowLongW(row, GWL_STYLE);
        last = row;
    }
    if (!Seen.Scroll || !last)
        return;
    SendMessageW(window, WM_NEXTDLGCTL, (WPARAM)last, TRUE);
    GetClientRect(Seen.Panel, &client);
    MapWindowPoints(Seen.Panel, window, (POINT *)&client, 2);
    {
        RECT rect = ChildRect(window, last);
        Seen.Revealed = GetFocus() == last && rect.top >= client.top && rect.bottom <= client.bottom;
    }
}

static void Record(HWND window)
{
    HDC dc;
    RECT client;
    size_t i;
    dc = GetDC(window);
    Seen.Dpi = dc ? GetDeviceCaps(dc, LOGPIXELSY) : USER_DEFAULT_SCREEN_DPI;
    GetClientRect(window, &client);
    Seen.Client.cx = client.right;
    Seen.Client.cy = client.bottom;
    Seen.Banner = ChildRect(window, GetDlgItem(window, IDC_SEC_BANNER));
    GetWindowTextW(GetDlgItem(window, IDC_SEC_BANNER), Seen.Header, ARRAYSIZE(Seen.Header));
    Seen.BannerColor = dc ? GetPixel(dc, 2, 2) : CLR_INVALID;
    if (dc)
        ReleaseDC(window, dc);
    GetWindowTextW(window, Seen.Title, ARRAYSIZE(Seen.Title));
    RecordFonts(window);
    RecordPlacement(window);
    Seen.FirstFocus = GetDlgCtrlID(GetFocus());
    Seen.FirstDefault = SendMessageW(window, DM_GETDEFID, 0, 0);
    Seen.LabelVisible = Visible(window, IDC_SEC_LABEL);
    Seen.TopLineVisible = Visible(window, IDC_SEC_TOP_LINE);
    Seen.NoteVisible = Visible(window, IDC_SEC_NOTE);
    Seen.RememberVisible = Visible(window, IDC_SEC_REMEMBER);
    Seen.PublisherVisible = Visible(window, IDC_SEC_PUBLISHER);
    Seen.LinkVisible = Visible(window, IDC_SEC_PUBLISHER_LINK);
    GetDlgItemTextW(window, IDC_SEC_PUBLISHER_LINK, Seen.Link, ARRAYSIZE(Seen.Link));
    for (i = 0; i < ARRAYSIZE(Fixed); ++i)
        Seen.Rects[i] = ChildRect(window, GetDlgItem(window, Fixed[i].Id));
    Seen.BottomLine = ChildRect(window, GetDlgItem(window, IDC_SEC_BOTTOM_LINE));
    Seen.Ok = ChildRect(window, GetDlgItem(window, IDOK));
    Seen.Cancel = ChildRect(window, GetDlgItem(window, IDCANCEL));
    RecordRows(window);
}

static void Act(HWND window)
{
    int i;
    if (!Seen.Captured)
        Record(window);
    Seen.Captured = TRUE;
    if (Mode == ModeConnect)
    {
        for (i = 0; i < Seen.Rows; ++i)
            CheckDlgButton(Seen.Panel, IDC_SEC_ROW + i, (Ticks & (1UL << i)) ? BST_CHECKED : BST_UNCHECKED);
        if (TickRemember)
            CheckDlgButton(window, IDC_SEC_REMEMBER, BST_CHECKED);
    }
    PostMessageW(window, WM_COMMAND, Mode == ModeConnect ? IDOK : IDCANCEL, 0);
}

static void CloseMessage(HWND window)
{
    HWND button = FindWindowExW(window, NULL, WC_BUTTONW, NULL);
    ok(button != NULL, "The message has no button\n");
    if (button)
        SendMessageW(window, WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(button), BN_CLICKED), (LPARAM)button);
}

static LRESULT CALLBACK CbtProc(int code, WPARAM wParam, LPARAM lParam)
{
    HWND window = (HWND)wParam;
    WCHAR name[16];
    if (code == HCBT_ACTIVATE && GetClassNameW(window, name, ARRAYSIZE(name)) && !wcscmp(name, L"#32770"))
    {
        if (GetDlgItem(window, IDC_SEC_BANNER) && GetDlgItem(window, IDC_SEC_NOTE))
        {
            Seen.Shown++;
            BannerAfterPaint(window, Act);
        }
        else if (Mode == ModeMessage)
        {
            Seen.Messages++;
            BannerAfterPaint(window, CloseMessage);
        }
        else
        {
            Seen.Consents++;
            GetWindowTextW(window, Seen.Title, ARRAYSIZE(Seen.Title));
            if (Mode == ModeConsentAccept)
                PostMessageW(window, TDM_CLICK_VERIFICATION, TRUE, FALSE);
            if (Mode == ModeConsentAccept || Mode == ModeConsentUnchecked)
                PostMessageW(window, TDM_CLICK_BUTTON, IDOK, 0);
            PostMessageW(window, TDM_CLICK_BUTTON, IDCANCEL, 0);
        }
    }
    return CallNextHookEx(Hook, code, wParam, lParam);
}

static void Expect(MODE mode, DWORD ticks, BOOL remember)
{
    Mode = mode;
    Ticks = ticks;
    TickRemember = remember;
    ZeroMemory(&Seen, sizeof(Seen));
}

static PCCERT_CONTEXT Signer(void)
{
    BYTE certificate[1024];
    DWORD size = sizeof(certificate);
    if (!CryptStringToBinaryA(RdpClientTestSigner, 0, CRYPT_STRING_BASE64, certificate, &size, NULL, NULL))
        return NULL;
    return CertCreateCertificateContext(X509_ASN_ENCODING, certificate, size);
}

static rdpFile *ReadText(const char *text, WCHAR *path, size_t count)
{
    WCHAR directory[MAX_PATH];
    rdpFile *file = NULL;
    DWORD written;
    HANDLE handle;
    ok(count >= MAX_PATH, "The path buffer holds %Iu characters\n", count);
    if (!GetTempPathW(ARRAYSIZE(directory), directory) || !GetTempFileNameW(directory, L"rdp", 0, path))
        return NULL;
    handle = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (handle == INVALID_HANDLE_VALUE)
        return NULL;
    if (WriteFile(handle, text, (DWORD)strlen(text), &written, NULL) && written == strlen(text))
    {
        CloseHandle(handle);
        file = RdpClientReadFile(path);
    }
    else
        CloseHandle(handle);
    return file;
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

static LSTATUS ReadDword(HKEY root, const WCHAR *path, const WCHAR *name, DWORD *value)
{
    DWORD type = REG_NONE, size = sizeof(*value);
    LSTATUS error = RegGetValueW(root, path, name, RRF_RT_ANY, &type, value, &size);
    if (error == ERROR_SUCCESS && (type != REG_DWORD || size != sizeof(*value)))
        return ERROR_INVALID_DATA;
    return error;
}

static void ExpectRect(RECT seen, LONG left, LONG top, LONG right, LONG bottom, const char *name)
{
    ok(seen.left == left && seen.top == top && seen.right == right && seen.bottom == bottom,
       "%s is at %ld,%ld-%ld,%ld, not %ld,%ld-%ld,%ld\n", name, seen.left, seen.top, seen.right, seen.bottom, left, top,
       right, bottom);
}

static void ExpectColor(COLORREF seen, COLORREF expected, const char *name)
{
    if (seen == CLR_INVALID)
    {
        skip("The dialog is not on a visible desktop\n");
        return;
    }
    ok(seen == expected, "%s is 0x%06lx, not 0x%06lx\n", name, seen, expected);
}

static void ExpectString(const WCHAR *text, UINT id)
{
    WCHAR expected[512];
    ok(LoadStringW(GetModuleHandleW(NULL), id, expected, ARRAYSIZE(expected)) > 0, "String %u is missing\n", id);
    ok(!wcscmp(text, expected), "The dialog shows %ls, not %ls\n", text, expected);
}

static int ExpectedRows(DWORD shown)
{
    int rows = 0, i;
    for (i = 0; i < MAX_ROWS; ++i)
        rows += (shown & Order[i]) != 0;
    return rows;
}

static BOOL Prompt(PCCERT_CONTEXT signer, DWORD shown, DWORD *allowed, BOOL *remember)
{
    return RdpClientSecurityPrompt(GetModuleHandleW(NULL), NULL, "192.0.2.1", signer, shown, allowed, remember);
}

static void ExpectCommon(DWORD shown, LONG height, BOOL signer)
{
    int rows = ExpectedRows(shown), i, row = 0;
    LONG line;
    ok(Seen.Shown == 1, "The warning was shown %ld times\n", Seen.Shown);
    ok(Seen.Consents == 0, "A consent was shown %ld times\n", Seen.Consents);
    ok(Seen.Rows == rows, "The warning lists %d rows, not %d\n", Seen.Rows, rows);
    for (i = 0; i < MAX_ROWS && row < Seen.Rows; ++i)
    {
        if (!(shown & Order[i]))
            continue;
        ExpectString(Seen.Labels[row], Labels[i]);
        row++;
    }
    ok(Seen.FirstFocus == IDCANCEL, "The focus starts on %d\n", Seen.FirstFocus);
    ok(LOWORD(Seen.FirstDefault) == IDOK, "The default button is %u\n", LOWORD(Seen.FirstDefault));
    ok(Seen.Fonts > 0 && Seen.OtherFonts == 0, "%d of %d controls do not use the dialog font\n", Seen.OtherFonts,
       Seen.Fonts);
    ok(!_wcsicmp(Seen.Face, L"MS Shell Dlg 2"), "The dialog font is %ls\n", Seen.Face);
    ok(Seen.LabelVisible == (rows != 0) && Seen.TopLineVisible == (rows != 0) && Seen.NoteVisible == (rows != 0),
       "With %d rows the label, line and note are %d %d %d\n", rows, Seen.LabelVisible, Seen.TopLineVisible,
       Seen.NoteVisible);
    ok(Seen.RememberVisible == (signer && rows != 0), "The remember box is %d\n", Seen.RememberVisible);
    ok(Seen.PublisherVisible == !signer && Seen.LinkVisible == signer, "Publisher %d, link %d\n",
       Seen.PublisherVisible, Seen.LinkVisible);
    ok(Seen.Scroll == (rows > 7), "With %d rows the scroll bar is %d\n", rows, Seen.Scroll);
    ok(!Seen.Scroll || Seen.Revealed, "The focused last row is not scrolled into view\n");
    ok(abs(Seen.Left - Seen.ExpectedLeft) <= 1 && abs(Seen.Top - Seen.ExpectedTop) <= 1,
       "The warning is at %ld,%ld, not %ld,%ld\n", Seen.Left, Seen.Top, Seen.ExpectedLeft, Seen.ExpectedTop);
    ExpectString(Seen.Header, signer ? IDS_SEC_SIGNED_HEADER : IDS_SEC_UNSIGNED_HEADER);
    ExpectColor(Seen.BannerColor, signer ? RGB(0xF8, 0xD2, 0x67) : RGB(0xFF, 0xBB, 0x83), "The banner");
    if (Seen.Dpi != WARNING_DPI)
    {
        skip("The layout is checked at %d DPI only, not %d\n", WARNING_DPI, Seen.Dpi);
        return;
    }
    ok(Seen.FontHeight == -11, "The dialog font is %ld high\n", Seen.FontHeight);
    ok(Seen.Client.cx == 540 && Seen.Client.cy == height, "The client area is %ldx%ld, not 540x%ld\n", Seen.Client.cx,
       Seen.Client.cy, height);
    ExpectRect(Seen.Banner, 0, 0, 540, 49, "The banner");
    line = height - 51;
    ExpectRect(Seen.BottomLine, 0, line, 542, line + 2, "The bottom line");
    ExpectRect(Seen.Ok, 372, line + 17, 447, line + 40, "Connect");
    ExpectRect(Seen.Cancel, 455, line + 17, 530, line + 40, "Cancel");
    for (i = 0; i < (int)ARRAYSIZE(Fixed); ++i)
    {
        if (Fixed[i].Id == IDC_SEC_PUBLISHER_LINK && !signer)
            continue;
        if ((Fixed[i].Id == IDC_SEC_TOP_LINE || Fixed[i].Id == IDC_SEC_LABEL) && !rows)
            continue;
        ExpectRect(Seen.Rects[i], Fixed[i].Rect.left, Fixed[i].Rect.top, Fixed[i].Rect.right, Fixed[i].Rect.bottom,
                   "A fixed control");
    }
    if (!rows)
        return;
    ok(Seen.RowStyle == (WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_NOTIFY | BS_VCENTER | BS_AUTOCHECKBOX),
       "The rows have style 0x%08lx\n", Seen.RowStyle);
    if (rows > 7)
    {
        ExpectRect(Seen.PanelRect, 66, 231, 474, 381, "The scrolled panel");
        ok((Seen.PanelStyle & SS_SUNKEN) && (Seen.PanelExStyle & WS_EX_STATICEDGE) &&
               (Seen.PanelExStyle & WS_EX_CONTROLPARENT),
           "The scrolled panel has style 0x%08lx 0x%08lx\n", Seen.PanelStyle, Seen.PanelExStyle);
        ExpectRect(Seen.RowRects[0], 72, 232, 72 + 381, 252, "The first scrolled row");
        return;
    }
    ExpectRect(Seen.PanelRect, 66, 231, 474, 231 + rows * 20, "The panel");
    ok(!(Seen.PanelStyle & SS_SUNKEN) && !(Seen.PanelExStyle & WS_EX_STATICEDGE) &&
           (Seen.PanelExStyle & WS_EX_CONTROLPARENT),
       "The panel has style 0x%08lx 0x%08lx\n", Seen.PanelStyle, Seen.PanelExStyle);
    for (i = 0; i < rows; ++i)
        ExpectRect(Seen.RowRects[i], 71, 231 + i * 20, 469, 251 + i * 20, "A row");
}

static void TestLayout(PCCERT_CONTEXT signer)
{
    static const struct
    {
        DWORD Shown;
        BOOL Signed;
        LONG Height;
    } Cases[] = {
        { RDPCLIENT_RESOURCE_SMARTCARDS | RDPCLIENT_RESOURCE_WEBAUTHN, FALSE, 359 },
        { RDPCLIENT_RESOURCE_SMARTCARDS | RDPCLIENT_RESOURCE_WEBAUTHN | RDPCLIENT_RESOURCE_CLIPBOARD |
              RDPCLIENT_RESOURCE_PRINTERS,
          TRUE, 419 },
        { 0xf08e7, FALSE, 469 },
        { 0, FALSE, 261 },
        { 0, TRUE, 261 },
        { RDPCLIENT_RESOURCE_DRIVES, FALSE, 339 },
        { 0x308a5, FALSE, 459 },
    };
    DWORD allowed;
    BOOL remember;
    size_t i;
    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        if (Cases[i].Signed && !signer)
            continue;
        Expect(ModeCancel, 0, FALSE);
        allowed = 0;
        remember = TRUE;
        ok(!Prompt(Cases[i].Signed ? signer : NULL, Cases[i].Shown, &allowed, &remember), "Cancel returned TRUE\n");
        ExpectCommon(Cases[i].Shown, Cases[i].Height, Cases[i].Signed);
        if (Cases[i].Signed)
            ok(!wcscmp(Seen.Link, L"<a>LiberNT RDP Sign Test</a>"), "The publisher is %ls\n", Seen.Link);
        if (Cases[i].Signed || Cases[i].Shown)
            continue;
        ok(Seen.Dpi != WARNING_DPI || (Seen.BottomLine.top == 210), "Without rows the line is at %ld\n",
           Seen.BottomLine.top);
    }
}

static void TestChoices(PCCERT_CONTEXT signer)
{
    const DWORD shown = RDPCLIENT_RESOURCE_DRIVES | RDPCLIENT_RESOURCE_CLIPBOARD | RDPCLIENT_RESOURCE_PRINTERS;
    DWORD allowed;
    BOOL remember;

    Expect(ModeConnect, 0x2, FALSE);
    allowed = 0;
    remember = TRUE;
    ok(Prompt(NULL, shown, &allowed, &remember), "Connect returned FALSE\n");
    ok(!Seen.Checked[0] && !Seen.Checked[1] && !Seen.Checked[2], "Rows start ticked: %d %d %d\n", Seen.Checked[0],
       Seen.Checked[1], Seen.Checked[2]);
    ok(allowed == RDPCLIENT_RESOURCE_CLIPBOARD, "Ticking the clipboard allowed 0x%lx\n", allowed);
    ok(!remember, "An unsigned warning returned the remember box\n");

    Expect(ModeConnect, 0x5, FALSE);
    allowed = RDPCLIENT_RESOURCE_PRINTERS;
    ok(Prompt(NULL, shown, &allowed, &remember), "Connect returned FALSE\n");
    ok(!Seen.Checked[0] && !Seen.Checked[1] && Seen.Checked[2], "The allowed printers are not ticked: %d %d %d\n",
       Seen.Checked[0], Seen.Checked[1], Seen.Checked[2]);
    ok(allowed == (RDPCLIENT_RESOURCE_DRIVES | RDPCLIENT_RESOURCE_PRINTERS), "The rows allowed 0x%lx\n", allowed);

    if (!signer)
        return;
    Expect(ModeConnect, 0x1, TRUE);
    allowed = 0;
    remember = FALSE;
    ok(Prompt(signer, shown, &allowed, &remember), "Connect returned FALSE\n");
    ok(allowed == RDPCLIENT_RESOURCE_DRIVES && remember, "Signed: allowed 0x%lx, remember %d\n", allowed, remember);

    Expect(ModeCancel, 0, FALSE);
    allowed = 0;
    ok(!Prompt(signer, shown, &allowed, &remember), "Cancel returned TRUE\n");
}

static void ForgetSigner(void)
{
    LSTATUS error = RegDeleteKeyW(HKEY_CURRENT_USER, SIGNER_KEY);
    ok(error == ERROR_SUCCESS || error == ERROR_FILE_NOT_FOUND, "RegDeleteKey failed %ld\n", error);
}

static DWORD StoredChoices(void)
{
    static const WCHAR *const Names[MAX_ROWS] = {
        L"SmartCards", L"WebAuthn", L"Drives",   L"PnP",      L"Clipboard",  L"Cameras",
        L"Microphones", L"Location", L"Ports", L"Printers", L"PosDevices",
    };
    DWORD stored = 0, value;
    size_t i;
    for (i = 0; i < ARRAYSIZE(Names); ++i)
    {
        if (ReadDword(HKEY_CURRENT_USER, SIGNER_KEY, Names[i], &value) == ERROR_SUCCESS && value == 1)
            stored |= Order[i];
    }
    return stored;
}

static void TestRemember(PCCERT_CONTEXT signer)
{
    HINSTANCE instance = GetModuleHandleW(NULL);
    WCHAR path[MAX_PATH];
    rdpFile *file = ReadText(HEAD "redirectsmartcards:i:0\r\nredirectwebauthn:i:0\r\nredirectclipboard:i:1\r\n"
                                  "redirectprinters:i:1\r\ndrivestoredirect:s:*\r\n",
                             path, ARRAYSIZE(path));
    const DWORD shown = RDPCLIENT_RESOURCE_DRIVES | RDPCLIENT_RESOURCE_CLIPBOARD | RDPCLIENT_RESOURCE_PRINTERS;
    DWORD value = 1;
    rdpContext *context;
    HKEY key;

    ok(file != NULL, "The file could not be read\n");
    if (!file)
        return;
    DeleteFileW(path);
    ok(RdpClientFileResources(file) == shown, "The file asks for 0x%lx\n", RdpClientFileResources(file));

    ok(RdpClientTrustFile(TEST_HOST, 0x8e7), "RdpClientTrustFile failed\n");
    context = NewContext(file);
    if (context)
    {
        Expect(ModeConnect, 0, FALSE);
        ok(RdpClientCheckSecurity(instance, context->settings, file, NULL), "Connect returned FALSE\n");
        ok(Seen.Shown == 1, "A stored computer skipped the warning: %ld\n", Seen.Shown);
        ok(!freerdp_settings_get_bool(context->settings, FreeRDP_RedirectClipboard), "The clipboard was kept\n");
        ok(!freerdp_settings_get_bool(context->settings, FreeRDP_RedirectPrinters), "Printers were kept\n");
        freerdp_client_context_free(context);
    }
    RegDeleteKeyValueW(HKEY_CURRENT_USER, CLIENT_KEY L"\\LocalDevices", L"rdpclient-test.invalid");

    if (!signer)
        goto done;
    ForgetSigner();
    ok(RegCreateKeyExW(HKEY_CURRENT_USER, SIGNER_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &key, NULL) == ERROR_SUCCESS,
       "RegCreateKeyEx failed\n");
    RegSetValueExW(key, L"PosDevices", 0, REG_DWORD, (const BYTE *)&value, sizeof(value));
    RegSetValueExW(key, L"Drives", 0, REG_DWORD, (const BYTE *)&value, sizeof(value));
    RegCloseKey(key);

    context = NewContext(file);
    if (context)
    {
        Expect(ModeConnect, 0x2, TRUE);
        ok(RdpClientCheckSecurity(instance, context->settings, file, signer), "Connect returned FALSE\n");
        ok(Seen.Checked[0] && !Seen.Checked[1] && !Seen.Checked[2], "Stored drives are not ticked: %d %d %d\n",
           Seen.Checked[0], Seen.Checked[1], Seen.Checked[2]);
        ok(StoredChoices() == (RDPCLIENT_RESOURCE_CLIPBOARD | RDPCLIENT_RESOURCE_POS_DEVICES),
           "Remember stored 0x%lx\n", StoredChoices());
        ok(ReadDword(HKEY_CURRENT_USER, SIGNER_KEY, L"Drives", &value) == ERROR_FILE_NOT_FOUND,
           "An unticked row kept its value\n");
        ok(freerdp_settings_get_bool(context->settings, FreeRDP_RedirectClipboard), "The clipboard was dropped\n");
        ok(!freerdp_settings_get_bool(context->settings, FreeRDP_RedirectPrinters), "Printers were kept\n");
        freerdp_client_context_free(context);
    }

    context = NewContext(file);
    if (context)
    {
        Expect(ModeConnect, 0x6, FALSE);
        ok(RdpClientCheckSecurity(instance, context->settings, file, signer), "Connect returned FALSE\n");
        ok(Seen.Shown == 1, "A remembered publisher skipped the warning: %ld\n", Seen.Shown);
        ok(!Seen.Checked[0] && Seen.Checked[1] && !Seen.Checked[2], "The stored clipboard is not ticked\n");
        ok(StoredChoices() == (RDPCLIENT_RESOURCE_CLIPBOARD | RDPCLIENT_RESOURCE_POS_DEVICES),
           "Connect without remember stored 0x%lx\n", StoredChoices());
        freerdp_client_context_free(context);
    }

    context = NewContext(file);
    if (context)
    {
        Expect(ModeConnect, 0, TRUE);
        ok(RdpClientCheckSecurity(instance, context->settings, file, signer), "Connect returned FALSE\n");
        ok(StoredChoices() == RDPCLIENT_RESOURCE_POS_DEVICES, "Remember with nothing ticked stored 0x%lx\n",
           StoredChoices());
        freerdp_client_context_free(context);
    }

    context = NewContext(file);
    if (context)
    {
        Expect(ModeCancel, 0x7, TRUE);
        ok(!RdpClientCheckSecurity(instance, context->settings, file, signer), "Cancel returned TRUE\n");
        ok(StoredChoices() == RDPCLIENT_RESOURCE_POS_DEVICES, "Cancel stored 0x%lx\n", StoredChoices());
        freerdp_client_context_free(context);
    }
    ForgetSigner();

done:
    freerdp_client_rdp_file_free(file);
}

static void TestConsent(void)
{
    HINSTANCE instance = GetModuleHandleW(NULL);
    WCHAR title[128];
    DWORD original = 0, value = 0;
    LSTATUS saved = ReadDword(HKEY_CURRENT_USER, CLIENT_KEY, CONSENT_VALUE, &original);
    HKEY key;

    RegDeleteKeyValueW(HKEY_CURRENT_USER, CLIENT_KEY, CONSENT_VALUE);
    ok(LoadStringW(instance, IDS_TITLE, title, ARRAYSIZE(title)) > 0, "No title\n");

    Expect(ModeConsentCancel, 0, FALSE);
    ok(!RdpClientLaunchConsent(instance, NULL), "Cancel returned TRUE\n");
    ok(Seen.Consents == 1, "The consent was shown %ld times\n", Seen.Consents);
    ok(!wcscmp(Seen.Title, title), "The consent is titled %ls\n", Seen.Title);
    ok(ReadDword(HKEY_CURRENT_USER, CLIENT_KEY, CONSENT_VALUE, &value) == ERROR_FILE_NOT_FOUND,
       "Cancel stored the consent\n");

    Expect(ModeConsentUnchecked, 0, FALSE);
    ok(!RdpClientLaunchConsent(instance, NULL), "OK without the check box returned TRUE\n");
    ok(Seen.Consents == 1, "The consent was shown %ld times\n", Seen.Consents);
    ok(ReadDword(HKEY_CURRENT_USER, CLIENT_KEY, CONSENT_VALUE, &value) == ERROR_FILE_NOT_FOUND,
       "OK without the check box stored the consent\n");

    Expect(ModeConsentAccept, 0, FALSE);
    ok(RdpClientLaunchConsent(instance, NULL), "OK returned FALSE\n");
    ok(Seen.Consents == 1, "The consent was shown %ld times\n", Seen.Consents);
    ok(ReadDword(HKEY_CURRENT_USER, CLIENT_KEY, CONSENT_VALUE, &value) == ERROR_SUCCESS && value == 1,
       "OK stored %lu\n", value);

    Expect(ModeConsentCancel, 0, FALSE);
    ok(RdpClientLaunchConsent(instance, NULL), "An accepted consent returned FALSE\n");
    ok(Seen.Consents == 0, "An accepted consent was shown %ld times\n", Seen.Consents);

    RegDeleteKeyValueW(HKEY_CURRENT_USER, CLIENT_KEY, CONSENT_VALUE);
    if (saved == ERROR_SUCCESS &&
        RegCreateKeyExW(HKEY_CURRENT_USER, CLIENT_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &key, NULL) == ERROR_SUCCESS)
    {
        RegSetValueExW(key, CONSENT_VALUE, 0, REG_DWORD, (const BYTE *)&original, sizeof(original));
        RegCloseKey(key);
    }
}

static void TestFile(void)
{
    HINSTANCE instance = GetModuleHandleW(NULL);
    WCHAR path[MAX_PATH];
    DWORD original = 0, value = 1;
    LSTATUS saved = ReadDword(HKEY_CURRENT_USER, CLIENT_KEY, CONSENT_VALUE, &original);
    rdpFile *file = ReadText(HEAD "redirectdrives:i:1\r\nsignscope:s:Full Address\r\nsignature:s:AQABAAEAAAA=\r\n",
                             path, ARRAYSIZE(path));
    rdpContext *context = file ? NewContext(file) : NULL;
    HKEY key;

    ok(context != NULL, "The corrupt file could not be read\n");
    if (!context)
        goto done;
    RegDeleteKeyValueW(HKEY_CURRENT_USER, CLIENT_KEY, CONSENT_VALUE);
    Expect(ModeConsentCancel, 0, FALSE);
    ok(!RdpClientCheckFile(instance, context->settings, path, file), "Cancel returned TRUE\n");
    ok(Seen.Consents == 1 && Seen.Messages == 0 && Seen.Shown == 0,
       "Cancelling the consent showed %ld consents, %ld messages, %ld warnings\n", Seen.Consents, Seen.Messages,
       Seen.Shown);

    ok(RegCreateKeyExW(HKEY_CURRENT_USER, CLIENT_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &key, NULL) == ERROR_SUCCESS,
       "RegCreateKeyEx failed\n");
    RegSetValueExW(key, CONSENT_VALUE, 0, REG_DWORD, (const BYTE *)&value, sizeof(value));
    RegCloseKey(key);
    Expect(ModeMessage, 0, FALSE);
    ok(!RdpClientCheckFile(instance, context->settings, path, file), "A corrupt file returned TRUE\n");
    ok(Seen.Messages == 1 && Seen.Shown == 0, "A corrupt file showed %ld messages, %ld warnings\n", Seen.Messages,
       Seen.Shown);

    RegDeleteKeyValueW(HKEY_CURRENT_USER, CLIENT_KEY, CONSENT_VALUE);
    if (saved == ERROR_SUCCESS &&
        RegCreateKeyExW(HKEY_CURRENT_USER, CLIENT_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &key, NULL) == ERROR_SUCCESS)
    {
        RegSetValueExW(key, CONSENT_VALUE, 0, REG_DWORD, (const BYTE *)&original, sizeof(original));
        RegCloseKey(key);
    }
    freerdp_client_context_free(context);
done:
    DeleteFileW(path);
    freerdp_client_rdp_file_free(file);
}

static void TestPolicy(void)
{
    DWORD value = 0;
    BOOL legacy = ReadDword(HKEY_LOCAL_MACHINE, POLICY_KEY, L"RedirectionWarningDialogVersion", &value) ==
                      ERROR_SUCCESS &&
                  value == 1;
    ok(RdpClientLegacyWarning() == legacy, "The policy reads %d, not %d\n", RdpClientLegacyWarning(), legacy);
}

START_TEST(ClientWarning)
{
    PCCERT_CONTEXT signer = Signer();
    ok(signer != NULL, "The test signer could not be decoded\n");
    TestPolicy();
    Hook = SetWindowsHookExW(WH_CBT, CbtProc, NULL, GetCurrentThreadId());
    ok(Hook != NULL, "SetWindowsHookEx failed: %lu\n", GetLastError());
    if (Hook && BannerHooksStart())
    {
        TestConsent();
        TestFile();
        TestLayout(signer);
        TestChoices(signer);
        TestRemember(signer);
    }
    if (Hook)
        UnhookWindowsHookEx(Hook);
    BannerHooksStop();
    if (signer)
        CertFreeCertificateContext(signer);
}
