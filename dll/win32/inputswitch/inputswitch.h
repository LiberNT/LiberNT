#pragma once

#include <stdlib.h>
#include <windef.h>
#include <winbase.h>
#include <winuser.h>
#include <winnls.h>
#include <winreg.h>
#include <wingdi.h>
#include <shellapi.h>
#include <tchar.h>
#include <strsafe.h>
#include <ime/indicml.h> /* INDICATOR_CLASS, INDICM_... */
#include <inputindicator.h>
#include <inputswitch_undoc.h>
#include <cjkcode.h> /* LANGID_... */

#include "resource.h"
#include "indicdll/resource.h"

#define CCH_LAYOUT_ID       8   // Character Count of a layout ID like "00000409"
#define CCH_ULONG_DEC       10  // Maximum Character Count of a ULONG in decimal

#define WM_LANG_CHANGED    (WM_USER + 10200)
#define WM_WINDOW_ACTIVATE (WM_USER + 10300)

typedef struct tagSPECIAL_ID
{
    DWORD dwLayoutId;
    HKL hKL;
    TCHAR szKLID[CCH_LAYOUT_ID + 1];
} SPECIAL_ID, *PSPECIAL_ID;

#define KBSWITCH_LOT_DEFAULT  0x0001
#define KBSWITCH_LOT_DISABLED 0x0002

typedef struct tagKBSWITCH_PROFILE
{
    DWORD dwProfileType;
    LANGID langid;
    GUID clsid;
    GUID guidProfile;
    GUID catid;
    DWORD dwSubstituteLayout;
    DWORD dwFlags;
    WCHAR szId[MAX_PATH];
} KBSWITCH_PROFILE;

VOID
GetKLIDFromHKLAndIds(HKL hKL, const SPECIAL_ID *pSpecialIds, INT cSpecialIds, LPTSTR szKLID, SIZE_T KLIDLength);

VOID
GetLanguageIndicatorAbbrev(
    _In_ LANGID wLangID,
    _Out_writes_(cchBuf) LPTSTR pszBuf,
    _In_ SIZE_T cchBuf);

UINT
FilterEnabledProfiles(
    _In_reads_opt_(cIn) const KBSWITCH_PROFILE *pIn,
    _In_ UINT cIn,
    _Out_writes_(cOutMax) KBSWITCH_PROFILE *pOut,
    _In_ UINT cOutMax);

BOOL
ShouldShowLanguageIndicator(
    _In_ BOOL bHasProfileEnum,
    _In_ UINT cEnabledProfiles,
    _In_ UINT cLoadedLayouts);

#define IME_STATUS_NO_IME 0
#define IME_STATUS_IME_CLOSED 1
#define IME_STATUS_IME_OPEN 2
#define IME_STATUS_IME_NATIVE 4
#define IME_STATUS_IME_FULLSHAPE 8

static inline BOOL
IsWndClassName(_In_opt_ HWND hwndTarget, PCTSTR pszName)
{
    TCHAR szClass[32];
    GetClassName(hwndTarget, szClass, _countof(szClass));
    return lstrcmpi(szClass, pszName) == 0;
}

static inline BOOL
IsConsoleWnd(_In_opt_ HWND hwndTarget)
{
    return IsWndClassName(hwndTarget, TEXT("ConsoleWindowClass"));
}
