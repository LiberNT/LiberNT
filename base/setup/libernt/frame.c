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

#define NDEBUG
#include <debug.h>

typedef struct _SETUP_FRAME_ANCHOR
{
    HWND hCtrl;
    RECT Base;
    UINT Flags;
} SETUP_FRAME_ANCHOR;

#define FRAME_ANCHOR_MOVEX  0x1
#define FRAME_ANCHOR_MOVEY  0x2
#define FRAME_ANCHOR_SIZEX  0x4
#define FRAME_ANCHOR_SIZEY  0x8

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
    BOOL Dark;
    HBRUSH hDarkBrush;
    SIZE MinSize;
    SIZE BaseClient;
    SETUP_FRAME_ANCHOR Anchors[16 + SETUP_MAX_PAGES];
    INT AnchorCount;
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

typedef BOOLEAN (WINAPI *ALLOW_DARK_MODE_FOR_WINDOW)(HWND, BOOLEAN);

static BOOL CALLBACK
ApplyDarkModeChildProc(
    _In_ HWND hChild,
    _In_ LPARAM lParam)
{
    ALLOW_DARK_MODE_FOR_WINDOW AllowWin = (ALLOW_DARK_MODE_FOR_WINDOW)lParam;

    AllowWin(hChild, TRUE);
    SendMessageW(hChild, WM_THEMECHANGED, 0, 0);
    return TRUE;
}

static VOID
FrameApplyDarkModeChildren(
    _In_ HWND hwnd)
{
    HMODULE hUxTheme = GetModuleHandleW(L"uxtheme.dll");
    ALLOW_DARK_MODE_FOR_WINDOW AllowWin;

    if (!hUxTheme)
        return;
    AllowWin = (ALLOW_DARK_MODE_FOR_WINDOW)GetProcAddress(hUxTheme, MAKEINTRESOURCEA(133));
    if (AllowWin)
        EnumChildWindows(hwnd, ApplyDarkModeChildProc, (LPARAM)AllowWin);
}

static BOOL
FrameEnableUxThemeDarkMode(
    _In_ HWND hwnd)
{
    typedef int (WINAPI *SET_PREFERRED_APP_MODE)(int);
    typedef BOOLEAN (WINAPI *SHOULD_APPS_USE_DARK_MODE)(void);
    HMODULE hUxTheme = LoadLibraryW(L"uxtheme.dll");
    SET_PREFERRED_APP_MODE SetMode;
    ALLOW_DARK_MODE_FOR_WINDOW AllowWin;
    SHOULD_APPS_USE_DARK_MODE ShouldDark;
    BOOL Dark = FALSE;

    if (!hUxTheme)
        return FALSE;
    SetMode = (SET_PREFERRED_APP_MODE)GetProcAddress(hUxTheme, MAKEINTRESOURCEA(135));
    AllowWin = (ALLOW_DARK_MODE_FOR_WINDOW)GetProcAddress(hUxTheme, MAKEINTRESOURCEA(133));
    ShouldDark = (SHOULD_APPS_USE_DARK_MODE)GetProcAddress(hUxTheme, MAKEINTRESOURCEA(132));
    if (SetMode)
        SetMode(1);
    if (ShouldDark)
        Dark = (ShouldDark() != FALSE);
    if (hwnd && AllowWin)
    {
        AllowWin(hwnd, TRUE);
        EnumChildWindows(hwnd, ApplyDarkModeChildProc, (LPARAM)AllowWin);
    }
    return Dark;
}

INT_PTR
SetupFrameHandleCtlColor(
    _In_ UINT uMsg,
    _In_ WPARAM wParam)
{
    if (!Frame.Dark || !Frame.hDarkBrush)
        return 0;
    if (uMsg == WM_CTLCOLORDLG || uMsg == WM_CTLCOLORSTATIC ||
        uMsg == WM_CTLCOLOREDIT || uMsg == WM_CTLCOLORBTN)
    {
        HDC hdc = (HDC)wParam;
        SetTextColor(hdc, RGB(240, 240, 240));
        SetBkColor(hdc, RGB(32, 32, 32));
        return (INT_PTR)Frame.hDarkBrush;
    }
    return 0;
}

static LRESULT CALLBACK
DarkListHeaderSubclass(
    _In_ HWND hWnd,
    _In_ UINT uMsg,
    _In_ WPARAM wParam,
    _In_ LPARAM lParam,
    _In_ UINT_PTR uIdSubclass,
    _In_ DWORD_PTR dwRefData)
{
    UNREFERENCED_PARAMETER(dwRefData);
    if (uMsg == WM_NOTIFY)
    {
        LPNMHDR hdr = (LPNMHDR)lParam;
        if (hdr->code == NM_CUSTOMDRAW && hdr->hwndFrom == ListView_GetHeader(hWnd))
        {
            LPNMCUSTOMDRAW nmcd = (LPNMCUSTOMDRAW)lParam;
            if (nmcd->dwDrawStage == CDDS_PREPAINT)
                return CDRF_NOTIFYITEMDRAW;
            if (nmcd->dwDrawStage == CDDS_ITEMPREPAINT)
            {
                SetTextColor(nmcd->hdc, RGB(240, 240, 240));
                return CDRF_DODEFAULT;
            }
        }
    }
    else if (uMsg == WM_NCDESTROY)
    {
        RemoveWindowSubclass(hWnd, DarkListHeaderSubclass, uIdSubclass);
    }
    return DefSubclassProc(hWnd, uMsg, wParam, lParam);
}

VOID
SetupFrameApplyListTheme(
    _In_ HWND hList)
{
    if (!Frame.Dark || !hList)
        return;
    ListView_SetBkColor(hList, RGB(25, 25, 25));
    ListView_SetTextBkColor(hList, RGB(25, 25, 25));
    ListView_SetTextColor(hList, RGB(240, 240, 240));
    SetWindowSubclass(hList, DarkListHeaderSubclass, 1, 0);
}

VOID
SetupInitProcessPageLayout(
    _In_ HWND hwndDlg,
    _Out_ PPROCESS_PAGE_LAYOUT Layout)
{
    RECT rc;

    GetClientRect(hwndDlg, &rc);
    Layout->BaseSize.cx = rc.right - rc.left;
    Layout->BaseSize.cy = rc.bottom - rc.top;
    GetWindowRect(GetDlgItem(hwndDlg, IDC_ACTIVITY), &Layout->RcAct);
    MapWindowPoints(HWND_DESKTOP, hwndDlg, (LPPOINT)&Layout->RcAct, 2);
    GetWindowRect(GetDlgItem(hwndDlg, IDC_ITEM), &Layout->RcItem);
    MapWindowPoints(HWND_DESKTOP, hwndDlg, (LPPOINT)&Layout->RcItem, 2);
    GetWindowRect(GetDlgItem(hwndDlg, IDC_PROCESSPROGRESS), &Layout->RcProg);
    MapWindowPoints(HWND_DESKTOP, hwndDlg, (LPPOINT)&Layout->RcProg, 2);
    GetWindowRect(GetDlgItem(hwndDlg, IDC_PROCESS_FAILURES), &Layout->RcFail);
    MapWindowPoints(HWND_DESKTOP, hwndDlg, (LPPOINT)&Layout->RcFail, 2);
}

VOID
SetupResizeProcessPage(
    _In_ HWND hwndDlg,
    _In_ const PROCESS_PAGE_LAYOUT* Layout,
    _In_ INT Width,
    _In_ INT Height)
{
    INT dx, dy, yoff;
    HWND hAct = GetDlgItem(hwndDlg, IDC_ACTIVITY);
    HWND hItem = GetDlgItem(hwndDlg, IDC_ITEM);
    HWND hProg = GetDlgItem(hwndDlg, IDC_PROCESSPROGRESS);
    HWND hFail = GetDlgItem(hwndDlg, IDC_PROCESS_FAILURES);

    if (Layout->BaseSize.cx <= 0 || Layout->BaseSize.cy <= 0)
        return;

    dx = Width - Layout->BaseSize.cx;
    dy = Height - Layout->BaseSize.cy;
    yoff = dy / 2;
    SetWindowPos(hAct, NULL, Layout->RcAct.left, Layout->RcAct.top + yoff,
                 (Layout->RcAct.right - Layout->RcAct.left) + dx,
                 Layout->RcAct.bottom - Layout->RcAct.top,
                 SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(hProg, NULL, Layout->RcProg.left, Layout->RcProg.top + yoff,
                 (Layout->RcProg.right - Layout->RcProg.left) + dx,
                 Layout->RcProg.bottom - Layout->RcProg.top,
                 SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(hItem, NULL, Layout->RcItem.left, Layout->RcItem.top + yoff,
                 (Layout->RcItem.right - Layout->RcItem.left) + dx,
                 Layout->RcItem.bottom - Layout->RcItem.top,
                 SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(hFail, NULL, Layout->RcFail.left, Layout->RcFail.top + yoff,
                 (Layout->RcFail.right - Layout->RcFail.left) + dx,
                 (Layout->RcFail.bottom - Layout->RcFail.top) + (dy - yoff),
                 SWP_NOZORDER | SWP_NOACTIVATE);
    RedrawWindow(hAct, NULL, NULL, RDW_INVALIDATE | RDW_ERASE);
    RedrawWindow(hItem, NULL, NULL, RDW_INVALIDATE | RDW_ERASE);
}

VOID
SetupFinishProcessPage(
    _In_ HWND hwndDlg,
    _In_ BOOL Success,
    _In_ UINT ActivityId,
    _In_opt_ PCWSTR Failures,
    _In_ UINT ButtonId)
{
    HWND hProgress = GetDlgItem(hwndDlg, IDC_PROCESSPROGRESS);

    SetWindowLongPtrW(hProgress, GWL_STYLE, GetWindowLongPtrW(hProgress, GWL_STYLE) & ~PBS_MARQUEE);
    SendMessageW(hProgress, PBM_SETMARQUEE, FALSE, 0);
    SendMessageW(hProgress, PBM_SETRANGE32, 0, 100);
    SendMessageW(hProgress, PBM_SETPOS, 100, 0);
    SendMessageW(hProgress, PBM_SETSTATE, Success ? PBST_NORMAL : PBST_ERROR, 0);
    if (ActivityId)
        SetResText(GetDlgItem(hwndDlg, IDC_ACTIVITY), ActivityId);
    SetDlgItemTextW(hwndDlg, IDC_ITEM, L"");
    if (Failures && Failures[0])
    {
        SetDlgItemTextW(hwndDlg, IDC_PROCESS_FAILURES, Failures);
        ShowDlgItem(hwndDlg, IDC_ITEM, SW_HIDE);
        ShowDlgItem(hwndDlg, IDC_PROCESS_FAILURES, SW_SHOW);
    }
    else
    {
        SetDlgItemTextW(hwndDlg, IDC_PROCESS_FAILURES, L"");
        ShowDlgItem(hwndDlg, IDC_PROCESS_FAILURES, SW_HIDE);
        ShowDlgItem(hwndDlg, IDC_ITEM, SW_SHOW);
    }
    SetupFrameShowButtons(hwndDlg, FALSE, TRUE, FALSE);
    SetupFrameSetButtons(hwndDlg, FALSE, TRUE);
    SetupFrameSetButtonText(hwndDlg, IDC_FRAME_NEXT, ButtonId);
}

VOID
SetupFormatErrorText(
    _In_ DWORD Error,
    _Out_writes_(cchMessage) PWSTR Message,
    _In_ SIZE_T cchMessage,
    _Out_writes_(cchCode) PWSTR Code,
    _In_ SIZE_T cchCode)
{
    DWORD Flags = FORMAT_MESSAGE_IGNORE_INSERTS | FORMAT_MESSAGE_MAX_WIDTH_MASK;
    SIZE_T Length;

    if (cchMessage == 0 || cchCode == 0)
        return;

    Message[0] = UNICODE_NULL;
    if (!FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | Flags, NULL, Error, 0,
                        Message, (DWORD)cchMessage, NULL))
    {
        HMODULE hNtDll = GetModuleHandleW(L"ntdll.dll");

        if (!hNtDll ||
            !FormatMessageW(FORMAT_MESSAGE_FROM_HMODULE | Flags, hNtDll, Error, 0,
                            Message, (DWORD)cchMessage, NULL))
        {
            LoadStringW(GetModuleHandleW(NULL), IDS_OOBE_UNKNOWN_ERROR, Message, (INT)cchMessage);
        }
    }
    Length = wcslen(Message);
    while (Length && (Message[Length - 1] == L' ' || Message[Length - 1] == L'\r' || Message[Length - 1] == L'\n'))
        Message[--Length] = UNICODE_NULL;
    if (Error & 0x80000000)
        StringCchPrintfW(Code, cchCode, L"0x%08lx", Error);
    else
        StringCchPrintfW(Code, cchCode, L"%lu", Error);
}

VOID
SetupAppendFailureLine(
    _Inout_updates_(cchLog) PWSTR Log,
    _In_ SIZE_T cchLog,
    _In_ PCWSTR Step,
    _In_ DWORD Error)
{
    WCHAR Message[256];
    WCHAR Code[16];
    WCHAR Line[512];

    if (cchLog == 0)
        return;

    SetupFormatErrorText(Error, Message, ARRAYSIZE(Message), Code, ARRAYSIZE(Code));
    LoadPrintfW(Line, ARRAYSIZE(Line), IDS_OOBE_APP_FAILED, Step, Message, Code);
    if (Log[0])
        StringCchCatW(Log, cchLog, L"\r\n");
    StringCchCatW(Log, cchLog, Line);
}

static VOID
FrameTrackControl(
    _In_ HWND hCtrl,
    _In_ UINT Flags)
{
    RECT rc;

    if (!hCtrl || Frame.AnchorCount >= (INT)ARRAYSIZE(Frame.Anchors))
        return;
    GetWindowRect(hCtrl, &rc);
    MapWindowPoints(HWND_DESKTOP, Frame.hwnd, (LPPOINT)&rc, 2);
    Frame.Anchors[Frame.AnchorCount].hCtrl = hCtrl;
    Frame.Anchors[Frame.AnchorCount].Base = rc;
    Frame.Anchors[Frame.AnchorCount].Flags = Flags;
    Frame.AnchorCount++;
}

static VOID
FrameInitLayout(
    _In_ HWND hwnd)
{
    RECT rcWin, rcCli;
    HWND hChild;
    INT Page;

    Frame.AnchorCount = 0;
    GetWindowRect(hwnd, &rcWin);
    Frame.MinSize.cx = rcWin.right - rcWin.left;
    Frame.MinSize.cy = rcWin.bottom - rcWin.top;
    GetClientRect(hwnd, &rcCli);
    Frame.BaseClient.cx = rcCli.right - rcCli.left;
    Frame.BaseClient.cy = rcCli.bottom - rcCli.top;

    FrameTrackControl(GetDlgItem(hwnd, IDC_FRAME_TITLE), FRAME_ANCHOR_SIZEX);
    FrameTrackControl(GetDlgItem(hwnd, IDC_FRAME_SUBTITLE), FRAME_ANCHOR_SIZEX);
    FrameTrackControl(GetDlgItem(hwnd, IDC_FRAME_PAGE), FRAME_ANCHOR_SIZEX | FRAME_ANCHOR_SIZEY);
    for (hChild = GetWindow(hwnd, GW_CHILD); hChild; hChild = GetWindow(hChild, GW_HWNDNEXT))
    {
        if (GetDlgCtrlID(hChild) == -1 && (GetWindowLongPtrW(hChild, GWL_STYLE) & SS_ETCHEDHORZ) == SS_ETCHEDHORZ)
        {
            FrameTrackControl(hChild, FRAME_ANCHOR_MOVEY | FRAME_ANCHOR_SIZEX);
            break;
        }
    }
    FrameTrackControl(GetDlgItem(hwnd, IDC_FRAME_BACK), FRAME_ANCHOR_MOVEX | FRAME_ANCHOR_MOVEY);
    FrameTrackControl(GetDlgItem(hwnd, IDC_FRAME_NEXT), FRAME_ANCHOR_MOVEX | FRAME_ANCHOR_MOVEY);
    FrameTrackControl(GetDlgItem(hwnd, IDCANCEL), FRAME_ANCHOR_MOVEX | FRAME_ANCHOR_MOVEY);
    for (Page = 0; Page < Frame.PageCount; Page++)
        FrameTrackControl(Frame.Pages[Page], FRAME_ANCHOR_SIZEX | FRAME_ANCHOR_SIZEY);
}

static VOID
FrameLayout(
    _In_ INT Width,
    _In_ INT Height)
{
    HDWP hdwp;
    INT dx, dy, i;

    if (Frame.BaseClient.cx <= 0 || Frame.BaseClient.cy <= 0)
        return;
    dx = Width - Frame.BaseClient.cx;
    dy = Height - Frame.BaseClient.cy;
    hdwp = BeginDeferWindowPos(Frame.AnchorCount);
    for (i = 0; i < Frame.AnchorCount; i++)
    {
        SETUP_FRAME_ANCHOR* a = &Frame.Anchors[i];
        INT x = a->Base.left + ((a->Flags & FRAME_ANCHOR_MOVEX) ? dx : 0);
        INT y = a->Base.top + ((a->Flags & FRAME_ANCHOR_MOVEY) ? dy : 0);
        INT cx = (a->Base.right - a->Base.left) + ((a->Flags & FRAME_ANCHOR_SIZEX) ? dx : 0);
        INT cy = (a->Base.bottom - a->Base.top) + ((a->Flags & FRAME_ANCHOR_SIZEY) ? dy : 0);
        if (hdwp)
            hdwp = DeferWindowPos(hdwp, a->hCtrl, NULL, x, y, cx, cy, SWP_NOZORDER | SWP_NOACTIVATE);
        else
            SetWindowPos(a->hCtrl, NULL, x, y, cx, cy, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    if (hdwp)
        EndDeferWindowPos(hdwp);
    for (i = 0; i < Frame.AnchorCount; i++)
    {
        if ((Frame.Anchors[i].Flags & FRAME_ANCHOR_SIZEX) && !(Frame.Anchors[i].Flags & FRAME_ANCHOR_SIZEY))
            RedrawWindow(Frame.Anchors[i].hCtrl, NULL, NULL, RDW_INVALIDATE | RDW_ERASE);
    }
    InvalidateRect(Frame.hwnd, NULL, FALSE);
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
    {
        COLORREF Bg = Frame.Dark ? RGB(32, 32, 32) : GetSysColor(COLOR_3DFACE);
        RECT rcBody;

        FramePaintPanelEdge(hdc, Frame.Watermark.cx, 0, rc.right - Frame.Watermark.cx, Frame.Corner, Frame.Corner, Bg);
        FramePaintPanelEdge(hdc, Frame.Watermark.cx, Frame.Corner, Frame.Corner, rc.bottom - Frame.Corner, 0, Bg);
        rcBody.left = Frame.Watermark.cx + Frame.Corner;
        rcBody.top = Frame.Corner;
        rcBody.right = rc.right;
        rcBody.bottom = rc.bottom;
        FillRect(hdc, &rcBody, Frame.Dark && Frame.hDarkBrush ? Frame.hDarkBrush : GetSysColorBrush(COLOR_3DFACE));
    }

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
            Frame.Dark = !pSetupData->bWindowsHost;
            for (Page = 0; Page < Frame.PageCount && Frame.Dark; Page++)
                Frame.Dark = (Frame.PageInfo[Page].Flags & SETUP_PAGE_DARK) != 0;
            Frame.Dark = Frame.Dark && FrameEnableUxThemeDarkMode(hwnd);
            if (Frame.Dark)
            {
                BOOL Dark = TRUE;
                Frame.hDarkBrush = CreateSolidBrush(RGB(32, 32, 32));
                DwmSetWindowAttribute(hwnd, 20, &Dark, sizeof(Dark));
            }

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
                DwmExtendFrameIntoClientArea(hwnd, &Margins);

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
                SetWindowLongPtrW(Frame.Pages[Page], GWL_STYLE,
                                  GetWindowLongPtrW(Frame.Pages[Page], GWL_STYLE) | WS_CLIPCHILDREN);
                SetWindowPos(Frame.Pages[Page], HWND_TOP, rc.left, rc.top,
                             rc.right - rc.left, rc.bottom - rc.top, SWP_NOACTIVATE);
            }
            if (Frame.Dark)
                FrameApplyDarkModeChildren(hwnd);
            SetupApplyDialogFont(hwnd);
            FrameInitLayout(hwnd);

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

        case WM_GETMINMAXINFO:
            if (Frame.MinSize.cx > 0 && Frame.MinSize.cy > 0)
            {
                MINMAXINFO* Info = (MINMAXINFO*)lParam;
                Info->ptMinTrackSize.x = Frame.MinSize.cx;
                Info->ptMinTrackSize.y = Frame.MinSize.cy;
                return TRUE;
            }
            break;

        case WM_SIZE:
            if (wParam != SIZE_MINIMIZED)
                FrameLayout(LOWORD(lParam), HIWORD(lParam));
            return TRUE;

        case WM_ERASEBKGND:
            return TRUE;

        case WM_CTLCOLORDLG:
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORBTN:
        {
            INT_PTR Brush = SetupFrameHandleCtlColor(uMsg, wParam);
            if (Brush)
                return Brush;
            break;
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
            if (Frame.hDarkBrush)
                DeleteObject(Frame.hDarkBrush);
            Frame.hDarkBrush = NULL;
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
