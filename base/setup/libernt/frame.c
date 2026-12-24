/*
 * PROJECT:     LiberNT Setup
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Window shared by Setup and the first-boot setup
 * COPYRIGHT:   Copyright 2018-2024 Hermès Bélusca-Maïto <hermes.belusca-maito@reactos.org>
 *              Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "libernt.h"

#include "resource.h"

#include <shellapi.h>
#include <uxtheme.h>
#include <libernt/dwmframe.h>

#define NDEBUG
#include <debug.h>

typedef struct _SETUP_FRAME
{
    PSETUPDATA SetupData;
    HWND hwnd;
    const SETUP_PAGE_INFO* PageInfo;
    INT PageCount;
    HWND Pages[SETUP_MAX_PAGES];
    INT Current;
    INT First;
    INT Restart;
    HBITMAP hWatermark;
    SIZE Watermark;
    INT Corner;
    SIZE Client;
    HICON hShellIcon;
    HICON hShellSmallIcon;
} SETUP_FRAME;

static SETUP_FRAME Frame;

static VOID
FrameSetIcons(HWND hwnd)
{
    HICON hIcon = LoadIconW(Frame.SetupData->hInstance, MAKEINTRESOURCEW(IDI_MAIN));
    HICON hSmallIcon = hIcon;
    HICON hShellIcon = NULL;
    HICON hShellSmallIcon = NULL;
    WCHAR Path[MAX_PATH];
    SHFILEINFOW Info;
    DWORD Length;

    Length = IsThemeActive() ? 0 : GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    if (Length && Length < ARRAYSIZE(Path))
    {
        if (SHGetFileInfoW(Path, 0, &Info, sizeof(Info), SHGFI_ICON | SHGFI_LARGEICON))
            hIcon = hShellIcon = Info.hIcon;
        if (SHGetFileInfoW(Path, 0, &Info, sizeof(Info), SHGFI_ICON | SHGFI_SMALLICON))
            hSmallIcon = hShellSmallIcon = Info.hIcon;
    }
    SendMessageW(hwnd, WM_SETICON, ICON_BIG, (LPARAM)hIcon);
    SendMessageW(hwnd, WM_SETICON, ICON_SMALL, (LPARAM)hSmallIcon);
    if (Frame.hShellIcon)
        DestroyIcon(Frame.hShellIcon);
    if (Frame.hShellSmallIcon)
        DestroyIcon(Frame.hShellSmallIcon);
    Frame.hShellIcon = hShellIcon;
    Frame.hShellSmallIcon = hShellSmallIcon;
}

VOID
LoadPrintfW(
    _Out_writes_(cchText) PWSTR Text,
    _In_ SIZE_T cchText,
    _In_ UINT uID,
    ...)
{
    WCHAR Format[512];
    va_list Args;

    Text[0] = UNICODE_NULL;
    if (!LoadStringW(GetModuleHandleW(NULL), uID, Format, ARRAYSIZE(Format)))
        return;

    va_start(Args, uID);
    StringCchVPrintfW(Text, cchText, Format, Args);
    va_end(Args);
}

static PCWSTR
SetupUiFaceName(VOID)
{
    LANGID LangId = GetThreadUILanguage();

    switch (PRIMARYLANGID(LangId))
    {
        case LANG_JAPANESE:
            return L"Yu Gothic UI";
        case LANG_KOREAN:
            return L"Malgun Gothic";
        case LANG_CHINESE:
            switch (SUBLANGID(LangId))
            {
                case SUBLANG_CHINESE_TRADITIONAL:
                case SUBLANG_CHINESE_HONGKONG:
                case SUBLANG_CHINESE_MACAU:
                    return L"Microsoft JhengHei UI";
                default:
                    return L"Microsoft YaHei UI";
            }
        default:
            return NULL;
    }
}

static HFONT
CreateFrameFont(
    _In_ INT PointSize,
    _In_ LONG Weight)
{
    NONCLIENTMETRICSW Metrics;
    PCWSTR FaceName;
    LOGFONTW Font;
    HDC hdc;

    Metrics.cbSize = sizeof(Metrics);
    if (!SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0))
        return NULL;

    Font = Metrics.lfMessageFont;
    Font.lfWeight = Weight;
    Font.lfQuality = ANTIALIASED_QUALITY;
    FaceName = SetupUiFaceName();
    if (!FaceName && Weight == FW_NORMAL)
        FaceName = L"Tahoma";
    if (FaceName)
    {
        Font.lfCharSet = DEFAULT_CHARSET;
        StringCchCopyW(Font.lfFaceName, ARRAYSIZE(Font.lfFaceName), FaceName);
    }
    if (PointSize)
    {
        hdc = GetDC(NULL);
        Font.lfHeight = -MulDiv(PointSize, GetDeviceCaps(hdc, LOGPIXELSY), 72);
        ReleaseDC(NULL, hdc);
    }
    return CreateFontIndirectW(&Font);
}

static BOOL CALLBACK
ApplyChildFontProc(
    _In_ HWND hwnd,
    _In_ LPARAM lParam)
{
    PSETUPDATA pSetupData = (PSETUPDATA)lParam;
    HFONT hCurrent = (HFONT)SendMessageW(hwnd, WM_GETFONT, 0, 0);
    LOGFONTW CurrentLf, TitleLf;

    if (hCurrent == pSetupData->hTitleFont || hCurrent == pSetupData->hBoldFont)
        return TRUE;

    if (hCurrent && pSetupData->hTitleFont &&
        GetObjectW(hCurrent, sizeof(CurrentLf), &CurrentLf) &&
        GetObjectW(pSetupData->hTitleFont, sizeof(TitleLf), &TitleLf) &&
        abs(CurrentLf.lfHeight) >= abs(TitleLf.lfHeight))
    {
        SendMessageW(hwnd, WM_SETFONT, (WPARAM)pSetupData->hTitleFont, TRUE);
        return TRUE;
    }

    SendMessageW(hwnd, WM_SETFONT, (WPARAM)pSetupData->hBodyFont, TRUE);
    return TRUE;
}

VOID
SetupApplyDialogFont(
    _In_ HWND hwndDlg)
{
    if (!Frame.SetupData || !Frame.SetupData->hBodyFont)
        return;

    SendMessageW(hwndDlg, WM_SETFONT, (WPARAM)Frame.SetupData->hBodyFont, FALSE);
    EnumChildWindows(hwndDlg, ApplyChildFontProc, (LPARAM)Frame.SetupData);
}

static HRESULT CALLBACK
SetupMessageCallback(
    _In_ HWND hwnd,
    _In_ UINT msg,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam,
    _In_ LONG_PTR lpRefData)
{
    UNREFERENCED_PARAMETER(wParam);
    UNREFERENCED_PARAMETER(lParam);
    UNREFERENCED_PARAMETER(lpRefData);

    if (msg == TDN_CREATED)
        SetupApplyDialogFont(hwnd);
    return S_OK;
}

INT
SetupMessage(
    _In_opt_ HWND hwndOwner,
    _In_opt_ PCWSTR Icon,
    _In_ TASKDIALOG_COMMON_BUTTON_FLAGS Buttons,
    _In_ INT DefaultButton,
    _In_opt_ PCWSTR MainInstruction,
    _In_opt_ PCWSTR Content)
{
    TASKDIALOGCONFIG Config;
    INT Button = IDCANCEL;

    ZeroMemory(&Config, sizeof(Config));
    Config.cbSize = sizeof(Config);
    Config.hwndParent = hwndOwner;
    Config.hInstance = GetModuleHandleW(NULL);
    Config.dwFlags = hwndOwner ? TDF_POSITION_RELATIVE_TO_WINDOW : 0;
    Config.dwCommonButtons = Buttons;
    Config.pszWindowTitle = MAKEINTRESOURCEW(IDS_CAPTION);
    Config.pszMainIcon = Icon;
    Config.pszMainInstruction = MainInstruction;
    Config.pszContent = Content;
    Config.nDefaultButton = DefaultButton;
    Config.pfCallback = SetupMessageCallback;

    if (FAILED(TaskDialogIndirect(&Config, &Button, NULL, NULL)))
        return IDCANCEL;
    return Button;
}

VOID
SetResText(
    _In_ HWND hWnd,
    _In_ UINT uID)
{
    WCHAR Text[512];

    Text[0] = UNICODE_NULL;
    if (uID)
        LoadStringW(Frame.SetupData->hInstance, uID, Text, ARRAYSIZE(Text));
    SetWindowTextW(hWnd, Text);
}

VOID
EnableSetupCancel(
    _In_ HWND hFrame,
    _In_ BOOL Enable)
{
    EnableDlgItem(hFrame, IDCANCEL, Enable);
    EnableMenuItem(GetSystemMenu(hFrame, FALSE),
                   SC_CLOSE,
                   MF_BYCOMMAND | (Enable ? MF_ENABLED : MF_GRAYED));
}

VOID
SetupFrameSetButtons(
    _In_ HWND hPage,
    _In_ BOOL Back,
    _In_ BOOL Next)
{
    HWND hFrame = GetParent(hPage);

    EnableDlgItem(hFrame, IDC_FRAME_BACK, Back);
    EnableDlgItem(hFrame, IDC_FRAME_NEXT, Next);
}

VOID
SetupFrameShowButtons(
    _In_ HWND hPage,
    _In_ BOOL Back,
    _In_ BOOL Next,
    _In_ BOOL Cancel)
{
    HWND hFrame = GetParent(hPage);

    ShowDlgItem(hFrame, IDC_FRAME_BACK, Back ? SW_SHOW : SW_HIDE);
    ShowDlgItem(hFrame, IDC_FRAME_NEXT, Next ? SW_SHOW : SW_HIDE);
    ShowDlgItem(hFrame, IDCANCEL, Cancel ? SW_SHOW : SW_HIDE);
}

VOID
SetupFrameSetButtonText(
    _In_ HWND hPage,
    _In_ INT ButtonId,
    _In_ UINT uID)
{
    SetResText(GetDlgItem(GetParent(hPage), ButtonId), uID);
}

VOID
SetupFrameSetTitle(
    _In_ HWND hPage,
    _In_ UINT Title,
    _In_ UINT Subtitle)
{
    HWND hFrame = GetParent(hPage);

    SetResText(GetDlgItem(hFrame, IDC_FRAME_TITLE), Title);
    SetResText(GetDlgItem(hFrame, IDC_FRAME_SUBTITLE), Subtitle);
}

VOID
SetupFramePressNext(
    _In_ HWND hPage)
{
    HWND hFrame = GetParent(hPage);

    PostMessageW(hFrame, WM_COMMAND, MAKEWPARAM(IDC_FRAME_NEXT, BN_CLICKED),
                 (LPARAM)GetDlgItem(hFrame, IDC_FRAME_NEXT));
}

static VOID
FrameShowPage(
    _In_ INT Page)
{
    HWND hPage = Frame.Pages[Page];
    BOOL Back = (Page > Frame.First) && (Frame.PageInfo[Page].Flags & SETUP_PAGE_BACK);
    BOOL Cancel = !(Frame.PageInfo[Page].Flags & SETUP_PAGE_NO_CANCEL);

    if (Frame.Current >= 0)
    {
        SendMessageW(Frame.Pages[Frame.Current], SPN_KILLACTIVE, 0, 0);
        ShowWindow(Frame.Pages[Frame.Current], SW_HIDE);
    }

    Frame.Current = Page;
    SetupFrameSetTitle(hPage, Frame.PageInfo[Page].Title, Frame.PageInfo[Page].Subtitle);
    SetupFrameSetButtonText(hPage, IDC_FRAME_BACK, IDS_BACKBTN);
    SetupFrameSetButtonText(hPage, IDC_FRAME_NEXT, IDS_NEXTBTN);
    SetupFrameSetButtonText(hPage, IDCANCEL, IDS_CANCELBTN);
    SetupFrameShowButtons(hPage, Back, TRUE, Cancel);
    SetupFrameSetButtons(hPage, Back, TRUE);
    EnableSetupCancel(Frame.hwnd, Cancel);

    ShowWindow(hPage, SW_SHOW);
    SendMessageW(hPage, SPN_SETACTIVE, 0, 0);
}

VOID
SetupFrameGoTo(
    _In_ HWND hPage,
    _In_ INT Page)
{
    UNREFERENCED_PARAMETER(hPage);
    FrameShowPage(Page);
}

static BOOL
FrameSkipPage(
    _In_ INT Page)
{
    if (Frame.SetupData->bUnattend && (Frame.PageInfo[Page].Flags & SETUP_PAGE_SKIP_UNATTEND))
        return TRUE;
    if (Frame.SetupData->bUpgrade && (Frame.PageInfo[Page].Flags & SETUP_PAGE_SKIP_UPGRADE))
        return TRUE;
    return (Frame.PageInfo[Page].Flags & SETUP_PAGE_OPTIONAL) &&
           SendMessageW(Frame.Pages[Page], SPN_QUERYSKIP, 0, 0);
}

static INT
FrameNextPage(
    _In_ INT Page)
{
    while (Page < Frame.PageCount && FrameSkipPage(Page))
        Page++;
    return Page;
}

static VOID
FrameNext(VOID)
{
    HWND hNext = GetDlgItem(Frame.hwnd, IDC_FRAME_NEXT);
    INT Current = Frame.Current;
    INT Page;

    if (!IsWindowVisible(hNext) || !IsWindowEnabled(hNext))
        return;

    if (SendMessageW(Frame.Pages[Current], SPN_WIZNEXT, 0, 0) == -1 || Frame.Current != Current)
        return;

    Page = FrameNextPage(Current + 1);
    if (Page < Frame.PageCount)
        FrameShowPage(Page);
}

static VOID
FrameBack(VOID)
{
    HWND hBack = GetDlgItem(Frame.hwnd, IDC_FRAME_BACK);
    INT Current = Frame.Current;
    INT Page;

    if (!IsWindowVisible(hBack) || !IsWindowEnabled(hBack))
        return;

    if (SendMessageW(Frame.Pages[Current], SPN_WIZBACK, 0, 0) == -1 || Frame.Current != Current)
        return;

    Page = Current - 1;
    while (Page > Frame.First && FrameSkipPage(Page))
        Page--;
    if (Page >= Frame.First)
        FrameShowPage(Page);
}

static VOID
FrameCancel(VOID)
{
    if (!IsWindowEnabled(GetDlgItem(Frame.hwnd, IDCANCEL)))
        return;

    if (Frame.PageInfo[Frame.Current].Flags & SETUP_PAGE_CLOSE)
    {
        EndDialog(Frame.hwnd, IDCANCEL);
        return;
    }

    if (SendMessageW(Frame.Pages[Frame.Current], SPN_QUERYCANCEL, 0, 0))
        return;

    if (SetupMessage(Frame.hwnd, TD_WARNING_ICON, TDCBF_YES_BUTTON | TDCBF_NO_BUTTON, IDNO,
                     MAKEINTRESOURCEW(IDS_ABORTSETUP2), MAKEINTRESOURCEW(IDS_ABORTSETUP)) == IDYES)
    {
        EndDialog(Frame.hwnd, IDCANCEL);
    }
}

static VOID
FramePaintPanelEdge(
    _In_ HDC hdc,
    _In_ INT x,
    _In_ INT y,
    _In_ INT cx,
    _In_ INT cy,
    _In_ INT Radius,
    _In_ COLORREF Color)
{
    BITMAPINFO bmi;
    PULONG Bits = NULL;
    HBITMAP hbm;
    HDC hdcMem;
    LONG Limit = (LONG)Radius * 8 * (LONG)Radius * 8;
    INT i, j, sx, sy;

    if (cx <= 0 || cy <= 0)
        return;
    ZeroMemory(&bmi, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(bmi.bmiHeader);
    bmi.bmiHeader.biWidth = cx;
    bmi.bmiHeader.biHeight = -cy;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    hbm = CreateDIBSection(hdc, &bmi, DIB_RGB_COLORS, (PVOID*)&Bits, NULL, 0);
    if (!hbm)
        return;
    for (j = 0; j < cy; j++)
    {
        for (i = 0; i < cx; i++)
        {
            ULONG Alpha = 255;

            if (i < Radius && j < Radius)
            {
                ULONG Inside = 0;

                for (sy = 0; sy < 4; sy++)
                {
                    for (sx = 0; sx < 4; sx++)
                    {
                        LONG dx = Radius * 8 - (i * 8 + sx * 2 + 1);
                        LONG dy = Radius * 8 - (j * 8 + sy * 2 + 1);

                        if (dx * dx + dy * dy <= Limit)
                            Inside++;
                    }
                }
                Alpha = Inside * 255 / 16;
            }
            Bits[(SIZE_T)j * cx + i] = (Alpha << 24) |
                                       ((GetRValue(Color) * Alpha / 255) << 16) |
                                       ((GetGValue(Color) * Alpha / 255) << 8) |
                                       (GetBValue(Color) * Alpha / 255);
        }
    }
    hdcMem = CreateCompatibleDC(hdc);
    if (hdcMem)
    {
        HGDIOBJ hOld = SelectObject(hdcMem, hbm);

        BitBlt(hdc, x, y, cx, cy, hdcMem, 0, 0, SRCCOPY);
        SelectObject(hdcMem, hOld);
        DeleteDC(hdcMem);
    }
    DeleteObject(hbm);
}

static HBITMAP
LoadAlphaWatermark(
    _In_ HINSTANCE hInstance,
    _In_ UINT ResourceId,
    _Out_ PSIZE OutSize)
{
    HBITMAP hSrc, hDst = NULL;
    BITMAP bm;
    BITMAPINFO bmi;
    PULONG Bits = NULL;
    HDC hdc;

    OutSize->cx = 0;
    OutSize->cy = 0;
    hSrc = LoadImageW(hInstance, MAKEINTRESOURCEW(ResourceId), IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION);
    if (!hSrc)
        return NULL;
    if (!GetObjectW(hSrc, sizeof(bm), &bm) || bm.bmWidth <= 0 || bm.bmHeight <= 0 ||
        bm.bmWidth > 8192 || bm.bmHeight > 8192)
    {
        DeleteObject(hSrc);
        return NULL;
    }

    ZeroMemory(&bmi, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(bmi.bmiHeader);
    bmi.bmiHeader.biWidth = bm.bmWidth;
    bmi.bmiHeader.biHeight = -bm.bmHeight;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    hDst = CreateDIBSection(NULL, &bmi, DIB_RGB_COLORS, (PVOID *)&Bits, NULL, 0);
    hdc = CreateCompatibleDC(NULL);
    if (hDst && Bits && hdc &&
        GetDIBits(hdc, hSrc, 0, (UINT)bm.bmHeight, Bits, &bmi, DIB_RGB_COLORS) == bm.bmHeight)
    {
        SIZE_T Count = (SIZE_T)bm.bmWidth * (SIZE_T)bm.bmHeight;
        SIZE_T i;

        for (i = 0; i < Count; ++i)
        {
            ULONG Px = Bits[i] & 0x00FFFFFFu;
            Bits[i] = (Px != 0) ? (0xFF000000u | Px) : 0u;
        }
        OutSize->cx = bm.bmWidth;
        OutSize->cy = bm.bmHeight;
    }
    else
    {
        if (hDst)
        {
            DeleteObject(hDst);
            hDst = NULL;
        }
    }
    if (hdc)
        DeleteDC(hdc);
    DeleteObject(hSrc);
    return hDst;
}

static VOID
FramePaintColumn(
    _In_ HWND hwnd)
{
    PAINTSTRUCT ps;
    RECT rc;
    HDC hdc = BeginPaint(hwnd, &ps);

    GetClientRect(hwnd, &rc);
    rc.right = Frame.Watermark.cx;
    FillRect(hdc, &rc, GetStockObject(BLACK_BRUSH));

    if (Frame.hWatermark)
    {
        HDC hdcMem = CreateCompatibleDC(hdc);

        if (hdcMem)
        {
            HGDIOBJ hOld = SelectObject(hdcMem, Frame.hWatermark);

            BitBlt(hdc, 0, 0, Frame.Watermark.cx, min(Frame.Watermark.cy, rc.bottom), hdcMem, 0, 0, SRCCOPY);
            SelectObject(hdcMem, hOld);
            DeleteDC(hdcMem);
        }
    }

    GetClientRect(hwnd, &rc);
    FramePaintPanelEdge(hdc, Frame.Watermark.cx, 0, rc.right - Frame.Watermark.cx, Frame.Corner, Frame.Corner,
                        GetSysColor(COLOR_3DFACE));
    FramePaintPanelEdge(hdc, Frame.Watermark.cx, Frame.Corner, Frame.Corner, rc.bottom - Frame.Corner, 0,
                        GetSysColor(COLOR_3DFACE));

    EndPaint(hwnd, &ps);
}

static VOID
FrameCenter(
    _In_ HWND hwnd)
{
    RECT rcWork, rcWindow;

    SystemParametersInfoW(SPI_GETWORKAREA, 0, &rcWork, 0);
    GetWindowRect(hwnd, &rcWindow);
    SetWindowPos(hwnd, HWND_TOP,
                 rcWork.left + ((rcWork.right - rcWork.left) - (rcWindow.right - rcWindow.left)) / 2,
                 rcWork.top + ((rcWork.bottom - rcWork.top) - (rcWindow.bottom - rcWindow.top)) / 2,
                 0, 0, SWP_NOSIZE);
}

/* A theme with a taller title bar takes the height from the page */
static VOID
FrameKeepClient(
    _In_ HWND hwnd)
{
    RECT rcClient, rcWindow;

    GetClientRect(hwnd, &rcClient);
    if (IsIconic(hwnd) || (rcClient.right == Frame.Client.cx && rcClient.bottom == Frame.Client.cy))
        return;
    GetWindowRect(hwnd, &rcWindow);
    SetWindowPos(hwnd, NULL, 0, 0,
                 rcWindow.right - rcWindow.left + Frame.Client.cx - rcClient.right,
                 rcWindow.bottom - rcWindow.top + Frame.Client.cy - rcClient.bottom,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

static INT_PTR CALLBACK
SetupFrameProc(
    _In_ HWND hwnd,
    _In_ UINT uMsg,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam)
{
    switch (uMsg)
    {
        case WM_INITDIALOG:
        {
            PSETUPDATA pSetupData = (PSETUPDATA)lParam;
            MARGINS Margins = {0, 0, 0, 0};
            RECT rc;
            INT Page;

            Frame.SetupData = pSetupData;
            Frame.hwnd = hwnd;
            Frame.Current = -1;

            FrameSetIcons(hwnd);
            if (!pSetupData->hBodyFont)
                pSetupData->hBodyFont = CreateFrameFont(8, FW_NORMAL);
            if (!pSetupData->hTitleFont)
                pSetupData->hTitleFont = CreateFrameFont(12, FW_BOLD);
            if (!pSetupData->hBoldFont)
                pSetupData->hBoldFont = CreateFrameFont(0, FW_BOLD);
            SetDlgItemFont(hwnd, IDC_FRAME_TITLE, pSetupData->hTitleFont, FALSE);

            Frame.hWatermark = LoadAlphaWatermark(pSetupData->hInstance, IDB_WATERMARK, &Frame.Watermark);
            {
                HDC hdc = GetDC(hwnd);
                Frame.Corner = MulDiv(8, hdc ? GetDeviceCaps(hdc, LOGPIXELSX) : 96, 96);
                if (hdc)
                    ReleaseDC(hwnd, hdc);
            }
            Margins.cxLeftWidth = Frame.Watermark.cx + Frame.Corner;
            Margins.cyTopHeight = Frame.Corner;
            if (!pSetupData->bWindowsHost)
            {
                SetPropW(hwnd, DWM_PROP_OPAQUE_FRAME_PAINT, (HANDLE)1);
                DwmExtendFrameIntoClientArea(hwnd, &Margins);
            }

            GetWindowRect(GetDlgItem(hwnd, IDC_FRAME_PAGE), &rc);
            MapWindowPoints(HWND_DESKTOP, hwnd, (LPPOINT)&rc, 2);
            for (Page = 0; Page < Frame.PageCount; Page++)
            {
                Frame.Pages[Page] = CreateDialogParamW(pSetupData->hInstance,
                                                       MAKEINTRESOURCEW(Frame.PageInfo[Page].Template),
                                                       hwnd,
                                                       Frame.PageInfo[Page].Proc,
                                                       (LPARAM)pSetupData);
                if (!Frame.Pages[Page])
                {
                    EndDialog(hwnd, IDABORT);
                    return FALSE;
                }
                SetWindowPos(Frame.Pages[Page], HWND_TOP, rc.left, rc.top,
                             rc.right - rc.left, rc.bottom - rc.top, SWP_NOACTIVATE);
            }
            SetupApplyDialogFont(hwnd);

            GetClientRect(hwnd, &rc);
            Frame.Client.cx = rc.right;
            Frame.Client.cy = rc.bottom;
            FrameCenter(hwnd);
            Frame.First = FrameNextPage(0);
            Page = (Frame.Restart >= 0) ? Frame.Restart : Frame.First;
            Frame.Restart = -1;
            FrameShowPage(Page);
            return FALSE;
        }

        case WM_PAINT:
            FramePaintColumn(hwnd);
            return TRUE;

        case WM_THEMECHANGED:
            FrameSetIcons(hwnd);
            FrameKeepClient(hwnd);
            break;

        case WM_ACTIVATE:
            if (Frame.Current >= 0)
                SendMessageW(Frame.Pages[Frame.Current], WM_ACTIVATE, wParam, lParam);
            break;

        case WM_COMMAND:
            switch (LOWORD(wParam))
            {
                case IDOK:
                case IDC_FRAME_NEXT:
                    FrameNext();
                    return TRUE;
                case IDC_FRAME_BACK:
                    FrameBack();
                    return TRUE;
                case IDCANCEL:
                    FrameCancel();
                    return TRUE;
            }
            break;

        case WM_DESTROY:
            if (Frame.SetupData->hBodyFont)
                DeleteObject(Frame.SetupData->hBodyFont);
            if (Frame.SetupData->hTitleFont)
                DeleteObject(Frame.SetupData->hTitleFont);
            if (Frame.SetupData->hBoldFont)
                DeleteObject(Frame.SetupData->hBoldFont);
            Frame.SetupData->hBodyFont = NULL;
            Frame.SetupData->hTitleFont = NULL;
            Frame.SetupData->hBoldFont = NULL;
            if (Frame.hWatermark)
                DeleteObject(Frame.hWatermark);
            Frame.hWatermark = NULL;
            if (Frame.hShellIcon)
                DestroyIcon(Frame.hShellIcon);
            if (Frame.hShellSmallIcon)
                DestroyIcon(Frame.hShellSmallIcon);
            Frame.hShellIcon = Frame.hShellSmallIcon = NULL;
            break;
    }

    return FALSE;
}

VOID
SetupFrameReload(
    _In_ HWND hPage)
{
    UNREFERENCED_PARAMETER(hPage);
    Frame.Restart = Frame.Current;
    EndDialog(Frame.hwnd, IDRETRY);
}

VOID
SetSetupLanguage(
    _In_ PCWSTR LocaleId)
{
    LANGID LangId = LANGIDFROMLCID(wcstoul(LocaleId, NULL, 16));

    if (LangId && SetThreadUILanguage(LangId) != LangId)
        DPRINT1("SetThreadUILanguage(%04x) failed, error %lu\n", LangId, GetLastError());
}

INT_PTR
RunSetupFrame(
    _In_ PSETUPDATA pSetupData,
    _In_reads_(PageCount) const SETUP_PAGE_INFO* PageInfo,
    _In_ INT PageCount)
{
    INT_PTR Result;

    Frame.PageInfo = PageInfo;
    Frame.PageCount = min(PageCount, SETUP_MAX_PAGES);
    Frame.Restart = -1;
    do
    {
        Result = DialogBoxParamW(pSetupData->hInstance, MAKEINTRESOURCEW(IDD_SETUPFRAME),
                                 NULL, SetupFrameProc, (LPARAM)pSetupData);
    } while (Result == IDRETRY);
    return Result;
}
