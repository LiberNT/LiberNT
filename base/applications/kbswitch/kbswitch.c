/*
 * PROJECT:     ReactOS Keyboard Layout Switcher
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Switching Keyboard Layouts
 * COPYRIGHT:   Copyright Dmitry Chapyshev (dmitry@reactos.org)
 *              Copyright Colin Finck (mail@colinfinck.de)
 *              Copyright 2022-2025 Katayama Hirofumi MZ (katayama.hirofumi.mz@gmail.com)
 */
#include "kbswitch.h"
#include <libernt/inputlayout.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shlwapi_undoc.h>
#include <undocuser.h>
#include <imm.h>
#include <immdev.h>
#include <imm32_undoc.h>
#include <uxtheme.h>
#include <libernt/colorscheme.h>
#include <assert.h>
#include "imemenu.h"

#include <wine/debug.h>
WINE_DEFAULT_DEBUG_CHANNEL(internat);

/*
 * This program kbswitch is a mimic of Win2k's internat.exe.
 * However, there are some differences.
 *
 * Comparing with WinNT4 ActivateKeyboardLayout, WinXP ActivateKeyboardLayout has
 * process boundary, so we cannot activate the IME keyboard layout from the outer process.
 * It needs special care.
 *
 * We use global hook by our indicdll.dll, to watch the shell and the windows.
 *
 * It might not work correctly on Vista+ because keyboard layout change notification
 * won't be generated in Vista+.
 */

#define WM_NOTIFYICONMSG 0x8064
#define WM_PENICONMSG 0x8065

#define NOTIFY_ICON_ID_LANGUAGE 223
#define NOTIFY_ICON_ID_SYSTEM_PEN 224

#define TIMER_ID_LANG_CHANGED_DELAYED 0x10000
#define TIMER_LANG_CHANGED_DELAY 200
#define TIMER_ID_TIP_REFRESH 0x10001
#define TIMER_TIP_REFRESH_DELAY 500

#define IME_HKL_MASK 0xF000FFFF
#define IS_KOREAN_IME_HKL(hKL) ((HandleToUlong(hKL) & IME_HKL_MASK) == 0xE0000412)

#define MAX_KLS 64

typedef BOOL (APIENTRY *FN_KbSwitchSetHooks)(BOOL bDoHook);
typedef VOID (APIENTRY *FN_SetPenMenuData)(UINT nID, DWORD_PTR dwItemData); // indic!14

FN_KbSwitchSetHooks KbSwitchSetHooks = NULL;
FN_SetPenMenuData SetPenMenuData = NULL;

HINSTANCE g_hInst = NULL;
HMODULE   g_hHookDLL = NULL;
HICON     g_hTrayIcon = NULL;
BOOL      g_bTrayIconAdded = FALSE;
UINT      g_uTrayIconUpdate = 0;
HWND      g_hwndLastActive = NULL;
HWND      g_hwndLastFocus = NULL;
HWND      g_hwndIndicator = NULL;
HWINEVENTHOOK g_hFocusHook = NULL;
UINT      g_iKL = 0;
UINT      g_cKLs = 0;
HKL       g_ahKLs[MAX_KLS] = { NULL };
WORD      g_aiSysPenIcons[MAX_KLS] = { 0 };
WORD      g_anToolTipAtoms[MAX_KLS] = { 0 };
HICON     g_ahSysPenIcons[MAX_KLS] = { NULL };
BOOL      g_bSysPenNotifyAdded = FALSE;
BYTE      g_anFlags[MAX_KLS] = { 0 };
UINT      g_uTaskbarRestartMsg = 0;
UINT      g_uShellHookMessage = 0;
HWND      g_hTrayWnd = NULL;
HWND      g_hTrayNotifyWnd = NULL;

typedef struct tagTIP_INPUT_MODE
{
    DWORD dwThreadId;
    HWND hwndTip;
    HICON hIcon;
    WCHAR szTooltip[128];
} TIP_INPUT_MODE;

TIP_INPUT_MODE g_TipInputMode = { 0 };
DWORD g_dwTipRefreshThreadId = 0;

// Flags for g_anFlags
#define LAYOUTF_FAR_EAST 0x1
#define LAYOUTF_IME_ICON 0x2
#define LAYOUTF_TOOLTIP_ATOM 0x4
#define LAYOUTF_REMOVE_LEFT_DEF_MENU 0x8
#define LAYOUTF_REMOVE_RIGHT_DEF_MENU 0x10

// ImmGetOpenStatus cannot be used from different thread
static inline BOOL IsImeOpen(HWND hwndIme)
{
    return (BOOL)SendMessage(hwndIme, WM_IME_CONTROL, IMC_GETOPENSTATUS, 0);
}

// ImmGetConversionStatus cannot be used from different thread
static inline DWORD GetImeConversionMode(HWND hwndIme)
{
    return (DWORD)SendMessage(hwndIme, WM_IME_CONTROL, IMC_GETCONVERSIONMODE, 0);
}

static VOID
UpdateTrayInfo(VOID)
{
    g_hTrayWnd = FindWindow(TEXT("Shell_TrayWnd"), NULL);
    g_hTrayNotifyWnd = FindWindowEx(g_hTrayWnd, NULL, TEXT("TrayNotifyWnd"), NULL);
}


#define MAX_SPECIAL_IDS 256

SPECIAL_ID g_SpecialIds[MAX_SPECIAL_IDS];
INT g_cSpecialIds = 0;

static VOID LoadSpecialIds(VOID)
{
    TCHAR szKLID[KL_NAMELENGTH], szLayoutId[16];
    DWORD dwSize, dwIndex;
    HKEY hKey, hLayoutKey;

    g_cSpecialIds = 0;

    if (RegOpenKeyEx(HKEY_LOCAL_MACHINE,
                     TEXT("SYSTEM\\CurrentControlSet\\Control\\Keyboard Layouts"),
                     0, KEY_READ, &hKey) != ERROR_SUCCESS)
    {
        return;
    }

    for (dwIndex = 0; dwIndex < 1000; ++dwIndex)
    {
        dwSize = _countof(szKLID);
        if (RegEnumKeyEx(hKey, dwIndex, szKLID, &dwSize, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;

        if (RegOpenKeyEx(hKey, szKLID, 0, KEY_READ, &hLayoutKey) != ERROR_SUCCESS)
            continue;

        dwSize = sizeof(szLayoutId);
        if (RegQueryValueEx(hLayoutKey, TEXT("Layout Id"), NULL, NULL,
                            (LPBYTE)szLayoutId, &dwSize) == ERROR_SUCCESS)
        {
            DWORD dwKLID = _tcstoul(szKLID, NULL, 16);
            WORD wLangId = LOWORD(dwKLID), wLayoutId = LOWORD(_tcstoul(szLayoutId, NULL, 16));
            HKL hKL = (HKL)(LONG_PTR)(SPECIAL_MASK | MAKELONG(wLangId, wLayoutId));

            /* Add a special ID */
            g_SpecialIds[g_cSpecialIds].dwLayoutId = wLayoutId;
            g_SpecialIds[g_cSpecialIds].hKL = hKL;
            StringCchCopy(g_SpecialIds[g_cSpecialIds].szKLID,
                          _countof(g_SpecialIds[g_cSpecialIds].szKLID), szKLID);
            ++g_cSpecialIds;
        }

        RegCloseKey(hLayoutKey);

        if (g_cSpecialIds >= _countof(g_SpecialIds))
        {
            ERR("g_SpecialIds is full!");
            break;
        }
    }

    RegCloseKey(hKey);
}

static VOID
GetKLIDFromHKL(HKL hKL, LPTSTR szKLID, SIZE_T KLIDLength)
{
    GetKLIDFromHKLAndIds(hKL, g_SpecialIds, g_cSpecialIds, szKLID, KLIDLength);
}

static HWND
GetTargetWindow(HWND hwndFore OPTIONAL)
{
    HWND hwndTarget = (hwndFore ? hwndFore : GetForegroundWindow());
    if (!hwndTarget ||
        IsWndClassName(hwndTarget, INDICATOR_CLASS) ||
        IsWndClassName(hwndTarget, TEXT("Shell_TrayWnd")))
    {
        hwndTarget = g_hwndLastActive;
    }
    return hwndTarget;
}

static HWND
GetInputWindow(HWND hwndFore OPTIONAL)
{
    HWND hwndTarget = GetTargetWindow(hwndFore);
    GUITHREADINFO info = { sizeof(info) };

    if (hwndTarget && hwndTarget == g_hwndLastActive && GetAncestor(g_hwndLastFocus, GA_ROOT) == hwndTarget)
        return g_hwndLastFocus;
    if (GetGUIThreadInfo(GetWindowThreadProcessId(hwndTarget, NULL), &info) && info.hwndFocus &&
        GetAncestor(info.hwndFocus, GA_ROOT) == hwndTarget)
    {
        return info.hwndFocus;
    }
    return hwndTarget;
}

static HKL GetActiveKL(VOID)
{
    /* FIXME: Get correct console window's HKL when console window */
    HWND hwndTarget = GetInputWindow(NULL);
    TRACE("hwndTarget: %p\n", hwndTarget);
    DWORD dwTID = GetWindowThreadProcessId(hwndTarget, NULL);
    return GetKeyboardLayout(dwTID);
}

static VOID
DeletePenIcon(HWND hwnd, UINT iKL)
{
    UNREFERENCED_PARAMETER(hwnd);

    if (g_ahSysPenIcons[iKL])
    {
        DestroyIcon(g_ahSysPenIcons[iKL]);
        g_ahSysPenIcons[iKL] = NULL;
    }
}

static VOID
DestroyPenIcons(VOID)
{
    INT iKL;
    for (iKL = 0; iKL < g_cKLs; ++iKL)
    {
        if (g_ahSysPenIcons[iKL])
        {
            DestroyIcon(g_ahSysPenIcons[iKL]);
            g_ahSysPenIcons[iKL] = NULL;
        }
    }
}

static UINT
GetLayoutIndexFromHKL(HKL hKL)
{
    for (UINT iKL = 0; iKL < g_cKLs; ++iKL)
    {
        if (g_ahKLs[iKL] == hKL)
            return iKL;
    }
    return 0;
}

static VOID UpdateLayoutList(HKL hKL OPTIONAL)
{
    if (!hKL)
        hKL = GetActiveKL();

    HICON ahSysPenIcons[MAX_KLS];
    WORD aiSysPenIcons[MAX_KLS];
    BYTE anFlags[MAX_KLS];
    ZeroMemory(ahSysPenIcons, sizeof(ahSysPenIcons));
    FillMemory(aiSysPenIcons, sizeof(aiSysPenIcons), 0xFF);
    ZeroMemory(anFlags, sizeof(anFlags));

    HKL ahKLs[MAX_KLS];
    UINT iKL, nKLs = GetKeyboardLayoutList(_countof(ahKLs), ahKLs);

    /* Reuse old icons and flags */
    for (iKL = 0; iKL < nKLs; ++iKL)
    {
        LANGID wLangID = LOWORD(ahKLs[iKL]);
        switch (wLangID)
        {
            case LANGID_CHINESE_SIMPLIFIED:
            case LANGID_CHINESE_TRADITIONAL:
            case LANGID_JAPANESE:
            case LANGID_KOREAN:
                anFlags[iKL] |= LAYOUTF_FAR_EAST;
                break;
            default:
                anFlags[iKL] &= ~LAYOUTF_FAR_EAST;
                break;
        }

        UINT iKL2;
        for (iKL2 = 0; iKL2 < g_cKLs; ++iKL2)
        {
            if (ahKLs[iKL] == g_ahKLs[iKL2])
            {
                ahSysPenIcons[iKL] = g_ahSysPenIcons[iKL2];
                aiSysPenIcons[iKL] = g_aiSysPenIcons[iKL2];
                anFlags[iKL] = g_anFlags[iKL2];

                g_ahSysPenIcons[iKL2] = NULL;
                break;
            }
        }
    }

    DestroyPenIcons();

    g_cKLs = nKLs;

    C_ASSERT(sizeof(g_ahKLs) == sizeof(ahKLs));
    CopyMemory(g_ahKLs, ahKLs, sizeof(g_ahKLs));

    C_ASSERT(sizeof(g_ahSysPenIcons) == sizeof(ahSysPenIcons));
    CopyMemory(g_ahSysPenIcons, ahSysPenIcons, sizeof(g_ahSysPenIcons));

    C_ASSERT(sizeof(g_anFlags) == sizeof(anFlags));
    CopyMemory(g_anFlags, anFlags, sizeof(g_anFlags));

    g_iKL = GetLayoutIndexFromHKL(hKL);
}

static HKL GetHKLFromLayoutNum(UINT iKL)
{
    return (iKL < g_cKLs) ? g_ahKLs[iKL] : GetActiveKL();
}

static VOID
GetKLIDFromLayoutNum(UINT iKL, LPTSTR szKLID, SIZE_T KLIDLength)
{
    GetKLIDFromHKL(GetHKLFromLayoutNum(iKL), szKLID, KLIDLength);
}

static BOOL
GetSystemLibraryPath(LPTSTR szPath, SIZE_T cchPath, LPCTSTR FileName)
{
    if (!GetSystemDirectory(szPath, cchPath))
        return FALSE;

    StringCchCat(szPath, cchPath, TEXT("\\"));
    StringCchCat(szPath, cchPath, FileName);
    return TRUE;
}

static BOOL
GetLayoutName(UINT iKL, LPTSTR szName, SIZE_T NameLength)
{
    HKEY hKey;
    HRESULT hr;
    DWORD dwBufLen;
    TCHAR szBuf[MAX_PATH], szKLID[CCH_LAYOUT_ID + 1];

    GetKLIDFromLayoutNum(iKL, szKLID, _countof(szKLID));

    StringCchPrintf(szBuf, _countof(szBuf),
                    _T("SYSTEM\\CurrentControlSet\\Control\\Keyboard Layouts\\%s"), szKLID);

    if (RegOpenKeyEx(HKEY_LOCAL_MACHINE, szBuf, 0, KEY_READ, &hKey) != ERROR_SUCCESS)
        return FALSE;

    /* Use "Layout Display Name" value as an entry name if possible */
    hr = SHLoadRegUIString(hKey, _T("Layout Display Name"), szName, NameLength);
    if (SUCCEEDED(hr))
    {
        RegCloseKey(hKey);
        return TRUE;
    }

    /* Otherwise, use "Layout Text" value as an entry name */
    dwBufLen = NameLength * sizeof(TCHAR);
    if (RegQueryValueEx(hKey, _T("Layout Text"), NULL, NULL,
                        (LPBYTE)szName, &dwBufLen) == ERROR_SUCCESS)
    {
        RegCloseKey(hKey);
        return TRUE;
    }

    RegCloseKey(hKey);
    return FALSE;
}

static BOOL GetImeFile(LPTSTR szImeFile, SIZE_T cchImeFile, LPCTSTR szKLID)
{
    HKEY hKey;
    DWORD dwBufLen;
    TCHAR szBuf[MAX_PATH];

    szImeFile[0] = UNICODE_NULL;

    if (_tcslen(szKLID) != CCH_LAYOUT_ID)
        return FALSE; /* Invalid LCID */

    if (szKLID[0] != TEXT('E') && szKLID[0] != TEXT('e'))
        return FALSE; /* Not an IME HKL */

    StringCchPrintf(szBuf, _countof(szBuf),
                    _T("SYSTEM\\CurrentControlSet\\Control\\Keyboard Layouts\\%s"), szKLID);

    if (RegOpenKeyEx(HKEY_LOCAL_MACHINE, szBuf, 0, KEY_QUERY_VALUE, &hKey) != ERROR_SUCCESS)
        return FALSE;

    dwBufLen = cchImeFile * sizeof(TCHAR);
    if (RegQueryValueEx(hKey, _T("IME File"), NULL, NULL,
                        (LPBYTE)szImeFile, &dwBufLen) != ERROR_SUCCESS)
    {
        szImeFile[0] = UNICODE_NULL;
    }

    RegCloseKey(hKey);

    return (szImeFile[0] != UNICODE_NULL);
}

typedef struct tagLOAD_ICON
{
    INT nIconIndex;
    INT cxIcon, cyIcon;
    INT iIcon;
    HICON hIcon;
} LOAD_ICON, *PLOAD_ICON;

static BOOL CALLBACK
EnumResNameProc(
    HMODULE hModule,
    LPCTSTR lpszType,
    LPTSTR lpszName,
    LPARAM lParam)
{
    UNREFERENCED_PARAMETER(lpszType);

    PLOAD_ICON pLoadIcon = (PLOAD_ICON)lParam;
    if (pLoadIcon->iIcon == pLoadIcon->nIconIndex)
    {
        pLoadIcon->hIcon = (HICON)LoadImage(hModule, lpszName, IMAGE_ICON,
                                            pLoadIcon->cxIcon, pLoadIcon->cyIcon,
                                            LR_DEFAULTCOLOR);
        if (pLoadIcon->hIcon)
            return FALSE; /* Stop enumeration */
    }

    ++pLoadIcon->iIcon;
    return TRUE;
}

static HICON
FakeExtractIcon(PCTSTR pszImeFile, INT nIconIndex)
{
    HMODULE hImeDLL = LoadLibraryEx(pszImeFile, NULL, LOAD_LIBRARY_AS_DATAFILE);
    if (!hImeDLL)
        return NULL;

    LOAD_ICON LoadIcon =
    {
        nIconIndex, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CXSMICON)
    };
    EnumResourceNames(hImeDLL, RT_GROUP_ICON, EnumResNameProc, (LPARAM)&LoadIcon);

    FreeLibrary(hImeDLL);

    return LoadIcon.hIcon;
}

static HBITMAP BitmapFromIcon(HICON hIcon)
{
    HDC hdcScreen = GetDC(NULL);
    HDC hdc = CreateCompatibleDC(hdcScreen);
    INT cxIcon = GetSystemMetrics(SM_CXSMICON);
    INT cyIcon = GetSystemMetrics(SM_CYSMICON);
    HBITMAP hbm = CreateCompatibleBitmap(hdcScreen, cxIcon, cyIcon);
    HGDIOBJ hbmOld;

    if (hbm != NULL)
    {
        hbmOld = SelectObject(hdc, hbm);
        DrawIconEx(hdc, 0, 0, hIcon, cxIcon, cyIcon, 0, GetSysColorBrush(COLOR_MENU), DI_NORMAL);
        SelectObject(hdc, hbmOld);
    }

    DeleteDC(hdc);
    ReleaseDC(NULL, hdcScreen);
    return hbm;
}

static DWORD
GetImeStatus(HWND hwndTarget)
{
    HWND hwndIme = ImmGetDefaultIMEWnd(hwndTarget);
    if (!hwndIme)
        return IME_STATUS_IME_CLOSED;

    HIMC hIMC = (HIMC)SendMessage(hwndIme, WM_IME_SYSTEM, IMS_GETCONTEXT, (LPARAM)hwndTarget);
    if (!hIMC)
        return IME_STATUS_NO_IME;

    DWORD dwImeStatus = (IsImeOpen(hwndIme) ? IME_STATUS_IME_OPEN : IME_STATUS_IME_CLOSED);
    if (GetACP() == 949) // Korean
    {
        DWORD dwConversion = GetImeConversionMode(hwndIme);
        if (dwConversion & IME_CMODE_NATIVE)
            dwImeStatus |= IME_STATUS_IME_NATIVE;

        if (dwConversion & IME_CMODE_FULLSHAPE)
            dwImeStatus |= IME_STATUS_IME_FULLSHAPE;
    }

    return dwImeStatus;
}

static HICON
LoadDefaultPenIcon(PCWSTR szImeFile, HKL hKL)
{
    HWND hwndTarget = GetInputWindow(g_hwndLastActive);
    DWORD dwImeStatus = GetImeStatus(hwndTarget);

    INT nIconID = -1;
    if (IS_KOREAN_IME_HKL(hKL)) // Korean IME?
    {
        if (dwImeStatus != IME_STATUS_NO_IME)
        {
            if (dwImeStatus & IME_STATUS_IME_CLOSED)
            {
                nIconID = IDI_KOREAN_A_HALF;
            }
            else
            {
                if (dwImeStatus & IME_STATUS_IME_FULLSHAPE)
                {
                    if (dwImeStatus & IME_STATUS_IME_NATIVE)
                        nIconID = IDI_KOREAN_JR_FULL;
                    else
                        nIconID = IDI_KOREAN_A_FULL;
                }
                else
                {
                    if (dwImeStatus & IME_STATUS_IME_NATIVE)
                        nIconID = IDI_KOREAN_JR_HALF;
                    else
                        nIconID = IDI_KOREAN_A_HALF;
                }
            }
        }
    }
    else
    {
        if (dwImeStatus & IME_STATUS_IME_CLOSED)
            nIconID = IDI_IME_CLOSED;
        else if (dwImeStatus & IME_STATUS_IME_OPEN)
            nIconID = IDI_IME_OPEN;
        else
            nIconID = IDI_IME_DISABLED;
    }

    if (nIconID < 0)
        return NULL;

    return LoadIcon(g_hHookDLL, MAKEINTRESOURCE(nIconID));
}

static DWORD
GetLastActiveThreadId(VOID)
{
    return GetWindowThreadProcessId(GetInputWindow(g_hwndLastActive), NULL);
}

static BOOL
HasTipInputMode(VOID)
{
    return g_TipInputMode.hIcon && g_TipInputMode.dwThreadId == GetLastActiveThreadId() &&
           GetWindowThreadProcessId(g_TipInputMode.hwndTip, NULL) == g_TipInputMode.dwThreadId;
}

static VOID
ClearTipInputMode(VOID)
{
    if (g_TipInputMode.hIcon)
        DestroyIcon(g_TipInputMode.hIcon);
    ZeroMemory(&g_TipInputMode, sizeof(g_TipInputMode));
}

static VOID
EndTipRefresh(HWND hwnd)
{
    KillTimer(hwnd, TIMER_ID_TIP_REFRESH);
    g_dwTipRefreshThreadId = 0;
}

static VOID
RequestTipInputMode(HWND hwnd, DWORD dwThreadId)
{
    HWND hwndTip = NULL;
    EndTipRefresh(hwnd);
    while ((hwndTip = FindWindowExW(HWND_MESSAGE, hwndTip, INPUTINDICATOR_TIP_WNDCLASS, NULL)) != NULL)
    {
        if (GetWindowThreadProcessId(hwndTip, NULL) == dwThreadId &&
            PostMessageW(hwndTip, WM_INPUTINDICATOR_REFRESH, 0, 0))
        {
            g_dwTipRefreshThreadId = dwThreadId;
            SetTimer(hwnd, TIMER_ID_TIP_REFRESH, TIMER_TIP_REFRESH_DELAY, NULL);
            break;
        }
    }
}

static VOID
DeletePenNotifyIcon(HWND hwnd)
{
    if (!g_bSysPenNotifyAdded)
        return;

    NOTIFYICONDATA nid = { sizeof(nid), hwnd, NOTIFY_ICON_ID_SYSTEM_PEN };
    if (!Shell_NotifyIcon(NIM_DELETE, &nid))
        ERR("Shell_NotifyIcon(NIM_DELETE) failed\n");
    else
        g_bSysPenNotifyAdded = FALSE;
}

static VOID
UpdatePenIcon(HWND hwnd, UINT iKL)
{
    if (!HasTipInputMode() && g_dwTipRefreshThreadId && g_dwTipRefreshThreadId == GetLastActiveThreadId())
        return;

    DeletePenIcon(hwnd, iKL);

    if (HasTipInputMode())
    {
        NOTIFYICONDATA nid = { sizeof(nid), hwnd, NOTIFY_ICON_ID_SYSTEM_PEN };
        g_ahSysPenIcons[iKL] = CopyIcon(g_TipInputMode.hIcon);
        nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
        nid.uCallbackMessage = WM_PENICONMSG;
        nid.hIcon = g_ahSysPenIcons[iKL];
        StringCchCopy(nid.szTip, _countof(nid.szTip), g_TipInputMode.szTooltip);
        if (!Shell_NotifyIcon((g_bSysPenNotifyAdded ? NIM_MODIFY : NIM_ADD), &nid))
            ERR("Shell_NotifyIcon failed\n");
        else
            g_bSysPenNotifyAdded = TRUE;
        return;
    }

    // Not Far-East?
    if (!(g_anFlags[iKL] & LAYOUTF_FAR_EAST))
    {
        DeletePenNotifyIcon(hwnd);
        return;
    }

    // Get IME file
    TCHAR szKLID[CCH_LAYOUT_ID + 1], szImeFile[MAX_PATH];
    GetKLIDFromHKL(g_ahKLs[iKL], szKLID, _countof(szKLID));
    if (!GetImeFile(szImeFile, _countof(szImeFile), szKLID))
    {
        DeletePenNotifyIcon(hwnd);
        return;
    }

    // Load pen icon
    assert(!g_ahSysPenIcons[iKL]);
    if (g_anFlags[iKL] & LAYOUTF_IME_ICON)
        g_ahSysPenIcons[iKL] = FakeExtractIcon(szImeFile, g_aiSysPenIcons[iKL]);
    if (!g_ahSysPenIcons[iKL])
        g_ahSysPenIcons[iKL] = LoadDefaultPenIcon(szImeFile, g_ahKLs[iKL]);
    if (!g_ahSysPenIcons[iKL])
    {
        DeletePenNotifyIcon(hwnd);
        return;
    }

    // Add pen icon
    NOTIFYICONDATA nid = { sizeof(nid), hwnd, NOTIFY_ICON_ID_SYSTEM_PEN };
    nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    nid.uCallbackMessage = WM_PENICONMSG;
    nid.hIcon = g_ahSysPenIcons[iKL];

    if (g_anToolTipAtoms[iKL])
        GlobalGetAtomName(g_anToolTipAtoms[iKL], nid.szTip, _countof(nid.szTip));
    else
        ImmGetDescription(g_ahKLs[iKL], nid.szTip, _countof(nid.szTip));

    if (!Shell_NotifyIcon((g_bSysPenNotifyAdded ? NIM_MODIFY : NIM_ADD), &nid))
        ERR("Shell_NotifyIcon failed\n");
    else
        g_bSysPenNotifyAdded = TRUE;
}

static HICON
CreateModernTextIcon(LPCTSTR pszText, INT cxIcon, INT cyIcon)
{
    BITMAPINFO bmi;
    PULONG pBits = NULL;
    HDC hdcScreen, hdc;
    HBITMAP hbmColor, hbmMask;
    HGDIOBJ hbmOld, hFontOld;
    HFONT hFont;
    RECT rect;
    ICONINFO IconInfo;
    HICON hIcon;
    HWND hwndPanel;
    BOOL bLight;
    COLORREF crInk;
    ULONG rInk, gInk, bInk;
    INT i, cPixels = cxIcon * cyIcon;

    if (cxIcon <= 0 || cyIcon <= 0)
        return NULL;

    hdcScreen = GetDC(NULL);
    hdc = CreateCompatibleDC(hdcScreen);
    ZeroMemory(&bmi, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(bmi.bmiHeader);
    bmi.bmiHeader.biWidth = cxIcon;
    bmi.bmiHeader.biHeight = -cyIcon;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    hbmColor = CreateDIBSection(hdcScreen, &bmi, DIB_RGB_COLORS, (PVOID *)&pBits, NULL, 0);
    ReleaseDC(NULL, hdcScreen);
    hbmMask = CreateBitmap(cxIcon, cyIcon, 1, 1, NULL);

    if (!hdc || !hbmColor || !pBits || !hbmMask)
    {
        if (hbmMask)
            DeleteObject(hbmMask);
        if (hbmColor)
            DeleteObject(hbmColor);
        if (hdc)
            DeleteDC(hdc);
        return NULL;
    }

    ZeroMemory(pBits, (SIZE_T)cPixels * sizeof(ULONG));
    hFont = CreateFontW(-MulDiv(cyIcon, 11, 16), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                        ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    if (!hFont)
        hFont = (HFONT)GetStockObject(DEFAULT_GUI_FONT);

    SetRect(&rect, 0, 0, cxIcon, cyIcon);
    hbmOld = SelectObject(hdc, hbmColor);
    hFontOld = SelectObject(hdc, hFont);
    SetTextColor(hdc, RGB(255, 255, 255));
    SetBkMode(hdc, TRANSPARENT);
    DrawText(hdc, pszText, -1, &rect, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
    SelectObject(hdc, hFontOld);
    GdiFlush();

    hwndPanel = FindWindowW(L"PlasmaTrayPanel", NULL);
    bLight = !(hwndPanel && !GetPropW(hwndPanel, L"LiberNT.Shell.TrayPanelSolid")) &&
             (DwmSettingsReadColorScheme() == DWM_COLOR_SCHEME_LIGHT);
    crInk = bLight ? RGB(25, 25, 25) : RGB(255, 255, 255);
    rInk = GetRValue(crInk);
    gInk = GetGValue(crInk);
    bInk = GetBValue(crInk);

    for (i = 0; i < cPixels; ++i)
    {
        ULONG px = pBits[i];
        ULONG a = max((px >> 16) & 0xFF, max((px >> 8) & 0xFF, px & 0xFF));
        pBits[i] = a ? ((a << 24) | (rInk << 16) | (gInk << 8) | bInk) : 0;
    }

    SelectObject(hdc, hbmMask);
    PatBlt(hdc, 0, 0, cxIcon, cyIcon, BLACKNESS);
    SelectObject(hdc, hbmOld);

    ZeroMemory(&IconInfo, sizeof(IconInfo));
    IconInfo.fIcon = TRUE;
    IconInfo.hbmColor = hbmColor;
    IconInfo.hbmMask = hbmMask;
    hIcon = CreateIconIndirect(&IconInfo);

    if (hFont && hFont != GetStockObject(DEFAULT_GUI_FONT))
        DeleteObject(hFont);
    DeleteObject(hbmMask);
    DeleteObject(hbmColor);
    DeleteDC(hdc);
    return hIcon;
}

static HICON
CreateTrayIcon(LPTSTR szKLID, LPCTSTR szImeFile OPTIONAL, LANGID wLangID)
{
    TCHAR szBuf[4];
    HDC hdcScreen, hdc;
    HBITMAP hbmColor, hbmMono, hBmpOld;
    HFONT hFont, hFontOld;
    LOGFONT lf;
    RECT rect;
    ICONINFO IconInfo;
    HICON hIcon;
    INT cxIcon = GetSystemMetrics(SM_CXSMICON);
    INT cyIcon = GetSystemMetrics(SM_CYSMICON);
    TCHAR szPath[MAX_PATH];

    if (szImeFile && szImeFile[0])
    {
        if (GetSystemLibraryPath(szPath, _countof(szPath), szImeFile))
            return FakeExtractIcon(szPath, 0);
    }

    if (!wLangID && szKLID)
        wLangID = LANGIDFROMLCID(_tcstoul(szKLID, NULL, 16));
    GetLanguageIndicatorAbbrev(wLangID, szBuf, _countof(szBuf));

    if (IsThemeActive())
        return CreateModernTextIcon(szBuf, cxIcon, cyIcon);

    /* Create hdc, hbmColor and hbmMono */
    hdcScreen = GetDC(NULL);
    hdc = CreateCompatibleDC(hdcScreen);
    hbmColor = CreateCompatibleBitmap(hdcScreen, cxIcon, cyIcon);
    ReleaseDC(NULL, hdcScreen);
    hbmMono = CreateBitmap(cxIcon, cyIcon, 1, 1, NULL);

    /* Checking NULL */
    if (!hdc || !hbmColor || !hbmMono)
    {
        if (hbmMono)
            DeleteObject(hbmMono);
        if (hbmColor)
            DeleteObject(hbmColor);
        if (hdc)
            DeleteDC(hdc);
        return NULL;
    }

    /* Create a font */
    hFont = NULL;
    if (SystemParametersInfo(SPI_GETICONTITLELOGFONT, sizeof(lf), &lf, 0))
    {
        /* Override the current size with something manageable */
        lf.lfHeight = -11;
        lf.lfWidth = 0;
        hFont = CreateFontIndirect(&lf);
    }
    if (!hFont)
        hFont = (HFONT)GetStockObject(DEFAULT_GUI_FONT);

    SetRect(&rect, 0, 0, cxIcon, cyIcon);

    /* Draw hbmColor */
    hBmpOld = SelectObject(hdc, hbmColor);
    SetDCBrushColor(hdc, GetSysColor(COLOR_HIGHLIGHT));
    FillRect(hdc, &rect, (HBRUSH)GetStockObject(DC_BRUSH));
    hFontOld = SelectObject(hdc, hFont);
    SetTextColor(hdc, GetSysColor(COLOR_HIGHLIGHTTEXT));
    SetBkMode(hdc, TRANSPARENT);
    DrawText(hdc, szBuf, 2, &rect, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
    SelectObject(hdc, hFontOld);

    /* Fill hbmMono with black */
    SelectObject(hdc, hbmMono);
    PatBlt(hdc, 0, 0, cxIcon, cyIcon, BLACKNESS);
    SelectObject(hdc, hBmpOld);

    /* Create an icon from hbmColor and hbmMono */
    IconInfo.fIcon = TRUE;
    IconInfo.xHotspot = IconInfo.yHotspot = 0;
    IconInfo.hbmColor = hbmColor;
    IconInfo.hbmMask = hbmMono;
    hIcon = CreateIconIndirect(&IconInfo);

    /* Clean up */
    DeleteObject(hFont);
    DeleteObject(hbmMono);
    DeleteObject(hbmColor);
    DeleteDC(hdc);

    return hIcon;
}

static VOID SyncLanguageTrayIcon(HWND hwnd, HKL hKL OPTIONAL);

static VOID
AddTrayIcon(HWND hwnd)
{
    SyncLanguageTrayIcon(hwnd, NULL);
}

static VOID
DeleteTrayIcon(HWND hwnd)
{
    if (g_bTrayIconAdded)
    {
        NOTIFYICONDATA tnid = { sizeof(tnid), hwnd, NOTIFY_ICON_ID_LANGUAGE };
        g_bTrayIconAdded = FALSE;
        ++g_uTrayIconUpdate;
        if (!Shell_NotifyIcon(NIM_DELETE, &tnid))
            ERR("Shell_NotifyIcon(NIM_DELETE) failed\n");
    }

    if (g_hTrayIcon)
    {
        DestroyIcon(g_hTrayIcon);
        g_hTrayIcon = NULL;
    }
}

static BOOL CALLBACK
EnumWindowsProc(HWND hwnd, LPARAM lParam)
{
    PostMessage(hwnd, WM_INPUTLANGCHANGEREQUEST, INPUTLANGCHANGE_SYSCHARSET, lParam);
    return TRUE;
}

static VOID
ActivateLayout(HWND hwnd, UINT iKL, HWND hwndTarget OPTIONAL, BOOL bNoActivate)
{
    HKL hKl;

    if (iKL >= g_cKLs) /* Invalid */
        return;

    hKl = g_ahKLs[iKL];
    g_iKL = iKL;
    SyncLanguageTrayIcon(hwnd, hKl);

    if (hwndTarget && !bNoActivate)
        SetForegroundWindow(hwndTarget);

    ActivateKeyboardLayout(hKl, KLF_SETFORPROCESS);

    /* Post WM_INPUTLANGCHANGEREQUEST */
    if (hwndTarget)
    {
        PostMessage(hwndTarget, WM_INPUTLANGCHANGEREQUEST,
                    INPUTLANGCHANGE_SYSCHARSET, (LPARAM)hKl);
    }
    else
    {
        EnumWindows(EnumWindowsProc, (LPARAM) hKl);
    }
}

typedef UINT (WINAPI *FN_EnumEnabledLayoutOrTip)(LPCWSTR, LPCWSTR, LPCWSTR, KBSWITCH_PROFILE *, UINT);
typedef BOOL (WINAPI *FN_SetDefaultLayoutOrTip)(LPCWSTR, DWORD);

static KBSWITCH_PROFILE g_MenuProfiles[MAX_KLS];
static UINT g_cMenuProfiles = 0;

static FARPROC
GetInputDllProc(LPCSTR pszName)
{
    static HMODULE s_hInput;

    if (!s_hInput)
        s_hInput = LoadLibraryW(L"input.dll");
    return s_hInput ? GetProcAddress(s_hInput, pszName) : NULL;
}

static UINT
RefreshMenuProfiles(BOOL *pbHasEnum OPTIONAL)
{
    KBSWITCH_PROFILE rawProfiles[MAX_KLS];
    FN_EnumEnabledLayoutOrTip pEnum = (FN_EnumEnabledLayoutOrTip)GetInputDllProc("EnumEnabledLayoutOrTip");
    UINT cRaw;

    if (pbHasEnum)
        *pbHasEnum = (pEnum != NULL);
    if (!pEnum)
    {
        g_cMenuProfiles = 0;
        return 0;
    }

    cRaw = pEnum(NULL, NULL, NULL, rawProfiles, _countof(rawProfiles));
    if (cRaw > _countof(rawProfiles))
        cRaw = _countof(rawProfiles);
    g_cMenuProfiles = FilterEnabledProfiles(rawProfiles, cRaw, g_MenuProfiles, _countof(g_MenuProfiles));
    return g_cMenuProfiles;
}

static HICON
LoadTipProfileIcon(const KBSWITCH_PROFILE *pItem)
{
    WCHAR szKey[200], szClsid[40], szProf[40], szRawPath[MAX_PATH] = L"", szPath[MAX_PATH] = L"";
    DWORD cbPath = sizeof(szRawPath), dwIndex = 0, cbIndex = sizeof(dwIndex);
    HICON hIcon = NULL;
    HKEY hKey;

    if (!pItem || pItem->dwProfileType != 1 || wcslen(pItem->szId) < 81 || pItem->szId[4] != L':')
        return NULL;

    StringCchCopyNW(szClsid, _countof(szClsid), pItem->szId + 5, 38);
    StringCchCopyNW(szProf, _countof(szProf), pItem->szId + 43, 38);
    StringCchPrintfW(szKey, _countof(szKey),
                     L"SOFTWARE\\Microsoft\\CTF\\TIP\\%s\\LanguageProfile\\0x%08x\\%s",
                     szClsid, (UINT)pItem->langid, szProf);
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, szKey, 0, KEY_QUERY_VALUE | KEY_WOW64_64KEY, &hKey) != ERROR_SUCCESS)
        return NULL;

    if (RegGetValueW(hKey, NULL, L"IconFile", RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND,
                     NULL, szRawPath, &cbPath) != ERROR_SUCCESS || !szRawPath[0])
    {
        RegCloseKey(hKey);
        return NULL;
    }
    RegGetValueW(hKey, NULL, L"IconIndex", RRF_RT_REG_DWORD, NULL, &dwIndex, &cbIndex);
    RegCloseKey(hKey);

    if (!ExpandEnvironmentStringsW(szRawPath, szPath, _countof(szPath)) || !szPath[0])
        StringCchCopyW(szPath, _countof(szPath), szRawPath);
    if (!wcschr(szPath, L'\\') && !wcschr(szPath, L'/') && GetFileAttributesW(szPath) == INVALID_FILE_ATTRIBUTES)
    {
        WCHAR szSysPath[MAX_PATH];
        if (GetSystemLibraryPath(szSysPath, _countof(szSysPath), szPath))
            StringCchCopyW(szPath, _countof(szPath), szSysPath);
    }

    if (ExtractIconExW(szPath, (INT)dwIndex, NULL, &hIcon, 1) == 0 || hIcon == (HICON)1)
        return NULL;
    return hIcon;
}

static BOOL
GetMenuProfileName(const KBSWITCH_PROFILE *pItem, LPTSTR pszOut, UINT cchOut)
{
    WCHAR szLang[96] = L"", szDetail[96] = L"", szKey[200], szClsid[40], szProf[40];
    HKEY hKey;
    DWORD cbLoaded = 0, cbDetail = sizeof(szDetail);

    LANGID displayLang = pItem->langid;

    if (displayLang == 0x081a)
        displayLang = 0x241a;
    else if (displayLang == 0x0c1a)
        displayLang = 0x281a;

    GetLocaleInfoW(MAKELCID(displayLang, SORT_DEFAULT), LOCALE_SLANGUAGE, szLang, _countof(szLang));
    if (pItem->dwProfileType == 1 && wcslen(pItem->szId) >= 81 && pItem->szId[4] == L':')
    {
        StringCchCopyNW(szClsid, _countof(szClsid), pItem->szId + 5, 38);
        StringCchCopyNW(szProf, _countof(szProf), pItem->szId + 43, 38);
        StringCchPrintfW(szKey, _countof(szKey),
                         L"SOFTWARE\\Microsoft\\CTF\\TIP\\%s\\LanguageProfile\\0x%08x\\%s",
                         szClsid, (UINT)pItem->langid, szProf);
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, szKey, 0, KEY_QUERY_VALUE | KEY_WOW64_64KEY, &hKey) == ERROR_SUCCESS)
        {
            if (RegLoadMUIStringW(hKey, L"Display Description", szDetail, sizeof(szDetail), &cbLoaded, 0, NULL) != ERROR_SUCCESS)
                RegGetValueW(hKey, NULL, L"Description", RRF_RT_REG_SZ, NULL, szDetail, &cbDetail);
            RegCloseKey(hKey);
        }
    }
    else
    {
        LPCWSTR pszColon = wcschr(pItem->szId, L':');
        DWORD dwKlid = pItem->dwSubstituteLayout ? pItem->dwSubstituteLayout
                                                 : wcstoul(pszColon ? pszColon + 1 : pItem->szId, NULL, 16);
        StringCchPrintfW(szKey, _countof(szKey),
                         L"SYSTEM\\CurrentControlSet\\Control\\Keyboard Layouts\\%08lX", dwKlid);
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, szKey, 0, KEY_QUERY_VALUE, &hKey) == ERROR_SUCCESS)
        {
            if (RegLoadMUIStringW(hKey, L"Layout Display Name", szDetail, sizeof(szDetail), &cbLoaded, 0, NULL) != ERROR_SUCCESS)
                RegGetValueW(hKey, NULL, L"Layout Text", RRF_RT_REG_SZ, NULL, szDetail, &cbDetail);
            RegCloseKey(hKey);
        }
    }

    if (szLang[0] && szDetail[0] && _wcsicmp(szLang, szDetail) != 0)
        return SUCCEEDED(StringCchPrintf(pszOut, cchOut, TEXT("%s - %s"), szLang, szDetail));
    if (szDetail[0])
        return SUCCEEDED(StringCchCopy(pszOut, cchOut, szDetail));
    if (szLang[0])
        return SUCCEEDED(StringCchCopy(pszOut, cchOut, szLang));
    return FALSE;
}

static UINT
FindKlIndexForProfile(const KBSWITCH_PROFILE *pItem)
{
    LPCWSTR pszColon = wcschr(pItem->szId, L':');
    DWORD dwPhys = pItem->dwSubstituteLayout ? pItem->dwSubstituteLayout
                                             : wcstoul(pszColon ? pszColon + 1 : pItem->szId, NULL, 16);
    return FindInputLayout(g_ahKLs, g_cKLs, pItem->langid, pItem->dwProfileType == 2 ? dwPhys : 0);
}

static UINT
FindCheckedMenuProfile(VOID)
{
    HKL hklCur = (g_iKL < g_cKLs) ? g_ahKLs[g_iKL] : GetKeyboardLayout(0);
    LANGID curLang = LOWORD(HandleToUlong(hklCur));
    WCHAR szAsmKey[160], szDefault[48] = L"", szProfile[48] = L"";
    DWORD cbDefault = sizeof(szDefault), cbProfile = sizeof(szProfile);
    static const WCHAR szZeroGuid[] = L"{00000000-0000-0000-0000-000000000000}";
    UINT i;

    StringCchPrintfW(szAsmKey, _countof(szAsmKey),
                     L"Software\\Microsoft\\CTF\\Assemblies\\0x%08x\\{34745C63-B2F0-4784-8B67-5E12C8701A31}",
                     (UINT)curLang);
    RegGetValueW(HKEY_CURRENT_USER, szAsmKey, L"Default", RRF_RT_REG_SZ, NULL, szDefault, &cbDefault);
    RegGetValueW(HKEY_CURRENT_USER, szAsmKey, L"Profile", RRF_RT_REG_SZ, NULL, szProfile, &cbProfile);

    if (szProfile[0] && _wcsicmp(szProfile, szZeroGuid) != 0)
    {
        for (i = 0; i < g_cMenuProfiles; ++i)
        {
            if (g_MenuProfiles[i].langid == curLang && g_MenuProfiles[i].dwProfileType == 1 &&
                wcslen(g_MenuProfiles[i].szId) >= 81 && !_wcsicmp(g_MenuProfiles[i].szId + 43, szProfile))
            {
                return i;
            }
        }
    }
    if (!szDefault[0] || _wcsicmp(szDefault, szZeroGuid) != 0)
    {
        for (i = 0; i < g_cMenuProfiles; ++i)
        {
            if (g_MenuProfiles[i].langid == curLang && g_MenuProfiles[i].dwProfileType == 1)
                return i;
        }
    }
    for (i = 0; i < g_cMenuProfiles; ++i)
    {
        if (g_MenuProfiles[i].langid == curLang && g_MenuProfiles[i].dwProfileType == 2)
        {
            UINT Index = FindKlIndexForProfile(&g_MenuProfiles[i]);
            if (Index < g_cKLs && g_ahKLs[Index] == hklCur)
                return i;
        }
    }
    return 0;
}

static VOID
SyncLanguageTrayIcon(HWND hwnd, HKL hKL OPTIONAL)
{
    NOTIFYICONDATA tnid =
    {
        sizeof(tnid), hwnd, NOTIFY_ICON_ID_LANGUAGE, NIF_ICON | NIF_MESSAGE | NIF_TIP
    };
    TCHAR szKLID[CCH_LAYOUT_ID + 1], szName[MAX_PATH], szImeFile[80];
    BOOL bHasEnum = FALSE, bWasAdded;
    UINT uUpdate;
    LANGID wLangID;
    HICON hIcon = NULL;

    if (!hKL)
        hKL = GetHKLFromLayoutNum(g_iKL);

    RefreshMenuProfiles(&bHasEnum);
    if (!ShouldShowLanguageIndicator(bHasEnum, g_cMenuProfiles, g_cKLs))
    {
        DeleteTrayIcon(hwnd);
        return;
    }

    GetKLIDFromHKL(hKL, szKLID, _countof(szKLID));
    GetImeFile(szImeFile, _countof(szImeFile), szKLID);
    wLangID = LOWORD(HandleToUlong(hKL));
    szName[0] = 0;

    if (g_cMenuProfiles > 0)
    {
        UINT iChecked = FindCheckedMenuProfile();
        if (iChecked < g_cMenuProfiles)
        {
            wLangID = g_MenuProfiles[iChecked].langid;
            GetMenuProfileName(&g_MenuProfiles[iChecked], szName, _countof(szName));
            hIcon = LoadTipProfileIcon(&g_MenuProfiles[iChecked]);
        }
    }

    if (!szName[0] && !GetLocaleInfo(MAKELCID(wLangID, SORT_DEFAULT), LOCALE_SLANGUAGE, szName, _countof(szName)))
        GetLayoutName(g_iKL, szName, _countof(szName));

    if (!hIcon)
        hIcon = CreateTrayIcon(szKLID, szImeFile, wLangID);
    if (!hIcon)
        return;

    tnid.uCallbackMessage = WM_NOTIFYICONMSG;
    tnid.hIcon = hIcon;
    StringCchCopy(tnid.szTip, _countof(tnid.szTip), szName);

    bWasAdded = g_bTrayIconAdded;
    g_bTrayIconAdded = TRUE;
    uUpdate = ++g_uTrayIconUpdate;
    if (!(bWasAdded && Shell_NotifyIcon(NIM_MODIFY, &tnid)) && uUpdate == g_uTrayIconUpdate &&
        !Shell_NotifyIcon(NIM_ADD, &tnid) && uUpdate == g_uTrayIconUpdate)
    {
        g_bTrayIconAdded = bWasAdded;
    }
    if (uUpdate != g_uTrayIconUpdate)
    {
        DestroyIcon(hIcon);
        return;
    }

    if (g_hTrayIcon)
        DestroyIcon(g_hTrayIcon);
    g_hTrayIcon = hIcon;
}

static HMENU
BuildLeftPopupMenu(VOID)
{
    HMENU hMenu = CreatePopupMenu();
    TCHAR szName[MAX_PATH], szKLID[CCH_LAYOUT_ID + 1], szImeFile[80];
    HICON hIcon;
    MENUITEMINFO mii = { sizeof(mii) };
    BOOL bModern = IsThemeActive();
    UINT iKL, iProf;

    RefreshMenuProfiles(NULL);
    if (g_cMenuProfiles > 0)
    {
        for (iProf = 0; iProf < g_cMenuProfiles; ++iProf)
        {
            if (!GetMenuProfileName(&g_MenuProfiles[iProf], szName, _countof(szName)))
                continue;

            iKL = FindKlIndexForProfile(&g_MenuProfiles[iProf]);
            if (iKL < g_cKLs)
            {
                GetKLIDFromHKL(g_ahKLs[iKL], szKLID, _countof(szKLID));
                GetImeFile(szImeFile, _countof(szImeFile), szKLID);
            }
            else
            {
                StringCchPrintf(szKLID, _countof(szKLID), TEXT("%08X"), (UINT)g_MenuProfiles[iProf].langid);
                szImeFile[0] = 0;
            }

            ZeroMemory(&mii, sizeof(mii));
            mii.cbSize     = sizeof(mii);
            mii.fMask      = MIIM_ID | MIIM_STRING;
            mii.wID        = ID_LANG_BASE + iProf;
            mii.dwTypeData = szName;

            hIcon = LoadTipProfileIcon(&g_MenuProfiles[iProf]);
            if (!hIcon && (!bModern || szImeFile[0]))
                hIcon = CreateTrayIcon(szKLID, szImeFile, g_MenuProfiles[iProf].langid);
            if (hIcon)
            {
                mii.hbmpItem = BitmapFromIcon(hIcon);
                if (mii.hbmpItem)
                    mii.fMask |= MIIM_BITMAP;
            }
            InsertMenuItem(hMenu, -1, TRUE, &mii);
            if (hIcon)
                DestroyIcon(hIcon);
        }

        CheckMenuItem(hMenu, ID_LANG_BASE + FindCheckedMenuProfile(), MF_CHECKED);
        return hMenu;
    }

    for (iKL = 0; iKL < g_cKLs; ++iKL)
    {
        GetKLIDFromHKL(g_ahKLs[iKL], szKLID, _countof(szKLID));
        GetImeFile(szImeFile, _countof(szImeFile), szKLID);

        if (!GetLayoutName(iKL, szName, _countof(szName)))
            continue;

        ZeroMemory(&mii, sizeof(mii));
        mii.cbSize      = sizeof(mii);
        mii.fMask       = MIIM_ID | MIIM_STRING;
        mii.wID         = ID_LANG_BASE + iKL;
        mii.dwTypeData  = szName;

        hIcon = (!bModern || szImeFile[0])
                    ? CreateTrayIcon(szKLID, szImeFile, LOWORD(HandleToUlong(g_ahKLs[iKL])))
                    : NULL;
        if (hIcon)
        {
            mii.hbmpItem = BitmapFromIcon(hIcon);
            if (mii.hbmpItem)
                mii.fMask |= MIIM_BITMAP;
        }

        InsertMenuItem(hMenu, -1, TRUE, &mii);
        if (hIcon)
            DestroyIcon(hIcon);
    }

    CheckMenuItem(hMenu, ID_LANG_BASE + g_iKL, MF_CHECKED);

    return hMenu;
}

#define IFN_KbSwitchSetHooks 1
#define IFN_SetPenMenuData 14

static BOOL
SetHooks(VOID)
{
    g_hHookDLL = LoadLibrary(_T("indicdll.dll"));
    if (!g_hHookDLL)
        return FALSE;

    KbSwitchSetHooks =
        (FN_KbSwitchSetHooks)GetProcAddress(g_hHookDLL, MAKEINTRESOURCEA(IFN_KbSwitchSetHooks));
    SetPenMenuData =
        (FN_SetPenMenuData)GetProcAddress(g_hHookDLL, MAKEINTRESOURCEA(IFN_SetPenMenuData));

    if (!KbSwitchSetHooks || !SetPenMenuData || !KbSwitchSetHooks(TRUE))
    {
        ERR("SetHooks failed\n");
        return FALSE;
    }

    TRACE("SetHooks OK\n");
    return TRUE;
}

static VOID
DeleteHooks(VOID)
{
    if (KbSwitchSetHooks)
    {
        KbSwitchSetHooks(FALSE);
        KbSwitchSetHooks = NULL;
    }

    if (g_hHookDLL)
    {
        FreeLibrary(g_hHookDLL);
        g_hHookDLL = NULL;
    }

    TRACE("DeleteHooks OK\n");
}

static UINT GetLayoutNum(HKL hKL)
{
    UINT iKL;

    for (iKL = 0; iKL < g_cKLs; ++iKL)
    {
        if (g_ahKLs[iKL] == hKL)
            return iKL;
    }

    return 0;
}

UINT
UpdateLanguageDisplay(HWND hwnd, HKL hKL)
{
    g_iKL = GetLayoutNum(hKL);
    SyncLanguageTrayIcon(hwnd, hKL);
    return 0;
}

UINT
UpdateLanguageDisplayCurrent(HWND hwnd)
{
    UpdateLayoutList(NULL);
    HKL hKL = GetKeyboardLayout(GetLastActiveThreadId());
    UpdateLanguageDisplay(hwnd, hKL);
    UpdatePenIcon(hwnd, g_iKL);
    return 0;
}

static BOOL RememberLastActive(HWND hwnd, HWND hwndFore, BOOL bFocus)
{
    HWND hwndFocus = bFocus ? hwndFore : NULL;
    hwndFore = GetAncestor(hwndFore, GA_ROOT);

    if (!IsWindowVisible(hwndFore))
        return FALSE;

    if (IsWndClassName(hwndFore, INDICATOR_CLASS) ||
        IsWndClassName(hwndFore, TEXT("Shell_TrayWnd")))
    {
        return FALSE; /* Special window */
    }

    g_hwndLastActive = hwndFore;
    g_hwndLastFocus = NULL;
    g_hwndLastFocus = hwndFocus ? hwndFocus : GetInputWindow(hwndFore);
    return TRUE;
}

static VOID CALLBACK
FocusEventProc(HWINEVENTHOOK hHook, DWORD dwEvent, HWND hwndFocus, LONG idObject, LONG idChild,
               DWORD dwThreadId, DWORD dwTime);

// WM_CREATE
static INT
KbSwitch_OnCreate(HWND hwnd)
{
    if (!SetHooks())
    {
        MessageBox(NULL, TEXT("SetHooks failed."), NULL, MB_ICONERROR);
        return -1; /* Failed */
    }

    LoadSpecialIds();
    UpdateTrayInfo();
    UpdateLayoutList(NULL);
    AddTrayIcon(hwnd);
    UpdatePenIcon(hwnd, g_iKL);

    g_hwndIndicator = hwnd;
    g_hFocusHook = SetWinEventHook(EVENT_OBJECT_FOCUS, EVENT_OBJECT_FOCUS, NULL, FocusEventProc, 0, 0,
                                   WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    if (!g_hFocusHook)
        ERR("SetWinEventHook failed\n");

    ActivateLayout(hwnd, g_iKL, NULL, TRUE);
    g_uTaskbarRestartMsg = RegisterWindowMessage(TEXT("TaskbarCreated"));

    return 0; /* Success */
}

// WM_DESTROY
static void
KbSwitch_OnDestroy(HWND hwnd)
{
    KillTimer(hwnd, TIMER_ID_LANG_CHANGED_DELAYED);
    EndTipRefresh(hwnd);
    if (g_hFocusHook)
        UnhookWinEvent(g_hFocusHook);
    DeleteHooks();
    DeleteTrayIcon(hwnd);
    DestroyPenIcons();
    DeletePenNotifyIcon(hwnd);
    ClearTipInputMode();
    PostQuitMessage(0);
}

// WM_TIMER
static void
KbSwitch_OnTimer(HWND hwnd, UINT_PTR nTimerID)
{
    if (nTimerID == TIMER_ID_LANG_CHANGED_DELAYED)
    {
        KillTimer(hwnd, nTimerID);
        HKL hKL = GetActiveKL();
        UpdateLayoutList(hKL);
        UpdateLanguageDisplay(hwnd, hKL);
        UpdatePenIcon(hwnd, g_iKL);
    }
    else if (nTimerID == TIMER_ID_TIP_REFRESH)
    {
        EndTipRefresh(hwnd);
        UpdatePenIcon(hwnd, g_iKL);
    }
}

// WM_NOTIFYICONMSG
static void
KbSwitch_OnNotifyIconMsg(HWND hwnd, UINT uMouseMsg)
{
    if (uMouseMsg != WM_LBUTTONUP && uMouseMsg != WM_RBUTTONUP)
        return;

    UpdateLayoutList(NULL);
    SyncLanguageTrayIcon(hwnd, NULL);
    if (!g_bTrayIconAdded)
        return;

    POINT pt;
    GetCursorPos(&pt);

    SetForegroundWindow(hwnd);

    TPMPARAMS params = { sizeof(params) };
    GetWindowRect(g_hTrayNotifyWnd, &params.rcExclude);

    INT nID;
    if (uMouseMsg == WM_LBUTTONUP)
    {
        /* Rebuild the left popup menu on every click to take care of keyboard layout changes */
        HMENU hPopupMenu = BuildLeftPopupMenu();
        UINT uFlags = TPM_VERTICAL | TPM_RIGHTALIGN | TPM_RETURNCMD | TPM_LEFTBUTTON;
        nID = TrackPopupMenuEx(hPopupMenu, uFlags, pt.x, pt.y, hwnd, &params);
        DestroyMenu(hPopupMenu);
    }
    else /* WM_RBUTTONUP */
    {
        HMENU hPopupMenu = LoadMenu(g_hInst, MAKEINTRESOURCE(IDR_POPUP));
        HMENU hSubMenu = GetSubMenu(hPopupMenu, 0);
        UINT uFlags = TPM_VERTICAL | TPM_RIGHTALIGN | TPM_RETURNCMD | TPM_RIGHTBUTTON;
        nID = TrackPopupMenuEx(hSubMenu, uFlags, pt.x, pt.y, hwnd, &params);
        DestroyMenu(hPopupMenu);
    }

    PostMessage(hwnd, WM_NULL, 0, 0);

    if (nID)
        PostMessage(hwnd, WM_COMMAND, nID, 0);
}

static BOOL
IsRegImeToolbarShown(VOID)
{
    HKEY hKey;
    LSTATUS error = RegOpenKey(HKEY_CURRENT_USER, TEXT("Control Panel\\Input Method"), &hKey);
    if (error)
    {
        ERR("Cannot open regkey: 0x%lX\n", error);
        return TRUE;
    }

    WCHAR szText[8];
    DWORD cbValue = sizeof(szText);
    error = RegQueryValueEx(hKey, TEXT("Show Status"), NULL, NULL, (PBYTE)szText, &cbValue);
    if (error)
    {
        RegCloseKey(hKey);
        return TRUE;
    }

    BOOL ret = !!_wtoi(szText);
    RegCloseKey(hKey);
    return ret;
}

static VOID
ShowImeToolbar(HWND hwndTarget, BOOL bShowToolbar)
{
    HKEY hKey;
    LSTATUS error = RegOpenKey(HKEY_CURRENT_USER, TEXT("Control Panel\\Input Method"), &hKey);
    if (error)
    {
        ERR("Cannot open regkey: 0x%lX\n", error);
        return;
    }

    WCHAR szText[8];
    StringCchPrintf(szText, _countof(szText), TEXT("%d"), bShowToolbar);

    DWORD cbValue = (lstrlen(szText) + 1) * sizeof(TCHAR);
    RegSetValueEx(hKey, TEXT("Show Status"), 0, REG_SZ, (PBYTE)szText, cbValue);
    RegCloseKey(hKey);

    HWND hwndIme = ImmGetDefaultIMEWnd(hwndTarget);
    PostMessage(hwndIme, WM_IME_SYSTEM, IMS_NOTIFYIMESHOW, bShowToolbar);
}

// WM_PENICONMSG
static VOID
KbSwitch_OnPenIconMsg(HWND hwnd, UINT uMouseMsg)
{
    if (uMouseMsg != WM_LBUTTONUP && uMouseMsg != WM_RBUTTONUP)
        return;

    POINT pt;
    GetCursorPos(&pt);

    if (HasTipInputMode())
    {
        WPARAM wClick = (uMouseMsg == WM_RBUTTONUP) ? INPUTINDICATOR_CLICK_RIGHT : INPUTINDICATOR_CLICK_LEFT;
        NOTIFYICONIDENTIFIER nii = { sizeof(nii), hwnd, NOTIFY_ICON_ID_SYSTEM_PEN };
        RECT rcIcon;
        SetForegroundWindow(GetTargetWindow(g_hwndLastActive));
        if (SUCCEEDED(Shell_NotifyIconGetRect(&nii, &rcIcon)))
        {
            PostMessageW(g_TipInputMode.hwndTip, WM_INPUTINDICATOR_CLICKRECT, MAKEWPARAM(rcIcon.left, rcIcon.top),
                         MAKELPARAM(rcIcon.right, rcIcon.bottom));
        }
        PostMessageW(g_TipInputMode.hwndTip, WM_INPUTINDICATOR_CLICK, wClick, MAKELPARAM(pt.x, pt.y));
        return;
    }

    if (!(g_anFlags[g_iKL] & LAYOUTF_FAR_EAST))
        return;

    // Get target window
    TRACE("g_hwndLastActive: %p\n", g_hwndLastActive);
    HWND hwndTarget = GetInputWindow(g_hwndLastActive);
    TRACE("hwndTarget: %p\n", hwndTarget);

    // Get default IME window
    HWND hwndIme = ImmGetDefaultIMEWnd(hwndTarget);
    if (!hwndIme)
    {
        WARN("No default IME\n");
        return;
    }

    // Get IME context from another process
    HIMC hIMC = (HIMC)SendMessage(hwndIme, WM_IME_SYSTEM, IMS_GETCONTEXT, (LPARAM)hwndTarget);
    if (!hIMC)
    {
        WARN("No HIMC\n");
        return;
    }

    // Is IME open?
    BOOL bImeOn = IsImeOpen(hwndIme);

    // Workaround of TrackPopupMenu's bug.
    // NOTE: This might change IME status.
    SetForegroundWindow(hwnd);

    // Create IME menu
    BOOL bRightButton = (uMouseMsg == WM_RBUTTONUP);
    PIMEMENUNODE pImeMenu = CreateImeMenu(hIMC, NULL, bRightButton);
    HMENU hMenu = MenuFromImeMenu(pImeMenu);

    HKL hKL = g_ahKLs[g_iKL];
    BOOL bSoftOn = FALSE, bShowToolbar = FALSE;
    TCHAR szText[128];
    if (bRightButton)
    {
        if (!(g_anFlags[g_iKL] & LAYOUTF_REMOVE_RIGHT_DEF_MENU)) // Add default menu items?
        {
            if (GetMenuItemCount(hMenu))
                AppendMenu(hMenu, MF_SEPARATOR, 0, NULL); // Separator

            // "Input System (IME) configuration..."
            LoadString(g_hInst, IDS_INPUTSYSTEM, szText, _countof(szText));
            AppendMenu(hMenu, MF_STRING, ID_INPUTSYSTEM, szText);
        }
    }
    else
    {
        if (!(g_anFlags[g_iKL] & LAYOUTF_REMOVE_LEFT_DEF_MENU)) // Add default menu items?
        {
            if (GetMenuItemCount(hMenu))
                AppendMenu(hMenu, MF_SEPARATOR, 0, NULL); // Separator

            if (!IS_KOREAN_IME_HKL(hKL)) // Not Korean IME?
            {
                // "IME ON / OFF"
                UINT nId = (bImeOn ? IDS_IME_ON : IDS_IME_OFF);
                LoadString(g_hInst, nId, szText, _countof(szText));
                AppendMenu(hMenu, MF_STRING, ID_IMEONOFF, szText);
            }

            if ((ImmGetProperty(hKL, IGP_CONVERSION) & IME_CMODE_SOFTKBD) &&
                IsWindow(hwndIme)) // Is Soft Keyboard available?
            {
                // "Soft Keyboard ON / OFF"
                bSoftOn = (SendMessage(hwndIme, WM_IME_SYSTEM, IMS_GETCONVSTATUS, 0) & IME_CMODE_SOFTKBD);
                UINT nId = (bSoftOn ? IDS_SOFTKBD_ON : IDS_SOFTKBD_OFF);
                LoadString(g_hInst, nId, szText, _countof(szText));
                AppendMenu(hMenu, MF_STRING, ID_SOFTKBDONOFF, szText);
            }

            if (GetMenuItemCount(hMenu))
                AppendMenu(hMenu, MF_SEPARATOR, 0, NULL); // Separator

            // "Show toolbar"
            LoadString(g_hInst, IDS_SHOWTOOLBAR, szText, _countof(szText));
            AppendMenu(hMenu, MF_STRING, ID_SHOWTOOLBAR, szText);
            bShowToolbar = IsRegImeToolbarShown();
            if (bShowToolbar)
                CheckMenuItem(hMenu, ID_SHOWTOOLBAR, MF_CHECKED);
        }
    }

    if (!GetMenuItemCount(hMenu)) // No items?
    {
        // Clean up
        DestroyMenu(hMenu);
        CleanupImeMenus();

        SetForegroundWindow(hwndTarget);
        return;
    }

    // TrackPopupMenuEx flags
    UINT uFlags = TPM_VERTICAL | TPM_RIGHTALIGN | TPM_RETURNCMD;
    uFlags |= (bRightButton ? TPM_RIGHTBUTTON : TPM_LEFTBUTTON);

    // Exclude the notification area
    TPMPARAMS params = { sizeof(params) };
    GetWindowRect(g_hTrayNotifyWnd, &params.rcExclude);

    // Show the popup menu
    INT nID = TrackPopupMenuEx(hMenu, uFlags, pt.x, pt.y, hwnd, &params);

    // Workaround of TrackPopupMenu's bug
    PostMessage(hwnd, WM_NULL, 0, 0);

    // Back to target window
    SetForegroundWindow(hwndTarget);

    if (nID) // Action!
    {
        if (nID >= ID_STARTIMEMENU) // IME internal menu ID?
        {
            MENUITEMINFO mii = { sizeof(mii), MIIM_DATA };
            GetMenuItemInfo(hMenu, nID, FALSE, &mii);

            if (pImeMenu)
                nID = GetRealImeMenuID(pImeMenu, nID);

            if (SetPenMenuData)
                SetPenMenuData(nID, mii.dwItemData);

            PostMessage(hwndIme, WM_IME_SYSTEM, IMS_IMEMENUITEMSELECTED, (LPARAM)hwndTarget);
        }
        else // Otherwise action of IME menu item
        {
            switch (nID)
            {
                case ID_INPUTSYSTEM:
                    if (IS_IME_HKL(hKL))
                        PostMessage(hwndIme, WM_IME_SYSTEM, IMS_CONFIGURE, (LPARAM)hKL);
                    break;
                case ID_IMEONOFF:
                    PostMessage(hwndIme, WM_IME_SYSTEM, IMS_SETOPENSTATUS, !bImeOn);
                    break;
                case ID_SOFTKBDONOFF:
                    PostMessage(hwndIme, WM_IME_SYSTEM, IMS_SOFTKBDONOFF, !bSoftOn);
                    break;
                case ID_SHOWTOOLBAR:
                    ShowImeToolbar(hwndTarget, !bShowToolbar);
                    break;
                default:
                {
                    PostMessage(hwnd, WM_COMMAND, nID, 0);
                    break;
                }
            }
        }
    }

    // Clean up
    DestroyMenu(hMenu);
    CleanupImeMenus();
}

// WM_COMMAND
static void
KbSwitch_OnCommand(HWND hwnd, UINT nID)
{
    switch (nID)
    {
        case ID_EXIT:
            PostMessage(hwnd, WM_CLOSE, 0, 0);
            break;

        case ID_PREFERENCES:
        {
            INT_PTR ret = (INT_PTR)ShellExecute(hwnd, NULL,
                                                TEXT("ms-settings:regionlanguage"), NULL,
                                                NULL, SW_SHOWNORMAL);
            if (ret <= 32)
            {
                ret = (INT_PTR)ShellExecute(hwnd, NULL,
                                            TEXT("control.exe"), TEXT("input.dll"),
                                            NULL, SW_SHOWNORMAL);
            }
            if (ret <= 32)
                MessageBox(hwnd, _T("Can't start language settings"), NULL, MB_ICONERROR);
            break;
        }

        default:
        {
            if (nID >= ID_LANG_BASE)
            {
                UINT iChoice = nID - ID_LANG_BASE;

                if (!IsWindow(g_hwndLastActive))
                {
                    g_hwndLastActive = NULL;
                }
                if (g_cMenuProfiles > 0 && iChoice < g_cMenuProfiles)
                {
                    FN_SetDefaultLayoutOrTip pSetDef =
                        (FN_SetDefaultLayoutOrTip)GetInputDllProc("SetDefaultLayoutOrTip");
                    if (pSetDef)
                        pSetDef(g_MenuProfiles[iChoice].szId, 0);
                    ActivateLayout(hwnd, FindKlIndexForProfile(&g_MenuProfiles[iChoice]), g_hwndLastActive, FALSE);
                }
                else
                {
                    ActivateLayout(hwnd, iChoice, g_hwndLastActive, FALSE);
                }
            }
            break;
        }
    }
}

// WM_LANG_CHANGED (HSHELL_LANGUAGE)
static LRESULT
KbSwitch_OnLangChanged(HWND hwnd, HWND hwndTarget OPTIONAL, HKL hKL OPTIONAL)
{
    TRACE("WM_LANG_CHANGED: hwndTarget:%p, hKL:%p\n", hwndTarget, hKL);
    /* Delayed action */
    KillTimer(hwnd, TIMER_ID_LANG_CHANGED_DELAYED);
    SetTimer(hwnd, TIMER_ID_LANG_CHANGED_DELAYED, TIMER_LANG_CHANGED_DELAY, NULL);
    return 0;
}

static LRESULT
FollowInputWindow(HWND hwnd, HWND hwndFore, BOOL bFocus)
{
    if (RememberLastActive(hwnd, hwndFore, bFocus))
    {
        DWORD dwThreadId = GetLastActiveThreadId();
        if (g_TipInputMode.dwThreadId != dwThreadId)
        {
            ClearTipInputMode();
            RequestTipInputMode(hwnd, dwThreadId);
        }
        return UpdateLanguageDisplayCurrent(hwnd);
    }
    return 0;
}

// WM_WINDOW_ACTIVATE (HCBT_ACTIVATE / HCBT_SETFOCUS / HSHELL_WINDOWACTIVATED)
static LRESULT
KbSwitch_OnWindowActivate(HWND hwnd, HWND hwndTarget OPTIONAL, LPARAM lParam OPTIONAL)
{
    TRACE("WM_WINDOW_ACTIVATE: hwndTarget:%p, lParam:%p\n", hwndTarget, lParam);
    return FollowInputWindow(hwnd, hwndTarget ? hwndTarget : GetForegroundWindow(), FALSE);
}

static VOID CALLBACK
FocusEventProc(HWINEVENTHOOK hHook, DWORD dwEvent, HWND hwndFocus, LONG idObject, LONG idChild,
               DWORD dwThreadId, DWORD dwTime)
{
    if (hwndFocus && GetAncestor(hwndFocus, GA_ROOT) == GetForegroundWindow())
        FollowInputWindow(g_hwndIndicator, hwndFocus, TRUE);
}

static BOOL
KbSwitch_OnCopyData(HWND hwnd, HWND hwndSender, PCOPYDATASTRUCT pcds)
{
    if (!pcds || pcds->dwData != INPUTINDICATOR_COPYDATA_ID || !pcds->lpData ||
        pcds->cbData < sizeof(INPUTINDICATOR_TIPSTATE))
        return FALSE;

    PINPUTINDICATOR_TIPSTATE pState = (PINPUTINDICATOR_TIPSTATE)pcds->lpData;
    HWND hwndTip = (HWND)(ULONG_PTR)pState->hwndTip;
    if (pState->cbSize < sizeof(INPUTINDICATOR_TIPSTATE) || hwndTip != hwndSender)
        return FALSE;

    if (pState->dwThreadId == g_dwTipRefreshThreadId)
        EndTipRefresh(hwnd);
    if (pState->dwThreadId != GetLastActiveThreadId())
    {
        if (pState->dwThreadId == g_TipInputMode.dwThreadId && !pState->hIcon)
            ClearTipInputMode();
        return TRUE;
    }

    ClearTipInputMode();
    if (pState->hIcon && GetWindowThreadProcessId(hwndTip, NULL) == pState->dwThreadId &&
        IsWndClassName(hwndTip, INPUTINDICATOR_TIP_WNDCLASS))
    {
        g_TipInputMode.hIcon = CopyIcon((HICON)(ULONG_PTR)pState->hIcon);
        g_TipInputMode.dwThreadId = pState->dwThreadId;
        g_TipInputMode.hwndTip = hwndTip;
        StringCchCopyW(g_TipInputMode.szTooltip, _countof(g_TipInputMode.szTooltip), pState->szTooltip);
    }
    UpdatePenIcon(hwnd, g_iKL);
    return TRUE;
}

// WM_SETTINGCHANGE
static void
KbSwitch_OnSettingChange(HWND hwnd, WPARAM wParam, LPARAM lParam)
{
    UNREFERENCED_PARAMETER(lParam);
    if (!wParam || wParam == SPI_SETNONCLIENTMETRICS || wParam == SPI_SETDEFAULTINPUTLANG)
    {
        UpdateLanguageDisplayCurrent(hwnd);
    }
}

static LRESULT
KbSwitch_OnDefault(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    if (uMsg == g_uTaskbarRestartMsg)
    {
        g_bTrayIconAdded = FALSE;
        g_bSysPenNotifyAdded = FALSE;
        UpdateTrayInfo();
        UpdateLayoutList(NULL);
        AddTrayIcon(hwnd);
        UpdatePenIcon(hwnd, g_iKL);
        return 0;
    }

    if (uMsg == g_uShellHookMessage)
    {
        TRACE("g_uShellHookMessage: wParam:%p, lParam:%p\n", wParam, lParam);
        if (wParam == HSHELL_LANGUAGE)
            PostMessage(hwnd, WM_LANG_CHANGED, 0, 0);
        else if (wParam == HSHELL_WINDOWACTIVATED || wParam == HSHELL_RUDEAPPACTIVATED)
            PostMessage(hwnd, WM_WINDOW_ACTIVATE, 0, 0);
        return 0;
    }

    return DefWindowProc(hwnd, uMsg, wParam, lParam);
}

static VOID
OnIndicatorMsg(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    HKL hKL = (HKL)lParam;
    UINT iKL = GetLayoutIndexFromHKL(hKL);
    if (iKL >= g_cKLs)
        return;

    g_iKL = iKL;

    switch (uMsg)
    {
        case INDICM_SETIMEICON:
            if (LOWORD(wParam) == MAXWORD)
            {
                g_anFlags[iKL] &= ~LAYOUTF_IME_ICON;
                g_aiSysPenIcons[iKL] = MAXWORD;
            }
            else
            {
                g_anFlags[iKL] |= LAYOUTF_IME_ICON;
                g_aiSysPenIcons[iKL] = (WORD)wParam;
            }
            UpdatePenIcon(hwnd, iKL);
            break;

        case INDICM_SETIMETOOLTIPS:
            if (LOWORD(wParam) == MAXWORD)
            {
                g_anFlags[iKL] &= ~LAYOUTF_TOOLTIP_ATOM;
            }
            else
            {
                g_anFlags[iKL] |= LAYOUTF_TOOLTIP_ATOM;
                g_anToolTipAtoms[iKL] = LOWORD(wParam);
            }
            UpdatePenIcon(hwnd, iKL);
            break;

        case INDICM_REMOVEDEFAULTMENUITEMS:
            if (wParam)
            {
                if (wParam & RDMI_LEFT)
                    g_anFlags[iKL] |= LAYOUTF_REMOVE_LEFT_DEF_MENU;
                if (wParam & RDMI_RIGHT)
                    g_anFlags[iKL] |= LAYOUTF_REMOVE_RIGHT_DEF_MENU;
            }
            else
            {
                g_anFlags[iKL] &= ~(LAYOUTF_REMOVE_LEFT_DEF_MENU | LAYOUTF_REMOVE_RIGHT_DEF_MENU);
            }
            break;

        default:
        {
            ERR("uMsg: %u\n", uMsg);
            return;
        }
    }
}

LRESULT CALLBACK
WndProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    switch (uMsg)
    {
        case WM_CREATE:
            return KbSwitch_OnCreate(hwnd);

        case WM_TIMER:
            KbSwitch_OnTimer(hwnd, (UINT_PTR)wParam);
            break;

        case WM_LANG_CHANGED: /* Comes from indicdll.dll and this module */
            return KbSwitch_OnLangChanged(hwnd, (HWND)wParam, (HKL)lParam);

        case WM_WINDOW_ACTIVATE: /* Comes from indicdll.dll and this module */
            return KbSwitch_OnWindowActivate(hwnd, (HWND)wParam, lParam);

        case WM_NOTIFYICONMSG:
            KbSwitch_OnNotifyIconMsg(hwnd, (UINT)lParam);
            break;

        case WM_PENICONMSG:
            KbSwitch_OnPenIconMsg(hwnd, (UINT)lParam);
            break;

        case WM_COMMAND:
            KbSwitch_OnCommand(hwnd, LOWORD(wParam));
            break;

        case WM_SETTINGCHANGE:
            KbSwitch_OnSettingChange(hwnd, wParam, lParam);
            break;

        case WM_SYSCOLORCHANGE:
        case WM_THEMECHANGED:
            UpdateLanguageDisplayCurrent(hwnd);
            break;

        case WM_COPYDATA:
            return KbSwitch_OnCopyData(hwnd, (HWND)wParam, (PCOPYDATASTRUCT)lParam);

        case WM_DESTROY:
            KbSwitch_OnDestroy(hwnd);
            break;

        case INDICM_SETIMEICON:
        case INDICM_SETIMETOOLTIPS:
        case INDICM_REMOVEDEFAULTMENUITEMS:
            if (InSendMessageEx(NULL))
                break; /* Must be a PostMessage call for quick response, not SendMessage */

            OnIndicatorMsg(hwnd, uMsg, wParam, lParam);
            break;

        case WM_INPUTLANGCHANGEREQUEST:
            TRACE("WM_INPUTLANGCHANGEREQUEST(%p, %p)\n", wParam, lParam);
            SetTimer(hwnd, TIMER_ID_LANG_CHANGED_DELAYED, TIMER_LANG_CHANGED_DELAY, NULL);
            break;

        default:
            return KbSwitch_OnDefault(hwnd, uMsg, wParam, lParam);
    }

    return 0;
}

INT WINAPI
_tWinMain(HINSTANCE hInstance, HINSTANCE hPrevInst, LPTSTR lpCmdLine, INT nCmdShow)
{
    WNDCLASS WndClass;
    MSG msg;
    HANDLE hMutex;
    HWND hwnd;

    switch (GetUserDefaultUILanguage())
    {
        case MAKELANGID(LANG_HEBREW, SUBLANG_DEFAULT):
            TRACE("LAYOUT_RTL\n");
            SetProcessDefaultLayout(LAYOUT_RTL);
            break;
        default:
            break;
    }

    hMutex = CreateMutex(NULL, FALSE, INDICATOR_CLASS);
    if (!hMutex)
    {
        ERR("!hMutex\n");
        return 1;
    }

    if (GetLastError() == ERROR_ALREADY_EXISTS)
    {
        ERR("Another instance is already running\n");
        CloseHandle(hMutex);
        return 1;
    }

    g_hInst = hInstance;

    ZeroMemory(&WndClass, sizeof(WndClass));
    WndClass.lpfnWndProc   = WndProc;
    WndClass.hInstance     = hInstance;
    WndClass.hCursor       = LoadCursor(NULL, IDC_ARROW);
    WndClass.lpszClassName = INDICATOR_CLASS;
    if (!RegisterClass(&WndClass))
    {
        CloseHandle(hMutex);
        return 1;
    }

    hwnd = CreateWindow(INDICATOR_CLASS, NULL, 0, 0, 0, 1, 1, HWND_DESKTOP, NULL, hInstance, NULL);
    g_uShellHookMessage = RegisterWindowMessage(L"SHELLHOOK");
    if (!RegisterShellHookWindow(hwnd))
    {
        ERR("RegisterShellHookWindow failed\n");
        DestroyWindow(hwnd);
        CloseHandle(hMutex);
        return 1;
    }

    while (GetMessage(&msg, NULL, 0, 0))
    {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    CloseHandle(hMutex);
    return 0;
}
