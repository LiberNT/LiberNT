/*
 * PROJECT:     LiberNT Settings
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Settings window, navigation, search and page rendering
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define SECURITY_WIN32
#include "settings.h"
#include "networkview.h"
#include "arrangectl.h"
#include "shadow.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
extern "C"
{
#include <netioapi.h>
}
#include <wlanapi.h>
#include <secext.h>
#include <libernt/dwmsettings.h>
#include <libernt/lnttheme.h>
#include <libernt/dwmframe.h>
#include <uxtheme.h>
#include <vssym32.h>
#include <algorithm>
#include <cmath>

using namespace ShellFrame;

#define IDC_SEARCH 100
#define IDC_SCROLL 101
#define IDC_BACK 102
#define IDC_FORWARD 103
#define IDC_NAVTREE 104
#define IDC_CRUMBS 105
#define IDC_ROW_FIRST 1000
#define BAR_ACTION (-2)
#define GALLERY_CELL (100 + 6 + 15)
#define TIMER_REFRESH 1
#define TIMER_SETTING 2
#define TIMER_SCROLL 3
#define WM_SETTINGS_CONTROL (WM_APP + 16)
#define WM_SETTINGS_NAVIGATE (WM_APP + 17)

HINSTANCE Instance;

enum class PanelText
{
    Title,
    Label,
    Button,
    Heading,
    NetworkHeading
};

struct RowPlace
{
    int Group;
    int Row;
    RECT Box;
    RECT Control;
    RECT Bar;
    int TitleLines;
    int DetailLines;
    std::vector<RECT> Actions;
    std::vector<RECT> Options;
    std::vector<RECT> Tiles;
};

struct RowControl
{
    HWND Window;
    int Place;
    int Action;
    int Height;
    HICON Image;
    LRESULT Committed;
    int Option;
    int Tile;
};

struct HeroGeometry
{
    RECT Badge;
    RECT Text;
    int Height;
    std::vector<RECT> Tiles;
};

static void
RoundPath(Gdiplus::GraphicsPath &path, const Gdiplus::RectF &box, float radius)
{
    float diameter = min(radius * 2.0f, min(box.Width, box.Height));

    if (diameter <= 0.0f)
    {
        path.AddRectangle(box);
        return;
    }
    path.AddArc(box.X, box.Y, diameter, diameter, 180.0f, 90.0f);
    path.AddArc(box.X + box.Width - diameter, box.Y, diameter, diameter, 270.0f, 90.0f);
    path.AddArc(box.X + box.Width - diameter, box.Y + box.Height - diameter, diameter, diameter, 0.0f, 90.0f);
    path.AddArc(box.X, box.Y + box.Height - diameter, diameter, diameter, 90.0f, 90.0f);
    path.CloseFigure();
}

static void
RoundPath(Gdiplus::GraphicsPath &path, const Gdiplus::RectF &box, float top, float bottom)
{
    float limit = min(box.Width, box.Height), upper = min(top * 2.0f, limit), lower = min(bottom * 2.0f, limit);

    if (upper > 0.0f)
    {
        path.AddArc(box.X, box.Y, upper, upper, 180.0f, 90.0f);
        path.AddArc(box.X + box.Width - upper, box.Y, upper, upper, 270.0f, 90.0f);
    }
    else
        path.AddLine(box.X, box.Y, box.X + box.Width, box.Y);
    if (lower > 0.0f)
    {
        path.AddArc(box.X + box.Width - lower, box.Y + box.Height - lower, lower, lower, 0.0f, 90.0f);
        path.AddArc(box.X, box.Y + box.Height - lower, lower, lower, 90.0f, 90.0f);
    }
    else
        path.AddLine(box.X + box.Width, box.Y + box.Height, box.X, box.Y + box.Height);
    path.CloseFigure();
}

static void
FillRoundF(Gdiplus::Graphics &graphics, const Gdiplus::RectF &box, float radius, const Gdiplus::Color &color)
{
    Gdiplus::GraphicsPath path(Gdiplus::FillModeAlternate);
    Gdiplus::SolidBrush brush(color);

    RoundPath(path, box, radius);
    graphics.FillPath(&brush, &path);
}

static Gdiplus::Color
Opaque(COLORREF color)
{
    return Gdiplus::Color(GetRValue(color), GetGValue(color), GetBValue(color));
}

static COLORREF
Over(COLORREF base, COLORREF ink, int alpha)
{
    return RGB((int)lround(GetRValue(base) + (GetRValue(ink) - GetRValue(base)) * alpha / 255.0),
               (int)lround(GetGValue(base) + (GetGValue(ink) - GetGValue(base)) * alpha / 255.0),
               (int)lround(GetBValue(base) + (GetBValue(ink) - GetBValue(base)) * alpha / 255.0));
}

static double
ToLinear(int channel)
{
    double c = channel / 255.0;

    return c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4);
}

static int
ToGamma(double c)
{
    c = c <= 0.0031308 ? 12.92 * c : 1.055 * pow(c, 1.0 / 2.4) - 0.055;
    return (int)lround(min(1.0, max(0.0, c)) * 255.0);
}

static COLORREF
ShiftLightness(COLORREF color, double delta)
{
    double r = ToLinear(GetRValue(color)), g = ToLinear(GetGValue(color)), b = ToLinear(GetBValue(color));
    double l = pow(0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b, 1.0 / 3.0);
    double m = pow(0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b, 1.0 / 3.0);
    double s = pow(0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b, 1.0 / 3.0);
    double L = 0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s + delta;
    double A = 1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s;
    double B = 0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s;

    l = L + 0.3963377774 * A + 0.2158037573 * B;
    m = L - 0.1055613458 * A - 0.0638541728 * B;
    s = L - 0.0894841775 * A - 1.2914855480 * B;
    l = l * l * l;
    m = m * m * m;
    s = s * s * s;
    return RGB(ToGamma(4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s),
               ToGamma(-1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s),
               ToGamma(-0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s));
}

static void
FillShadow(Gdiplus::Graphics &graphics, Gdiplus::RectF box, float radius, float offset, float blur, BYTE alpha)
{
    ShadowMask shadow = MakeShadow(box.X, box.Y, box.Width, box.Height, radius, offset, blur);
    int left = shadow.Left, top = shadow.Top, width = shadow.Width, height = shadow.Height;
    Gdiplus::Bitmap layer(width, height, PixelFormat32bppARGB);
    Gdiplus::Rect area(0, 0, width, height);
    Gdiplus::BitmapData data;

    if (layer.LockBits(&area, Gdiplus::ImageLockModeWrite, PixelFormat32bppARGB, &data) != Gdiplus::Ok)
        return;
    for (int y = 0; y < height; y++)
    {
        UINT32 *row = (UINT32 *)((BYTE *)data.Scan0 + (INT_PTR)y * data.Stride);

        for (int x = 0; x < width; x++)
            row[x] = (UINT32)(shadow.Levels[(size_t)y * width + x] * alpha / 255) << 24;
    }
    layer.UnlockBits(&data);
    graphics.DrawImage(&layer, Gdiplus::Rect(left, top, width, height), 0, 0, width, height, Gdiplus::UnitPixel);
}

struct SearchEntry
{
    PageId Page;
    std::wstring Title;
    std::wstring Detail;
    std::wstring Keywords;
    std::wstring Path;
    LPCWSTR Icon;
};

struct JobData
{
    ~JobData()
    {
        delete Job;
    }

    Settings::Job *Job;
    HWND Window;
};

static DWORD WINAPI
JobThread(LPVOID parameter)
{
    JobData *job = (JobData *)parameter;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    job->Job->Work();
    CoUninitialize();
    if (!PostMessageW(job->Window, WM_SETTINGS_JOB, 0, (LPARAM)job))
        delete job;
    return 0;
}

static VOID WINAPI
AddressChanged(PVOID context, PMIB_UNICASTIPADDRESS_ROW row, MIB_NOTIFICATION_TYPE type)
{
    PostMessageW((HWND)context, WM_SETTINGS_REFRESH, 0, 0);
}

static VOID WINAPI
InterfaceChanged(PVOID context, PMIB_IPINTERFACE_ROW row, MIB_NOTIFICATION_TYPE type)
{
    PostMessageW((HWND)context, WM_SETTINGS_REFRESH, 0, 0);
}

static VOID WINAPI
WlanChanged(PWLAN_NOTIFICATION_DATA data, PVOID context)
{
    if (!data || data->NotificationSource != WLAN_NOTIFICATION_SOURCE_ACM)
        return;
    if (data->NotificationCode == wlan_notification_acm_connection_attempt_fail &&
        data->dwDataSize >= sizeof(WLAN_CONNECTION_NOTIFICATION_DATA) && data->pData)
    {
        const WLAN_CONNECTION_NOTIFICATION_DATA *connection = (const WLAN_CONNECTION_NOTIFICATION_DATA *)data->pData;
        std::wstring *name = new std::wstring();

        for (ULONG i = 0; i < connection->dot11Ssid.uSSIDLength && i < DOT11_SSID_MAX_LENGTH; i++)
            name->push_back((WCHAR)connection->dot11Ssid.ucSSID[i]);
        if (name->empty())
            *name = connection->strProfileName;
        if (!PostMessageW((HWND)context, WM_SETTINGS_WIFI_FAILED, 0, (LPARAM)name))
            delete name;
    }
    switch (data->NotificationCode)
    {
        case wlan_notification_acm_connection_attempt_fail:
        case wlan_notification_acm_scan_complete:
        case wlan_notification_acm_scan_fail:
        case wlan_notification_acm_connection_complete:
        case wlan_notification_acm_disconnected:
        case wlan_notification_acm_interface_arrival:
        case wlan_notification_acm_interface_removal:
            PostMessageW((HWND)context, WM_SETTINGS_REFRESH, 0, 0);
            break;
        default:
            break;
    }
}

static void PageFromCommandLine(LPCWSTR commandLine, PageId *page, std::wstring *param);

static bool
Contains(const std::wstring &text, LPCWSTR query)
{
    return !text.empty() && StrStrIW(text.c_str(), query) != NULL;
}

class SettingsWindow : public FrameWindow, public SettingsHost
{
public:
    SettingsWindow() :
        m_Page(PageId::System),
        m_Scroll(0),
        m_ScrollTarget(0),
        m_ScrollShown(0),
        m_ScrollAnimating(FALSE),
        m_ContentHeight(0),
        m_HotAccount(FALSE),
        m_TrackingClient(FALSE),
        m_NavTree(NULL),
        m_NavImages(NULL),
        m_NavFilledImages(NULL),
        m_PageBrush(NULL),
        m_PageColor(CLR_NONE),
        m_Search(NULL),
        m_ScrollBar(NULL),
        m_CardBrush(NULL),
        m_CardColor(CLR_NONE),
        m_SearchFont(NULL),
        m_SmallIcon(NULL),
        m_BigIcon(NULL),
        m_IndexReady(false)
    {
        ULONG length = _countof(m_User);
        if (!GetUserNameExW(NameDisplay, m_User, &length) || !m_User[0])
        {
            DWORD size = _countof(m_User);
            if (!GetUserNameW(m_User, &size))
                m_User[0] = UNICODE_NULL;
        }
        m_Admin = IsAdmin();
        m_Theme.SetFontQuality(ANTIALIASED_QUALITY);
        m_Theme.SetFollowSystemColors(!IsThemeActive());
    }

    void SetInitialPage(PageId page, const std::wstring &param)
    {
        m_Page = page;
        m_Param = param;
    }

    HWND Window() const override { return m_hwnd; }

    void FocusInitialSearch()
    {
        if (m_Search && IsWindowVisible(m_Search) && IsWindowEnabled(m_Search) &&
            GetForegroundWindow() == m_hwnd && !IsIconic(m_hwnd))
            SetFocus(m_Search);
    }

    void Refresh() override
    {
        Rebuild(FALSE);
    }

    void Open(PageId page, const std::wstring &param) override
    {
        Navigate(page, param, TRUE);
    }

    void Back() override
    {
        GoBack();
    }

    void StartJob(Settings::Job *work) override
    {
        JobData *job = new JobData;
        HANDLE thread;

        job->Job = work;
        job->Window = m_hwnd;
        thread = CreateThread(NULL, 0, JobThread, job, 0, NULL);
        if (thread)
            CloseHandle(thread);
        else
        {
            job->Job->Work();
            job->Job->Done();
            delete job;
        }
    }

    void SetTimerRefresh(UINT milliseconds) override
    {
        SetTimer(m_hwnd, TIMER_REFRESH, milliseconds, NULL);
    }

protected:
    int CaptionHeight() const override { return m_Theme.CaptionHeight(); }
    int GlassWidth() const override { return m_Theme.IsFlat() ? 0 : PanelLeft() + PanelRadius(); }
    int GlassTop() const override { return CaptionHeight() + PanelRadius(); }

    BOOL IsCaptionClient(POINT pt) override
    {
        UNREFERENCED_PARAMETER(pt);
        return FALSE;
    }

    void LoadWindowIcons()
    {
        HICON smallIcon = NULL;
        HICON bigIcon = NULL;
        WCHAR path[MAX_PATH];
        SHFILEINFOW info;
        DWORD length = IsThemeActive() ? 0 : GetModuleFileNameW(NULL, path, _countof(path));

        if (length && length < _countof(path))
        {
            if (SHGetFileInfoW(path, 0, &info, sizeof(info), SHGFI_ICON | SHGFI_SMALLICON))
                smallIcon = info.hIcon;
            if (SHGetFileInfoW(path, 0, &info, sizeof(info), SHGFI_ICON | SHGFI_LARGEICON))
                bigIcon = info.hIcon;
        }
        if (!smallIcon)
        {
            smallIcon = (HICON)LoadImageW(Instance, MAKEINTRESOURCEW(IDI_SYSTEMSETTINGS), IMAGE_ICON,
                                          GetSystemMetricsForDpi(SM_CXSMICON, m_Theme.Dpi()),
                                          GetSystemMetricsForDpi(SM_CYSMICON, m_Theme.Dpi()), 0);
        }
        if (!bigIcon)
        {
            bigIcon = (HICON)LoadImageW(Instance, MAKEINTRESOURCEW(IDI_SYSTEMSETTINGS), IMAGE_ICON,
                                        GetSystemMetricsForDpi(SM_CXICON, m_Theme.Dpi()),
                                        GetSystemMetricsForDpi(SM_CYICON, m_Theme.Dpi()), 0);
        }
        SendMessageW(m_hwnd, WM_SETICON, ICON_SMALL, (LPARAM)smallIcon);
        SendMessageW(m_hwnd, WM_SETICON, ICON_BIG, (LPARAM)bigIcon);
        if (m_SmallIcon)
            DestroyIcon(m_SmallIcon);
        if (m_BigIcon)
            DestroyIcon(m_BigIcon);
        m_SmallIcon = smallIcon;
        m_BigIcon = bigIcon;
    }

    void OnCreate() override
    {
        WCHAR cue[64];

        SetPropW(m_hwnd, UXTHEME_PROP_STABLE_DARK_FRAME, (HANDLE)1);

        LoadWindowIcons();

        PlaceWindow();
        m_Search = CreateWindowExW(0, WC_EDITW, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                                   0, 0, 0, 0, m_hwnd, (HMENU)IDC_SEARCH, Instance, NULL);
        m_ScrollBar = CreateWindowExW(0, WC_SCROLLBARW, L"", WS_CHILD | SBS_VERT, 0, 0, 0, 0, m_hwnd,
                                      (HMENU)IDC_SCROLL, Instance, NULL);
        SetWindowSubclass(m_Search, SearchProc, 0, (DWORD_PTR)this);
        CreateChrome();
        StringCchCopyW(cue, _countof(cue), Str(IDS_FIND_SETTING).c_str());
        SendMessageW(m_Search, EM_SETCUEBANNER, TRUE, (LPARAM)cue);
        OnThemeChanged();
        NotifyUnicastIpAddressChange(AF_UNSPEC, AddressChanged, m_hwnd, FALSE, &m_AddressNotify);
        NotifyIpInterfaceChange(AF_UNSPEC, InterfaceChanged, m_hwnd, FALSE, &m_InterfaceNotify);
        {
            DWORD version = 0;
            if (WlanOpenHandle(2, NULL, &version, &m_Wlan) == ERROR_SUCCESS)
                WlanRegisterNotification(m_Wlan, WLAN_NOTIFICATION_SOURCE_ACM, TRUE, WlanChanged, m_hwnd, NULL, NULL);
            else
                m_Wlan = NULL;
        }
        Rebuild(TRUE);
    }

    void OnThemeChanged() override
    {
        LOGFONTW lf;

        MeasureAccountText();
        if (m_SearchFont)
            DeleteObject(m_SearchFont);
        m_SearchFont = NULL;
        if (m_Search)
        {
            GetObjectW(m_Theme.Font(TextStyle::Body), sizeof(lf), &lf);
            m_SearchFont = CreateFontIndirectW(&lf);
            SendMessageW(m_Search, WM_SETFONT, (WPARAM)m_SearchFont, TRUE);
        }
        ApplyControlTheme(m_ScrollBar);
        m_NavButtons.SetColors(Glass(GlassTone::Text), Glass(GlassTone::TextDisabled));
        if (m_NavTree)
        {
            std::vector<PageId> pages = Categories();
            std::vector<LPCWSTR> icons;
            HIMAGELIST old;

            std::vector<std::wstring> filledNames;
            std::vector<LPCWSTR> filled;

            for (PageId page : pages)
            {
                std::wstring name = FindPage(page)->Icon;
                size_t suffix = name.rfind(L"_regular");

                icons.push_back(FindPage(page)->Icon);
                if (suffix != std::wstring::npos)
                    name.replace(suffix, 8, L"_filled");
                filledNames.push_back(name);
            }
            for (const std::wstring &name : filledNames)
                filled.push_back(name.c_str());
            old = m_NavImages;
            m_NavImages = GlyphList(icons.data(), icons.size(), m_Theme.Scale(20),
                                    Glass(m_Theme.SpecSelection() ? GlassTone::TextSecondary : GlassTone::Text));
            SendMessageW(m_NavTree, TVM_SETIMAGELIST, TVSIL_NORMAL, (LPARAM)m_NavImages);
            if (old)
                ImageList_Destroy(old);
            old = m_NavFilledImages;
            m_NavFilledImages = m_Theme.SchemeSelection() ?
                                    GlyphList(icons.data(), icons.size(), m_Theme.Scale(20), m_Theme.Colors().AccentText) :
                                    GlyphList(filled.data(), filled.size(), m_Theme.Scale(20),
                                              m_Theme.SpecSelection() ? m_Theme.Colors().Link : Glass(GlassTone::Text));
            if (old)
                ImageList_Destroy(old);
            SendMessageW(m_NavTree, TVM_SETBKCOLOR, 0,
                         m_Theme.IsFlat() ? PaneColor() :
                         GetPropW(m_hwnd, DWM_PROP_BACKDROP_COLOR) ? RGB(0, 0, 0) : Glass(GlassTone::Clear));
            SendMessageW(m_NavTree, TVM_SETTEXTCOLOR, 0, Glass(GlassTone::Text));
            SendMessageW(m_NavTree, WM_SETFONT, (WPARAM)m_Theme.Font(TextStyle::Body), TRUE);
        }
    }

    bool LightControls() const
    {
        return IsThemeActive() && !m_Theme.IsHighContrast() && !m_Theme.IsDark();
    }

    void ApplyControlTheme(HWND hwnd)
    {
        if (hwnd)
            SetWindowTheme(hwnd, LightControls() ? L"ContentLight" : NULL, NULL);
    }

    void PlaceWindow()
    {
        MONITORINFO monitor = { sizeof(monitor) };
        RECT work, frame;
        int width, height;

        if (!GetMonitorInfoW(MonitorFromWindow(m_hwnd, MONITOR_DEFAULTTONEAREST), &monitor))
            return;
        work = monitor.rcWork;
        GetWindowRect(m_hwnd, &frame);
        width = min((int)(frame.right - frame.left), (int)(work.right - work.left) - m_Theme.Scale(24));
        height = min((int)(frame.bottom - frame.top), (int)(work.bottom - work.top) - m_Theme.Scale(24));
        SetWindowPos(m_hwnd, NULL, work.left + (work.right - work.left - width) / 2,
                     work.top + (work.bottom - work.top - height) / 2, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
    }

    void OnLayout(const RECT &client) override
    {
        RECT box = SearchRect();

        UNREFERENCED_PARAMETER(client);
        if (m_Search)
        {
            TEXTMETRICW tm;
            HDC dc = GetDC(m_Search);
            HGDIOBJ old = SelectObject(dc, m_SearchFont ? m_SearchFont : m_Theme.Font(TextStyle::Body));
            int height;

            GetTextMetricsW(dc, &tm);
            SelectObject(dc, old);
            ReleaseDC(m_Search, dc);
            height = tm.tmHeight;
            MoveWindow(m_Search, box.left + m_Theme.Scale(m_Theme.IsFlat() ? 8 : 1 + 12 + 16 + 8),
                       box.top + (box.bottom - box.top - height) / 2,
                       box.right - box.left - m_Theme.Scale(1 + 12 + 16 + 8 + 12 + 1), height, TRUE);
        }
        LayoutChrome(client);
        LayoutContent();
    }

    void OnPaint(Canvas &canvas, const RECT &client) override
    {
        RECT glass = { 0, 0, GlassWidth(), client.bottom }, caption = { 0, 0, PanelLeft(), CaptionHeight() };
        RECT band = { glass.right, 0, client.right, GlassTop() };
        RECT paint, part, account = AccountRect(), search = SearchRect();

        if (!IntersectRect(&paint, &PaintRect(), &client))
            return;
        if (IntersectRect(&part, &glass, &paint))
            canvas.Fill(part, GlassBackground());
        if (m_Theme.CaptionGlass() && IntersectRect(&part, &band, &paint))
            canvas.Fill(part, GlassBackground());
        PaintPanel(canvas, client, paint);
        if (IntersectRect(&part, &caption, &paint))
            PaintCaption(canvas);
        if (IntersectRect(&part, &account, &paint))
            PaintAccount(canvas);
        if (IntersectRect(&part, &search, &paint))
            PaintSearch(canvas);
        PaintContent(canvas, client, paint);
#if SHELLFRAME_CUSTOM_CAPTION_BUTTONS
        PaintCaptionButtons(canvas, client, PaneColor());
#endif
    }

    void PaintPanel(Canvas &canvas, const RECT &client, const RECT &paint)
    {
        COLORREF color = PaneColor();
        Gdiplus::SolidBrush fill(Gdiplus::Color(255, GetRValue(color), GetGValue(color), GetBValue(color)));
        int left = PanelLeft(), top = m_Theme.CaptionGlass() ? CaptionHeight() : 0, radius = PanelRadius();
        RECT corner = { left, top, GlassWidth(), GlassTop() }, part;
        RECT edges[] = { { GlassWidth(), top, client.right, GlassTop() },
                         { left, GlassTop(), GlassWidth(), client.bottom } };
        RECT body = { GlassWidth(), m_Theme.CaptionGlass() ? GlassTop() : 0, client.right, client.bottom };

        if (IntersectRect(&part, &body, &paint))
            canvas.Fill(part, color);
        if (!radius)
            return;
        for (const RECT &edge : edges)
        {
            if (IntersectRect(&part, &edge, &paint))
                canvas.Graphics().FillRectangle(&fill, Gdiplus::Rect(part.left, part.top, part.right - part.left,
                                                                     part.bottom - part.top));
        }
        if (IntersectRect(&part, &corner, &paint))
        {
            Gdiplus::GraphicsPath path(Gdiplus::FillModeAlternate);
            float x = (float)left, y = (float)top, size = (float)radius;

            path.AddArc(x, y, size * 2.0f, size * 2.0f, 180.0f, 90.0f);
            path.AddLine(x + size, y, x + size, y + size);
            path.CloseFigure();
            canvas.Graphics().FillPath(&fill, &path);
        }
    }

    COLORREF PaneColor() const
    {
        return m_Theme.HasThemePalette() && !m_Theme.IsFlat() ? m_Theme.Colors().Content : m_Theme.Colors().Window;
    }

    COLORREF SideColor() const
    {
        return m_Theme.IsFlat() ? PaneColor() : Glass(GlassTone::Clear);
    }

    COLORREF SideTint(BOOL selected) const
    {
        if (m_Theme.IsFlat())
        {
            const Palette &c = m_Theme.Colors();

            /* A little of the accent keeps the selected row from looking grey */
            if (selected)
                return Over(Over(PaneColor(), c.Accent, m_Theme.IsDark() ? 13 : 3), c.TextSecondary, m_Theme.IsDark() ? 21 : 18);
            return Over(PaneColor(), c.Text, 10);
        }
        return GlassTint(selected ? 26 : 13);
    }

    /* A flat theme has wider cards with the text further in */
    int CardInset() const { return m_Theme.Scale(m_Theme.IsFlat() ? 20 : 16); }
    int CardText() const { return m_Theme.Scale(m_Theme.IsFlat() ? 60 : 52); }
    int CardHeight() const { return m_Theme.Scale(m_Theme.IsFlat() ? 69 : 64); }

    LRESULT HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam) override
    {
        switch (msg)
        {
            case WM_MOUSEMOVE:
                OnMouseMove(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
                break;
            case WM_MOUSELEAVE:
                m_TrackingClient = FALSE;
                SetHot(FALSE);
                break;
            case WM_LBUTTONUP:
                OnButtonUp(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
                return 0;
            case WM_XBUTTONUP:
                if (GET_XBUTTON_WPARAM(wParam) == XBUTTON1)
                    GoBack();
                else if (GET_XBUTTON_WPARAM(wParam) == XBUTTON2)
                    GoForward();
                return TRUE;
            case WM_APPCOMMAND:
                if (GET_APPCOMMAND_LPARAM(lParam) == APPCOMMAND_BROWSER_BACKWARD)
                {
                    GoBack();
                    return TRUE;
                }
                if (GET_APPCOMMAND_LPARAM(lParam) == APPCOMMAND_BROWSER_FORWARD)
                {
                    GoForward();
                    return TRUE;
                }
                break;
            case WM_MOUSEWHEEL:
                ScrollSmooth(-MulDiv(GET_WHEEL_DELTA_WPARAM(wParam), m_Theme.Scale(64), WHEEL_DELTA));
                return 0;
            case WM_VSCROLL:
                if ((HWND)lParam == m_ScrollBar)
                {
                    OnScrollBar(LOWORD(wParam));
                    return 0;
                }
                break;
            case WM_HSCROLL:
            {
                int index = ControlIndex((HWND)lParam);
                if (index >= 0)
                {
                    OnSlider(index, LOWORD(wParam));
                    return 0;
                }
                break;
            }
            case WM_KEYDOWN:
                if (OnKey((UINT)wParam))
                    return 0;
                break;
            case WM_SYSKEYDOWN:
                if (wParam == VK_LEFT)
                {
                    GoBack();
                    return 0;
                }
                if (wParam == VK_RIGHT)
                {
                    GoForward();
                    return 0;
                }
                break;
            case WM_COMMAND:
            {
                int index = ControlIndex((HWND)lParam);
                if (LOWORD(wParam) == IDC_SEARCH && HIWORD(wParam) == EN_CHANGE)
                    OnSearchChanged();
                if ((HWND)lParam == m_NavButtons.Window() && LOWORD(wParam) == IDC_BACK)
                    GoBack();
                if ((HWND)lParam == m_NavButtons.Window() && LOWORD(wParam) == IDC_FORWARD)
                    GoForward();
                if (index >= 0 && HIWORD(wParam) == BN_CLICKED)
                    PostMessageW(m_hwnd, WM_SETTINGS_CONTROL, index, 0);
                if (HIWORD(wParam) == BN_CLICKED && CrumbIndex((HWND)lParam) >= 0)
                    PostMessageW(m_hwnd, WM_SETTINGS_NAVIGATE, (WPARAM)m_CrumbPages[CrumbIndex((HWND)lParam)], 0);
                if (index >= 0 && (HIWORD(wParam) == CBN_SELENDOK ||
                                   (HIWORD(wParam) == CBN_SELCHANGE && !SendMessageW((HWND)lParam, CB_GETDROPPEDSTATE, 0, 0))))
                {
                    LRESULT selection = SendMessageW((HWND)lParam, CB_GETCURSEL, 0, 0);
                    if (selection != CB_ERR && selection != m_Controls[index].Committed)
                    {
                        m_Controls[index].Committed = selection;
                        PostMessageW(m_hwnd, WM_SETTINGS_CONTROL, index, selection);
                    }
                }
                if (index >= 0 && HIWORD(wParam) == CBN_SELENDCANCEL)
                    SendMessageW((HWND)lParam, CB_SETCURSEL, m_Controls[index].Committed, 0);
                if (index >= 0 && (HIWORD(wParam) == ACN_SELECT || HIWORD(wParam) == ACN_MOVED) &&
                    TakeArrangement(index, HIWORD(wParam) == ACN_MOVED))
                {
                    PostMessageW(m_hwnd, WM_SETTINGS_CONTROL, index, 0);
                }
                if (index >= 0 && HIWORD(wParam) == ACN_DRAGDONE && m_RebuildWaiting)
                    SetTimer(m_hwnd, TIMER_SETTING, USER_TIMER_MINIMUM, NULL);
                break;
            }
            case WM_NOTIFY:
            {
                NMHDR *header = (NMHDR *)lParam;
                LRESULT result;
                if (m_NavButtons.OnNotify(header, &result, SideColor()))
                    return result;
                if (header->hwndFrom == m_NavTree && header->code == NM_CUSTOMDRAW)
                    return DrawNavItem((NMTVCUSTOMDRAW *)lParam);
                if (header->hwndFrom == m_NavTree && header->code == NM_CLICK)
                {
                    DWORD position = GetMessagePos();
                    TVHITTESTINFO hit = { { GET_X_LPARAM(position), GET_Y_LPARAM(position) } };
                    ScreenToClient(m_NavTree, &hit.pt);
                    TreeView_HitTest(m_NavTree, &hit);
                    if (hit.hItem && hit.hItem == TreeView_GetSelection(m_NavTree) &&
                        (hit.flags & (TVHT_ONITEMICON | TVHT_ONITEMLABEL | TVHT_ONITEMINDENT | TVHT_ONITEMRIGHT)))
                    {
                        TVITEMW data = { TVIF_PARAM };
                        data.hItem = hit.hItem;
                        if (SendMessageW(m_NavTree, TVM_GETITEMW, 0, (LPARAM)&data) &&
                            (PageId)data.lParam != PageId::Legacy)
                            PostMessageW(m_hwnd, WM_SETTINGS_NAVIGATE, (WPARAM)data.lParam, 0);
                    }
                    return 0;
                }
                if (header->hwndFrom == m_NavTree && header->code == TVN_SELCHANGEDW)
                {
                    NMTREEVIEWW *tree = (NMTREEVIEWW *)lParam;
                    if (tree->action == TVC_BYMOUSE ||
                        (tree->action == TVC_BYKEYBOARD && (PageId)tree->itemNew.lParam != PageId::Legacy))
                        PostMessageW(m_hwnd, WM_SETTINGS_NAVIGATE, (WPARAM)tree->itemNew.lParam, 0);
                    return 0;
                }
                if (header->hwndFrom == m_NavTree && header->code == TVN_KEYDOWN &&
                    ((NMTVKEYDOWN *)lParam)->wVKey == VK_RETURN)
                {
                    TVITEMW data = { TVIF_PARAM };

                    data.hItem = (HTREEITEM)SendMessageW(m_NavTree, TVM_GETNEXTITEM, TVGN_CARET, 0);
                    if (data.hItem && SendMessageW(m_NavTree, TVM_GETITEMW, 0, (LPARAM)&data))
                        PostMessageW(m_hwnd, WM_SETTINGS_NAVIGATE, (WPARAM)data.lParam, 0);
                    return 0;
                }
                break;
            }
            case WM_SETTINGS_NAVIGATE:
                Navigate((PageId)wParam, (PageId)wParam == PageId::Adapter ? m_Param.substr(0, m_Param.find(L'\n')) : std::wstring(), TRUE);
                return 0;
            case WM_DRAWITEM:
            {
                DRAWITEMSTRUCT *item = (DRAWITEMSTRUCT *)lParam;
                int index = ControlIndex(item->hwndItem);
                if (item->CtlType == ODT_BUTTON && CrumbIndex(item->hwndItem) >= 0)
                {
                    DrawCrumb(CrumbIndex(item->hwndItem), item);
                    return TRUE;
                }
                if (item->CtlType == ODT_BUTTON && index >= 0)
                {
                    DrawRowButton(index, item);
                    return TRUE;
                }
                if (item->CtlType == ODT_COMBOBOX && index >= 0)
                    return TRUE;
                break;
            }
            case WM_MEASUREITEM:
            {
                MEASUREITEMSTRUCT *item = (MEASUREITEMSTRUCT *)lParam;

                if (item->CtlType == ODT_COMBOBOX)
                {
                    TEXTMETRICW metrics;
                    HDC dc = GetDC(m_hwnd);
                    HGDIOBJ old = SelectObject(dc, m_Theme.Font(TextStyle::Body));

                    GetTextMetricsW(dc, &metrics);
                    SelectObject(dc, old);
                    ReleaseDC(m_hwnd, dc);
                    item->itemHeight = metrics.tmHeight;
                    return TRUE;
                }
                break;
            }
            case WM_CTLCOLORSTATIC:
            case WM_CTLCOLORBTN:
                if (ControlIndex((HWND)lParam) >= 0 || (HWND)lParam == m_ScrollBar)
                {
                    SetTextColor((HDC)wParam, m_Theme.Colors().Text);
                    SetBkColor((HDC)wParam, m_Theme.Colors().Card);
                    return (LRESULT)CardBrush();
                }
                break;
            case WM_CTLCOLOREDIT:
                if (NetworkEditor() && ControlIndex((HWND)lParam) >= 0)
                {
                    SetTextColor((HDC)wParam, m_Theme.Colors().Text);
                    SetBkColor((HDC)wParam, m_Theme.Colors().Card);
                    return (LRESULT)CardBrush();
                }
                if ((HWND)lParam == m_Search)
                {
                    SetTextColor((HDC)wParam, m_Theme.Colors().Text);
                    SetBkColor((HDC)wParam, SearchFill());
                    return (LRESULT)SearchBrush();
                }
                /* fallthrough */
            case WM_CTLCOLORLISTBOX:
                if (LightControls() && (HWND)lParam != m_Search)
                {
                    SetTextColor((HDC)wParam, m_Theme.Colors().Text);
                    SetBkColor((HDC)wParam, m_Theme.Colors().Card);
                    return (LRESULT)CardBrush();
                }
                break;
            case WM_PRINTCLIENT:
                if (PaintChildBackground((HDC)wParam))
                    return 0;
                break;
            case WM_ERASEBKGND:
                if (WindowFromDC((HDC)wParam) != m_hwnd && PaintChildBackground((HDC)wParam))
                    return 1;
                break;
            case WM_PAINT:
                if (m_Outdated)
                    UpdateTheme();
                break;
            case WM_SETTINGS_CONTROL:
                ActivateControl((int)wParam, (int)lParam);
                return 0;
            case WM_TIMER:
                if (wParam == TIMER_SCROLL)
                {
                    OnScrollTimer();
                    return 0;
                }
                if (wParam == TIMER_REFRESH || wParam == TIMER_SETTING)
                {
                    KillTimer(m_hwnd, wParam);
                    if (!NetworkEditor())
                        Rebuild(FALSE);
                    return 0;
                }
                break;
            case WM_COPYDATA:
            {
                COPYDATASTRUCT *data = (COPYDATASTRUCT *)lParam;
                PageId page;
                std::wstring param;
                if (data && data->dwData == 1 && data->lpData && data->cbData >= sizeof(WCHAR))
                {
                    std::wstring command((LPCWSTR)data->lpData, data->cbData / sizeof(WCHAR));
                    PageFromCommandLine(command.c_str(), &page, &param);
                    if (StrStrIW(command.c_str(), L"ms-settings:"))
                        Navigate(page, param, TRUE);
                }
                return TRUE;
            }
            case WM_SETTINGS_WIFI_FAILED:
            {
                std::wstring *name = (std::wstring *)lParam;
                TASKDIALOGCONFIG config = { sizeof(config) };
                std::wstring title = Str(IDS_APP_TITLE), heading = Str(IDS_WIFI_CANT_CONNECT);

                config.hwndParent = m_hwnd;
                config.dwFlags = TDF_POSITION_RELATIVE_TO_WINDOW;
                config.dwCommonButtons = TDCBF_OK_BUTTON;
                config.pszWindowTitle = title.c_str();
                config.pszMainIcon = TD_ERROR_ICON;
                config.pszMainInstruction = heading.c_str();
                config.pszContent = name->c_str();
                TaskDialogIndirect(&config, NULL, NULL, NULL);
                delete name;
                return 0;
            }
            case WM_SETTINGS_JOB:
            {
                JobData *job = (JobData *)lParam;
                job->Job->Done();
                delete job;
                return 0;
            }
            case WM_GETMINMAXINFO:
            {
                MINMAXINFO *info = (MINMAXINFO *)lParam;
                info->ptMinTrackSize.x = m_Theme.Scale(600);
                info->ptMinTrackSize.y = m_Theme.Scale(440);
                return 0;
            }
            case WM_SETTINGS_VOLUME:
                if (m_Page == PageId::Sound || m_Page == PageId::System)
                    SetTimer(m_hwnd, TIMER_SETTING, 100, NULL);
                return 0;
            case WM_SETTINGS_REFRESH:
            case WM_DISPLAYCHANGE:
            case WM_DEVICECHANGE:
            case WM_TIMECHANGE:
            case WM_POWERBROADCAST:
                SetTimer(m_hwnd, TIMER_SETTING, 400, NULL);
                break;
            case WM_THEMECHANGED:
            case WM_SETTINGCHANGE:
            {
                LRESULT result;
                bool theme = msg == WM_THEMECHANGED || wParam == SPI_SETNONCLIENTMETRICS ||
                             wParam == SPI_SETICONTITLELOGFONT ||
                             (!wParam && lParam && !lstrcmpiW((LPCWSTR)lParam, L"ImmersiveColorSet"));

                if (theme && m_Committing)
                {
                    m_Outdated = true;
                    RedrawWindow(m_hwnd, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
                    return 0;
                }
                m_Theme.SetFollowSystemColors(!IsThemeActive());
                if (msg == WM_THEMECHANGED)
                    LoadWindowIcons();
                result = FrameWindow::HandleMessage(msg, wParam, lParam);
                if (theme)
                {
                    KillTimer(m_hwnd, TIMER_SETTING);
                    Rebuild(FALSE);
                    RedrawWindow(m_hwnd, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW);
                    return result;
                }
                SetTimer(m_hwnd, TIMER_SETTING, 300, NULL);
                Invalidate(NULL);
                return result;
            }
            case WM_DESTROY:
                RemovePropW(m_hwnd, UXTHEME_PROP_STABLE_DARK_FRAME);
                if (m_AddressNotify)
                    CancelMibChangeNotify2(m_AddressNotify);
                if (m_InterfaceNotify)
                    CancelMibChangeNotify2(m_InterfaceNotify);
                m_AddressNotify = m_InterfaceNotify = NULL;
                if (m_Wlan)
                {
                    WlanRegisterNotification(m_Wlan, WLAN_NOTIFICATION_SOURCE_NONE, TRUE, NULL, NULL, NULL, NULL);
                    WlanCloseHandle(m_Wlan, NULL);
                    m_Wlan = NULL;
                }
                if (m_SearchFont)
                    DeleteObject(m_SearchFont);
                m_SearchFont = NULL;
                FreePanelFonts();
                DestroyControls();
                if (m_CardBrush)
                    DeleteObject(m_CardBrush);
                m_CardBrush = NULL;
                if (m_PageBrush)
                    DeleteObject(m_PageBrush);
                m_PageBrush = NULL;
                if (m_SearchBrush)
                    DeleteObject(m_SearchBrush);
                m_SearchBrush = NULL;
                m_NavButtons.Destroy();
                if (m_NavImages)
                    ImageList_Destroy(m_NavImages);
                m_NavImages = NULL;
                if (m_NavFilledImages)
                    ImageList_Destroy(m_NavFilledImages);
                m_NavFilledImages = NULL;
                if (m_SmallIcon)
                    DestroyIcon(m_SmallIcon);
                if (m_BigIcon)
                    DestroyIcon(m_BigIcon);
                m_SmallIcon = m_BigIcon = NULL;
                FreeImages();
                PostQuitMessage(0);
                return 0;
        }
        return FrameWindow::HandleMessage(msg, wParam, lParam);
    }

private:
    static LRESULT CALLBACK SearchProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR data)
    {
        SettingsWindow *window = (SettingsWindow *)data;

        UNREFERENCED_PARAMETER(id);
        if (msg == WM_KEYDOWN && wParam == VK_ESCAPE)
        {
            SetWindowTextW(hwnd, L"");
            return 0;
        }
        if (msg == WM_KEYDOWN && wParam == VK_RETURN)
        {
            window->OpenFirstResult();
            return 0;
        }
        if (msg == WM_CHAR && (wParam == VK_RETURN || wParam == VK_ESCAPE))
            return 0;
        if ((msg == WM_PAINT || msg == WM_ERASEBKGND) && GetFocus() != hwnd && window->SearchOnGlass())
        {
            if (msg == WM_PAINT)
                window->PaintSearchOnGlass(hwnd);
            return msg == WM_ERASEBKGND;
        }
        if (msg == WM_PAINT && window->m_Theme.IsFlat() && !GetWindowTextLengthW(hwnd))
        {
            LRESULT result = DefSubclassProc(hwnd, msg, wParam, lParam);

            window->PaintSearchHint(hwnd);
            return result;
        }
        if (msg == WM_SETFOCUS || msg == WM_KILLFOCUS)
        {
            LRESULT result = DefSubclassProc(hwnd, msg, wParam, lParam);
            RECT pill = window->SearchRect();

            InvalidateRect(window->m_hwnd, &pill, FALSE);
            InvalidateRect(hwnd, NULL, TRUE);
            return result;
        }
        return DefSubclassProc(hwnd, msg, wParam, lParam);
    }

    /* The edit control draws its hint in the colour of disabled text, which is hard to read in a flat theme */
    void PaintSearchHint(HWND hwnd)
    {
        RECT client, text;
        HDC dc;
        HGDIOBJ old;

        HideCaret(hwnd);
        dc = GetDC(hwnd);
        GetClientRect(hwnd, &client);
        SendMessageW(hwnd, EM_GETRECT, 0, (LPARAM)&text);
        FillRect(dc, &client, SearchBrush());
        old = SelectObject(dc, (HFONT)SendMessageW(hwnd, WM_GETFONT, 0, 0));
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, m_Theme.Colors().TextSecondary);
        DrawTextW(dc, Str(IDS_FIND_SETTING).c_str(), -1, &text, DT_SINGLELINE | DT_LEFT | DT_TOP | DT_NOPREFIX);
        SelectObject(dc, old);
        ReleaseDC(hwnd, dc);
        ShowCaret(hwnd);
    }

    RECT SearchRect() const
    {
        RECT account = AccountRect();
        int gap = m_Theme.Scale(m_Theme.IsFlat() ? 12 : 10);
        RECT rc = { m_Theme.Scale(8), account.bottom + gap, PanelLeft() - SideMargin(),
                    account.bottom + gap + m_Theme.Scale(32) };
        return rc;
    }

    int AccountTextWidth() const
    {
        return m_Theme.IsFlat() ? PanelLeft() - m_Theme.Scale(8 + 8 + 48 + 12 + 4)
                                : PanelLeft() - m_Theme.Scale(8 + 8 + 10 + 44 + 12 + 10);
    }

    int SideMargin() const { return m_Theme.Scale(m_Theme.IsFlat() ? 4 : 8); }

    std::wstring AccountKind() const
    {
        std::wstring kind = Str(m_Admin ? IDS_ACCOUNT_ADMIN_LOCAL : IDS_ACCOUNT_STANDARD_LOCAL);
        size_t dot = kind.find(L" \x00B7");

        /* The narrow sidebar of a flat theme has room for the first part only */
        return m_Theme.IsFlat() && dot != std::wstring::npos ? kind.substr(0, dot) : kind;
    }

    void MeasureAccountText()
    {
        RECT name = { 0, 0, AccountTextWidth(), 0 }, kind = name;
        HDC dc = GetDC(m_hwnd);
        HGDIOBJ old = SelectObject(dc, GlassFont(TextStyle::BodyStrong));

        DrawTextW(dc, m_User, -1, &name, DT_SINGLELINE | DT_CALCRECT);
        SelectObject(dc, GlassFont(TextStyle::Caption));
        DrawTextW(dc, AccountKind().c_str(), -1, &kind,
                  DT_WORDBREAK | DT_CALCRECT);
        SelectObject(dc, old);
        ReleaseDC(m_hwnd, dc);
        m_NameHeight = name.bottom - name.top;
        m_AccountTextHeight = m_NameHeight + kind.bottom - kind.top;
    }

    RECT AccountRect() const
    {
        RECT rc = { m_Theme.Scale(8), CaptionHeight(), PanelLeft() - SideMargin(),
                    CaptionHeight() + m_Theme.Scale(16) + max(m_Theme.Scale(44), m_AccountTextHeight) };

        if (m_Theme.IsFlat())
            rc.bottom = rc.top + m_Theme.Scale(8) + max(m_Theme.Scale(48), m_AccountTextHeight);
        return rc;
    }

    int NavTop() const { return SearchRect().bottom + m_Theme.Scale(m_Theme.IsFlat() ? 16 : 10); }
    int NavRow() const { return m_Theme.Scale(m_Theme.IsFlat() ? 38 : 40); }

    int ContentSpace() const
    {
        RECT client;

        GetClientRect(m_hwnd, &client);
        return max(0, (int)client.right - PanelLeft() - m_Gutter -
                          (m_Theme.IsFlat() ? m_Theme.Scale(20 + 32) : 2 * m_Theme.Scale(44)));
    }

    int ContentLeft() const
    {
        if (m_Theme.IsFlat())
            return PanelLeft() + m_Theme.Scale(20);
        return PanelLeft() + m_Theme.Scale(44) + (ContentSpace() - min(ContentSpace(), m_Theme.Scale(m_ContentWidth))) / 2;
    }

    int PanelLeft() const { return m_Theme.SidebarWidth(); }
    int PanelRadius() const { return m_Theme.PaneRadius(); }

    int ContentRight() const
    {
        return ContentLeft() + min(ContentSpace(), m_Theme.Scale(m_Theme.IsFlat() ? max(1000, m_ContentWidth) : m_ContentWidth));
    }


    std::vector<PageId> Categories() const
    {
        std::vector<PageId> pages;
        UINT count;
        const PageInfo *table = PageTable(&count);

        for (UINT i = 0; i < count; i++)
        {
            if (table[i].Parent == PageId::None && table[i].Id != PageId::Search)
                pages.push_back(table[i].Id);
        }
        return pages;
    }

    PageId TopLevel(PageId page) const
    {
        const PageInfo *info = FindPage(page);

        while (info && info->Parent != PageId::None)
            info = FindPage(info->Parent);
        return info ? info->Id : PageId::None;
    }

    void FreeImages()
    {
        for (size_t g = 0; g < m_Groups.size(); g++)
        {
            for (size_t r = 0; r < m_Groups[g].Rows.size(); r++)
            {
                SettingRow &row = m_Groups[g].Rows[r];

                if (row.Image)
                    DestroyIcon(row.Image);
                row.Image = NULL;
                if (row.Picture)
                    DeleteObject(row.Picture);
                row.Picture = NULL;
                for (HBITMAP picture : row.Pictures)
                {
                    if (picture)
                        DeleteObject(picture);
                }
                row.Pictures.clear();
            }
        }
    }

    /* A setting can send several theme notices while it is applied. They mark the page outdated, so that it is
     * built once, when the theme engine paints the window or when the setting is done. */
    void Commit(const Settings::RowCallback<void> &change, int value)
    {
        bool outer = m_Committing;

        m_Committing = true;
        m_Updated = false;
        change(value);
        m_Committing = outer;
        if (m_Outdated)
            UpdateTheme();
        else if (!m_Updated)
            Rebuild(FALSE);
    }

    void UpdateTheme()
    {
        m_Outdated = false;
        m_Updated = true;
        KillTimer(m_hwnd, TIMER_SETTING);
        m_Theme.SetFollowSystemColors(!IsThemeActive());
        LoadWindowIcons();
        FrameWindow::HandleMessage(WM_THEMECHANGED, 0, 0);
        Rebuild(FALSE);
    }

    void PrepareAdapters()
    {
        m_AdapterSummary = {};
        if (m_Groups.size() < 2 || m_Groups[0].Network != NetworkSection::Columns ||
            m_Groups[1].Network != NetworkSection::Adapters)
            return;

        auto &columns = m_Groups[0].Rows;
        auto &rows = m_Groups[1].Rows;
        for (const auto &row : rows)
        {
            if (row.Kind == RowKind::Navigate)
                m_AdapterSummary.Include(row.Status);
        }
        size_t active = (size_t)m_AdapterOrder.Column;
        if (active >= columns.size())
            return;
        columns[active].Icon = m_AdapterOrder.Descending ? L"arrow_sort_down_16_regular" : L"arrow_sort_up_16_regular";
        std::stable_sort(rows.begin(), rows.end(), [this](const SettingRow &a, const SettingRow &b)
        {
            const auto &left = m_AdapterOrder.Key(a.Title, a.Addresses, a.Value);
            const auto &right = m_AdapterOrder.Key(b.Title, b.Addresses, b.Value);
            int result = StrCmpLogicalW(left.c_str(), right.c_str());
            return m_AdapterOrder.Descending ? result > 0 : result < 0;
        });
    }

    void Rebuild(BOOL resetScroll)
    {
        if (!resetScroll && ArrangementDragging())
        {
            m_RebuildWaiting = true;
            return;
        }
        m_RebuildWaiting = false;

        const PageInfo *info = FindPage(m_Page);
        PageBuilder page(this, m_Param, false);
        int focusPlace = -1, focusAction = -1, focus = ControlIndex(GetFocus());

        if (focus >= 0)
        {
            focusPlace = m_Controls[focus].Place;
            focusAction = m_Controls[focus].Action;
        }
        DestroyControls();
        FreeImages();
        if (m_Page == PageId::Search)
            BuildSearch(page);
        else if (info && info->Build)
            info->Build(page);
        if (page.Title.empty() && info)
            page.Title = Str(info->Title);
        m_Title = page.Title;
        m_AdapterTitle = page.AdapterTitle;
        m_ContentWidth = page.Width;
        m_Groups.swap(page.Groups);
        PrepareAdapters();
        if (resetScroll)
        {
            m_Scroll = 0;
            focusPlace = -1;
        }
        LayoutContent();
        CreateControls();
        UpdateChrome();
        for (size_t i = 0; i < m_Controls.size() && focusPlace >= 0; i++)
        {
            if (m_Controls[i].Place == focusPlace && m_Controls[i].Action == focusAction)
                SetFocus(m_Controls[i].Window);
        }
        Invalidate(NULL);
    }

    void Navigate(PageId page, const std::wstring &param, BOOL remember)
    {
        if (page == PageId::Legacy)
        {
            Launch(L"control.exe");
            PostMessageW(m_hwnd, WM_CLOSE, 0, 0);
            return;
        }
        if (page == m_Page && param == m_Param)
            return;
        if (remember)
        {
            m_Back.push_back(std::make_pair(m_Page, m_Param));
            m_Forward.clear();
        }
        if (page != PageId::Search && m_Page == PageId::Search && m_Search)
        {
            m_Page = page;
            SetWindowTextW(m_Search, L"");
        }
        m_Page = page;
        m_Param = param;
        KillTimer(m_hwnd, TIMER_REFRESH);
        Rebuild(TRUE);
    }

    void GoBack()
    {
        if (m_Back.empty())
            return;
        m_Forward.push_back(std::make_pair(m_Page, m_Param));
        m_Page = m_Back.back().first;
        m_Param = m_Back.back().second;
        m_Back.pop_back();
        if (m_Page != PageId::Search && m_Search && GetWindowTextLengthW(m_Search))
        {
            PageId page = m_Page;
            SetWindowTextW(m_Search, L"");
            m_Page = page;
        }
        Rebuild(TRUE);
    }

    void GoForward()
    {
        if (m_Forward.empty())
            return;
        m_Back.push_back(std::make_pair(m_Page, m_Param));
        m_Page = m_Forward.back().first;
        m_Param = m_Forward.back().second;
        m_Forward.pop_back();
        Rebuild(TRUE);
    }

    std::vector<std::pair<PageId, std::wstring>> Breadcrumb() const
    {
        std::vector<std::pair<PageId, std::wstring>> parts;
        const PageInfo *info = FindPage(m_Page);

        if (!info || m_Page == PageId::Search)
            return parts;
        for (info = FindPage(info->Parent); info; info = FindPage(info->Parent))
            parts.insert(parts.begin(), std::make_pair(info->Id, info->Id == PageId::Adapter && !m_AdapterTitle.empty() ?
                                                     m_AdapterTitle : Str(info->Title)));
        return parts;
    }

    int RowHeight(const SettingRow &row, int width)
    {
        switch (row.Kind)
        {
            case RowKind::Hero:
            {
                RECT box = { 0, 0, width, 0 };
                return HeroLayout(row, box).Height;
            }
            case RowKind::Arrangement:
                return m_Theme.Scale(ARRANGE_PICTURE_HEIGHT + 24);
            case RowKind::Text:
            {
                RECT rc = { 0, 0, width - m_Theme.Scale(32), 0 };
                HDC dc = GetDC(m_hwnd);
                HGDIOBJ old = SelectObject(dc, m_Theme.Font(TextStyle::Body));
                DrawTextW(dc, row.Title.c_str(), -1, &rc, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
                SelectObject(dc, old);
                ReleaseDC(m_hwnd, dc);
                return rc.bottom + m_Theme.Scale(28);
            }
            case RowKind::Choice:
                if (row.Style == ChoiceStyle::Gallery)
                {
                    int columns, tileWidth, lines;

                    GalleryGeometry(width, &columns, &tileWidth);
                    lines = (GalleryCells(row, columns) + columns - 1) / columns;
                    return lines ? lines * m_Theme.Scale(GALLERY_CELL) + (lines - 1) * m_Theme.Scale(14) : 0;
                }
                return CardHeight();
            default:
                if (row.Bar)
                    return m_Theme.Scale(84);
                return CardHeight();
        }
    }

    void GalleryGeometry(int width, int *columns, int *tileWidth) const
    {
        int gap = m_Theme.Scale(12);

        *columns = max(1, (width + gap) / (m_Theme.Scale(162) + gap));
        *tileWidth = max(1, (width - gap * (*columns - 1)) / *columns);
    }

    static int GalleryTotal(const SettingRow &row)
    {
        return (int)row.Options.size() + (row.Action.empty() ? 0 : 1);
    }

    static int GalleryCells(const SettingRow &row, int columns)
    {
        int cells = GalleryTotal(row);

        return row.Lines > 0 && !row.Checked ? min(cells, row.Lines * columns) : cells;
    }

    void LayoutGallery(const SettingRow &row, RowPlace &place)
    {
        const RECT &rc = place.Box;
        int columns, tileWidth, gap = m_Theme.Scale(12), cells, add = row.Action.empty() ? 0 : 1;

        GalleryGeometry(rc.right - rc.left, &columns, &tileWidth);
        cells = GalleryCells(row, columns);
        place.Options.clear();
        place.Actions.clear();
        SetRectEmpty(&place.Control);
        for (int i = 0; i < cells; i++)
        {
            RECT cell;

            cell.left = rc.left + (i % columns) * (tileWidth + gap);
            cell.top = rc.top + (i / columns) * (m_Theme.Scale(GALLERY_CELL) + m_Theme.Scale(14));
            cell.right = cell.left + tileWidth;
            cell.bottom = cell.top + m_Theme.Scale(GALLERY_CELL);
            if (i < add)
                place.Actions.push_back(cell);
            else
                place.Options.push_back(cell);
            UnionRect(&place.Control, &place.Control, &cell);
        }
        if (add && !row.Actions.empty() && row.Lines > 0 && GalleryTotal(row) > row.Lines * columns &&
            place.Group < (int)m_GroupTitles.size())
        {
            const RECT &title = m_GroupTitles[place.Group];
            int width = MeasureWidth(row.Actions[0], PanelFont(PanelText::Label));
            RECT link = { title.right - width, title.top, title.right, title.bottom };

            place.Actions.push_back(link);
        }
    }

    HFONT PanelFont(PanelText text)
    {
        static const struct { int Height; int Weight; LPCWSTR Face; } Styles[] =
        {
            { 22, FW_SEMIBOLD, L"Segoe UI Semibold" },
            { 13, FW_NORMAL, L"Segoe UI Variable Text" },
            { 14, FW_SEMIBOLD, L"Segoe UI Semibold" },
            { 17, FW_SEMIBOLD, L"Segoe UI Semibold" },
            { 15, FW_SEMIBOLD, L"Segoe UI Semibold" },
        };
        int i = (int)text;

        if (m_PanelFontDpi != m_Theme.Dpi())
        {
            FreePanelFonts();
            m_PanelFontDpi = m_Theme.Dpi();
        }
        if (!m_PanelFonts[i])
            m_PanelFonts[i] = CreateFontW(-m_Theme.Scale(Styles[i].Height), 0, 0, 0, Styles[i].Weight, FALSE, FALSE, FALSE,
                                          DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                                          DEFAULT_PITCH | FF_SWISS, Styles[i].Face);
        return m_PanelFonts[i] ? m_PanelFonts[i] : m_Theme.Font(TextStyle::Body);
    }

    void FreePanelFonts()
    {
        for (HFONT &font : m_PanelFonts)
        {
            if (font)
                DeleteObject(font);
            font = NULL;
        }
        m_PanelFontDpi = 0;
    }

    int SegmentWidths(const SettingRow &row, int available, std::vector<int> &widths)
    {
        int padding = row.Padding ? row.Padding : 12, total = 0;

        for (;;)
        {
            widths.clear();
            total = m_Theme.Scale(8) + m_Theme.Scale(2) * max(0, (int)row.Options.size() - 1);
            for (const std::wstring &option : row.Options)
            {
                widths.push_back(MeasureWidth(option, PanelFont(PanelText::Label)) + 2 * m_Theme.Scale(padding));
                total += widths.back();
            }
            if (total <= available || padding <= 4)
                return total;
            padding--;
        }
    }

    int CheckboxWidth(const SettingRow &row)
    {
        return m_Theme.Scale(16 + 8) + MeasureWidth(row.Title, PanelFont(PanelText::Label));
    }

    int ActionWidth(const SettingRow &row)
    {
        return MeasureWidth(row.Action, PanelFont(PanelText::Button)) + m_Theme.Scale(36);
    }

    int PanelRowWidth(const SettingGroup &group, size_t r)
    {
        const SettingRow &row = group.Rows[r];
        std::vector<int> widths;

        if (row.Flow)
            return 0;
        switch (row.Kind)
        {
            case RowKind::Choice:
                return SegmentWidths(row, MAXLONG, widths);
            case RowKind::Button:
                return ActionWidth(row) + (r + 1 < group.Rows.size() && group.Rows[r + 1].Flow
                                               ? m_Theme.Scale(16) + CheckboxWidth(group.Rows[r + 1])
                                               : 0);
            case RowKind::Toggle:
                return CheckboxWidth(row);
            default:
                return 0;
        }
    }

    void LayoutPanelRow(const SettingRow &row, RowPlace &place)
    {
        const RECT &rc = place.Box;
        int middle = (rc.top + rc.bottom) / 2;

        switch (row.Kind)
        {
            case RowKind::Choice:
            {
                std::vector<int> widths;
                int total = SegmentWidths(row, rc.right - rc.left, widths), x;

                SetRect(&place.Bar, rc.left, rc.top, rc.right, rc.top + m_Theme.Scale(16));
                SetRect(&place.Control, rc.left, rc.top + m_Theme.Scale(24), rc.left + total, rc.top + m_Theme.Scale(24 + 38));
                x = place.Control.left + m_Theme.Scale(4);
                for (int width : widths)
                {
                    RECT option = { x, place.Control.top + m_Theme.Scale(4), x + width, place.Control.bottom - m_Theme.Scale(4) };

                    place.Options.push_back(option);
                    x = option.right + m_Theme.Scale(2);
                }
                break;
            }
            case RowKind::Button:
            {
                RECT button = { rc.left, rc.top, rc.left + ActionWidth(row), rc.top + m_Theme.Scale(37) };

                place.Actions.push_back(button);
                place.Control = button;
                break;
            }
            case RowKind::Toggle:
                SetRect(&place.Control, rc.left, middle - m_Theme.Scale(10), min(rc.right, rc.left + CheckboxWidth(row)),
                        middle + m_Theme.Scale(10));
                break;
            default:
                break;
        }
    }

    int PanelRowHeight(const SettingRow &row) const
    {
        switch (row.Kind)
        {
            case RowKind::Choice:
                return m_Theme.Scale(16 + 8 + 38);
            case RowKind::Button:
                return m_Theme.Scale(37);
            default:
                return m_Theme.Scale(20);
        }
    }

    /* A small screen with a picture of the desktop, and its facts in two columns beside it, or under it when narrow */
    int LayoutPreview(int g, int left, int right, int top)
    {
        const SettingGroup &group = m_Groups[g];
        int width = min(m_Theme.Scale(256), right - left), height = width * 156 / 256, gap = m_Theme.Scale(16);
        int facts = (int)group.Rows.size() - 1, lines = (facts + 1) / 2, row = m_Theme.Scale(40), space = m_Theme.Scale(20);
        bool stacked = right - left < width + m_Theme.Scale(24 + 2 * 130) + gap;
        int x = stacked ? left : left + width + m_Theme.Scale(24), column = min((right - x - gap) / 2, m_Theme.Scale(220));
        int block = lines ? lines * row + (lines - 1) * space : 0, y, bottom;

        y = stacked ? top + height + space : top + max(0, height - block) / 2;
        bottom = stacked ? y + block : top + max(height, block);
        for (int r = 0; r <= facts; r++)
        {
            RowPlace place = RowPlace();

            place.Group = g;
            place.Row = r;
            if (!r)
            {
                SetRect(&place.Box, left, top, right, bottom);
                SetRect(&place.Control, left, top, left + width, top + height);
            }
            else
            {
                int cell = x + ((r - 1) % 2) * (column + gap), line = y + ((r - 1) / 2) * (row + space);

                SetRect(&place.Box, cell, line, cell + column, line + row);
            }
            m_Places.push_back(place);
        }
        return bottom;
    }

    void PaintPreviewRow(Canvas &canvas, int place)
    {
        const Palette &c = m_Theme.Colors();
        const RowPlace &where = m_Places[place];
        const SettingRow &row = m_Groups[where.Group].Rows[where.Row];
        RECT box = ScreenBox(where.Box), line;
        int size = m_Theme.Scale(20);

        if (row.Kind == RowKind::Hero)
        {
            RECT screen = ScreenBox(where.Control);
            Gdiplus::RectF frame((float)screen.left, (float)screen.top, (float)(screen.right - screen.left),
                                 (float)(screen.bottom - screen.top));
            float bezel = m_Theme.ScaleF(5.0f);

            FillRoundF(canvas.Graphics(), frame, m_Theme.ScaleF(8.0f), Gdiplus::Color(0x15, 0x19, 0x1E));
            if (row.Picture)
                FillCover(canvas.Graphics(), row.Picture,
                          Gdiplus::RectF(frame.X + bezel, frame.Y + bezel, frame.Width - 2.0f * bezel,
                                         frame.Height - 2.0f * bezel), m_Theme.ScaleF(3.0f));
            return;
        }
        if (row.Icon)
        {
            SetRect(&line, box.left, (box.top + box.bottom - size) / 2, box.left + size, (box.top + box.bottom + size) / 2);
            canvas.Icon(row.Icon, line, c.Accent);
        }
        SetRect(&line, box.left + size + m_Theme.Scale(12), box.top + m_Theme.Scale(2), box.right, box.top + m_Theme.Scale(22));
        canvas.Text(row.Title.c_str(), line, m_Theme.Font(TextStyle::Body), c.Text,
                    DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
        line.top = line.bottom;
        line.bottom += m_Theme.Scale(16);
        canvas.Text(row.Value.c_str(), line, m_Theme.Font(TextStyle::Caption), c.TextSecondary,
                    DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
    }

    int LayoutPanel(int g, int left, int right, int top)
    {
        SettingGroup &group = m_Groups[g];
        int pad = m_Theme.Scale(25), inner = max(0, right - left - 2 * pad), bezel = m_Theme.Scale(9);
        int monitor = m_Theme.Scale(418), minimum = 0, x, y, screenHeight, monitorHeight, bottom;
        std::vector<RowPlace> places(group.Rows.size());
        RECT area;
        bool stacked;

        for (size_t r = 1; r < group.Rows.size(); r++)
            minimum = max(minimum, PanelRowWidth(group, r));
        stacked = inner < monitor + m_Theme.Scale(32) + minimum;
        if (stacked)
            monitor = min(monitor, inner);
        screenHeight = (monitor - 2 * bezel) * 9 / 16;
        monitorHeight = screenHeight + 2 * bezel + m_Theme.Scale(16 + 6);
        x = stacked ? left + pad + (inner - monitor) / 2 : left + pad;
        if (stacked)
            SetRect(&area, left + pad, top + pad + monitorHeight + m_Theme.Scale(24), right - pad, 0);
        else
            SetRect(&area, x + monitor + m_Theme.Scale(32), top + pad, right - pad, 0);
        for (size_t r = 0; r < places.size(); r++)
        {
            places[r].Group = g;
            places[r].Row = (int)r;
            places[r].TitleLines = places[r].DetailLines = 0;
            SetRectEmpty(&places[r].Box);
            SetRectEmpty(&places[r].Control);
            SetRectEmpty(&places[r].Bar);
        }
        SetRect(&places[0].Bar, area.left, area.top, area.right, area.top + m_Theme.Scale(27 + 4 + 16));
        SetRect(&places[0].Control, x + bezel, top + pad + bezel, x + monitor - bezel, top + pad + bezel + screenHeight);
        y = places[0].Bar.bottom;
        for (size_t r = 1; r < places.size(); r++)
        {
            const SettingRow &row = group.Rows[r];
            RowPlace &place = places[r];

            if (row.Flow && r > 1)
            {
                const RowPlace &before = places[r - 1];
                RECT anchor = before.Actions.empty() ? before.Control : before.Actions.back();

                SetRect(&place.Box, anchor.right + m_Theme.Scale(16), before.Box.top, area.right, before.Box.bottom);
            }
            else
            {
                y += m_Theme.Scale(row.Kind == RowKind::Button ? 22 : 18);
                SetRect(&place.Box, area.left, y, area.right, y + PanelRowHeight(row));
                y = place.Box.bottom;
            }
            LayoutPanelRow(row, place);
        }
        bottom = stacked ? y : max(y, top + pad + monitorHeight);
        bottom += pad;
        SetRect(&places[0].Box, left, top, right, bottom);
        for (RowPlace &place : places)
            m_Places.push_back(place);
        return bottom;
    }

    static void FillCover(Gdiplus::Graphics &graphics, HBITMAP bitmap, const Gdiplus::RectF &box, float radius)
    {
        BITMAP info;
        Gdiplus::GraphicsPath path(Gdiplus::FillModeAlternate);
        float width, height, scale;

        if (!bitmap || !GetObjectW(bitmap, sizeof(info), &info) || info.bmWidth <= 0 || !info.bmHeight)
            return;
        width = (float)info.bmWidth;
        height = (float)labs(info.bmHeight);
        scale = max(box.Width / width, box.Height / height);
        {
            Gdiplus::Bitmap image(bitmap, NULL);
            Gdiplus::TextureBrush brush(&image, Gdiplus::WrapModeClamp);

            brush.TranslateTransform(box.X + (box.Width - width * scale) / 2.0f, box.Y + (box.Height - height * scale) / 2.0f,
                                     Gdiplus::MatrixOrderPrepend);
            brush.ScaleTransform(scale, scale, Gdiplus::MatrixOrderPrepend);
            RoundPath(path, box, radius);
            graphics.FillPath(&brush, &path);
        }
    }

    int MeasureWidth(const std::wstring &text, HFONT font)
    {
        SIZE size = { 0, 0 };
        HDC dc = GetDC(m_hwnd);
        HGDIOBJ old = SelectObject(dc, font);
        GetTextExtentPoint32W(dc, text.c_str(), (int)text.length(), &size);
        SelectObject(dc, old);
        ReleaseDC(m_hwnd, dc);
        return size.cx;
    }

    int HeaderBottom() const
    {
        return m_Theme.Scale(m_Theme.IsFlat() ? 92 : 112);
    }

    bool NetworkEditor() const
    {
        return !m_Groups.empty() && m_Groups.front().Network == NetworkSection::Editor;
    }

    void EditNetwork(int action, int selection)
    {
        auto &rows = m_Groups.front().Rows;
        if (action < 0)
        {
            rows.front().Selected = selection;
            LayoutContent();
            PositionControls();
            Invalidate(NULL);
            return;
        }
        if (action > 0)
        {
            GoBack();
            return;
        }
        std::vector<std::wstring> values;
        for (const auto &control : m_Controls)
        {
            if (rows[m_Places[control.Place].Row].Kind != RowKind::Info)
                continue;
            WCHAR text[16] = {};
            GetWindowTextW(control.Window, text, _countof(text));
            values.push_back(text);
        }
        HWND apply = NULL;
        for (const auto &control : m_Controls)
            if (control.Action == 0)
                apply = control.Window;
        if (!apply || !IsWindowEnabled(apply))
            return;
        EnableWindow(apply, FALSE);
        PageId page = m_Page;
        std::wstring name = m_Param;
        ApplyNetworkAssignment(this, name, page == PageId::AdapterDns, rows.front().Selected == 1, values,
                               [this, apply, page, name](int result)
                               {
                                   bool current = m_Page == page && m_Param == name && ControlIndex(apply) >= 0;
                                   if (FAILED(result))
                                   {
                                       if (current)
                                           EnableWindow(apply, TRUE);
                                       ShowError(m_hwnd, (DWORD)result);
                                   }
                                   else if (current)
                                       GoBack();
                                   else if (!NetworkEditor())
                                       Refresh();
                               });
    }

    NetworkView NetworkCanvas(Canvas &canvas)
    {
        return NetworkView{canvas, m_Theme, PanelFont(PanelText::Label), PanelFont(PanelText::NetworkHeading)};
    }

    int LayoutNetwork(int g, int left, int right, int previous)
    {
        using Section = NetworkSection;
        const SettingGroup &group = m_Groups[g];
        Section section = group.Network;
        int dpi = m_Theme.Dpi();
        NetworkLayout layout{MulDiv(right - left, 96, dpi)};
        int y = layout.Top(section, MulDiv(previous, 96, dpi), g ? m_Groups[g - 1].Rows.size() : 0);
        bool profiles = section == Section::Profiles;
        int inset = section == Section::Columns || section == Section::Services || profiles ? 2 : 0;
        RECT title = {left + m_Theme.Scale(inset), m_Theme.Scale(y), right - m_Theme.Scale(profiles ? 156 : 0),
                      m_Theme.Scale(y + (profiles ? 36 : 18))};
        m_GroupTitles.push_back(title);
        if (!group.Title.empty())
            y += layout.Header(section);
        RECT panel = {left, m_Theme.Scale(y), right, m_Theme.Scale(y)};
        size_t count = group.Rows.size();
        bool pair = section == Section::Configuration && layout.Width >= 420;
        int tab = left;
        for (size_t i = 0; i < count; ++i)
        {
            const auto &row = group.Rows[i];
            RowPlace place = RowPlace();
            place.Group = g;
            place.Row = (int)i;
            int extra = row.Options.empty() ? 0 : (int)row.Options.size() - 1;
            int height = layout.Height(section, i, count, extra);
            place.Box = RECT{left, m_Theme.Scale(y), right, m_Theme.Scale(y + height)};
            if (section == Section::Columns)
            {
                auto cell = layout.Column(i);
                place.Box.left = left + m_Theme.Scale(cell.Left);
                place.Box.right = cell.Right == layout.Width ? right : left + m_Theme.Scale(cell.Right);
                place.Box.top = m_Theme.Scale(y + cell.Top);
                place.Box.bottom = m_Theme.Scale(y + cell.Top + (layout.Table() ? height : 32));
            }
            if (pair)
            {
                if (!i)
                    place.Box.right = (left + right) / 2 - m_Theme.Scale(3);
                else
                    place.Box.left = (left + right) / 2 + m_Theme.Scale(3);
            }
            if (section == Section::Tabs)
            {
                int scan = max(m_Theme.Scale(86), MeasureWidth(group.Rows.back().Title, PanelFont(PanelText::Label)) + m_Theme.Scale(54));
                int end = layout.SingleColumn() ? right : right - scan;
                if (layout.SingleColumn())
                {
                    if (i + 1 == count)
                        place.Box.top += m_Theme.Scale(41);
                    else
                        place.Box.bottom -= m_Theme.Scale(41);
                }
                if (i + 1 == count)
                    place.Box.left = max(left, right - scan);
                else
                {
                    int limit = end - m_Theme.Scale(i ? 8 : 74);
                    place.Box.left = tab;
                    place.Box.right = min(limit, tab + MeasureWidth(row.Title, PanelFont(PanelText::Label)));
                    tab = place.Box.right + m_Theme.Scale(19);
                }
            }
            if (section == Section::Device)
            {
                int center = (place.Box.top + place.Box.bottom) / 2;
                place.Control = RECT{right - m_Theme.Scale(40), center - m_Theme.Scale(11),
                                     right - m_Theme.Scale(1), center + m_Theme.Scale(11)};
            }
            else if (section == Section::Editor && row.Kind != RowKind::Button)
            {
                bool hidden = i && !group.Rows.front().Selected;
                height = hidden ? 0 : i ? 78 : 95;
                place.Box.bottom = m_Theme.Scale(y + height);
                if (!hidden)
                {
                    int top = place.Box.bottom - m_Theme.Scale(52);
                    place.Control = RECT{left + m_Theme.Scale(22), top, right - m_Theme.Scale(22), top + m_Theme.Scale(42)};
                    if (i)
                        InflateRect(&place.Control, -m_Theme.Scale(10), -m_Theme.Scale(11));
                }
            }
            else if (section == Section::Editor || section == Section::Join)
            {
                int inset = m_Theme.Scale(section == Section::Editor ? 22 : 19);
                int x = left + inset, top = m_Theme.Scale(y + (section == Section::Editor ? 15 : 169));
                for (size_t a = 0; a <= row.Actions.size(); ++a)
                {
                    const auto &label = a ? row.Actions[a - 1] : row.Action;
                    int width = MeasureWidth(label, PanelFont(PanelText::Label)) + m_Theme.Scale(28);
                    if (a && x + width > right - inset)
                    {
                        x = left + inset;
                        top += m_Theme.Scale(40);
                    }
                    int end = min(x + width, right - inset);
                    place.Actions.push_back(RECT{x, top, end, top + m_Theme.Scale(33)});
                    x = end + m_Theme.Scale(10);
                }
                place.Box.bottom = top + m_Theme.Scale(50);
                height = MulDiv(place.Box.bottom, 96, dpi) - y;
            }
            else
                LayoutControl(row, place);
            m_Places.push_back(place);
            if (i + 1 == count || (!pair && section != Section::Tabs && section != Section::Columns))
                y += height;
            if (i + 1 < count && (section == Section::Services || (section == Section::Configuration && !pair)))
                y += section == Section::Services ? 5 : 6;
        }
        panel.bottom = m_Theme.Scale(y);
        m_GroupBoxes.push_back(panel);
        return panel.bottom;
    }

    void LayoutContent()
    {
        int left = ContentLeft(), right = ContentRight(), y = HeaderBottom();
        bool card = false;

        if (!m_hwnd)
            return;
        m_Places.clear();
        m_GroupBoxes.clear();
        m_GroupTitles.clear();
        m_GroupIcons.clear();
        for (size_t g = 0; g < m_Groups.size(); g++)
        {
            SettingGroup &group = m_Groups[g];
            RECT box, title;
            bool icons = false;

            for (size_t r = 0; r < group.Rows.size(); r++)
                icons = icons || ((group.Rows[r].Icon || group.Rows[r].Image) && group.Rows[r].Kind != RowKind::Hero);
            m_GroupIcons.push_back(icons);
            if (group.Network != NetworkSection::None)
            {
                y = LayoutNetwork((int)g, left, right, y);
                continue;
            }

            if (g && (!group.Title.empty() || !card))
                y += m_Theme.Scale(24) - (card ? m_Theme.Scale(4) : 0);
            card = CardGroup(group);
            SetRect(&title, left, y, right, y);
            if (!group.Title.empty() && group.Heading)
            {
                SetRect(&title, left, y, right, y + m_Theme.Scale(21));
                y = title.bottom + m_Theme.Scale(12);
            }
            else if (!group.Title.empty())
            {
                SetRect(&title, left + m_Theme.Scale(4), y, right, y + m_Theme.Scale(20));
                y = title.bottom + m_Theme.Scale(8);
            }
            m_GroupTitles.push_back(title);
            box.left = left;
            box.right = right;
            box.top = y;
            if (PreviewGroup(group))
                y = LayoutPreview((int)g, left, right, y);
            else if (PanelGroup(group))
                y = LayoutPanel((int)g, left, right, y);
            for (size_t r = 0; !PanelGroup(group) && r < group.Rows.size(); r++)
            {
                SettingRow &row = group.Rows[r];
                RowPlace place;
                int height = RowHeight(row, right - left);

                if (r)
                    y += m_Theme.Scale(2);
                place.Group = (int)g;
                place.Row = (int)r;
                SetRect(&place.Box, left, y, right, y + height);
                SetRectEmpty(&place.Control);
                SetRectEmpty(&place.Bar);
                LayoutControl(row, place);
                place.TitleLines = TextLines(row, place, row.Title, TextStyle::Body);
                place.DetailLines = TextLines(row, place, row.Detail, TextStyle::Caption);
                if (place.TitleLines > 1 || place.DetailLines > 1)
                {
                    height = max(height, m_Theme.Scale(row.Bar ? 44 : 24) + TextBlock(place));
                    place.Box.bottom = y + height;
                    place.Actions.clear();
                    LayoutControl(row, place);
                }
                if (row.Bar)
                    SetRect(&place.Bar, left + (icons ? CardText() : CardInset()), y + height - m_Theme.Scale(24),
                            right - m_Theme.Scale(16), y + height - m_Theme.Scale(12));
                m_Places.push_back(place);
                y += height;
            }
            box.bottom = y;
            m_GroupBoxes.push_back(box);
            if (!group.Footer.empty())
                y += m_Theme.Scale(30);
            if (card)
                y += m_Theme.Scale(4);
        }
        m_ContentHeight = y + m_Theme.Scale(!m_Groups.empty() && m_Groups.back().Network != NetworkSection::None ? 20 : 40);
        {
            RECT client;
            int gutter;

            GetClientRect(m_hwnd, &client);
            gutter = m_ContentHeight - HeaderBottom() > client.bottom - HeaderBottom()
                         ? GetSystemMetricsForDpi(SM_CXVSCROLL, m_Theme.Dpi())
                         : 0;
            if (gutter != m_Gutter)
            {
                m_Gutter = gutter;
                LayoutContent();
                return;
            }
        }
        ClampScroll();
    }

    int ControlWidth(int share, int preferred) const
    {
        return min(preferred, max(m_Theme.Scale(96), (ContentRight() - ContentLeft()) * share / 100));
    }

    void LayoutControl(const SettingRow &row, RowPlace &place)
    {
        RECT &rc = place.Box, &control = place.Control;
        int middle = (rc.top + rc.bottom) / 2, right = rc.right - m_Theme.Scale(16);

        switch (row.Kind)
        {
            case RowKind::Toggle:
                SetRect(&control, right - m_Theme.Scale(44), middle - m_Theme.Scale(13), right, middle + m_Theme.Scale(13));
                break;
            case RowKind::Choice:
            {
                int width;

                if (row.Style == ChoiceStyle::Gallery)
                {
                    LayoutGallery(row, place);
                    break;
                }
                width = m_Theme.Scale(140);
                if (row.Selected >= 0 && row.Selected < (int)row.Options.size())
                    width = max(width, MeasureWidth(row.Options[row.Selected], m_Theme.Font(TextStyle::Body)) +
                                           m_Theme.Scale(1 + 12 + 8 + 16 + 8 + 1));
                width = min(width, ControlWidth(45, m_Theme.Scale(300)));
                SetRect(&control, right - width, middle - m_Theme.Scale(16), right, middle + m_Theme.Scale(16));
                break;
            }
            case RowKind::Slider:
                SetRect(&control, right - ControlWidth(35, m_Theme.Scale(220)), middle - m_Theme.Scale(14), right,
                        middle + m_Theme.Scale(14));
                break;
            case RowKind::Hero:
            case RowKind::Button:
            {
                std::vector<std::wstring> actions = row.Actions;
                if (!row.Action.empty())
                    actions.insert(actions.begin(), row.Action);
                if (row.Kind == RowKind::Hero)
                {
                    right = rc.right - m_Theme.Scale(24);
                    place.Tiles = HeroLayout(row, rc).Tiles;
                }
                for (size_t i = actions.size(); i-- > 0;)
                {
                    int width = max(m_Theme.Scale(32), MeasureWidth(actions[i], m_Theme.Font(TextStyle::Body)) +
                                                        m_Theme.Scale(26));
                    RECT button = { right - width, middle - m_Theme.Scale(16), right, middle + m_Theme.Scale(16) };
                    place.Actions.insert(place.Actions.begin(), button);
                    right -= width + m_Theme.Scale(8);
                }
                if (!place.Actions.empty())
                {
                    control = place.Actions.front();
                    control.right = place.Actions.back().right;
                }
                break;
            }
            case RowKind::Navigate:
            case RowKind::Link:
                control = rc;
                break;
            case RowKind::Arrangement:
                SetRect(&control, rc.left + m_Theme.Scale(12), rc.top + m_Theme.Scale(12), rc.right - m_Theme.Scale(12),
                        rc.bottom - m_Theme.Scale(12));
                break;
            default:
                break;
        }
    }

    RECT ViewRect() const
    {
        RECT client, view;

        GetClientRect(m_hwnd, &client);
        SetRect(&view, PanelLeft(), HeaderBottom() - m_Theme.Scale(8), client.right, client.bottom);
        return view;
    }

    void InvalidateView()
    {
        RECT view = ViewRect();

        Invalidate(&view);
    }

    int MaxScroll()
    {
        RECT client;

        GetClientRect(m_hwnd, &client);
        return max(0, m_ContentHeight - HeaderBottom() - ((int)client.bottom - HeaderBottom()));
    }

    void ScrollSmooth(int delta)
    {
        if (!m_ScrollAnimating || m_Scroll != m_ScrollShown)
            m_ScrollTarget = m_Scroll;
        m_ScrollTarget = max(0, min(m_ScrollTarget + delta, MaxScroll()));
        if (m_ScrollTarget == m_Scroll)
            return;
        m_ScrollShown = m_Scroll;
        if (!m_ScrollAnimating)
        {
            m_ScrollAnimating = TRUE;
            SetTimer(m_hwnd, TIMER_SCROLL, USER_TIMER_MINIMUM, NULL);
        }
    }

    void OnScrollTimer()
    {
        int distance = m_ScrollTarget - m_Scroll;

        if (m_Scroll != m_ScrollShown || distance == 0)
        {
            KillTimer(m_hwnd, TIMER_SCROLL);
            m_ScrollAnimating = FALSE;
            return;
        }
        if (abs(distance) <= m_Theme.Scale(2))
            m_Scroll = m_ScrollTarget;
        else
            m_Scroll += distance / 3 ? distance / 3 : (distance > 0 ? 1 : -1);
        ClampScroll();
        m_ScrollShown = m_Scroll;
        InvalidateView();
        UpdateWindow(m_hwnd);
        if (m_Scroll == m_ScrollTarget)
        {
            KillTimer(m_hwnd, TIMER_SCROLL);
            m_ScrollAnimating = FALSE;
        }
    }

    void ClampScroll()
    {
        RECT client;
        int view;

        GetClientRect(m_hwnd, &client);
        view = client.bottom - HeaderBottom() + m_Theme.Scale(0);
        m_Scroll = max(0, min(m_Scroll, max(0, m_ContentHeight - HeaderBottom() - view)));
        if (m_ScrollBar)
        {
            SCROLLINFO info = { sizeof(info), SIF_RANGE | SIF_PAGE | SIF_POS };
            int width = GetSystemMetricsForDpi(SM_CXVSCROLL, m_Theme.Dpi());

            info.nMax = max(0, m_ContentHeight - HeaderBottom() - 1);
            info.nPage = (UINT)max(0, view);
            info.nPos = m_Scroll;
            SetScrollInfo(m_ScrollBar, SB_CTL, &info, TRUE);
            SetWindowPos(m_ScrollBar, NULL, client.right - width, HeaderBottom(), width,
                         max(0, (int)client.bottom - HeaderBottom() - m_Theme.Scale(4)),
                         SWP_NOZORDER | SWP_NOACTIVATE |
                         (m_ContentHeight - HeaderBottom() > view ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
        }
        if (m_Controls.empty() || GalleryControlsMatch())
            PositionControls();
        else
            CreateControls();
    }

    bool GalleryControlsMatch() const
    {
        for (size_t i = 0; i < m_Places.size(); i++)
        {
            const RowPlace &where = m_Places[i];
            const SettingRow &row = m_Groups[where.Group].Rows[where.Row];
            size_t options = 0, actions = 0, named = row.Actions.size() + (row.Action.empty() ? 0 : 1);

            if (row.Kind != RowKind::Choice || row.Style != ChoiceStyle::Gallery)
                continue;
            for (const RowControl &control : m_Controls)
            {
                if (control.Place != (int)i)
                    continue;
                if (control.Option >= 0)
                    options++;
                else if (control.Action >= 0)
                    actions++;
            }
            if (options != min(where.Options.size(), row.Options.size()) || actions != min(where.Actions.size(), named))
                return false;
        }
        return true;
    }

    RECT ScreenBox(const RECT &rc) const
    {
        RECT out = rc;
        OffsetRect(&out, 0, -m_Scroll);
        return out;
    }

    void PaintCaption(Canvas &canvas)
    {
        int size = m_Theme.Scale(20);
        RECT title = { m_Theme.Scale(18) + size + m_Theme.Scale(10), 0, PanelLeft(), CaptionHeight() };
        HICON icon = (HICON)LoadImageW(Instance, MAKEINTRESOURCEW(IDI_SYSTEMSETTINGS), IMAGE_ICON, size, size, 0);

        canvas.Graphics().Flush(Gdiplus::FlushIntentionSync);
        if (m_Theme.IsFlat())
        {
            title.left = m_Theme.Scale(46);
            title.bottom = m_Theme.Scale(36);
        }
        else if (icon)
            DrawIconEx(canvas.Dc(), m_Theme.Scale(18), (CaptionHeight() - size) / 2, icon, size, size, 0, NULL, DI_NORMAL);
        if (icon)
            DestroyIcon(icon);
        canvas.GlassText(Str(IDS_APP_TITLE).c_str(), title,
                         GlassFont(m_Theme.IsFlat() ? TextStyle::Caption : TextStyle::BodyStrong),
                         IsActive() ? Glass(GlassTone::Text) : Glass(GlassTone::TextSecondary),
                         DT_SINGLELINE | DT_VCENTER | DT_LEFT);
    }

    void PaintSearch(Canvas &canvas)
    {
        RECT pill = SearchRect(), glyph;
        const Palette &c = m_Theme.Colors();
        float radius = (pill.bottom - pill.top) / 2.0f;
        HTHEME theme = m_Theme.SchemeSelection() ? OpenThemeData(m_hwnd, L"Edit") : NULL;
        BOOL focused = GetFocus() == m_Search, glass = SearchOnGlass();

        if (theme)
        {
            canvas.Graphics().Flush(Gdiplus::FlushIntentionSync);
            DrawThemeBackground(theme, canvas.Dc(), EP_EDITTEXT, focused ? ETS_FOCUSED : ETS_NORMAL, &pill, NULL);
            CloseThemeData(theme);
        }
        else if (m_Theme.IsFlat())
        {
            RECT inner = pill, line = pill;

            InflateRect(&inner, -1, -1);
            canvas.FillRound(pill, m_Theme.ScaleF(4.0f), c.CardBorder);
            if (focused)
            {
                /* The accent line keeps the box's bottom corners */
                canvas.FillRound(pill, m_Theme.ScaleF(4.0f), c.Accent);
                line.bottom -= m_Theme.Scale(2);
                canvas.FillRound(line, m_Theme.ScaleF(4.0f), c.CardBorder);
                inner.bottom = line.bottom;
            }
            canvas.FillRound(inner, m_Theme.ScaleF(3.0f), c.Card);
        }
        else if (glass)
        {
            RECT inner = pill;

            InflateRect(&inner, -1, -1);
            if (focused)
                canvas.FillRound(inner, radius - 1.0f, c.ControlFillFocus);
            else
                canvas.GlassFill(inner, radius - 1.0f, c.InputGlassFill, c.InputGlassFillOpacity);
            canvas.GlassFill(pill, radius, c.InputGlassStroke, c.InputGlassStrokeOpacity, 1.0f);
        }
        else
        {
            canvas.FillRound(pill, radius, c.ControlStroke);
            InflateRect(&pill, -1, -1);
            canvas.FillRound(pill, radius - 1.0f, c.ControlFill);
            InflateRect(&pill, 1, 1);
        }
        SetRect(&glyph, pill.left + m_Theme.Scale(1 + 12), 0, pill.left + m_Theme.Scale(1 + 12 + 16), 0);
        if (m_Theme.IsFlat())
            SetRect(&glyph, pill.right - m_Theme.Scale(10 + 16), 0, pill.right - m_Theme.Scale(10), 0);
        glyph.top = (pill.top + pill.bottom - m_Theme.Scale(16)) / 2;
        glyph.bottom = glyph.top + m_Theme.Scale(16);
        canvas.Icon(L"search_16_regular", glyph, c.TextSecondary);
        if (!glass || focused)
        {
            RECT content = { pill.left + (LONG)radius, pill.top + 1, pill.right - (LONG)radius, pill.bottom - 1 };

            canvas.Graphics().Flush(Gdiplus::FlushIntentionSync);
            MarkGlassContent(canvas.Dc(), content);
        }
    }

    void CenterIcon(Canvas &canvas, const RECT &box, int size, LPCWSTR name, COLORREF color)
    {
        RECT glyph;
        glyph.left = box.left + (box.right - box.left - size) / 2;
        glyph.top = box.top + (box.bottom - box.top - size) / 2;
        glyph.right = glyph.left + size;
        glyph.bottom = glyph.top + size;
        canvas.Icon(name, glyph, color);
    }

    void PaintAccount(Canvas &canvas)
    {
        RECT tile = AccountRect(), avatar, name, kind;

        int top = (tile.top + tile.bottom - m_AccountTextHeight) / 2;

        if (m_HotAccount || TopLevel(m_Page) == PageId::Accounts)
            canvas.FillRound(tile, m_Theme.ScaleF(m_Theme.IsFlat() ? 4.0f : 8.0f), SideTint(TopLevel(m_Page) == PageId::Accounts));
        SetRect(&avatar, tile.left + m_Theme.Scale(10), (tile.top + tile.bottom - m_Theme.Scale(44)) / 2,
                tile.left + m_Theme.Scale(54), (tile.top + tile.bottom + m_Theme.Scale(44)) / 2);
        if (m_Theme.IsFlat())
        {
            SetRect(&avatar, tile.left + m_Theme.Scale(8), (tile.top + tile.bottom - m_Theme.Scale(48)) / 2,
                    tile.left + m_Theme.Scale(56), (tile.top + tile.bottom + m_Theme.Scale(48)) / 2);
            canvas.FillRound(avatar, m_Theme.ScaleF(24.0f), Over(PaneColor(), m_Theme.Colors().Accent, 26));
            CenterIcon(canvas, avatar, m_Theme.Scale(20), L"person_20_regular", m_Theme.Colors().Accent);
        }
        else
        {
            canvas.FillRound(avatar, m_Theme.ScaleF(22.0f), GlassTint(26));
            CenterIcon(canvas, avatar, m_Theme.Scale(20), L"person_20_regular", Glass(GlassTone::Text));
        }
        name.left = avatar.right + m_Theme.Scale(12);
        name.right = name.left + AccountTextWidth();
        name.top = top;
        name.bottom = top + m_NameHeight;
        canvas.GlassText(m_User, name, GlassFont(TextStyle::BodyStrong), Glass(GlassTone::Text),
                         DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
        kind = name;
        kind.top = name.bottom;
        kind.bottom = top + m_AccountTextHeight;
        canvas.GlassText(AccountKind().c_str(), kind, GlassFont(TextStyle::Caption), Glass(GlassTone::TextSecondary), DT_WORDBREAK);
    }

    void PaintHeader(Canvas &canvas)
    {
        RECT rc = HeaderRect();
        std::vector<RECT> crumbs, separators;

        CrumbLayout(crumbs, separators);
        if (crumbs.empty())
        {
            canvas.Text(m_Title.c_str(), rc, m_Theme.Font(TextStyle::Title), m_Theme.Colors().Text,
                        DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
            return;
        }
        for (const RECT &separator : separators)
            canvas.Icon(L"chevron_right_20_regular", separator, m_Theme.Colors().TextTertiary);
        rc = crumbs.back();
        InflateRect(&rc, -m_Theme.Scale(8), 0);
        canvas.Text(m_Title.c_str(), rc, m_Theme.Font(TextStyle::Title), m_Theme.Colors().Text,
                    DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
    }

    RECT HeaderRect() const
    {
        int top = !m_Groups.empty() && m_Groups.front().Network != NetworkSection::None ? 52 : 50;

        if (m_Theme.IsFlat())
            top -= 10;
        return {ContentLeft(), m_Theme.Scale(top), ContentRight(), m_Theme.Scale(top + 36)};
    }

    void PaintContent(Canvas &canvas, const RECT &client, const RECT &paint)
    {
        const Palette &c = m_Theme.Colors();
        RECT header = HeaderRect(), view = ViewRect(), part;
        HRGN clip;

        if (IntersectRect(&part, &header, &paint))
            PaintHeader(canvas);
        if (!IntersectRect(&view, &view, &paint))
            return;
        clip = CreateRectRgnIndirect(&view);
        SelectClipRgn(canvas.Dc(), clip);
        canvas.Graphics().SetClip(Gdiplus::Rect(view.left, view.top, view.right - view.left, view.bottom - view.top));
        for (size_t g = 0; g < m_Groups.size(); g++)
        {
            RECT title = ScreenBox(m_GroupTitles[g]), box = ScreenBox(m_GroupBoxes[g]), extent;

            UnionRect(&extent, &title, &box);
            extent.bottom += m_Theme.Scale(28);
            if (!IntersectRect(&part, &extent, &view))
                continue;
            if (m_Groups[g].Network == NetworkSection::Columns)
            {
                std::wstring count = Format(IDS_NET_COUNT, m_AdapterSummary.Connected, m_AdapterSummary.Total);
                RECT summary = title;
                summary.right -= m_Theme.Scale(2);
                if (NetworkLayout{MulDiv(box.right - box.left, 96, m_Theme.Dpi())}.SingleColumn())
                    OffsetRect(&summary, 0, m_Theme.Scale(20));
                else
                {
                    summary.left = max(title.left, summary.right - MeasureWidth(count, PanelFont(PanelText::Label)));
                    title.right = summary.left - m_Theme.Scale(8);
                }
                canvas.Text(count.c_str(), summary, PanelFont(PanelText::Label), c.TextSecondary,
                            DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_END_ELLIPSIS);
            }
            if (m_Groups[g].Network == NetworkSection::Profiles)
            {
                RECT button = {title.right + m_Theme.Scale(10), title.top + m_Theme.Scale(1),
                               title.right + m_Theme.Scale(153), title.bottom - m_Theme.Scale(2)};
                canvas.FillRound(button, m_Theme.ScaleF(6), c.ControlFill);
                canvas.Icon(L"add_16_regular", RECT{button.left + m_Theme.Scale(9), button.top + m_Theme.Scale(8),
                            button.left + m_Theme.Scale(25), button.top + m_Theme.Scale(24)}, c.TextDisabled);
                button.left += m_Theme.Scale(30);
                canvas.Text(Str(IDS_VPN_ADD).c_str(), button, PanelFont(PanelText::Label), c.TextDisabled,
                            DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
            }
            if (!m_Groups[g].Title.empty())
                canvas.Text(m_Groups[g].Title.c_str(), title,
                            m_Groups[g].Network != NetworkSection::None ? PanelFont(PanelText::NetworkHeading) :
                            m_Groups[g].Heading ? PanelFont(PanelText::Heading) : m_Theme.Font(TextStyle::BodyStrong), c.Text,
                            DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
            if (m_Groups[g].Rows.empty())
                continue;
            if (!m_Groups[g].Footer.empty())
            {
                RECT footer = { box.left + m_Theme.Scale(4), box.bottom + m_Theme.Scale(6), box.right, box.bottom + m_Theme.Scale(28) };
                canvas.Text(m_Groups[g].Footer.c_str(), footer, m_Theme.Font(TextStyle::Caption), c.TextSecondary,
                            DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
            }
        }
        for (size_t i = 0; i < m_Places.size(); i++)
        {
            RECT box = ScreenBox(m_Places[i].Box);
            if (!IntersectRect(&part, &box, &view))
                continue;
            PaintRow(canvas, (int)i);
        }
        canvas.Graphics().ResetClip();
        SelectClipRgn(canvas.Dc(), NULL);
        DeleteObject(clip);
    }

    void PaintRow(Canvas &canvas, int place)
    {
        const Palette &c = m_Theme.Colors();
        RowPlace &where = m_Places[place];
        SettingRow &row = m_Groups[where.Group].Rows[where.Row];
        RECT rc = ScreenBox(where.Box), control = ScreenBox(where.Control), text;
        COLORREF title = row.Enabled ? c.Text : c.TextDisabled, detail = row.Enabled ? c.TextSecondary : c.TextDisabled;
        int textLeft = rc.left + CardInset(), textRight;

        if (row.Kind == RowKind::Navigate || row.Kind == RowKind::Link || row.Kind == RowKind::Arrangement)
            return;
        if (m_Groups[where.Group].Network != NetworkSection::None)
        {
            NetworkCanvas(canvas).Row(m_Groups[where.Group], where.Row, rc, false, false);
            if (row.Kind == RowKind::Toggle || row.Kind == RowKind::Choice)
            {
                for (const auto &item : m_Controls)
                    if (item.Place == place)
                        PaintFocusRing(canvas, item.Window, m_Theme.ScaleF(row.Kind == RowKind::Toggle ? 11.0f : 4.0f));
            }
            return;
        }
        if (PreviewGroup(m_Groups[where.Group]))
        {
            PaintPreviewRow(canvas, place);
            return;
        }
        if (PanelGroup(m_Groups[where.Group]))
        {
            PaintPanelRow(canvas, place);
            return;
        }
        if (row.Kind == RowKind::Choice && row.Style == ChoiceStyle::Gallery)
        {
            PaintGalleryRings(canvas, row, where);
            return;
        }
        PaintRowCard(canvas.Graphics(), where, rc, c.Card);
        if (row.Kind == RowKind::Hero)
        {
            PaintHero(canvas, row, rc);
            return;
        }
        if (row.Kind == RowKind::Toggle || (row.Kind == RowKind::Choice && row.Style == ChoiceStyle::List))
        {
            for (const RowControl &item : m_Controls)
            {
                if (item.Place == place && item.Option < 0 && item.Action == -1)
                    PaintFocusRing(canvas, item.Window, m_Theme.ScaleF(row.Kind == RowKind::Toggle ? 13.0f : 4.0f));
            }
        }
        if (row.Kind == RowKind::Text)
        {
            text = rc;
            InflateRect(&text, -m_Theme.Scale(16), -m_Theme.Scale(14));
            canvas.Text(row.Title.c_str(), text, m_Theme.Font(TextStyle::Body), detail, DT_WORDBREAK | DT_LEFT);
            return;
        }
        if (row.Image || row.Icon)
        {
            RECT glyph;
            int size = m_Theme.Scale(20);
            glyph.left = rc.left + CardInset();
            glyph.top = rc.top + (rc.bottom - rc.top - size) / 2;
            glyph.right = glyph.left + size;
            glyph.bottom = glyph.top + size;
            if (row.Image)
            {
                canvas.Graphics().Flush(Gdiplus::FlushIntentionSync);
                DrawIconEx(canvas.Dc(), glyph.left - m_Theme.Scale(2), glyph.top - m_Theme.Scale(2), row.Image,
                           size + m_Theme.Scale(4), size + m_Theme.Scale(4), 0, NULL, DI_NORMAL);
            }
            else
                canvas.Icon(row.Icon, glyph, row.Enabled ? c.Glyph : c.TextDisabled);
            textLeft = rc.left + CardText();
        }
        if (m_GroupIcons[where.Group])
            textLeft = rc.left + CardText();
        if (row.Kind == RowKind::Info)
        {
            int valueWidth = row.Value.empty() ? 0 : min(MeasureWidth(row.Value, m_Theme.Font(TextStyle::Body)),
                                                          (rc.right - textLeft) / 2);
            RECT value = { rc.right - m_Theme.Scale(16) - valueWidth, rc.top, rc.right - m_Theme.Scale(16), rc.bottom };

            if (valueWidth)
                canvas.Text(row.Value.c_str(), value, m_Theme.Font(TextStyle::Body), detail,
                            DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_END_ELLIPSIS);
        }
        if (row.Kind == RowKind::Slider)
        {
            std::wstring label = row.Label ? row.Label(row.Position) : row.Value;
            if (!label.empty())
            {
                int width = MeasureWidth(label, m_Theme.Font(TextStyle::Body));
                RECT value = { control.left - m_Theme.Scale(12) - width, rc.top, control.left - m_Theme.Scale(12), rc.bottom };
                canvas.Text(label.c_str(), value, m_Theme.Font(TextStyle::Body), detail,
                            DT_SINGLELINE | DT_VCENTER | DT_RIGHT);
            }
        }
        TextColumn(row, where, rc, control, &textLeft, &textRight);
        canvas.Graphics().Flush(Gdiplus::FlushIntentionSync);
        SetBkMode(canvas.Dc(), TRANSPARENT);
        DrawRowText(canvas, row, where, rc, textLeft, textRight, title, detail);
    }

    /* Around a tile whose picture starts at x, y. The ring of a flat theme stands 2 px off the picture. */
    void DrawGalleryRing(Gdiplus::Graphics &graphics, float x, float y, float width)
    {
        bool flat = m_Theme.IsFlat();
        float ring = m_Theme.ScaleF(flat ? 2.0f : 3.0f), radius = m_Theme.ScaleF(flat ? 4.0f : 8.0f);
        float out = (flat ? m_Theme.ScaleF(2.0f) : 0.0f) + ring / 2.0f;
        Gdiplus::Pen pen(Opaque(m_Theme.Colors().Accent), ring);
        Gdiplus::GraphicsPath path(Gdiplus::FillModeAlternate);

        RoundPath(path, Gdiplus::RectF(x - out, y - out, width + 2.0f * out, (float)m_Theme.Scale(100) + 2.0f * out),
                  radius + out);
        graphics.DrawPath(&pen, &path);
    }

    void PaintGalleryRings(Canvas &canvas, const SettingRow &row, const RowPlace &where)
    {
        RECT tile;

        if (row.Selected < 0 || row.Selected >= (int)where.Options.size())
            return;
        tile = ScreenBox(where.Options[row.Selected]);
        DrawGalleryRing(canvas.Graphics(), (float)tile.left, (float)tile.top, (float)(tile.right - tile.left));
    }

    void DrawTileFocus(Gdiplus::Graphics &graphics, const DRAWITEMSTRUCT *item, float width, float height, float radius)
    {
        float s = m_Theme.ScaleF(1.0f);
        Gdiplus::Pen outer(Gdiplus::Color(0xE6, 0xFF, 0xFF, 0xFF), 2.0f * s), inner(Gdiplus::Color(0x99, 0, 0, 0), s);
        Gdiplus::GraphicsPath innerPath(Gdiplus::FillModeAlternate), outerPath(Gdiplus::FillModeAlternate);

        if (!(item->itemState & ODS_FOCUS) || (item->itemState & ODS_NOFOCUSRECT))
            return;
        RoundPath(innerPath, Gdiplus::RectF(2.5f * s, 2.5f * s, width - 5.0f * s, height - 5.0f * s), radius - 2.0f * s);
        RoundPath(outerPath, Gdiplus::RectF(4.0f * s, 4.0f * s, width - 8.0f * s, height - 8.0f * s), radius - 3.0f * s);
        graphics.DrawPath(&inner, &innerPath);
        graphics.DrawPath(&outer, &outerPath);
    }

    void DrawPictureOption(const RowControl &control, const SettingRow &row, const DRAWITEMSTRUCT *item)
    {
        const Palette &c = m_Theme.Colors();
        RECT rc = item->rcItem, caption;
        Canvas canvas(item->hDC, rc);
        Gdiplus::Graphics &graphics = canvas.Graphics();
        float width = (float)(rc.right - rc.left), height = (float)m_Theme.Scale(100);
        float radius = m_Theme.ScaleF(m_Theme.IsFlat() ? 4.0f : 8.0f);
        Gdiplus::RectF box(0.0f, 0.0f, width, height);

        canvas.Fill(rc, PaneColor());
        if (control.Option < (int)row.Pictures.size() && row.Pictures[control.Option])
            FillCover(graphics, row.Pictures[control.Option], box, radius);
        else
            FillRoundF(graphics, box, radius, Opaque(c.ControlFill));
        /* The tile also covers the space below its picture, where the bottom of the ring is */
        if (control.Option == row.Selected && m_Theme.IsFlat())
            DrawGalleryRing(graphics, 0.0f, 0.0f, width);
        else if (control.Option == row.Selected)
        {
            int size = m_Theme.Scale(22), glyph = m_Theme.Scale(12);
            RECT badge = { rc.right - m_Theme.Scale(6) - size, m_Theme.Scale(6), rc.right - m_Theme.Scale(6), m_Theme.Scale(6) + size };
            RECT mark = { (badge.left + badge.right - glyph) / 2, (badge.top + badge.bottom - glyph) / 2, 0, 0 };

            mark.right = mark.left + glyph;
            mark.bottom = mark.top + glyph;
            canvas.FillEllipse(badge, c.Accent);
            canvas.Icon(L"checkmark_12_filled", mark, c.AccentText);
        }
        if (item->itemState & ODS_DISABLED)
        {
            Gdiplus::SolidBrush veil(Gdiplus::Color(153, GetRValue(PaneColor()), GetGValue(PaneColor()), GetBValue(PaneColor())));

            graphics.FillRectangle(&veil, Gdiplus::RectF(0.0f, 0.0f, width, (float)(rc.bottom - rc.top)));
        }
        DrawTileFocus(graphics, item, width, height, radius);
        SetRect(&caption, 0, m_Theme.Scale(100 + 6), rc.right, rc.bottom);
        canvas.Text(row.Options[control.Option].c_str(), caption, m_Theme.Font(TextStyle::Caption), c.TextSecondary,
                    DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
    }

    void DrawGalleryAction(const RowControl &control, const SettingRow &row, const DRAWITEMSTRUCT *item)
    {
        const Palette &c = m_Theme.Colors();
        RECT rc = item->rcItem;
        Canvas canvas(item->hDC, rc);
        Gdiplus::Graphics &graphics = canvas.Graphics();
        BOOL hot = item->hwndItem == m_HotRow;

        canvas.Fill(rc, PaneColor());
        if (control.Action == 0)
        {
            float s = m_Theme.ScaleF(1.0f), width = (float)(rc.right - rc.left), height = (float)m_Theme.Scale(100);
            Gdiplus::Pen dash(Opaque(c.ControlStrongStroke), 2.0f * s);
            Gdiplus::REAL pattern[] = { 2.5f, 1.0f };
            Gdiplus::GraphicsPath path(Gdiplus::FillModeAlternate);
            int icon = m_Theme.Scale(20), block = icon + m_Theme.Scale(6 + 15), top = (m_Theme.Scale(100) - block) / 2;
            RECT glyph = { (rc.right - icon) / 2, top, (rc.right - icon) / 2 + icon, top + icon };
            RECT label = { 0, glyph.bottom + m_Theme.Scale(6), rc.right, glyph.bottom + m_Theme.Scale(6 + 15) };
            RECT caption = { 0, m_Theme.Scale(100 + 6), rc.right, rc.bottom };

            dash.SetDashPattern(pattern, _countof(pattern));
            RoundPath(path, Gdiplus::RectF(s, s, width - 2.0f * s, height - 2.0f * s), m_Theme.ScaleF(8.0f) - s);
            graphics.DrawPath(&dash, &path);
            canvas.Icon(L"add_20_regular", glyph, c.Text);
            canvas.Text(row.Action.c_str(), label, m_Theme.Font(TextStyle::Caption), c.Text,
                        DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_END_ELLIPSIS);
            canvas.Text(row.Detail.c_str(), caption, m_Theme.Font(TextStyle::Caption), c.TextTertiary,
                        DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
            DrawTileFocus(graphics, item, width, height, m_Theme.ScaleF(8.0f));
            return;
        }
        if (control.Action == 1 && !row.Actions.empty())
        {
            HFONT heading = PanelFont(PanelText::Heading), label = PanelFont(PanelText::Label);
            TEXTMETRICW big = {}, link = {};
            HDC hdc = canvas.Dc();
            HGDIOBJ old = SelectObject(hdc, heading);
            RECT text = rc;

            GetTextMetricsW(hdc, &big);
            SelectObject(hdc, label);
            GetTextMetricsW(hdc, &link);
            SelectObject(hdc, old);
            text.top = (rc.bottom - rc.top - (big.tmAscent + big.tmDescent)) / 2 + big.tmAscent - link.tmAscent;
            canvas.Text(row.Actions[0].c_str(), text, label, hot ? ShiftLightness(c.Accent, m_Theme.IsDark() ? 0.08 : -0.08) : c.Accent,
                        DT_SINGLELINE | DT_TOP | DT_RIGHT);
            if ((item->itemState & ODS_FOCUS) && !(item->itemState & ODS_NOFOCUSRECT))
                DrawFocusRect(canvas.Dc(), &rc);
        }
    }

    void PaintPanelRow(Canvas &canvas, int place)
    {
        const Palette &c = m_Theme.Colors();
        const RowPlace &where = m_Places[place];
        const SettingRow &row = m_Groups[where.Group].Rows[where.Row];
        Gdiplus::Graphics &graphics = canvas.Graphics();
        float s = m_Theme.ScaleF(1.0f);

        if (row.Kind == RowKind::Hero)
        {
            RECT card = ScreenBox(where.Box), screen = ScreenBox(where.Control), text = ScreenBox(where.Bar), line;
            Gdiplus::RectF box((float)card.left, (float)card.top, (float)(card.right - card.left), (float)(card.bottom - card.top));
            Gdiplus::RectF image((float)screen.left, (float)screen.top, (float)(screen.right - screen.left),
                                 (float)(screen.bottom - screen.top));
            float bezel = m_Theme.ScaleF(9.0f), strip = m_Theme.ScaleF(20.0f), square = m_Theme.ScaleF(10.0f);
            float gap = m_Theme.ScaleF(6.0f), middle = image.X + image.Width / 2.0f, neck = image.GetBottom() + bezel;
            Gdiplus::RectF frame(image.X - bezel, image.Y - bezel, image.Width + 2.0f * bezel, image.Height + 2.0f * bezel);
            Gdiplus::GraphicsPath bar(Gdiplus::FillModeAlternate);
            Gdiplus::SolidBrush shade(Gdiplus::Color(0xC7, 20, 18, 16));

            FillRoundF(graphics, box, m_Theme.ScaleF(10.0f), Opaque(c.CardBorder));
            FillRoundF(graphics, Gdiplus::RectF(box.X + s, box.Y + s, box.Width - 2.0f * s, box.Height - 2.0f * s),
                       m_Theme.ScaleF(10.0f) - s, Opaque(c.Card));
            FillRoundF(graphics, frame, m_Theme.ScaleF(10.0f), Gdiplus::Color(0x3A, 0x35, 0x2F));
            FillRoundF(graphics, Gdiplus::RectF(frame.X + s, frame.Y + s, frame.Width - 2.0f * s, frame.Height - 2.0f * s),
                       m_Theme.ScaleF(10.0f) - s, Gdiplus::Color(0x0E, 0x0D, 0x0C));
            if (row.Picture)
                FillCover(graphics, row.Picture, image, m_Theme.ScaleF(4.0f));
            else
                FillRoundF(graphics, image, m_Theme.ScaleF(4.0f), Opaque(row.Colors.empty() ? GetSysColor(COLOR_DESKTOP) : row.Colors[0]));
            RoundPath(bar, Gdiplus::RectF(image.X, image.GetBottom() - strip, image.Width, strip), 0.0f, m_Theme.ScaleF(4.0f));
            graphics.FillPath(&shade, &bar);
            for (int i = 0; i < 4; i++)
            {
                Gdiplus::RectF cell(middle - (4.0f * square + 3.0f * gap) / 2.0f + i * (square + gap),
                                    image.GetBottom() - strip / 2.0f - square / 2.0f, square, square);

                FillRoundF(graphics, cell, m_Theme.ScaleF(2.0f), i ? Gdiplus::Color(0x6B, 0x64, 0x5B) : Opaque(c.Accent));
            }
            {
                Gdiplus::SolidBrush stand(Gdiplus::Color(0x34, 0x30, 0x2B));

                graphics.FillRectangle(&stand, Gdiplus::RectF(middle - m_Theme.ScaleF(9.0f), neck, m_Theme.ScaleF(18.0f),
                                                              m_Theme.ScaleF(16.0f)));
                FillRoundF(graphics, Gdiplus::RectF(middle - m_Theme.ScaleF(55.0f), neck + m_Theme.ScaleF(16.0f),
                                                    m_Theme.ScaleF(110.0f), m_Theme.ScaleF(6.0f)),
                           m_Theme.ScaleF(3.0f), Gdiplus::Color(0x34, 0x30, 0x2B));
            }
            SetRect(&line, text.left, text.top, text.right, text.top + m_Theme.Scale(27));
            canvas.Text(row.Title.c_str(), line, PanelFont(PanelText::Title), c.Text,
                        DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
            SetRect(&line, text.left, line.bottom + m_Theme.Scale(4), text.right, line.bottom + m_Theme.Scale(4 + 16));
            canvas.Text(row.Detail.c_str(), line, PanelFont(PanelText::Label), c.TextSecondary,
                        DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
            return;
        }
        if (row.Kind == RowKind::Choice)
        {
            RECT label = ScreenBox(where.Bar), track = ScreenBox(where.Control);
            Gdiplus::RectF box((float)track.left, (float)track.top, (float)(track.right - track.left),
                               (float)(track.bottom - track.top));

            canvas.Text(row.Title.c_str(), label, PanelFont(PanelText::Label), c.TextSecondary,
                        DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
            FillRoundF(graphics, box, m_Theme.ScaleF(6.0f), Opaque(c.ControlStroke));
            FillRoundF(graphics, Gdiplus::RectF(box.X + s, box.Y + s, box.Width - 2.0f * s, box.Height - 2.0f * s),
                       m_Theme.ScaleF(6.0f) - s, Opaque(PaneColor()));
        }
        for (const RowControl &item : m_Controls)
        {
            if (item.Place == place)
                PaintFocusRing(canvas, item.Window, m_Theme.ScaleF(row.Kind == RowKind::Toggle ? 3.0f : row.Kind == RowKind::Button ? 6.0f : 4.0f));
        }
    }

    void DrawSegment(const RowControl &control, const SettingRow &row, const DRAWITEMSTRUCT *item)
    {
        const Palette &c = m_Theme.Colors();
        RECT rc = item->rcItem;
        Canvas canvas(item->hDC, rc);
        BOOL dark = m_Theme.IsDark(), hot = item->hwndItem == m_HotRow, checked = control.Option == row.Selected;
        COLORREF ink = dark ? RGB(0xFF, 0xFF, 0xFF) : RGB(0, 0, 0);
        COLORREF fill = checked ? (dark ? Over(c.Card, ink, 0x17) : c.Card) : hot ? Over(PaneColor(), ink, 0x0A) : PaneColor();

        canvas.Fill(rc, PaneColor());
        if (fill != PaneColor())
            FillRoundF(canvas.Graphics(), Gdiplus::RectF(0.0f, 0.0f, (float)rc.right, (float)rc.bottom), m_Theme.ScaleF(4.0f),
                       Opaque(fill));
        canvas.Text(row.Options[control.Option].c_str(), rc, PanelFont(PanelText::Label),
                    (item->itemState & ODS_DISABLED) ? c.TextDisabled : c.Text, DT_SINGLELINE | DT_VCENTER | DT_CENTER);
    }

    void DrawAccentButton(const SettingRow &row, const DRAWITEMSTRUCT *item)
    {
        const Palette &c = m_Theme.Colors();
        RECT rc = item->rcItem;
        Canvas canvas(item->hDC, rc);
        BOOL dark = m_Theme.IsDark(), enabled = !(item->itemState & ODS_DISABLED);
        BOOL pressed = enabled && (item->itemState & ODS_SELECTED), hot = enabled && item->hwndItem == m_HotRow;
        COLORREF fill = pressed ? ShiftLightness(c.Accent, dark ? -0.08 : 0.09) : hot ? ShiftLightness(c.Accent, dark ? -0.04 : 0.045) : c.Accent;

        canvas.Fill(rc, c.Card);
        FillRoundF(canvas.Graphics(), Gdiplus::RectF(0.0f, 0.0f, (float)rc.right, (float)rc.bottom), m_Theme.ScaleF(6.0f),
                   Opaque(enabled ? fill : c.ControlFill));
        canvas.Text(row.Action.c_str(), rc, PanelFont(PanelText::Button), enabled ? c.AccentText : c.TextDisabled,
                    DT_SINGLELINE | DT_VCENTER | DT_CENTER);
    }

    void DrawCheckbox(HWND hwnd, HDC hdc, const SettingRow &row)
    {
        const Palette &c = m_Theme.Colors();
        RECT rc, label;
        BOOL on = (SendMessageW(hwnd, BM_GETSTATE, 0, 0) & BST_CHECKED) != 0, enabled = IsWindowEnabled(hwnd);
        int size = m_Theme.Scale(16), glyph = m_Theme.Scale(12);

        GetClientRect(hwnd, &rc);
        {
            Canvas canvas(hdc, rc);
            int top = (rc.bottom - size) / 2;
            Gdiplus::RectF box(0.0f, (float)top, (float)size, (float)size);
            float s = m_Theme.ScaleF(1.0f), radius = m_Theme.ScaleF(3.0f);

            canvas.Fill(rc, c.Card);
            if (on)
            {
                RECT mark = { (size - glyph) / 2, top + (size - glyph) / 2, (size - glyph) / 2 + glyph, top + (size - glyph) / 2 + glyph };

                FillRoundF(canvas.Graphics(), box, radius, Opaque(enabled ? c.Accent : c.TextDisabled));
                canvas.Icon(L"checkmark_12_filled", mark, c.AccentText);
            }
            else
            {
                FillRoundF(canvas.Graphics(), box, radius, Opaque(c.ControlStrongStroke));
                FillRoundF(canvas.Graphics(), Gdiplus::RectF(box.X + s, box.Y + s, box.Width - 2.0f * s, box.Height - 2.0f * s),
                           radius - s, Opaque(c.Card));
            }
            SetRect(&label, size + m_Theme.Scale(8), 0, rc.right, rc.bottom);
            canvas.Text(row.Title.c_str(), label, PanelFont(PanelText::Label), enabled ? c.Text : c.TextDisabled,
                        DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
        }
    }

    static bool PanelGroup(const SettingGroup &group)
    {
        return group.Panel && !group.Rows.empty() && group.Rows[0].Kind == RowKind::Hero;
    }

    static bool PreviewGroup(const SettingGroup &group)
    {
        return PanelGroup(group) && group.Rows[0].Preview;
    }

    static bool CardGroup(const SettingGroup &group)
    {
        return PanelGroup(group) || (group.Rows.size() == 1 && group.Rows[0].Kind == RowKind::Hero);
    }

    int TextBlock(const RowPlace &where) const
    {
        return max(1, where.TitleLines) * m_Theme.Scale(20) +
               (where.DetailLines ? m_Theme.Scale(1) + where.DetailLines * m_Theme.Scale(16) : 0);
    }

    int TextTop(const RECT &rc, const SettingRow &row, const RowPlace &where) const
    {
        return (rc.top + rc.bottom - TextBlock(where)) / 2 - (row.Bar ? m_Theme.Scale(10) : 0);
    }

    std::vector<std::wstring> WrapLines(const std::wstring &text, HFONT font, int width)
    {
        std::vector<std::wstring> lines;
        HDC dc = GetDC(m_hwnd);
        HGDIOBJ old = SelectObject(dc, font);
        size_t start = 0;

        while (start < text.size())
        {
            size_t end = start, fit = start, breakAt = std::wstring::npos;
            SIZE size;

            while (end < text.size())
            {
                bool cjk = text[end] >= 0x2E80;

                if (text[end] == L' ')
                {
                    breakAt = end++;
                    continue;
                }
                if (cjk && end > start)
                    breakAt = end;
                if (!GetTextExtentPoint32W(dc, text.c_str() + start, (int)(end + 1 - start), &size) || size.cx > width)
                    break;
                end++;
                if (cjk || Hyphen(text, end - 1))
                    breakAt = end;
                fit = end;
            }
            if (end >= text.size())
                breakAt = text.size();
            else if (breakAt == std::wstring::npos || breakAt <= start)
                breakAt = max(fit, start + 1);
            end = breakAt;
            while (end > start && text[end - 1] == L' ')
                end--;
            lines.push_back(text.substr(start, end - start));
            start = breakAt;
            while (start < text.size() && text[start] == L' ')
                start++;
        }
        SelectObject(dc, old);
        ReleaseDC(m_hwnd, dc);
        return lines;
    }

    void TextColumn(const SettingRow &row, const RowPlace &where, const RECT &rc, const RECT &control, int *left,
                    int *right)
    {
        bool button = row.Kind == RowKind::Navigate || row.Kind == RowKind::Link;
        int l = rc.left + CardInset(), r = rc.right - m_Theme.Scale(16);

        if (row.Image || row.Icon || row.Kind == RowKind::Link || m_GroupIcons[where.Group])
            l = rc.left + CardText();
        if (button)
        {
            if (row.Kind == RowKind::Navigate && row.Target != PageId::None)
                r -= m_Theme.Scale(32);
            if (!row.Value.empty())
                r -= min(MeasureWidth(row.Value, m_Theme.Font(TextStyle::Body)), (r - l) / 2) + m_Theme.Scale(16);
        }
        else
        {
            if (!IsRectEmpty(&control))
                r = control.left - m_Theme.Scale(16);
            if (row.Kind == RowKind::Info && !row.Value.empty())
                r = rc.right - m_Theme.Scale(32) -
                    min(MeasureWidth(row.Value, m_Theme.Font(TextStyle::Body)), (rc.right - l) / 2);
            if (row.Kind == RowKind::Slider)
            {
                std::wstring label = row.Label ? row.Label(row.Position) : row.Value;

                if (!label.empty())
                    r = control.left - m_Theme.Scale(28) - MeasureWidth(label, m_Theme.Font(TextStyle::Body));
            }
        }
        *left = l;
        *right = r;
    }

    int TextLines(const SettingRow &row, const RowPlace &where, const std::wstring &text, TextStyle style)
    {
        int left, right;

        if (text.empty() || row.Kind == RowKind::Hero || row.Kind == RowKind::Text ||
            (row.Kind == RowKind::Choice && row.Style == ChoiceStyle::Gallery))
            return 0;
        TextColumn(row, where, where.Box,
                   row.Kind == RowKind::Navigate || row.Kind == RowKind::Link ? RECT{ 0, 0, 0, 0 } : where.Control,
                   &left, &right);
        return (int)WrapLines(text, m_Theme.Font(style), max(1, right - left)).size();
    }

    int DrawLines(Canvas &canvas, const std::wstring &text, TextStyle style, int lineHeight, int left, int top,
                  int right, COLORREF color)
    {
        std::vector<std::wstring> lines = WrapLines(text, m_Theme.Font(style), max(1, right - left));

        for (size_t i = 0; i < lines.size(); i++)
        {
            RECT line = { left, top + (int)i * lineHeight, right, top + (int)(i + 1) * lineHeight };

            canvas.Text(lines[i].c_str(), line, m_Theme.Font(style), color,
                        DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
        }
        return (int)lines.size() * lineHeight;
    }

    void DrawRowText(Canvas &canvas, const SettingRow &row, const RowPlace &where, const RECT &rc, int left, int right,
                     COLORREF title, COLORREF detail)
    {
        int top = TextTop(rc, row, where);

        top += DrawLines(canvas, row.Title, TextStyle::Body, m_Theme.Scale(20), left, top, right, title);
        if (!row.Detail.empty())
            DrawLines(canvas, row.Detail, TextStyle::Caption, m_Theme.Scale(16), left, top + m_Theme.Scale(1), right,
                      detail);
    }

    void PaintRowCard(Gdiplus::Graphics &graphics, const RowPlace &where, const RECT &rc, COLORREF fill)
    {
        const SettingGroup &group = m_Groups[where.Group];
        float s = m_Theme.ScaleF(1.0f), top = m_Theme.ScaleF(where.Row ? 3.0f : 10.0f);
        float bottom = m_Theme.ScaleF(where.Row + 1 < (int)group.Rows.size() ? 3.0f : 10.0f);
        Gdiplus::RectF box((float)rc.left, (float)rc.top, (float)(rc.right - rc.left), (float)(rc.bottom - rc.top));
        Gdiplus::GraphicsPath edge(Gdiplus::FillModeAlternate), inside(Gdiplus::FillModeAlternate);
        Gdiplus::SolidBrush border(Opaque(m_Theme.Colors().CardBorder)), brush(Opaque(fill));

        if (CardGroup(group))
        {
            bool dark = m_Theme.IsDark() != FALSE;

            top = bottom = m_Theme.ScaleF(8.0f);
            if (!m_Theme.IsFlat())
            {
                FillShadow(graphics, box, top, s, 2.0f * s, dark ? 0x38 : 0x12);
                FillShadow(graphics, box, top, 0.0f, s, dark ? 0x33 : 0x12);
            }
        }
        if (m_Theme.IsFlat())
            top = bottom = m_Theme.ScaleF(4.0f);
        RoundPath(edge, box, top, bottom);
        RoundPath(inside, Gdiplus::RectF(box.X + s, box.Y + s, box.Width - 2.0f * s, box.Height - 2.0f * s), top - s,
                  bottom - s);
        graphics.FillPath(&border, &edge);
        graphics.FillPath(&brush, &inside);
    }

    void DrawOption(int index, const DRAWITEMSTRUCT *item)
    {
        const RowControl &control = m_Controls[index];
        const SettingRow &row = m_Groups[m_Places[control.Place].Group].Rows[m_Places[control.Place].Row];

        if (row.Style == ChoiceStyle::Gallery)
            DrawPictureOption(control, row, item);
        else
            DrawSegment(control, row, item);
    }

    static bool Hyphen(const std::wstring &text, size_t i)
    {
        return text[i] == L'-' && i > 0 && text[i - 1] != L' ' && i + 1 < text.size() && text[i + 1] != L' ' &&
               (text[i + 1] < L'0' || text[i + 1] > L'9');
    }

    void ContentWidths(const std::wstring &text, TextStyle style, int *widest, int *narrowest)
    {
        HDC dc = GetDC(m_hwnd);
        HGDIOBJ old = SelectObject(dc, m_Theme.Font(style));
        size_t length = text.size(), start = 0;
        SIZE size;

        while (length && text[length - 1] == L' ')
            length--;
        *widest = length && GetTextExtentPoint32W(dc, text.c_str(), (int)length, &size) ? size.cx : 0;
        *narrowest = 0;
        while (start < length)
        {
            size_t end = start;

            if (text[start] == L' ')
            {
                start++;
                continue;
            }
            while (end < length && text[end] != L' ')
            {
                bool cjk = text[end] >= 0x2E80;

                if (cjk && end > start)
                    break;
                end++;
                if (cjk || Hyphen(text, end - 1))
                    break;
            }
            if (GetTextExtentPoint32W(dc, text.c_str() + start, (int)(end - start), &size))
                *narrowest = max(*narrowest, (int)size.cx);
            start = end;
        }
        SelectObject(dc, old);
        ReleaseDC(m_hwnd, dc);
    }

    static void ShrinkItems(const std::vector<int> &base, const std::vector<int> &least, std::vector<int> &size,
                            int space)
    {
        std::vector<bool> frozen(base.size(), false);
        int sum = 0;

        size = base;
        for (int value : base)
            sum += value;
        if (sum <= space)
            return;
        for (;;)
        {
            std::vector<bool> clamped(base.size(), false);
            int used = 0, scaled = 0, violation = 0;

            for (size_t i = 0; i < base.size(); i++)
            {
                used += frozen[i] ? size[i] : base[i];
                scaled += frozen[i] ? 0 : base[i];
            }
            if (!scaled)
                return;
            for (size_t i = 0; i < base.size(); i++)
            {
                int target;

                if (frozen[i])
                    continue;
                target = base[i] + MulDiv(space - used, base[i], scaled);
                size[i] = max(target, least[i]);
                clamped[i] = size[i] != target;
                violation += size[i] - target;
            }
            if (!violation)
                return;
            for (size_t i = 0; i < base.size(); i++)
                frozen[i] = frozen[i] || clamped[i];
        }
    }

    int TextHeight(const std::wstring &text, TextStyle style, int lineHeight, int width)
    {
        return text.empty() ? 0 : (int)WrapLines(text, m_Theme.Font(style), max(1, width)).size() * lineHeight;
    }

    int HeroActionsWidth(const SettingRow &row)
    {
        std::vector<std::wstring> actions = row.Actions;
        int width = 0;

        if (!row.Action.empty())
            actions.insert(actions.begin(), row.Action);
        for (size_t i = 0; i < actions.size(); i++)
            width += max(m_Theme.Scale(32), MeasureWidth(actions[i], m_Theme.Font(TextStyle::Body)) + m_Theme.Scale(26)) +
                     (i ? m_Theme.Scale(8) : 0);
        return width;
    }

    HeroGeometry HeroLayout(const SettingRow &row, const RECT &box)
    {
        HeroGeometry hero;
        int left = box.left + m_Theme.Scale(24), right = box.right - m_Theme.Scale(24), top = box.top + m_Theme.Scale(20);
        int content, text, badge;

        if (row.Device)
        {
            std::vector<int> base(row.Tiles.empty() ? 1 : 2), least(base.size()), size;
            std::vector<int> tileBase, tileLeast, tileSize;
            int widest[2], narrowest[2], gap = row.Tiles.empty() ? 0 : m_Theme.Scale(20), tiles = 0, x;

            badge = m_Theme.Scale(56);
            ContentWidths(row.Title, TextStyle::Subtitle, &widest[0], &narrowest[0]);
            ContentWidths(row.Detail, TextStyle::Body, &widest[1], &narrowest[1]);
            base[0] = badge + m_Theme.Scale(14) + max(widest[0], widest[1]);
            least[0] = badge + m_Theme.Scale(14) + max(narrowest[0], narrowest[1]);
            for (size_t i = 0; i < row.Tiles.size(); i++)
            {
                ContentWidths(row.Tiles[i].Title, TextStyle::BodyStrong, &widest[0], &narrowest[0]);
                ContentWidths(row.Tiles[i].Detail, TextStyle::Caption, &widest[1], &narrowest[1]);
                tileBase.push_back(m_Theme.Scale(14 + 20 + 12 + 14) + max(widest[0], widest[1]));
                tileLeast.push_back(m_Theme.Scale(14 + 20 + 12 + 14) + max(narrowest[0], narrowest[1]));
                base[1] += tileBase.back() + (i ? m_Theme.Scale(8) : 0);
                least[1] += tileLeast.back() + (i ? m_Theme.Scale(8) : 0);
            }
            ShrinkItems(base, least, size, right - left - gap);
            text = TextHeight(row.Title, TextStyle::Subtitle, m_Theme.Scale(28), size[0] - badge - m_Theme.Scale(14)) +
                   TextHeight(row.Detail, TextStyle::Body, m_Theme.Scale(20), size[0] - badge - m_Theme.Scale(14));
            content = max(badge, text);
            if (!row.Tiles.empty())
            {
                ShrinkItems(tileBase, tileLeast, tileSize, size[1] - m_Theme.Scale(8) * (int)(row.Tiles.size() - 1));
                for (size_t i = 0; i < row.Tiles.size(); i++)
                    tiles = max(tiles, m_Theme.Scale(20) +
                                           max(m_Theme.Scale(20),
                                               TextHeight(row.Tiles[i].Title, TextStyle::BodyStrong, m_Theme.Scale(20),
                                                          tileSize[i] - m_Theme.Scale(60)) +
                                                   TextHeight(row.Tiles[i].Detail, TextStyle::Caption, m_Theme.Scale(16),
                                                              tileSize[i] - m_Theme.Scale(60))));
                content = max(content, tiles);
                x = size[0] + size[1] + gap <= right - left ? right - size[1] : left + size[0] + gap;
                for (size_t i = 0; i < row.Tiles.size(); i++)
                {
                    RECT tile = { x, top + (content - tiles) / 2, x + tileSize[i], top + (content - tiles) / 2 + tiles };

                    hero.Tiles.push_back(tile);
                    x = tile.right + m_Theme.Scale(8);
                }
            }
            SetRect(&hero.Text, left + badge + m_Theme.Scale(14), top + (content - text) / 2, left + size[0],
                    top + (content - text) / 2 + text);
        }
        else
        {
            int actions = HeroActionsWidth(row), textLeft, textRight;

            badge = m_Theme.Scale(row.Image ? 64 : 48);
            textLeft = left + badge + m_Theme.Scale(20);
            textRight = right - (actions ? actions + m_Theme.Scale(20) : 0);
            text = TextHeight(row.Title, TextStyle::Subtitle, m_Theme.Scale(28), textRight - textLeft) +
                   TextHeight(row.Detail, TextStyle::Body, m_Theme.Scale(20), textRight - textLeft);
            content = max(max(badge, text), actions ? m_Theme.Scale(32) : 0);
            SetRect(&hero.Text, textLeft, top + (content - text) / 2, textRight, top + (content - text) / 2 + text);
        }
        SetRect(&hero.Badge, left, top + (content - badge) / 2, left + badge, top + (content - badge) / 2 + badge);
        hero.Height = m_Theme.Scale(40) + content;
        return hero;
    }

    void PaintHero(Canvas &canvas, const SettingRow &row, const RECT &rc)
    {
        const Palette &c = m_Theme.Colors();
        HeroGeometry hero = HeroLayout(row, rc);
        int top = hero.Text.top;

        if (row.Image)
        {
            canvas.Graphics().Flush(Gdiplus::FlushIntentionSync);
            DrawIconEx(canvas.Dc(), hero.Badge.left, hero.Badge.top, row.Image, hero.Badge.right - hero.Badge.left,
                       hero.Badge.bottom - hero.Badge.top, 0, NULL, DI_NORMAL);
        }
        else if (row.Device)
        {
            if (row.Icon)
                CenterIcon(canvas, hero.Badge, m_Theme.Scale(48), row.Icon, c.Link);
        }
        else
        {
            canvas.FillEllipse(hero.Badge, c.Accent);
            CenterIcon(canvas, hero.Badge, m_Theme.Scale(20), row.Icon ? row.Icon : L"info_20_regular", c.AccentText);
        }
        canvas.Graphics().Flush(Gdiplus::FlushIntentionSync);
        SetBkMode(canvas.Dc(), TRANSPARENT);
        top += DrawLines(canvas, row.Title, TextStyle::Subtitle, m_Theme.Scale(28), hero.Text.left, top,
                         hero.Text.right, c.Text);
        if (!row.Detail.empty())
            DrawLines(canvas, row.Detail, TextStyle::Body, m_Theme.Scale(20), hero.Text.left, top, hero.Text.right,
                      c.TextSecondary);
    }

    void DrawTile(int index, const DRAWITEMSTRUCT *item)
    {
        const Palette &c = m_Theme.Colors();
        const RowControl &control = m_Controls[index];
        const SettingRow &row = m_Groups[m_Places[control.Place].Group].Rows[m_Places[control.Place].Row];
        const HeroTile &tile = row.Tiles[control.Tile];
        RECT rc = item->rcItem, glyph;
        Canvas canvas(item->hDC, rc);
        int width = rc.right - rc.left - m_Theme.Scale(60), left = rc.left + m_Theme.Scale(14 + 20 + 12);
        int title = TextHeight(tile.Title, TextStyle::BodyStrong, m_Theme.Scale(20), width);
        int top = rc.top + (rc.bottom - rc.top - title - TextHeight(tile.Detail, TextStyle::Caption, m_Theme.Scale(16),
                                                                   width)) / 2;

        canvas.Fill(rc, c.Card);
        if (item->hwndItem == m_HotRow || (item->itemState & ODS_SELECTED))
        {
            canvas.Graphics().Flush(Gdiplus::FlushIntentionSync);
            FillRoundSmooth(canvas.Dc(), rc, m_Theme.ScaleF(6.0f), c.CardHover);
        }
        SetRect(&glyph, rc.left + m_Theme.Scale(14), (rc.top + rc.bottom - m_Theme.Scale(20)) / 2,
                rc.left + m_Theme.Scale(14 + 20), (rc.top + rc.bottom - m_Theme.Scale(20)) / 2 + m_Theme.Scale(20));
        if (tile.Icon)
            canvas.Icon(tile.Icon, glyph, c.Link);
        canvas.Graphics().Flush(Gdiplus::FlushIntentionSync);
        SetBkMode(canvas.Dc(), TRANSPARENT);
        DrawLines(canvas, tile.Title, TextStyle::BodyStrong, m_Theme.Scale(20), left, top,
                  rc.right - m_Theme.Scale(14), c.Text);
        if (!tile.Detail.empty())
            DrawLines(canvas, tile.Detail, TextStyle::Caption, m_Theme.Scale(16), left, top + title,
                      rc.right - m_Theme.Scale(14), c.TextSecondary);
        if ((item->itemState & ODS_FOCUS) && !(item->itemState & ODS_NOFOCUSRECT))
        {
            RECT focus = rc;

            InflateRect(&focus, -m_Theme.Scale(2), -m_Theme.Scale(2));
            DrawFocusRect(canvas.Dc(), &focus);
        }
    }

    void SetHot(BOOL account)
    {
        if (account == m_HotAccount)
            return;
        m_HotAccount = account;
        RECT tile = AccountRect();
        Invalidate(&tile);
    }

    void OnMouseMove(int x, int y)
    {
        RECT account = AccountRect();
        POINT pt = { x, y };

        if (!m_TrackingClient)
        {
            TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, m_hwnd, 0 };
            m_TrackingClient = TrackMouseEvent(&tme);
        }
        SetHot(PtInRect(&account, pt));
    }

    void OnButtonUp(int x, int y)
    {
        RECT account = AccountRect();
        POINT pt = { x, y };

        if (PtInRect(&account, pt))
            Navigate(PageId::Accounts, std::wstring(), TRUE);
    }

    HIMAGELIST GlyphList(const LPCWSTR *names, size_t count, int size, COLORREF color)
    {
        HIMAGELIST list = ImageList_Create(size, size, ILC_COLOR32, (int)count, 0);

        for (size_t i = 0; list && i < count; i++)
        {
            HICON icon = CreateGlyphIcon(names[i], size, color);
            ImageList_AddIcon(list, icon);
            if (icon)
                DestroyIcon(icon);
        }
        return list;
    }

    void CreateChrome()
    {
        std::vector<PageId> pages = Categories();
        std::wstring back = Str(IDS_BACK), forward = Str(IDS_FORWARD);

        m_NavButtons.Create(m_hwnd, m_Theme, IDC_BACK, IDC_FORWARD, back.c_str(), forward.c_str(),
                            Glass(GlassTone::Text), Glass(GlassTone::TextDisabled));
        ShowWindow(m_NavButtons.Window(), SW_HIDE);

        m_NavTree = CreateWindowExW(0, WC_TREEVIEWW, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | TVS_FULLROWSELECT |
                                    TVS_SHOWSELALWAYS | TVS_TRACKSELECT | TVS_NOHSCROLL, 0, 0, 0, 0, m_hwnd,
                                    (HMENU)IDC_NAVTREE, Instance, NULL);
        if (m_NavTree)
        {
            SendMessageW(m_NavTree, WM_SETFONT, (WPARAM)m_Theme.Font(TextStyle::Body), FALSE);
            SendMessageW(m_NavTree, TVM_SETITEMHEIGHT, NavRow(), 0);
            for (size_t i = 0; i < pages.size(); i++)
            {
                TVINSERTSTRUCTW insert = { };
                std::wstring title = Str(FindPage(pages[i])->Title);

                insert.hParent = TVI_ROOT;
                insert.hInsertAfter = TVI_LAST;
                insert.item.mask = TVIF_TEXT | TVIF_IMAGE | TVIF_SELECTEDIMAGE | TVIF_PARAM;
                insert.item.pszText = (LPWSTR)title.c_str();
                insert.item.iImage = insert.item.iSelectedImage = (int)i;
                insert.item.lParam = (LPARAM)pages[i];
                SendMessageW(m_NavTree, TVM_INSERTITEMW, 0, (LPARAM)&insert);
            }
        }
    }

    void LayoutChrome(const RECT &client)
    {
        if (m_NavButtons.Window())
        {
            if (m_Theme.IsFlat())
                m_NavButtons.Place(m_Theme.Scale(10), m_Theme.Scale(18), TRUE);
            ShowWindow(m_NavButtons.Window(), m_Theme.IsFlat() ? SW_SHOWNA : SW_HIDE);
        }
        if (m_NavTree && SendMessageW(m_NavTree, TVM_GETITEMHEIGHT, 0, 0) != NavRow())
            SendMessageW(m_NavTree, TVM_SETITEMHEIGHT, NavRow(), 0);
        if (m_NavTree)
            SetWindowPos(m_NavTree, NULL, m_Theme.Scale(8), NavTop(), PanelLeft() - m_Theme.Scale(8),
                         max(0, (int)client.bottom - NavTop() - m_Theme.Scale(8)), SWP_NOZORDER | SWP_NOACTIVATE);
        PositionCrumbs();
    }

    void UpdateChrome()
    {
        std::vector<std::pair<PageId, std::wstring>> crumbs = Breadcrumb();
        PageId current = TopLevel(m_Page);
        HTREEITEM item;

        m_NavButtons.Enable(!m_Back.empty(), !m_Forward.empty());
        if (m_NavTree)
        {
            for (item = (HTREEITEM)SendMessageW(m_NavTree, TVM_GETNEXTITEM, TVGN_ROOT, 0); item;
                 item = (HTREEITEM)SendMessageW(m_NavTree, TVM_GETNEXTITEM, TVGN_NEXT, (LPARAM)item))
            {
                TVITEMW data = { TVIF_PARAM, item };

                SendMessageW(m_NavTree, TVM_GETITEMW, 0, (LPARAM)&data);
                if ((PageId)data.lParam == current)
                    break;
            }
            SendMessageW(m_NavTree, TVM_SELECTITEM, TVGN_CARET, (LPARAM)item);
        }
        if (crumbs == m_CrumbParts)
        {
            PositionCrumbs();
            return;
        }
        for (HWND button : m_CrumbButtons)
            DestroyWindow(button);
        m_CrumbButtons.clear();
        m_CrumbPages.clear();
        m_CrumbParts = crumbs;
        for (size_t i = 0; i < crumbs.size(); i++)
        {
            HWND button = CreateWindowExW(0, WC_BUTTONW, crumbs[i].second.c_str(),
                                          WS_CHILD | WS_CLIPSIBLINGS | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0, m_hwnd,
                                          (HMENU)(INT_PTR)IDC_CRUMBS, Instance, NULL);

            if (!button)
                continue;
            SendMessageW(button, WM_SETFONT, (WPARAM)m_Theme.Font(TextStyle::Title), FALSE);
            SetWindowSubclass(button, RowButtonProc, 0, (DWORD_PTR)this);
            SetWindowSubclass(button, CrumbProc, 0, (DWORD_PTR)this);
            m_CrumbButtons.push_back(button);
            m_CrumbPages.push_back(crumbs[i].first);
        }
        PositionCrumbs();
    }

    int CrumbIndex(HWND hwnd) const
    {
        for (size_t i = 0; hwnd && i < m_CrumbButtons.size(); i++)
        {
            if (m_CrumbButtons[i] == hwnd)
                return (int)i;
        }
        return -1;
    }

    void CrumbLayout(std::vector<RECT> &crumbs, std::vector<RECT> &separators)
    {
        std::vector<std::pair<PageId, std::wstring>> parts = Breadcrumb();
        RECT header = HeaderRect();
        std::vector<int> base, least, size;
        int x = header.left - m_Theme.Scale(8), current;

        crumbs.clear();
        separators.clear();
        if (parts.empty())
            return;
        for (const std::pair<PageId, std::wstring> &part : parts)
        {
            base.push_back(MeasureWidth(part.second, m_Theme.Font(TextStyle::Title)) + m_Theme.Scale(16));
            least.push_back(m_Theme.Scale(16));
        }
        current = MeasureWidth(m_Title, m_Theme.Font(TextStyle::Title)) + m_Theme.Scale(16);
        base.push_back(current);
        least.push_back(current);
        ShrinkItems(base, least, size, header.right - x - m_Theme.Scale(28) * (int)parts.size());
        for (size_t i = 0; i < size.size(); i++)
        {
            RECT crumb = { x, header.top, x + size[i], header.bottom };

            crumbs.push_back(crumb);
            x = crumb.right;
            if (i + 1 < size.size())
            {
                RECT separator = { x + m_Theme.Scale(4), (header.top + header.bottom - m_Theme.Scale(20)) / 2,
                                   x + m_Theme.Scale(24), (header.top + header.bottom - m_Theme.Scale(20)) / 2 +
                                                              m_Theme.Scale(20) };

                separators.push_back(separator);
                x += m_Theme.Scale(28);
            }
        }
    }

    void PositionCrumbs()
    {
        std::vector<RECT> crumbs, separators;
        HWND after = m_NavTree;

        CrumbLayout(crumbs, separators);
        for (size_t i = 0; i < m_CrumbButtons.size() && i < crumbs.size(); i++)
        {
            SetWindowPos(m_CrumbButtons[i], after, crumbs[i].left, crumbs[i].top, crumbs[i].right - crumbs[i].left,
                         crumbs[i].bottom - crumbs[i].top, SWP_NOACTIVATE | SWP_SHOWWINDOW | (after ? 0 : SWP_NOZORDER));
            after = m_CrumbButtons[i];
        }
    }

    COLORREF PaneHover() const
    {
        const Palette &c = m_Theme.Colors();
        COLORREF ink = m_Theme.IsDark() ? RGB(255, 255, 255) : RGB(0, 0, 0);
        int range = 0, shift = 0, alpha;

        if (!m_Theme.HasThemePalette())
            return c.SubtleHover;
        for (int s = 0; s < 24; s += 8)
        {
            int span = abs((int)((ink >> s) & 0xFF) - (int)((c.Window >> s) & 0xFF));

            if (span > range)
            {
                range = span;
                shift = s;
            }
        }
        if (!range)
            return c.SubtleHover;
        alpha = (abs((int)((c.SubtleHover >> shift) & 0xFF) - (int)((c.Window >> shift) & 0xFF)) * 255 + range / 2) / range;
        return RGB((GetRValue(ink) * alpha + GetRValue(PaneColor()) * (255 - alpha) + 127) / 255,
                   (GetGValue(ink) * alpha + GetGValue(PaneColor()) * (255 - alpha) + 127) / 255,
                   (GetBValue(ink) * alpha + GetBValue(PaneColor()) * (255 - alpha) + 127) / 255);
    }

    static LRESULT CALLBACK CrumbProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR data)
    {
        SettingsWindow *window = (SettingsWindow *)data;
        int index = window->CrumbIndex(hwnd);

        UNREFERENCED_PARAMETER(id);
        if (msg == WM_KEYDOWN && wParam == VK_RETURN && index >= 0)
        {
            PostMessageW(window->m_hwnd, WM_SETTINGS_NAVIGATE, (WPARAM)window->m_CrumbPages[index], 0);
            return 0;
        }
        if (msg == WM_NCDESTROY)
            RemoveWindowSubclass(hwnd, CrumbProc, 0);
        return DefSubclassProc(hwnd, msg, wParam, lParam);
    }

    void DrawCrumb(int index, const DRAWITEMSTRUCT *item)
    {
        const Palette &c = m_Theme.Colors();
        RECT rc = item->rcItem, text = item->rcItem;
        Canvas canvas(item->hDC, rc);
        BOOL hot = item->hwndItem == m_HotRow;
        WCHAR title[128] = L"";

        UNREFERENCED_PARAMETER(index);
        GetWindowTextW(item->hwndItem, title, _countof(title));
        canvas.Fill(rc, PaneColor());
        canvas.Graphics().Flush(Gdiplus::FlushIntentionSync);
        if (hot)
            FillRoundSmooth(canvas.Dc(), rc, m_Theme.ScaleF(8.0f), PaneHover());
        SetBkMode(canvas.Dc(), TRANSPARENT);
        InflateRect(&text, -m_Theme.Scale(8), 0);
        DrawLabel(canvas, title, text, m_Theme.Font(TextStyle::Title), hot ? c.Text : c.TextSecondary,
                  DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
        if ((item->itemState & ODS_FOCUS) && !(item->itemState & ODS_NOFOCUSRECT))
        {
            RECT focus = rc;

            InflateRect(&focus, -m_Theme.Scale(2), -m_Theme.Scale(2));
            DrawFocusRect(canvas.Dc(), &focus);
        }
    }

    BOOL PaintChildBackground(HDC hdc)
    {
        RECT box;
        HBRUSH glass;

        if (GetClipBox(hdc, &box) == NULLREGION || GetClipBox(hdc, &box) == ERROR)
            return FALSE;
        if (InControls(box))
        {
            FillRect(hdc, &box, CardBrush());
            return TRUE;
        }
        if (box.left < PanelLeft())
        {
            glass = CreateSolidBrush(SideColor());
            FillRect(hdc, &box, glass);
            DeleteObject(glass);
            return TRUE;
        }
        FillRect(hdc, &box, PageBrush());
        return TRUE;
    }

    HBRUSH PageBrush()
    {
        COLORREF color = PaneColor();

        if (!m_PageBrush || color != m_PageColor)
        {
            if (m_PageBrush)
                DeleteObject(m_PageBrush);
            m_PageBrush = CreateSolidBrush(color);
            m_PageColor = color;
        }
        return m_PageBrush;
    }

    static LRESULT CALLBACK ControlProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR data)
    {
        SettingsWindow *window = (SettingsWindow *)data;
        LRESULT result;

        UNREFERENCED_PARAMETER(id);
        if (window->SelectMessage(hwnd, msg, wParam, &result))
            return result;
        switch (msg)
        {
            case WM_PAINT:
            {
                PAINTSTRUCT paint;
                HDC hdc = BeginPaint(hwnd, &paint);

                window->DrawControl(hwnd, hdc);
                EndPaint(hwnd, &paint);
                return 0;
            }
            case WM_PRINTCLIENT:
                window->DrawControl(hwnd, (HDC)wParam);
                return 0;
            case WM_ERASEBKGND:
                return 1;
            case WM_MOUSEMOVE:
                if (window->m_HotRow != hwnd)
                {
                    TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, hwnd, 0 };
                    HWND old = window->m_HotRow;

                    window->m_HotRow = hwnd;
                    TrackMouseEvent(&tme);
                    if (old)
                        InvalidateRect(old, NULL, FALSE);
                    RedrawWindow(hwnd, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
                }
                break;
            case WM_MOUSELEAVE:
                if (window->m_HotRow == hwnd)
                    window->m_HotRow = NULL;
                RedrawWindow(hwnd, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
                break;
            case WM_SETFOCUS:
            case WM_KILLFOCUS:
            case WM_UPDATEUISTATE:
                result = DefSubclassProc(hwnd, msg, wParam, lParam);
                window->InvalidateFocusRing(hwnd);
                RedrawWindow(hwnd, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
                return result;
            case WM_ENABLE:
            case WM_KEYDOWN:
            case WM_KEYUP:
            case WM_CHAR:
            case WM_LBUTTONDOWN:
            case WM_LBUTTONUP:
            case WM_CAPTURECHANGED:
            case WM_COMMAND:
            case BM_SETCHECK:
            case BM_SETSTATE:
            case CB_SETCURSEL:
            case CB_SHOWDROPDOWN:
                result = DefSubclassProc(hwnd, msg, wParam, lParam);
                RedrawWindow(hwnd, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
                return result;
            case WM_NCDESTROY:
                if (window->m_HotRow == hwnd)
                    window->m_HotRow = NULL;
                RemoveWindowSubclass(hwnd, ControlProc, 0);
                break;
        }
        return DefSubclassProc(hwnd, msg, wParam, lParam);
    }

    static bool IsSelect(HWND hwnd)
    {
        WCHAR name[16];

        return GetClassNameW(hwnd, name, _countof(name)) && !lstrcmpiW(name, WC_COMBOBOXW);
    }

    bool SelectMessage(HWND hwnd, UINT msg, WPARAM wParam, LRESULT *result)
    {
        bool open = m_Menu && m_MenuOwner == hwnd;

        if (!IsSelect(hwnd))
            return false;
        *result = 0;
        switch (msg)
        {
            case WM_LBUTTONDOWN:
            case WM_LBUTTONDBLCLK:
                SetFocus(hwnd);
                if (!open)
                    OpenMenu(hwnd, false);
                return true;
            case WM_KEYDOWN:
                if (open)
                {
                    MenuKey(wParam);
                    return true;
                }
                if (wParam != VK_F4)
                    return false;
                OpenMenu(hwnd, true);
                return true;
            case WM_SYSKEYDOWN:
                if (wParam != VK_DOWN && wParam != VK_UP)
                    return open;
                if (open)
                    MenuKey(VK_RETURN);
                else
                    OpenMenu(hwnd, true);
                return true;
            case WM_CHAR:
            case WM_SYSCHAR:
            case WM_MOUSEWHEEL:
                return open;
            case WM_KILLFOCUS:
                if (open)
                    CloseMenu(-1);
                return false;
            case CB_SHOWDROPDOWN:
                if (wParam)
                    OpenMenu(hwnd, true);
                else if (m_MenuOwner == hwnd)
                    CloseMenu(-1);
                *result = TRUE;
                return true;
            case CB_GETDROPPEDSTATE:
                *result = m_MenuOwner == hwnd;
                return true;
        }
        return false;
    }

    void MenuColors()
    {
        typedef HRESULT(WINAPI * PFN_LOAD)(HLNTCOLORS *);
        typedef VOID(WINAPI * PFN_CLOSE)(HLNTCOLORS);
        typedef HRESULT(WINAPI * PFN_COLOR)(HLNTCOLORS, LNT_COLOR_SET, LNT_COLOR_STATE, LNT_COLOR_ROLE, COLORREF *);
        static HMODULE engine = LoadLibraryW(L"lnttheme.dll");
        PFN_LOAD pLoad = engine ? (PFN_LOAD)GetProcAddress(engine, "LntThemeLoadActiveColorScheme") : NULL;
        PFN_CLOSE pClose = engine ? (PFN_CLOSE)GetProcAddress(engine, "LntThemeCloseColorScheme") : NULL;
        PFN_COLOR pColor = engine ? (PFN_COLOR)GetProcAddress(engine, "LntThemeGetSchemeColor") : NULL;
        const Palette &c = m_Theme.Colors();
        HLNTCOLORS colors = NULL;
        COLORREF back, ink, glyph;

        m_MenuBack = c.Card;
        m_MenuInk = c.Text;
        m_MenuGlyph = c.TextSecondary;
        if (!pLoad || !pClose || !pColor || pLoad(&colors) != S_OK || !colors)
            return;
        if (pColor(colors, LntColorSetTooltip, LntColorStateActive, LntBackgroundNormal, &back) == S_OK &&
            pColor(colors, LntColorSetTooltip, LntColorStateActive, LntForegroundNormal, &ink) == S_OK &&
            pColor(colors, LntColorSetTooltip, LntColorStateActive, LntForegroundInactive, &glyph) == S_OK)
        {
            m_MenuBack = back;
            m_MenuInk = ink;
            m_MenuGlyph = glyph;
        }
        pClose(colors);
    }

    static LRESULT CALLBACK MenuProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
    {
        SettingsWindow *window = (SettingsWindow *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);

        switch (msg)
        {
            case WM_NCCREATE:
                SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)((CREATESTRUCTW *)lParam)->lpCreateParams);
                break;
            case WM_MOUSEACTIVATE:
                return MA_NOACTIVATE;
            case WM_MOUSEMOVE:
            case WM_LBUTTONDOWN:
            case WM_LBUTTONUP:
            case WM_RBUTTONDOWN:
            case WM_MBUTTONDOWN:
                if (window && window->m_Menu == hwnd)
                    window->MenuPointer(msg, lParam);
                return 0;
            case WM_TIMER:
                if (window && window->m_Menu == hwnd)
                    window->PresentMenu();
                return 0;
            case WM_CAPTURECHANGED:
                if (window && window->m_Menu == hwnd && (HWND)lParam != hwnd)
                    window->CloseMenu(-1);
                return 0;
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }

    RECT MenuItem(int index) const
    {
        int pad = m_Theme.Scale(4), height = m_Theme.Scale(32);
        RECT item = { m_MenuBody.left + pad, m_MenuBody.top + pad + index * height, m_MenuBody.right - pad,
                      m_MenuBody.top + pad + (index + 1) * height };

        return item;
    }

    int MenuItemAt(POINT pt) const
    {
        for (int i = 0; i < (int)m_MenuItems.size(); i++)
        {
            RECT item = MenuItem(i);

            if (PtInRect(&item, pt))
                return i;
        }
        return -1;
    }

    void OpenMenu(HWND combo, bool keyboard)
    {
        static bool registered = false;
        int count = (int)SendMessageW(combo, CB_GETCOUNT, 0, 0), widest = 0, width, height;
        int pad = m_Theme.Scale(4);
        RECT anchor;
        MONITORINFO monitor = { sizeof(monitor) };
        BOOL animate = FALSE;

        if (m_Menu || count <= 0 || !IsWindowEnabled(combo))
            return;
        if (!registered)
        {
            WNDCLASSEXW cls = { sizeof(cls) };

            cls.lpfnWndProc = MenuProc;
            cls.hInstance = GetModuleHandleW(NULL);
            cls.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
            cls.lpszClassName = L"LiberNTSettingsMenu";
            registered = RegisterClassExW(&cls) != 0;
        }
        m_MenuItems.clear();
        for (int i = 0; i < count; i++)
        {
            LRESULT length = SendMessageW(combo, CB_GETLBTEXTLEN, i, 0);
            std::wstring text(length > 0 ? (size_t)length : 0, L'\0');

            if (length > 0)
                SendMessageW(combo, CB_GETLBTEXT, i, (LPARAM)&text[0]);
            widest = max(widest, MeasureWidth(text, m_Theme.Font(TextStyle::Body)));
            m_MenuItems.push_back(text);
        }
        m_MenuChecked = (int)SendMessageW(combo, CB_GETCURSEL, 0, 0);
        m_MenuHot = keyboard ? m_MenuChecked : -1;
        m_MenuPressed = -1;
        GetCursorPos(&m_MenuCursor);
        MenuColors();
        GetWindowRect(combo, &anchor);
        GetMonitorInfoW(MonitorFromRect(&anchor, MONITOR_DEFAULTTONEAREST), &monitor);
        width = min(m_Theme.Scale(320), max((int)(anchor.right - anchor.left), widest + m_Theme.Scale(4 + 10 + 16 + 12 + 10 + 4)));
        height = 2 * pad + count * m_Theme.Scale(32);
        SetRect(&m_MenuBody, anchor.left, anchor.bottom + pad, anchor.left + width, anchor.bottom + pad + height);
        m_MenuRight = m_MenuBody.right > monitor.rcWork.right - m_Theme.Scale(8);
        if (m_MenuRight)
            OffsetRect(&m_MenuBody, max((int)monitor.rcWork.left + m_Theme.Scale(8), (int)anchor.right - width) - m_MenuBody.left, 0);
        m_MenuAbove = m_MenuBody.bottom > monitor.rcWork.bottom - m_Theme.Scale(8);
        if (m_MenuAbove)
            OffsetRect(&m_MenuBody, 0,
                       max((int)monitor.rcWork.top + m_Theme.Scale(8), (int)anchor.top - pad - height) - m_MenuBody.top);
        m_MenuMargin = m_Theme.Scale(96);
        SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animate, 0);
        m_MenuAnimate = animate != FALSE;
        m_MenuSettled = false;
        m_MenuStart = GetTickCount64();
        NotifySelect(combo, CBN_DROPDOWN);
        m_MenuOwner = combo;
        m_Menu = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE, L"LiberNTSettingsMenu",
                                 L"", WS_POPUP, m_MenuBody.left - m_MenuMargin, m_MenuBody.top - m_MenuMargin,
                                 width + 2 * m_MenuMargin, height + 2 * m_MenuMargin, m_hwnd, NULL,
                                 GetModuleHandleW(NULL), this);
        if (!m_Menu)
        {
            m_MenuOwner = NULL;
            return;
        }
        /* FIXME: the menu material is drawn opaque; the blurred, saturated backdrop of .mat-thick is not composed */
        /* TODO: expose the open menu items to MSAA */
        RenderMenu();
        PresentMenu();
        ShowWindow(m_Menu, SW_SHOWNOACTIVATE);
        SetCapture(m_Menu);
        RedrawWindow(combo, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
        if (m_MenuAnimate)
            SetTimer(m_Menu, 1, 15, NULL);
    }

    void CloseMenu(int choice)
    {
        HWND menu = m_Menu, owner = m_MenuOwner;

        if (!menu)
            return;
        m_Menu = NULL;
        m_MenuOwner = NULL;
        if (GetCapture() == menu)
            ReleaseCapture();
        DestroyWindow(menu);
        if (m_MenuImage)
        {
            DeleteObject(m_MenuImage);
            m_MenuImage = NULL;
        }
        if (!IsWindow(owner))
            return;
        if (choice >= 0)
        {
            if (choice != (int)SendMessageW(owner, CB_GETCURSEL, 0, 0))
                SendMessageW(owner, CB_SETCURSEL, choice, 0);
            NotifySelect(owner, CBN_SELENDOK);
        }
        else
            NotifySelect(owner, CBN_SELENDCANCEL);
        NotifySelect(owner, CBN_CLOSEUP);
        RedrawWindow(owner, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
    }

    static void NotifySelect(HWND select, WORD code)
    {
        SendMessageW(GetParent(select), WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(select), code), (LPARAM)select);
    }

    void MenuKey(WPARAM key)
    {
        int count = (int)m_MenuItems.size(), hot = m_MenuHot >= 0 ? m_MenuHot : (int)SendMessageW(m_MenuOwner, CB_GETCURSEL, 0, 0);

        switch (key)
        {
            case VK_ESCAPE:
            case VK_TAB:
                CloseMenu(-1);
                return;
            case VK_RETURN:
            case VK_F4:
                CloseMenu(hot);
                return;
            case VK_UP:
            case VK_PRIOR:
                hot = hot < 0 ? count - 1 : max(0, key == VK_UP ? hot - 1 : 0);
                break;
            case VK_DOWN:
            case VK_NEXT:
                hot = hot < 0 ? 0 : min(count - 1, key == VK_DOWN ? hot + 1 : count - 1);
                break;
            case VK_HOME:
                hot = 0;
                break;
            case VK_END:
                hot = count - 1;
                break;
            default:
                return;
        }
        if (hot == m_MenuHot)
            return;
        MarkMenuItem(hot, m_MenuPressed);
        SendMessageW(m_MenuOwner, CB_SETCURSEL, hot, 0);
        NotifySelect(m_MenuOwner, CBN_SELCHANGE);
    }

    void MenuPointer(UINT msg, LPARAM lParam)
    {
        POINT pt = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
        int index, hot = m_MenuHot, pressed = m_MenuPressed;

        ClientToScreen(m_Menu, &pt);
        index = MenuItemAt(pt);
        switch (msg)
        {
            case WM_MOUSEMOVE:
                /* The system also sends this when a window appears under a pointer that stays where it is */
                if (pt.x == m_MenuCursor.x && pt.y == m_MenuCursor.y)
                    return;
                m_MenuCursor = pt;
                hot = index;
                break;
            case WM_LBUTTONDOWN:
                if (!PtInRect(&m_MenuBody, pt))
                {
                    CloseMenu(-1);
                    return;
                }
                hot = pressed = index;
                break;
            case WM_LBUTTONUP:
                if (pressed >= 0 && pressed == index)
                {
                    CloseMenu(index);
                    return;
                }
                pressed = -1;
                break;
            default:
                if (!PtInRect(&m_MenuBody, pt))
                    CloseMenu(-1);
                return;
        }
        if (hot == m_MenuHot && pressed == m_MenuPressed)
            return;
        MarkMenuItem(hot, pressed);
    }

    /* Only the items that change are drawn and presented. While the menu opens, its timer presents them */
    void MarkMenuItem(int hot, int pressed)
    {
        int changed[] = { m_MenuHot, hot };
        RECT dirty = { 0, 0, 0, 0 };

        m_MenuHot = hot;
        m_MenuPressed = pressed;
        if (!m_MenuImage)
            return;
        for (int index : changed)
        {
            RECT item;

            if (index < 0)
                continue;
            item = MenuItem(index);
            OffsetRect(&item, m_MenuMargin - m_MenuBody.left, m_MenuMargin - m_MenuBody.top);
            UnionRect(&dirty, &dirty, &item);
        }
        RenderMenuItems(changed[0], changed[0] == changed[1] ? -1 : changed[1]);
        if (m_MenuSettled || !m_MenuAnimate)
            PresentMenu(&dirty);
    }

    void RenderMenu()
    {
        bool dark = m_Theme.IsDark() != FALSE;
        int margin = m_MenuMargin, w = m_MenuBody.right - m_MenuBody.left + 2 * margin;
        int h = m_MenuBody.bottom - m_MenuBody.top + 2 * margin;
        float s = m_Theme.ScaleF(1.0f);
        BITMAPINFO info = { };
        BYTE *bits = NULL;
        Gdiplus::RectF body((float)margin, (float)margin, (float)(m_MenuBody.right - m_MenuBody.left),
                            (float)(m_MenuBody.bottom - m_MenuBody.top));

        if (m_MenuImage)
            DeleteObject(m_MenuImage);
        info.bmiHeader.biSize = sizeof(info.bmiHeader);
        info.bmiHeader.biWidth = w;
        info.bmiHeader.biHeight = -h;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        m_MenuImage = CreateDIBSection(NULL, &info, DIB_RGB_COLORS, (void **)&bits, NULL, 0);
        if (!m_MenuImage)
            return;
        ZeroMemory(bits, (size_t)w * h * 4);
        {
            Gdiplus::Bitmap bitmap(w, h, w * 4, PixelFormat32bppPARGB, bits);
            Gdiplus::Graphics graphics(&bitmap);
            Gdiplus::GraphicsPath edge(Gdiplus::FillModeAlternate);

            graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
            FillShadow(graphics, body, 8.0f * s, 18.0f * s, 48.0f * s, dark ? 0x75 : 0x33);
            FillShadow(graphics, body, 8.0f * s, 4.0f * s, 12.0f * s, dark ? 0x42 : 0x1A);
            FillRoundF(graphics, body, 8.0f * s, Opaque(m_MenuBack));
            RoundPath(edge, body, 8.0f * s);
            RoundPath(edge, Gdiplus::RectF(body.X + s, body.Y + s, body.Width - 2.0f * s, body.Height - 2.0f * s), 7.0f * s);
            {
                COLORREF line = Over(m_MenuBack, RGB(255, 255, 255), dark ? 0x1A : 0x80);
                Gdiplus::SolidBrush ring(Opaque(line));
                Gdiplus::SolidBrush top(Opaque(Over(line, RGB(255, 255, 255), dark ? 0x33 : 0xD9)));
                Gdiplus::GraphicsPath shape(Gdiplus::FillModeAlternate);
                Gdiplus::GraphicsState state;

                graphics.FillPath(&ring, &edge);
                RoundPath(shape, body, 8.0f * s);
                state = graphics.Save();
                graphics.SetClip(&shape, Gdiplus::CombineModeReplace);
                graphics.FillRectangle(&top, Gdiplus::RectF(body.X, body.Y, body.Width, s));
                graphics.Restore(state);
            }
            graphics.Flush(Gdiplus::FlushIntentionSync);
        }
        for (int i = 0; i < (int)m_MenuItems.size(); i++)
            RenderMenuItems(i, -1);
    }

    /* Draws up to two items over the plain body of the menu; an index of -1 stands for none */
    void RenderMenuItems(int first, int second)
    {
        bool dark = m_Theme.IsDark() != FALSE;
        float s = m_Theme.ScaleF(1.0f);
        int items[] = { first, second };
        BITMAP image;
        HDC dc;
        HGDIOBJ old, oldFont;

        if (!m_MenuImage || !GetObjectW(m_MenuImage, sizeof(image), &image))
            return;
        GdiFlush();
        dc = CreateCompatibleDC(NULL);
        old = SelectObject(dc, m_MenuImage);
        oldFont = SelectObject(dc, m_Theme.Font(TextStyle::Body));
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, m_MenuInk);
        for (int i : items)
        {
            RECT item, label;
            int width, height;
            BYTE *bits;

            if (i < 0 || i >= (int)m_MenuItems.size())
                continue;
            item = MenuItem(i);
            OffsetRect(&item, m_MenuMargin - m_MenuBody.left, m_MenuMargin - m_MenuBody.top);
            width = item.right - item.left;
            height = item.bottom - item.top;
            bits = (BYTE *)image.bmBits + (size_t)item.top * image.bmWidthBytes + (size_t)item.left * 4;
            {
                Gdiplus::Bitmap bitmap(width, height, image.bmWidthBytes, PixelFormat32bppPARGB, bits);
                Gdiplus::Graphics graphics(&bitmap);
                Gdiplus::RectF box(0.0f, 0.0f, (float)width, (float)height);
                COLORREF ink = dark ? RGB(255, 255, 255) : RGB(0, 0, 0);

                graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
                graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
                graphics.Clear(Opaque(m_MenuBack));
                if (i == m_MenuPressed && i == m_MenuHot)
                    FillRoundF(graphics, box, 4.0f * s, Opaque(Over(m_MenuBack, ink, dark ? 0x0A : 0x07)));
                else if (i == m_MenuHot)
                    FillRoundF(graphics, box, 4.0f * s, Opaque(Over(m_MenuBack, ink, dark ? 0x11 : 0x0B)));
                if (i == m_MenuChecked)
                    FillIcon(graphics, L"checkmark_16_regular",
                             Gdiplus::RectF(10.0f * s, (box.Height - 16.0f * s) / 2.0f, 16.0f * s, 16.0f * s), m_MenuGlyph);
                graphics.Flush(Gdiplus::FlushIntentionSync);
            }
            SetRect(&label, item.left + m_Theme.Scale(10 + 16 + 12), item.top, item.right - m_Theme.Scale(10), item.bottom);
            DrawTextW(dc, m_MenuItems[i].c_str(), (int)m_MenuItems[i].length(), &label,
                      DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS | DT_NOPREFIX);
            GdiFlush();
            for (int y = 0; y < height; y++)
            {
                for (int x = 0; x < width; x++)
                    bits[(size_t)y * image.bmWidthBytes + (size_t)x * 4 + 3] = 255;
            }
        }
        SelectObject(dc, oldFont);
        SelectObject(dc, old);
        DeleteDC(dc);
    }

    void PresentMenu(const RECT *dirty = NULL)
    {
        double t = 1.0, e, scale, shift;
        RECT window;
        SIZE size;
        POINT origin = { 0, 0 }, at;
        BLENDFUNCTION blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
        UPDATELAYEREDWINDOWINFO update = { sizeof(update) };
        HDC dc;
        HGDIOBJ old;
        HBITMAP frame = NULL;

        if (!m_Menu || !m_MenuImage)
            return;
        GetWindowRect(m_Menu, &window);
        size.cx = window.right - window.left;
        size.cy = window.bottom - window.top;
        at.x = window.left;
        at.y = window.top;
        if (m_MenuAnimate)
            t = min(1.0, (double)(GetTickCount64() - m_MenuStart) / 220.0);
        e = CubicBezier(0.1, 0.9, 0.2, 1.0, t);
        dc = CreateCompatibleDC(NULL);
        if (e < 1.0)
        {
            BITMAPINFO info = { };
            BYTE *bits = NULL;

            info.bmiHeader.biSize = sizeof(info.bmiHeader);
            info.bmiHeader.biWidth = size.cx;
            info.bmiHeader.biHeight = -size.cy;
            info.bmiHeader.biPlanes = 1;
            info.bmiHeader.biBitCount = 32;
            info.bmiHeader.biCompression = BI_RGB;
            frame = CreateDIBSection(NULL, &info, DIB_RGB_COLORS, (void **)&bits, NULL, 0);
            if (frame)
            {
                Gdiplus::Bitmap target(size.cx, size.cy, size.cx * 4, PixelFormat32bppPARGB, bits);
                BITMAP image;
                Gdiplus::Graphics graphics(&target);
                float ox = (float)(m_MenuMargin + (m_MenuRight ? m_MenuBody.right - m_MenuBody.left : 0));
                float oy = (float)(m_MenuMargin + (m_MenuAbove ? m_MenuBody.bottom - m_MenuBody.top : 0));

                ZeroMemory(bits, (size_t)size.cx * size.cy * 4);
                GetObjectW(m_MenuImage, sizeof(image), &image);
                scale = 0.94 + 0.06 * e;
                shift = -4.0 * m_Theme.ScaleF(1.0f) * (1.0 - e);
                graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBilinear);
                graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
                graphics.TranslateTransform(ox, oy);
                graphics.ScaleTransform((float)scale, (float)scale);
                graphics.TranslateTransform(-ox, (float)shift - oy);
                {
                    Gdiplus::Bitmap premultiplied(image.bmWidth, image.bmHeight, image.bmWidthBytes, PixelFormat32bppPARGB,
                                                  (BYTE *)image.bmBits);

                    graphics.DrawImage(&premultiplied, 0, 0, image.bmWidth, image.bmHeight);
                }
                graphics.Flush(Gdiplus::FlushIntentionSync);
            }
            blend.SourceConstantAlpha = (BYTE)lround(255.0 * e);
        }
        old = SelectObject(dc, frame ? frame : m_MenuImage);
        update.pptDst = &at;
        update.psize = &size;
        update.hdcSrc = dc;
        update.pptSrc = &origin;
        update.pblend = &blend;
        update.dwFlags = ULW_ALPHA;
        update.prcDirty = m_MenuSettled ? dirty : NULL;
        if (UpdateLayeredWindowIndirect(m_Menu, &update) && e >= 1.0 && !m_MenuSettled)
        {
            m_MenuSettled = true;
            KillTimer(m_Menu, 1);
        }
        SelectObject(dc, old);
        DeleteDC(dc);
        if (frame)
            DeleteObject(frame);
    }

    static double CubicBezier(double x1, double y1, double x2, double y2, double t)
    {
        double lo = 0.0, hi = 1.0, u = t;

        if (t <= 0.0 || t >= 1.0)
            return t <= 0.0 ? 0.0 : 1.0;
        for (int i = 0; i < 40; i++)
        {
            double x;

            u = (lo + hi) / 2.0;
            x = 3.0 * (1.0 - u) * (1.0 - u) * u * x1 + 3.0 * (1.0 - u) * u * u * x2 + u * u * u;
            if (x < t)
                lo = u;
            else
                hi = u;
        }
        return 3.0 * (1.0 - u) * (1.0 - u) * u * y1 + 3.0 * (1.0 - u) * u * u * y2 + u * u * u;
    }

    static BOOL PointerOver(HWND hwnd)
    {
        POINT pt;

        return GetCursorPos(&pt) && WindowFromPoint(pt) == hwnd;
    }

    BOOL FocusVisible(HWND hwnd) const
    {
        return GetFocus() == hwnd && !(SendMessageW(m_hwnd, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS);
    }

    RECT FocusRing(HWND hwnd) const
    {
        RECT rc;

        GetWindowRect(hwnd, &rc);
        MapWindowPoints(NULL, m_hwnd, (POINT *)&rc, 2);
        InflateRect(&rc, m_Theme.Scale(3), m_Theme.Scale(3));
        return rc;
    }

    void InvalidateFocusRing(HWND hwnd)
    {
        RECT ring = FocusRing(hwnd);

        InvalidateRect(m_hwnd, &ring, FALSE);
    }

    void PaintFocusRing(Canvas &canvas, HWND hwnd, float radius)
    {
        const Palette &c = m_Theme.Colors();
        RECT rc;
        float s = m_Theme.ScaleF(1.0f);
        Gdiplus::GraphicsPath path(Gdiplus::FillModeAlternate);
        Gdiplus::Pen pen(Opaque(Over(c.Card, c.Accent, m_Theme.IsDark() ? 140 : 128)), 2.0f * s);

        if (!FocusVisible(hwnd))
            return;
        GetWindowRect(hwnd, &rc);
        MapWindowPoints(NULL, m_hwnd, (POINT *)&rc, 2);
        RoundPath(path, Gdiplus::RectF(rc.left - 2.0f * s, rc.top - 2.0f * s, rc.right - rc.left + 4.0f * s,
                                       rc.bottom - rc.top + 4.0f * s), radius + 2.0f * s);
        canvas.Graphics().DrawPath(&pen, &path);
    }

    void DrawControl(HWND hwnd, HDC hdc)
    {
        WCHAR name[16];

        int index = ControlIndex(hwnd);

        if (index >= 0)
        {
            const auto &place = m_Places[m_Controls[index].Place];
            if (m_Groups[place.Group].Network == NetworkSection::Device)
            {
                RECT rc;
                GetClientRect(hwnd, &rc);
                Canvas canvas(hdc, rc);
                canvas.Fill(rc, PaneColor());
                NetworkCanvas(canvas).Switch(rc, m_Groups[place.Group].Rows[place.Row]);
                return;
            }
        }
        if (GetClassNameW(hwnd, name, _countof(name)) && !lstrcmpiW(name, WC_COMBOBOXW))
            DrawSelect(hwnd, hdc);
        else if (index >= 0 && m_Groups[m_Places[m_Controls[index].Place].Group].Rows[m_Places[m_Controls[index].Place].Row].Checkbox)
            DrawCheckbox(hwnd, hdc, m_Groups[m_Places[m_Controls[index].Place].Group].Rows[m_Places[m_Controls[index].Place].Row]);
        else
            DrawSwitch(hwnd, hdc);
    }

    void DrawSwitch(HWND hwnd, HDC hdc)
    {
        const Palette &c = m_Theme.Colors();
        RECT rc;
        LRESULT state = SendMessageW(hwnd, BM_GETSTATE, 0, 0);
        BOOL dark = m_Theme.IsDark(), on = (state & BST_CHECKED) != 0, pushed = (state & BST_PUSHED) != 0;
        BOOL enabled = IsWindowEnabled(hwnd), hot = enabled && PointerOver(hwnd);
        COLORREF ink = dark ? RGB(255, 255, 255) : RGB(0, 0, 0), track, knob;
        float s = m_Theme.ScaleF(1.0f), left, right, size, width, height;

        GetClientRect(hwnd, &rc);
        width = (float)(rc.right - rc.left);
        height = (float)(rc.bottom - rc.top);
        {
            Canvas canvas(hdc, rc);
            Gdiplus::Graphics &graphics = canvas.Graphics();

            canvas.Fill(rc, c.Card);
            if (on)
            {
                track = hot ? ShiftLightness(c.Accent, dark ? -0.04 : 0.045) : c.Accent;
                knob = c.AccentText;
                left = pushed ? 14.0f : hot ? 20.0f : 21.0f;
                right = hot || pushed ? 2.0f : 3.0f;
                size = hot || pushed ? 22.0f : 20.0f;
            }
            else
            {
                track = hot ? Over(c.Card, ink, dark ? 0x11 : 0x0B) : Over(c.Card, RGB(0, 0, 0), dark ? 0x24 : 0x06);
                knob = Over(track, ink, dark ? 0xB8 : 0x9E);
                left = hot ? 5.0f : 6.0f;
                right = pushed ? 18.0f : hot ? 23.0f : 24.0f;
                size = hot ? 16.0f : 14.0f;
            }
            FillRoundF(graphics, Gdiplus::RectF(0.0f, 0.0f, width, height), height / 2.0f, Opaque(track));
            if (!on)
            {
                Gdiplus::GraphicsPath ring(Gdiplus::FillModeAlternate);
                Gdiplus::SolidBrush brush(Opaque(Over(track, ink, dark ? 0x8C : 0x73)));

                RoundPath(ring, Gdiplus::RectF(0.0f, 0.0f, width, height), height / 2.0f);
                RoundPath(ring, Gdiplus::RectF(1.5f * s, 1.5f * s, width - 3.0f * s, height - 3.0f * s),
                          height / 2.0f - 1.5f * s);
                graphics.FillPath(&brush, &ring);
            }
            {
                Gdiplus::RectF box(left * s, (height - size * s) / 2.0f, width - (left + right) * s, size * s);

                if (on)
                    FillShadow(graphics, box, box.Height / 2.0f, s, 3.0f * s, 0x47);
                FillRoundF(graphics, box, box.Height / 2.0f, Opaque(knob));
            }
            if (!enabled)
            {
                Gdiplus::SolidBrush veil(Gdiplus::Color(153, GetRValue(c.Card), GetGValue(c.Card), GetBValue(c.Card)));

                graphics.FillRectangle(&veil, Gdiplus::RectF(0.0f, 0.0f, width, height));
            }
        }
    }

    void DrawSelect(HWND hwnd, HDC hdc)
    {
        const Palette &c = m_Theme.Colors();
        RECT rc, text, chevron;
        BOOL dark = m_Theme.IsDark(), enabled = IsWindowEnabled(hwnd);
        BOOL pressed = enabled && SendMessageW(hwnd, CB_GETDROPPEDSTATE, 0, 0), hot = enabled && PointerOver(hwnd);
        COLORREF ink = dark ? RGB(255, 255, 255) : RGB(0, 0, 0), wash = dark ? RGB(255, 255, 255) : RGB(0xFA, 0xFA, 0xFC);
        COLORREF face, side, edge, top, bottom, label;
        WCHAR value[256] = L"";
        float s = m_Theme.ScaleF(1.0f), width, height;

        GetClientRect(hwnd, &rc);
        width = (float)(rc.right - rc.left);
        height = (float)(rc.bottom - rc.top);
        if (!enabled)
            face = Over(c.Card, wash, dark ? 0x0A : 0x4D);
        else if (pressed)
            face = Over(c.Card, wash, dark ? 0x09 : 0x4D);
        else if (hot)
            face = Over(c.Card, wash, dark ? 0x17 : 0x80);
        else
            face = Over(c.Card, RGB(255, 255, 255), dark ? 0x11 : 0xB8);
        side = Over(c.Card, ink, dark ? 0x13 : 0x12);
        edge = Over(c.Card, ink, dark ? 0x1F : 0x2B);
        top = dark && enabled ? edge : side;
        bottom = !dark && enabled && !pressed ? edge : side;
        label = !enabled ? Over(face, ink, 0x57) : pressed ? Over(face, ink, dark ? 0xB8 : 0x9E)
                                                           : Over(face, ink, dark ? 0xF5 : 0xE6);
        GetWindowTextW(hwnd, value, _countof(value));
        if (m_Theme.SchemeSelection())
        {
            HTHEME theme = OpenThemeData(hwnd, L"Combobox");

            if (theme)
            {
                Canvas canvas(hdc, rc);
                int state = !enabled ? CBRO_DISABLED : pressed ? CBRO_PRESSED : hot ? CBRO_HOT : CBRO_NORMAL;

                canvas.Fill(rc, c.Card);
                canvas.Graphics().Flush(Gdiplus::FlushIntentionSync);
                DrawThemeBackground(theme, canvas.Dc(), CP_READONLY, state, &rc, NULL);
                SetRect(&chevron, rc.right - m_Theme.Scale(1 + 8 + 16), (rc.bottom - m_Theme.Scale(16)) / 2,
                        rc.right - m_Theme.Scale(1 + 8), (rc.bottom - m_Theme.Scale(16)) / 2 + m_Theme.Scale(16));
                DrawThemeBackground(theme, canvas.Dc(), CP_DROPDOWNBUTTONRIGHT,
                                    !enabled ? CBXSR_DISABLED : hot ? CBXSR_HOT : CBXSR_NORMAL, &chevron, NULL);
                if (FAILED(GetThemeColor(theme, CP_READONLY, state, TMT_TEXTCOLOR, &label)))
                    label = enabled ? c.Text : c.TextDisabled;
                CloseThemeData(theme);
                SetRect(&text, m_Theme.Scale(1 + 12), 0, chevron.left - m_Theme.Scale(8), rc.bottom);
                canvas.Text(value, text, m_Theme.Font(TextStyle::Body), label,
                            DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
                return;
            }
        }
        {
            Canvas canvas(hdc, rc);
            Gdiplus::Graphics &graphics = canvas.Graphics();
            Gdiplus::RectF box(0.0f, 0.0f, width, height);
            float radius = 4.0f * s;

            canvas.Fill(rc, c.Card);
            FillRoundF(graphics, box, radius, Opaque(side));
            {
                Gdiplus::GraphicsState state = graphics.Save();
                Gdiplus::PointF lower[] = { Gdiplus::PointF(0.0f, height), Gdiplus::PointF(radius, height - radius),
                                            Gdiplus::PointF(width - radius, height - radius), Gdiplus::PointF(width, height) };
                Gdiplus::PointF upper[] = { Gdiplus::PointF(0.0f, 0.0f), Gdiplus::PointF(radius, radius),
                                            Gdiplus::PointF(width - radius, radius), Gdiplus::PointF(width, 0.0f) };
                Gdiplus::GraphicsPath band(Gdiplus::FillModeAlternate);

                if (bottom != side)
                {
                    band.AddPolygon(lower, 4);
                    graphics.SetClip(&band, Gdiplus::CombineModeIntersect);
                    FillRoundF(graphics, box, radius, Opaque(bottom));
                    graphics.Restore(state);
                    state = graphics.Save();
                    band.Reset();
                }
                if (top != side)
                {
                    band.AddPolygon(upper, 4);
                    graphics.SetClip(&band, Gdiplus::CombineModeIntersect);
                    FillRoundF(graphics, box, radius, Opaque(top));
                }
                graphics.Restore(state);
            }
            FillRoundF(graphics, Gdiplus::RectF(s, s, width - 2.0f * s, height - 2.0f * s), radius - s, Opaque(face));
            SetRect(&chevron, rc.right - m_Theme.Scale(1 + 8 + 16), (rc.bottom - m_Theme.Scale(16)) / 2,
                    rc.right - m_Theme.Scale(1 + 8), (rc.bottom - m_Theme.Scale(16)) / 2 + m_Theme.Scale(16));
            canvas.Icon(L"chevron_down_16_regular", chevron, Over(face, ink, dark ? 0xB8 : 0x9E));
            SetRect(&text, m_Theme.Scale(1 + 12), 0, chevron.left - m_Theme.Scale(8), rc.bottom);
            canvas.Text(value, text, m_Theme.Font(TextStyle::Body), label,
                        DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
        }
    }

    static LRESULT CALLBACK RowButtonProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR data)
    {
        SettingsWindow *window = (SettingsWindow *)data;

        UNREFERENCED_PARAMETER(id);
        if (msg == WM_ERASEBKGND)
            return 1;
        if (msg == WM_MOUSEMOVE && window->m_HotRow != hwnd)
        {
            TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, hwnd, 0 };
            HWND old = window->m_HotRow;

            window->m_HotRow = hwnd;
            TrackMouseEvent(&tme);
            if (old)
                InvalidateRect(old, NULL, FALSE);
            InvalidateRect(hwnd, NULL, FALSE);
        }
        else if (msg == WM_MOUSELEAVE && window->m_HotRow == hwnd)
        {
            window->m_HotRow = NULL;
            InvalidateRect(hwnd, NULL, FALSE);
        }
        else if (msg == WM_NCDESTROY)
        {
            if (window->m_HotRow == hwnd)
                window->m_HotRow = NULL;
            RemoveWindowSubclass(hwnd, RowButtonProc, 0);
        }
        return DefSubclassProc(hwnd, msg, wParam, lParam);
    }

    void DrawLabel(Canvas &canvas, const std::wstring &text, RECT rc, HFONT font, COLORREF color, UINT format)
    {
        canvas.Text(text.c_str(), rc, font, color, format);
    }

    void DrawRowButton(int index, const DRAWITEMSTRUCT *item)
    {
        if (m_Controls[index].Option >= 0)
        {
            DrawOption(index, item);
            return;
        }
        if (m_Controls[index].Tile >= 0)
        {
            DrawTile(index, item);
            return;
        }
        if (m_Controls[index].Action >= 0)
        {
            const RowPlace &place = m_Places[m_Controls[index].Place];
            const SettingRow &owner = m_Groups[place.Group].Rows[place.Row];

            if (owner.Kind == RowKind::Choice && owner.Style == ChoiceStyle::Gallery)
            {
                DrawGalleryAction(m_Controls[index], owner, item);
                return;
            }
            if (PanelGroup(m_Groups[place.Group]))
            {
                DrawAccentButton(owner, item);
                return;
            }
        }
        const Palette &c = m_Theme.Colors();
        const RowControl &control = m_Controls[index];
        const RowPlace &where = m_Places[control.Place];
        const SettingRow &row = m_Groups[where.Group].Rows[where.Row];
        RECT rc = item->rcItem, text;
        Canvas canvas(item->hDC, rc);
        HDC hdc = canvas.Dc();
        BOOL enabled = !(item->itemState & ODS_DISABLED);
        BOOL pressed = enabled && (item->itemState & ODS_SELECTED), hot = enabled && item->hwndItem == m_HotRow;
        HICON icon = row.Image ? row.Image : control.Image;
        COLORREF title = enabled ? c.Text : c.TextDisabled, detail = enabled ? c.TextSecondary : c.TextDisabled;
        int left = rc.left + CardInset(), right = rc.right - m_Theme.Scale(16), size = m_Theme.Scale(20);
        int middle = (rc.top + rc.bottom) / 2;

        canvas.Fill(rc, PaneColor());
        if (m_Groups[where.Group].Network != NetworkSection::None)
        {
            NetworkCanvas(canvas).Row(m_Groups[where.Group], where.Row, rc, hot, pressed);
            if ((item->itemState & ODS_FOCUS) && !(item->itemState & ODS_NOFOCUSRECT))
            {
                canvas.Graphics().Flush(Gdiplus::FlushIntentionSync);
                InflateRect(&rc, -m_Theme.Scale(2), -m_Theme.Scale(2));
                DrawFocusRect(hdc, &rc);
            }
            return;
        }
        PaintRowCard(canvas.Graphics(), where, rc, pressed ? c.SubtlePressed : hot ? c.CardHover : c.Card);
        canvas.Graphics().Flush(Gdiplus::FlushIntentionSync);
        SetBkMode(hdc, TRANSPARENT);
        if (icon)
            DrawIconEx(hdc, left - (row.Image ? m_Theme.Scale(2) : 0), middle - size / 2, icon, size, size, 0, NULL,
                       DI_NORMAL);
        if (icon || m_GroupIcons[where.Group])
            left = rc.left + CardText();
        if (row.Kind == RowKind::Navigate && row.Target != PageId::None)
        {
            RECT chevron = { right - m_Theme.Scale(16), middle - m_Theme.Scale(8), right, middle + m_Theme.Scale(8) };

            canvas.Icon(L"chevron_right_16_regular", chevron, detail);
            right = chevron.left - m_Theme.Scale(16);
        }
        if (!row.Value.empty())
        {
            int width = min(MeasureWidth(row.Value, m_Theme.Font(TextStyle::Body)), (right - left) / 2);
            SetRect(&text, right - width, rc.top, right, rc.bottom);
            DrawLabel(canvas, row.Value, text, m_Theme.Font(TextStyle::Body), detail,
                     DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_END_ELLIPSIS);
            right -= width + m_Theme.Scale(16);
        }
        TextColumn(row, where, rc, RECT{ 0, 0, 0, 0 }, &left, &right);
        DrawRowText(canvas, row, where, rc, left, right, title, detail);
        if ((item->itemState & ODS_FOCUS) && !(item->itemState & ODS_NOFOCUSRECT))
        {
            RECT focus = rc;
            InflateRect(&focus, -m_Theme.Scale(2), -m_Theme.Scale(2));
            DrawFocusRect(hdc, &focus);
        }
    }

    LRESULT DrawNavItem(NMTVCUSTOMDRAW *draw)
    {
        if (draw->nmcd.dwDrawStage == CDDS_PREPAINT)
            return CDRF_NOTIFYITEMDRAW;
        if (draw->nmcd.dwDrawStage == CDDS_ITEMPREPAINT)
        {
            RECT rc = { 0, 0, draw->nmcd.rc.right - draw->nmcd.rc.left, draw->nmcd.rc.bottom - draw->nmcd.rc.top };
            RECT pill, label;
            WCHAR title[128] = L"";
            TVITEMW data = { TVIF_TEXT | TVIF_IMAGE | TVIF_STATE, (HTREEITEM)draw->nmcd.dwItemSpec, 0, TVIS_SELECTED, title,
                             _countof(title) };
            int size = m_Theme.Scale(20);
            BOOL selected, scheme, hot = (draw->nmcd.uItemState & CDIS_HOT) != 0;
            Canvas canvas(draw->nmcd.hdc, draw->nmcd.rc);
            HDC hdc = canvas.Dc();

            SendMessageW(m_NavTree, TVM_GETITEMW, 0, (LPARAM)&data);
            selected = (data.state & TVIS_SELECTED) != 0;
            scheme = selected && m_Theme.SchemeSelection();
            canvas.Fill(rc, GlassBackground());
            pill = rc;
            pill.right -= SideMargin();
            pill.bottom -= m_Theme.Scale(2);
            if (scheme)
                canvas.FillRound(pill, m_Theme.ScaleF(5.0f), m_Theme.Colors().Accent);
            else if ((selected || hot) && !m_Theme.SpecSelection())
            {
                canvas.FillRound(pill, m_Theme.ScaleF(m_Theme.IsFlat() ? 4.0f : 5.0f), SideTint(selected));
            }
            else if (selected || hot)
            {
                COLORREF back = Glass(GlassTone::Clear);
                int ink = m_Theme.IsDark() ? 255 : 0;
                int amount = m_Theme.IsDark() ? (selected ? 0x17 : 0x11) : (selected ? 0x0F : 0x0B);

                if (GetPropW(m_hwnd, DWM_PROP_FRAME_ALPHA))
                    canvas.GlassFill(pill, m_Theme.ScaleF(5.0f), RGB(ink, ink, ink), (BYTE)amount);
                else
                    FillRoundSmooth(hdc, pill, m_Theme.ScaleF(5.0f),
                                    RGB(GetRValue(back) + (ink - GetRValue(back)) * amount / 255,
                                        GetGValue(back) + (ink - GetGValue(back)) * amount / 255,
                                        GetBValue(back) + (ink - GetBValue(back)) * amount / 255));
            }
            if (selected && !scheme)
            {
                RECT bar = { pill.left, (pill.top + pill.bottom) / 2 - m_Theme.Scale(8), pill.left + m_Theme.Scale(3),
                             (pill.top + pill.bottom) / 2 + m_Theme.Scale(8) };

                canvas.FillRound(bar, m_Theme.ScaleF(1.5f), m_Theme.Colors().Accent);
            }
            canvas.GlassIcon(selected && m_NavFilledImages ? m_NavFilledImages : m_NavImages, data.iImage,
                             pill.left + m_Theme.Scale(10), (pill.top + pill.bottom - size) / 2);
            label = pill;
            label.left += m_Theme.Scale(m_Theme.IsFlat() ? 44 : 42);
            canvas.GlassText(title, label, GlassFont(TextStyle::Body),
                             scheme ? m_Theme.Colors().AccentText : Glass(GlassTone::Text),
                             DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
            if ((draw->nmcd.uItemState & CDIS_FOCUS) && GetFocus() == m_NavTree &&
                !(SendMessageW(m_hwnd, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS))
                DrawFocusRect(hdc, &pill);
            return CDRF_SKIPDEFAULT;
        }
        return CDRF_DODEFAULT;
    }

    COLORREF GlassBackground() const
    {
        if (m_Theme.IsFlat())
            return PaneColor();
        return GetPropW(m_hwnd, DWM_PROP_FRAME_ALPHA) ? SHELLFRAME_TRANSPARENT : Glass(GlassTone::Clear);
    }

    /* The spec composes the search field's fill and border onto the glass instead of painting them opaque */
    BOOL SearchOnGlass() const
    {
        return !m_Theme.SchemeSelection() && !m_Theme.IsFlat() && m_Theme.Colors().InputGlassFillOpacity &&
               m_Theme.Colors().InputGlassStrokeOpacity && GetPropW(m_hwnd, DWM_PROP_FRAME_ALPHA);
    }

    COLORREF SearchFill() const
    {
        if (m_Theme.SchemeSelection() || m_Theme.IsFlat())
            return m_Theme.Colors().Card;
        return SearchOnGlass() && GetFocus() == m_Search ? m_Theme.Colors().ControlFillFocus : m_Theme.Colors().ControlFill;
    }

    void PaintSearchOnGlass(HWND hwnd)
    {
        PAINTSTRUCT paint;
        HDC dc = BeginPaint(hwnd, &paint);
        RECT client, format;
        WCHAR text[256] = L"";
        BOOL cue = GetWindowTextW(hwnd, text, _countof(text)) == 0;

        GetClientRect(hwnd, &client);
        SendMessageW(hwnd, EM_GETRECT, 0, (LPARAM)&format);
        if (cue)
            SendMessageW(hwnd, EM_GETCUEBANNER, (WPARAM)text, _countof(text));
        {
            Canvas canvas(dc, client);

            canvas.Fill(client, SHELLFRAME_TRANSPARENT);
            canvas.GlassFill(client, 0.0f, m_Theme.Colors().InputGlassFill, m_Theme.Colors().InputGlassFillOpacity);
            if (text[0])
                canvas.GlassText(text, format, (HFONT)SendMessageW(hwnd, WM_GETFONT, 0, 0),
                                 cue ? m_Theme.Colors().TextTertiary : m_Theme.Colors().Text,
                                 DT_SINGLELINE | DT_LEFT | DT_TOP | DT_END_ELLIPSIS);
        }
        EndPaint(hwnd, &paint);
    }

    HBRUSH SearchBrush()
    {
        COLORREF color = SearchFill();

        if (!m_SearchBrush || color != m_SearchColor)
        {
            if (m_SearchBrush)
                DeleteObject(m_SearchBrush);
            m_SearchBrush = CreateSolidBrush(color);
            m_SearchColor = color;
        }
        return m_SearchBrush;
    }

    HBRUSH CardBrush()
    {
        COLORREF color = m_Theme.Colors().Card;

        if (!m_CardBrush || color != m_CardColor)
        {
            if (m_CardBrush)
                DeleteObject(m_CardBrush);
            m_CardBrush = CreateSolidBrush(color);
            m_CardColor = color;
        }
        return m_CardBrush;
    }

    bool ArrangementDragging() const
    {
        for (const RowControl &control : m_Controls)
        {
            const RowPlace &where = m_Places[control.Place];

            if (control.Action < 0 && m_Groups[where.Group].Rows[where.Row].Kind == RowKind::Arrangement &&
                SendMessageW(control.Window, ACM_ISDRAGGING, 0, 0))
            {
                return true;
            }
        }
        return false;
    }

    bool TakeArrangement(int index, bool moved)
    {
        const RowPlace &where = m_Places[m_Controls[index].Place];
        SettingRow &row = m_Groups[where.Group].Rows[where.Row];
        ARRANGE_LAYOUT layout;

        if (row.Kind != RowKind::Arrangement || !row.Draft ||
            !SendMessageW(m_Controls[index].Window, ACM_GETLAYOUT, 0, (LPARAM)&layout) ||
            layout.Count != row.Draft->Rects.size())
        {
            return false;
        }
        for (ULONG d = 0; d < layout.Count; d++)
            row.Draft->Rects[d] = layout.Rects[d];
        row.Draft->Main = layout.Main;
        row.Draft->Selected = layout.Selected;
        row.Draft->Moved = row.Draft->Moved || moved;
        return true;
    }

    int ControlIndex(HWND hwnd) const
    {
        for (size_t i = 0; hwnd && i < m_Controls.size(); i++)
        {
            if (m_Controls[i].Window == hwnd)
                return (int)i;
        }
        return -1;
    }

    RECT ControlRect(const RowControl &control) const
    {
        const RowPlace &where = m_Places[control.Place];
        RECT rc;

        if (control.Option >= 0)
            rc = where.Options[control.Option];
        else if (control.Tile >= 0)
            rc = where.Tiles[control.Tile];
        else if (control.Action >= 0)
            rc = where.Actions[control.Action];
        else if (control.Action == BAR_ACTION)
            rc = where.Bar;
        else
            rc = where.Control;
        if (control.Height)
        {
            rc.top = (rc.top + rc.bottom - control.Height) / 2;
            rc.bottom = rc.top + control.Height;
        }
        return rc;
    }

    BOOL InControls(const RECT &box) const
    {
        for (const RowControl &control : m_Controls)
        {
            RECT rc = ControlRect(control), overlap;

            OffsetRect(&rc, 0, -m_Scroll);
            if (IntersectRect(&overlap, &rc, &box))
                return TRUE;
        }
        return FALSE;
    }

    HWND AddControl(LPCWSTR className, LPCWSTR text, DWORD style, int place, int action)
    {
        HWND hwnd = CreateWindowExW(0, className, text, WS_CHILD | WS_CLIPSIBLINGS | style, 0, 0, 0, 0, m_hwnd,
                                    (HMENU)(INT_PTR)(IDC_ROW_FIRST + m_Controls.size()), Instance, NULL);
        RowControl control = { hwnd, place, action, 0, NULL, CB_ERR, -1, -1 };

        if (!hwnd)
            return NULL;
        ApplyControlTheme(hwnd);
        SendMessageW(hwnd, WM_SETFONT, (WPARAM)m_Theme.Font(TextStyle::Body), FALSE);
        m_Controls.push_back(control);
        return hwnd;
    }

    void DestroyControls()
    {
        for (const RowControl &control : m_Controls)
        {
            DestroyWindow(control.Window);
            if (control.Image)
                DestroyIcon(control.Image);
        }
        m_Controls.clear();
    }

    void CreateControls()
    {
        const Palette &c = m_Theme.Colors();

        DestroyControls();
        for (size_t i = 0; i < m_Places.size(); i++)
        {
            const RowPlace &where = m_Places[i];
            const SettingRow &row = m_Groups[where.Group].Rows[where.Row];
            std::vector<std::wstring> actions = row.Actions;
            HWND hwnd = NULL;

            if (!row.Action.empty())
                actions.insert(actions.begin(), row.Action);
            for (size_t a = 0; a < where.Actions.size() && a < actions.size(); a++)
            {
                bool drawn = PanelGroup(m_Groups[where.Group]) || (row.Kind == RowKind::Choice && row.Style == ChoiceStyle::Gallery);
                HWND button = AddControl(WC_BUTTONW, actions[a].c_str(), WS_TABSTOP |
                                         (drawn ? BS_OWNERDRAW : row.Accent && a == 0 ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON),
                                         (int)i, (int)a);
                if (button && drawn)
                    SetWindowSubclass(button, RowButtonProc, 0, (DWORD_PTR)this);
                if (button && !row.Enabled)
                    EnableWindow(button, FALSE);
            }
            for (size_t t = 0; t < where.Tiles.size() && t < row.Tiles.size(); t++)
            {
                const HeroTile &tile = row.Tiles[t];
                std::wstring name = tile.Detail.empty() ? tile.Title : tile.Title + L" " + tile.Detail;
                HWND button = AddControl(WC_BUTTONW, name.c_str(), WS_TABSTOP | BS_OWNERDRAW, (int)i, -1);

                if (!button)
                    continue;
                m_Controls.back().Tile = (int)t;
                SetWindowSubclass(button, RowButtonProc, 0, (DWORD_PTR)this);
            }
            switch (row.Kind)
            {
                case RowKind::Info:
                    if (m_Groups[where.Group].Network == NetworkSection::Editor)
                    {
                        hwnd = AddControl(WC_EDITW, row.Value.c_str(), WS_TABSTOP | ES_AUTOHSCROLL, (int)i, -1);
                        if (hwnd)
                        {
                            SendMessageW(hwnd, EM_SETLIMITTEXT, 15, 0);
                            SendMessageW(hwnd, EM_SETCUEBANNER, TRUE, (LPARAM)row.Title.c_str());
                        }
                    }
                    break;
                case RowKind::Toggle:
                    hwnd = AddControl(WC_BUTTONW, row.Title.c_str(), WS_TABSTOP | BS_CHECKBOX, (int)i, -1);
                    if (hwnd)
                    {
                        SendMessageW(hwnd, BM_SETCHECK, row.Checked ? BST_CHECKED : BST_UNCHECKED, 0);
                        SetWindowSubclass(hwnd, ControlProc, 0, (DWORD_PTR)this);
                    }
                    break;
                case RowKind::Choice:
                    if (row.Style != ChoiceStyle::List)
                    {
                        for (size_t o = 0; o < where.Options.size() && o < row.Options.size(); o++)
                        {
                            HWND option = AddControl(WC_BUTTONW, row.Options[o].c_str(), WS_TABSTOP | BS_OWNERDRAW,
                                                     (int)i, -1);

                            if (!option)
                                continue;
                            m_Controls.back().Option = (int)o;
                            SetWindowSubclass(option, RowButtonProc, 0, (DWORD_PTR)this);
                            if (!row.Enabled)
                                EnableWindow(option, FALSE);
                        }
                        break;
                    }
                    hwnd = AddControl(WC_COMBOBOXW, L"", WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED |
                                      CBS_HASSTRINGS, (int)i, -1);
                    if (hwnd)
                    {
                        RECT rc = where.Control, field;

                        for (const std::wstring &option : row.Options)
                            SendMessageW(hwnd, CB_ADDSTRING, 0, (LPARAM)option.c_str());
                        SendMessageW(hwnd, CB_SETCURSEL, row.Selected, 0);
                        m_Controls.back().Committed = SendMessageW(hwnd, CB_GETCURSEL, 0, 0);
                        SetWindowPos(hwnd, NULL, 0, 0, rc.right - rc.left, m_Theme.Scale(240), SWP_NOZORDER | SWP_NOMOVE);
                        GetWindowRect(hwnd, &field);
                        SendMessageW(hwnd, CB_SETITEMHEIGHT, (WPARAM)-1,
                                     SendMessageW(hwnd, CB_GETITEMHEIGHT, (WPARAM)-1, 0) + rc.bottom - rc.top -
                                         (field.bottom - field.top));
                        GetWindowRect(hwnd, &field);
                        m_Controls.back().Height = field.bottom - field.top;
                        SetWindowSubclass(hwnd, ControlProc, 0, (DWORD_PTR)this);
                    }
                    break;
                case RowKind::Slider:
                    hwnd = AddControl(TRACKBAR_CLASSW, row.Title.c_str(), WS_TABSTOP | TBS_HORZ | TBS_NOTICKS, (int)i, -1);
                    if (hwnd)
                    {
                        SendMessageW(hwnd, TBM_SETRANGEMIN, FALSE, row.Min);
                        SendMessageW(hwnd, TBM_SETRANGEMAX, FALSE, row.Max);
                        SendMessageW(hwnd, TBM_SETPAGESIZE, 0, max(1, (row.Max - row.Min) / 10));
                        SendMessageW(hwnd, TBM_SETPOS, TRUE, row.Position);
                    }
                    break;
                case RowKind::Navigate:
                case RowKind::Link:
                {
                    std::wstring label = row.Title;
                    if (m_Groups[where.Group].Network != NetworkSection::None)
                    {
                        if (!row.Detail.empty())
                            label += L" " + row.Detail;
                        if (m_Groups[where.Group].Network == NetworkSection::Adapters)
                        {
                            const auto &a = row.Addresses;
                            label += L" " + a.Ipv4 + L" " + a.Ipv6 + L" " + a.Gateway + L" " + a.Dns + L" " + a.AlternateDns;
                        }
                        if (!row.Value.empty())
                            label += L" " + row.Value;
                        if (!row.Action.empty())
                            label += L" " + row.Action;
                    }
                    hwnd = AddControl(WC_BUTTONW, label.c_str(), WS_TABSTOP | BS_OWNERDRAW, (int)i, -1);
                    if (hwnd)
                    {
                        LPCWSTR icon = row.Icon ? row.Icon : (row.Kind == RowKind::Link ? L"open_16_regular" : NULL);

                        if (!row.Image && icon && m_Groups[where.Group].Network == NetworkSection::None)
                            m_Controls.back().Image = CreateGlyphIcon(icon, m_Theme.Scale(20), c.Glyph);
                        SetWindowSubclass(hwnd, RowButtonProc, 0, (DWORD_PTR)this);
                    }
                    break;
                }
                case RowKind::Arrangement:
                    hwnd = AddControl(ARRANGE_CONTROL_CLASS, L"", WS_TABSTOP, (int)i, -1);
                    if (hwnd && row.Draft)
                    {
                        ARRANGE_STYLE style = { c.Card, c.ControlFill, c.Text, c.ControlStrongStroke, c.Accent,
                                                c.AccentText, c.Accent, m_Theme.Font(TextStyle::Subtitle),
                                                (UINT)m_Theme.Scale(96) };
                        ARRANGE_LAYOUT layout = { };

                        lstrcpynW(style.NameFormat, Str(IDS_DISPLAY_NUMBER).c_str(), ARRAYSIZE(style.NameFormat));

                        layout.Count = (ULONG)min(row.Draft->Rects.size(), (size_t)ARRANGE_MAX_DISPLAYS);
                        layout.Main = row.Draft->Main;
                        layout.Selected = row.Draft->Selected;
                        for (ULONG d = 0; d < layout.Count && d < row.Draft->Numbers.size(); d++)
                        {
                            layout.Numbers[d] = row.Draft->Numbers[d];
                            layout.Rects[d] = row.Draft->Rects[d];
                        }
                        SendMessageW(hwnd, ACM_SETSTYLE, 0, (LPARAM)&style);
                        SendMessageW(hwnd, ACM_SETLAYOUT, 0, (LPARAM)&layout);
                    }
                    break;
                default:
                    break;
            }
            if (hwnd && !row.Enabled)
                EnableWindow(hwnd, FALSE);
            if (row.Bar)
            {
                HWND bar = AddControl(PROGRESS_CLASSW, L"", 0, (int)i, BAR_ACTION);
                if (bar)
                {
                    SendMessageW(bar, PBM_SETRANGE32, 0, max(1, row.Max));
                    SendMessageW(bar, PBM_SETPOS, max(0, min(row.Max, row.Position)), 0);
                    if (row.Position * 10 >= row.Max * 9)
                        SendMessageW(bar, PBM_SETSTATE, PBST_ERROR, 0);
                    SetWindowPos(bar, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
                }
            }
        }
        PositionControls();
    }

    void PositionControls()
    {
        RECT view = ViewRect();
        HDWP defer;

        if (m_Controls.empty())
            return;
        defer = BeginDeferWindowPos((int)m_Controls.size());
        for (const RowControl &control : m_Controls)
        {
            RECT rc = ControlRect(control), visible;
            BOOL shown;
            int height;

            OffsetRect(&rc, 0, -m_Scroll);
            shown = IntersectRect(&visible, &rc, &view);
            if (shown)
            {
                OffsetRect(&visible, -rc.left, -rc.top);
                SetWindowRgn(control.Window, CreateRectRgnIndirect(&visible), FALSE);
            }
            height = control.Height ? m_Theme.Scale(240) : rc.bottom - rc.top;
            if (defer)
                defer = DeferWindowPos(defer, control.Window, control.Action == BAR_ACTION ? HWND_TOP : NULL, rc.left,
                                       rc.top, rc.right - rc.left, height,
                                       (control.Action == BAR_ACTION ? 0 : SWP_NOZORDER) | SWP_NOACTIVATE |
                                       SWP_NOCOPYBITS | SWP_NOREDRAW | (shown ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
        }
        if (defer)
            EndDeferWindowPos(defer);
        RedrawWindow(m_hwnd, &view, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    }

    void OnScrollBar(UINT code)
    {
        SCROLLINFO info = { sizeof(info), SIF_ALL };
        RECT client;
        int line = m_Theme.Scale(48);

        GetScrollInfo(m_ScrollBar, SB_CTL, &info);
        GetClientRect(m_hwnd, &client);
        switch (code)
        {
            case SB_LINEUP:
                m_Scroll -= line;
                break;
            case SB_LINEDOWN:
                m_Scroll += line;
                break;
            case SB_PAGEUP:
                m_Scroll -= (int)info.nPage;
                break;
            case SB_PAGEDOWN:
                m_Scroll += (int)info.nPage;
                break;
            case SB_THUMBTRACK:
            case SB_THUMBPOSITION:
                m_Scroll = info.nTrackPos;
                break;
            case SB_TOP:
                m_Scroll = 0;
                break;
            case SB_BOTTOM:
                m_Scroll = m_ContentHeight;
                break;
            default:
                return;
        }
        ClampScroll();
        InvalidateView();
        UpdateWindow(m_hwnd);
    }

    void OnSlider(int index, UINT code)
    {
        const RowControl &control = m_Controls[index];
        RowPlace &where = m_Places[control.Place];
        SettingRow &row = m_Groups[where.Group].Rows[where.Row];
        int value = (int)SendMessageW(control.Window, TBM_GETPOS, 0, 0);

        if (code == TB_ENDTRACK)
        {
            PostMessageW(m_hwnd, WM_SETTINGS_CONTROL, index, value);
            return;
        }
        if (value == row.Position)
            return;
        row.Position = value;
        if (row.Live && row.Change)
            row.Change(value);
        InvalidateView();
    }

    void ActivateControl(int index, int value)
    {
        RowControl control;
        RowPlace where;

        if (index < 0 || index >= (int)m_Controls.size())
            return;
        control = m_Controls[index];
        where = m_Places[control.Place];
        {
            SettingRow &row = m_Groups[where.Group].Rows[where.Row];

            if (!row.Enabled)
                return;
            if (control.Tile >= 0 && control.Tile < (int)row.Tiles.size())
            {
                PageId target = row.Tiles[control.Tile].Target;

                Navigate(target, std::wstring(), TRUE);
                return;
            }
            if (m_Groups[where.Group].Network == NetworkSection::Columns)
            {
                m_AdapterOrder.Select((AdapterColumn)where.Row);
                Rebuild(FALSE);
                return;
            }
            if (NetworkEditor())
            {
                EditNetwork(control.Action, value);
                return;
            }
            if (control.Action >= 0)
            {
                bool joining = m_Groups[where.Group].Network == NetworkSection::Join;
                Settings::RowCallback<void> invoke = row.Invoke;
                if (invoke)
                    invoke(control.Action);
                if (!joining)
                    Rebuild(FALSE);
                return;
            }
            switch (row.Kind)
            {
                case RowKind::Navigate:
                    if (row.Invoke)
                    {
                        Settings::RowCallback<void> invoke = row.Invoke;
                        invoke(0);
                    }
                    else if (row.Target != PageId::None)
                    {
                        PageId target = row.Target;
                        std::wstring param = row.Param;
                        Navigate(target, param, TRUE);
                    }
                    return;
                case RowKind::Link:
                    if (row.Invoke)
                    {
                        Settings::RowCallback<void> invoke = row.Invoke;
                        invoke(0);
                    }
                    return;
                case RowKind::Toggle:
                    if (row.Change)
                    {
                        Settings::RowCallback<void> change = row.Change;
                        Commit(change, row.Checked ? 0 : 1);
                        return;
                    }
                    Rebuild(FALSE);
                    return;
                case RowKind::Choice:
                    if (control.Option >= 0)
                        value = control.Option;
                    if (value >= 0 && value != row.Selected && row.Change)
                    {
                        Settings::RowCallback<void> change = row.Change;
                        Commit(change, value);
                        return;
                    }
                    Rebuild(FALSE);
                    return;
                case RowKind::Slider:
                    if (!row.Live && row.Change)
                    {
                        Settings::RowCallback<void> change = row.Change;
                        Commit(change, value);
                        return;
                    }
                    Rebuild(FALSE);
                    return;
                case RowKind::Arrangement:
                    Rebuild(FALSE);
                    return;
                default:
                    return;
            }
        }
    }

    BOOL OnKey(UINT key)
    {
        RECT client;
        int page;

        GetClientRect(m_hwnd, &client);
        page = max(m_Theme.Scale(64), (int)client.bottom - HeaderBottom() - m_Theme.Scale(48));
        switch (key)
        {
            case VK_BACK:
                GoBack();
                return TRUE;
            case VK_F3:
                SetFocus(m_Search);
                return TRUE;
            case 'F':
                if (GetKeyState(VK_CONTROL) < 0)
                {
                    SetFocus(m_Search);
                    SendMessageW(m_Search, EM_SETSEL, 0, -1);
                    return TRUE;
                }
                return FALSE;
            case VK_UP:
                m_Scroll -= m_Theme.Scale(48);
                break;
            case VK_DOWN:
                m_Scroll += m_Theme.Scale(48);
                break;
            case VK_PRIOR:
                m_Scroll -= page;
                break;
            case VK_NEXT:
                m_Scroll += page;
                break;
            case VK_HOME:
                m_Scroll = 0;
                break;
            case VK_END:
                m_Scroll = m_ContentHeight;
                break;
            default:
                return FALSE;
        }
        ClampScroll();
        InvalidateView();
        UpdateWindow(m_hwnd);
        return TRUE;
    }

    void BuildIndex()
    {
        UINT count;
        const PageInfo *table = PageTable(&count);

        if (m_IndexReady)
            return;
        for (UINT i = 0; i < count; i++)
        {
            PageBuilder page(this, std::wstring(), true);
            std::wstring path;
            const PageInfo *parent;
            SearchEntry entry;

            if (!table[i].Build || table[i].Id == PageId::Search || !PageAvailable(&table[i]))
                continue;
            table[i].Build(page);
            for (parent = FindPage(table[i].Parent); parent; parent = FindPage(parent->Parent))
                path = Str(parent->Title) + (path.empty() ? std::wstring() : L" \x203A " + path);
            entry.Page = table[i].Id;
            entry.Title = Str(table[i].Title);
            entry.Path = path;
            entry.Icon = table[i].Icon;
            m_Index.push_back(entry);
            for (size_t g = 0; g < page.Groups.size(); g++)
            {
                for (size_t r = 0; r < page.Groups[g].Rows.size(); r++)
                {
                    const SettingRow &row = page.Groups[g].Rows[r];
                    if (row.Kind == RowKind::Text || row.Kind == RowKind::Hero || row.Title.empty() || row.Image)
                        continue;
                    entry.Title = row.Title;
                    entry.Detail = row.Detail;
                    entry.Keywords = row.Keywords;
                    entry.Path = path.empty() ? Str(table[i].Title) : path + L" \x203A " + Str(table[i].Title);
                    entry.Icon = row.Icon ? row.Icon : table[i].Icon;
                    entry.Page = row.Kind == RowKind::Navigate && row.Target != PageId::None && row.Param.empty() ?
                                 row.Target : table[i].Id;
                    m_Index.push_back(entry);
                }
            }
        }
        m_IndexReady = true;
    }

    void BuildSearch(PageBuilder &page)
    {
        WCHAR query[128];
        std::vector<std::wstring> seen;
        int matches = 0;

        GetWindowTextW(m_Search, query, _countof(query));
        StrTrimW(query, L" ");
        page.Title = Str(IDS_SEARCH_RESULTS);
        page.Group();
        BuildIndex();
        for (size_t i = 0; i < m_Index.size() && matches < 60; i++)
        {
            const SearchEntry &entry = m_Index[i];
            std::wstring key = entry.Title + L"|" + entry.Path;
            if (!Contains(entry.Title, query) && !Contains(entry.Detail, query) && !Contains(entry.Keywords, query))
                continue;
            if (std::find(seen.begin(), seen.end(), key) != seen.end())
                continue;
            seen.push_back(key);
            page.Navigate(entry.Title, entry.Path, entry.Icon, entry.Page);
            matches++;
        }
        if (!matches)
            page.Text(Str(IDS_NO_RESULTS));
    }

    void OnSearchChanged()
    {
        WCHAR query[128];

        GetWindowTextW(m_Search, query, _countof(query));
        StrTrimW(query, L" ");
        if (!query[0])
        {
            if (m_Page == PageId::Search)
            {
                if (!m_Back.empty())
                    GoBack();
                else
                {
                    m_Page = PageId::System;
                    Rebuild(TRUE);
                }
            }
            return;
        }
        if (m_Page != PageId::Search)
        {
            m_Back.push_back(std::make_pair(m_Page, m_Param));
            m_Forward.clear();
            m_Page = PageId::Search;
            m_Param.clear();
        }
        Rebuild(TRUE);
    }

    void OpenFirstResult()
    {
        for (size_t i = 0; i < m_Places.size(); i++)
        {
            SettingRow &row = m_Groups[m_Places[i].Group].Rows[m_Places[i].Row];
            if (m_Page == PageId::Search && row.Kind == RowKind::Navigate)
            {
                PageId target = row.Target;
                Navigate(target, std::wstring(), TRUE);
                return;
            }
        }
    }

    PageId m_Page;
    std::wstring m_Param;
    std::wstring m_AdapterTitle;
    std::wstring m_Title;
    int m_ContentWidth = 800;
    std::vector<std::pair<PageId, std::wstring>> m_Back;
    std::vector<std::pair<PageId, std::wstring>> m_Forward;
    std::vector<SettingGroup> m_Groups;
    std::vector<RowPlace> m_Places;
    std::vector<RECT> m_GroupBoxes;
    std::vector<RECT> m_GroupTitles;
    std::vector<bool> m_GroupIcons;
    std::vector<SearchEntry> m_Index;
    int m_Scroll;
    int m_ScrollTarget;
    int m_ScrollShown;
    BOOL m_ScrollAnimating;
    int m_ContentHeight;
    BOOL m_HotAccount;
    BOOL m_TrackingClient;
    NavigationButtons m_NavButtons;
    HWND m_NavTree;
    HWND m_HotRow = NULL;
    int m_Gutter = 0;
    HWND m_Menu = NULL;
    HWND m_MenuOwner = NULL;
    HBITMAP m_MenuImage = NULL;
    bool m_Committing = false;
    bool m_Outdated = false;
    bool m_Updated = false;
    std::vector<std::wstring> m_MenuItems;
    RECT m_MenuBody = { 0, 0, 0, 0 };
    int m_MenuMargin = 0;
    int m_MenuChecked = -1;
    int m_MenuHot = -1;
    bool m_MenuSettled = false;
    POINT m_MenuCursor = { 0, 0 };
    int m_MenuPressed = -1;
    bool m_MenuAbove = false;
    bool m_MenuRight = false;
    bool m_MenuAnimate = false;
    ULONGLONG m_MenuStart = 0;
    COLORREF m_MenuBack = 0;
    COLORREF m_MenuInk = 0;
    COLORREF m_MenuGlyph = 0;
    std::vector<HWND> m_CrumbButtons;
    std::vector<PageId> m_CrumbPages;
    std::vector<std::pair<PageId, std::wstring>> m_CrumbParts;
    HIMAGELIST m_NavImages;
    HIMAGELIST m_NavFilledImages;
    HBRUSH m_SearchBrush = NULL;
    COLORREF m_SearchColor = CLR_NONE;
    HBRUSH m_PageBrush;
    COLORREF m_PageColor;
    std::vector<RowControl> m_Controls;
    bool m_RebuildWaiting = false;
    BOOL m_Admin = FALSE;
    int m_NameHeight = 0;
    int m_AccountTextHeight = 0;
    HANDLE m_AddressNotify = NULL;
    HANDLE m_InterfaceNotify = NULL;
    HANDLE m_Wlan = NULL;
    HWND m_Search;
    AdapterOrder m_AdapterOrder;
    AdapterSummary m_AdapterSummary;
    HWND m_ScrollBar;
    HBRUSH m_CardBrush;
    COLORREF m_CardColor;
    HFONT m_SearchFont;
    HFONT m_PanelFonts[5] = {};
    UINT m_PanelFontDpi = 0;
    HICON m_SmallIcon;
    HICON m_BigIcon;
    WCHAR m_User[UNLEN + 1];
    bool m_IndexReady;
};

static void
PageFromCommandLine(LPCWSTR commandLine, PageId *page, std::wstring *param)
{
    LPCWSTR uri = commandLine ? StrStrIW(commandLine, L"ms-settings:") : NULL;
    UINT count;
    const PageInfo *table = PageTable(&count);
    WCHAR name[96];
    size_t length = 0;

    *page = PageId::System;
    param->clear();
    if (!uri)
        return;
    uri += lstrlenW(L"ms-settings:");
    while (uri[length] && uri[length] != L'"' && uri[length] != L' ' && uri[length] != L'?' && length + 1 < _countof(name))
    {
        name[length] = uri[length];
        length++;
    }
    name[length] = UNICODE_NULL;
    if (!name[0])
        return;
    for (UINT i = 0; i < count; i++)
    {
        LPCWSTR list = PageAvailable(&table[i]) ? table[i].Uri : NULL;
        while (list && *list)
        {
            LPCWSTR end = StrChrW(list, L';');
            size_t part = end ? (size_t)(end - list) : wcslen(list);
            if (part == length && !StrCmpNIW(list, name, (int)part))
            {
                *page = table[i].Id;
                return;
            }
            list = end ? end + 1 : NULL;
        }
    }
}

class DumpHost : public SettingsHost
{
public:
    HWND Window() const override { return NULL; }
    void Refresh() override {}
    void Open(PageId page, const std::wstring &param) override {}
    void Back() override {}
    void StartJob(Settings::Job *job) override
    {
        job->Work();
        job->Done();
        delete job;
    }
    void SetTimerRefresh(UINT milliseconds) override {}
};

static int
ChooseSettingRow(LPCWSTR uri, LPCWSTR title, LPCWSTR option)
{
    DumpHost host;
    const PageInfo *pages;
    UINT count, i;

    pages = PageTable(&count);
    for (i = 0; i < count; i++)
    {
        PageBuilder page(&host, std::wstring(), false);

        std::wstring uris = pages[i].Uri ? std::wstring(L";") + pages[i].Uri + L";" : std::wstring();

        if (!pages[i].Build || !StrStrIW(uris.c_str(), (std::wstring(L";") + uri + L";").c_str()) ||
            !PageAvailable(&pages[i]))
            continue;
        pages[i].Build(page);
        for (const SettingGroup &group : page.Groups)
        {
            for (const SettingRow &row : group.Rows)
            {
                if (row.Kind == RowKind::Toggle && row.Title == title && row.Change)
                {
                    row.Change(!lstrcmpiW(option, L"on"));
                    return 0;
                }
                if (row.Kind != RowKind::Choice || row.Title != title || !row.Change)
                    continue;
                for (size_t option_index = 0; option_index < row.Options.size(); option_index++)
                {
                    if (row.Options[option_index] == option)
                    {
                        row.Change((int)option_index);
                        return 0;
                    }
                }
                return 2;
            }
        }
    }
    return 1;
}

static const PageInfo *
SelfTestPage(LPCWSTR uri)
{
    const PageInfo *pages;
    UINT count;

    pages = PageTable(&count);
    for (UINT i = 0; i < count; i++)
    {
        std::wstring uris = pages[i].Uri ? std::wstring(L";") + pages[i].Uri + L";" : std::wstring();

        if (pages[i].Build && StrStrIW(uris.c_str(), (std::wstring(L";") + uri + L";").c_str()) &&
            PageAvailable(&pages[i]))
            return &pages[i];
    }
    return NULL;
}

static int
ListSettingRows(LPCWSTR uri)
{
    static const LPCWSTR Kinds[] = { L"Hero", L"Info", L"Navigate", L"Toggle", L"Choice",
                                     L"Slider", L"Button", L"Link", L"Text" };
    DumpHost host;
    PageBuilder page(&host, std::wstring(), false);
    const PageInfo *info = SelfTestPage(uri);

    if (!info)
        return 1;
    info->Build(page);
    for (const SettingGroup &group : page.Groups)
    {
        for (const SettingRow &row : group.Rows)
        {
            std::wstring value;

            if (row.Kind == RowKind::Choice)
                value = row.Selected >= 0 && row.Selected < (int)row.Options.size() ? row.Options[row.Selected] : L"";
            else if (row.Kind == RowKind::Slider)
                value = Printf(L"%d", row.Position);
            else if (row.Kind == RowKind::Toggle)
                value = row.Checked ? L"on" : L"off";
            OutputDebugStringW(Printf(L"SETROWS: %s | %s | %s | %s%s\r\n", group.Title.c_str(),
                                      Kinds[(int)row.Kind], row.Title.c_str(), value.c_str(),
                                      row.Enabled ? L"" : L" (disabled)").c_str());
        }
    }
    OutputDebugStringW(L"SETROWS: DONE\r\n");
    return 0;
}

static int
SlideSettingRow(LPCWSTR uri, LPCWSTR title, LPCWSTR value)
{
    DumpHost host;
    PageBuilder page(&host, std::wstring(), false);
    const PageInfo *info = SelfTestPage(uri);

    if (!info)
        return 1;
    info->Build(page);
    for (const SettingGroup &group : page.Groups)
    {
        for (const SettingRow &row : group.Rows)
        {
            if (row.Kind != RowKind::Slider || row.Title != title || !row.Change)
                continue;
            row.Change(_wtoi(value));
            return 0;
        }
    }
    return 2;
}

static int
DumpSettingRows(VOID)
{
    DumpHost host;
    const PageInfo *pages;
    UINT count, i;

    pages = PageTable(&count);
    for (i = 0; i < count; i++)
    {
        PageBuilder page(&host, std::wstring(), false);

        if (!pages[i].Build || pages[i].Id == PageId::BootEntry || !PageAvailable(&pages[i]))
            continue;
        pages[i].Build(page);
        for (const SettingGroup &group : page.Groups)
        {
            for (const SettingRow &row : group.Rows)
            {
                std::wstring value;

                if (row.Kind == RowKind::Toggle)
                    value = row.Checked ? L"on" : L"off";
                else if (row.Kind == RowKind::Choice)
                    value = row.Selected >= 0 && row.Selected < (int)row.Options.size() ? row.Options[row.Selected]
                                                                                       : L"(none)";
                else if (row.Kind == RowKind::Slider)
                    value = Printf(L"%d", row.Position);
                else if (row.Kind == RowKind::Info)
                    value = row.Value;
                else
                    continue;
                OutputDebugStringW(Printf(L"SETDUMP: %s | %s | %s | %s%s\r\n", pages[i].Uri ? pages[i].Uri : L"-",
                                          group.Title.c_str(), row.Title.c_str(), value.c_str(),
                                          row.Enabled ? L"" : L" (disabled)").c_str());
            }
        }
    }
    OutputDebugStringW(L"SETDUMP: DONE\r\n");
    return 0;
}

static int
DumpDefaultApp(LPCWSTR name, bool set)
{
    DumpHost host;
    PageBuilder page(&host, name, false);

    BuildDefaultApp(page);
    for (const SettingGroup &group : page.Groups)
    {
        for (const SettingRow &row : group.Rows)
        {
            if (set && row.Kind == RowKind::Button && row.Invoke)
                row.Invoke(0);
            OutputDebugStringW(Printf(L"SETDUMP: defaultapp | %s | %s | %s | %s\r\n", group.Title.c_str(),
                                      row.Title.c_str(), row.Detail.c_str(), row.Value.c_str()).c_str());
        }
    }
    OutputDebugStringW(Printf(L"SETDUMP: defaultapp title | %s\r\n", page.Title.c_str()).c_str());
    OutputDebugStringW(L"SETDUMP: DONE\r\n");
    return 0;
}

int WINAPI
wWinMain(HINSTANCE instance, HINSTANCE previous, LPWSTR commandLine, int showCmd)
{
    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_STANDARD_CLASSES | ICC_DATE_CLASSES | ICC_BAR_CLASSES |
                                 ICC_PROGRESS_CLASS | ICC_TREEVIEW_CLASSES | ICC_LINK_CLASS };
    SettingsWindow window;
    PageId page;
    std::wstring param;
    HWND existing;
    MSG msg;
    LPWSTR *argv;
    int argc;
    bool focusHome = false;

    UNREFERENCED_PARAMETER(previous);
    Instance = instance;
    ArrangeControlRegister(instance);
    argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv && argc >= 3 && !lstrcmpiW(argv[1], L"/selftest"))
    {
        int failures;

        if (!lstrcmpiW(argv[2], L"settings-dump"))
        {
            CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
            failures = DumpSettingRows();
            CoUninitialize();
        }
        else if (!lstrcmpiW(argv[2], L"default-app") && argc >= 4)
        {
            CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
            failures = DumpDefaultApp(argv[3], argc >= 5 && !lstrcmpiW(argv[4], L"set"));
            CoUninitialize();
        }
        else if (!lstrcmpiW(argv[2], L"display-layout"))
        {
            failures = RunDisplayLayoutSelfTest(argc, argv);
        }
        else if (!lstrcmpiW(argv[2], L"settings-choose") && argc >= 6)
        {
            CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
            failures = ChooseSettingRow(argv[3], argv[4], argv[5]);
            CoUninitialize();
        }
        else if (!lstrcmpiW(argv[2], L"settings-rows") && argc >= 4)
        {
            CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
            failures = ListSettingRows(argv[3]);
            CoUninitialize();
        }
        else if (!lstrcmpiW(argv[2], L"settings-slide") && argc >= 6)
        {
            CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
            failures = SlideSettingRow(argv[3], argv[4], argv[5]);
            CoUninitialize();
        }
        else
        {
            failures = RunBootLoaderSelfTest(argv[2], argc >= 4 ? argv[3] : NULL);
        }

        LocalFree(argv);
        FinishBroadcasts();
        return failures;
    }
    if (argv)
    {
        focusHome = argc == 1 || (argc == 2 && !lstrcmpiW(argv[1], L"ms-settings:"));
        LocalFree(argv);
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    existing = FindWindowW(L"LiberNTSettingsWindow", NULL);
    if (existing)
    {
        COPYDATASTRUCT data = { 1, (DWORD)((lstrlenW(commandLine) + 1) * sizeof(WCHAR)), commandLine };
        if (IsIconic(existing))
            ShowWindow(existing, SW_RESTORE);
        SetForegroundWindow(existing);
        SendMessageW(existing, WM_COPYDATA, 0, (LPARAM)&data);
        return 0;
    }
    PageFromCommandLine(commandLine, &page, &param);
    window.SetInitialPage(page, param);
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    InitCommonControlsEx(&icc);
    if (!Startup())
        return 1;
    if (!window.Create(L"LiberNTSettingsWindow", Str(IDS_APP_TITLE).c_str(), NULL, 1100, 760, showCmd))
    {
        Shutdown();
        return 1;
    }
    if (focusHome)
        window.FocusInitialSearch();
    while (GetMessageW(&msg, NULL, 0, 0))
    {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_TAB && IsDialogMessageW(window.Window(), &msg))
            continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    FinishBroadcasts();
    Shutdown();
    CoUninitialize();
    return (int)msg.wParam;
}
