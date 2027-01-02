/*
 * PROJECT:     LiberNT Simplified Chinese Pinyin TIP
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Shared internal definitions for LiberPy core, dictionary, and UI
 * COPYRIGHT:   Copyright 2026 Chenghao Liu <linkmecry@gmail.com>
 *              Copyright 2026 LiberNT
 */

#pragma once

#ifndef WIN32_NO_STATUS
#define WIN32_NO_STATUS
#endif
#include <windows.h>
#include <strsafe.h>

#ifdef __cplusplus
extern "C" {
#endif

#define LIBERPY_CAND_CLASS       L"LiberPyTipCand"

#define LIBERPY_MAX_PINYIN       48
#define LIBERPY_MAX_DISPLAY      72
#define LIBERPY_MAX_CANDIDATES   90
#define LIBERPY_MAX_CAND_LEN     24
#define LIBERPY_PAGE_SIZE        9

#define LIBERPY_DICT_MAGIC       0x5950424Cu /* "LBPY" */
#define LIBERPY_DICT_VERSION     1u

#define LIBERPY_ACTION_NONE              0x0000u
#define LIBERPY_ACTION_START_COMP        0x0001u
#define LIBERPY_ACTION_UPDATE_COMP       0x0002u
#define LIBERPY_ACTION_END_COMP          0x0004u
#define LIBERPY_ACTION_COMMIT_TEXT       0x0008u
#define LIBERPY_ACTION_CANCEL_COMP       0x0010u
#define LIBERPY_ACTION_UPDATE_CANDIDATES 0x0020u
#define LIBERPY_ACTION_CLOSE_CANDIDATES  0x0040u
#define LIBERPY_ACTION_MODE_CHANGED      0x0080u

typedef enum _LIBERPY_DICT_STATUS
{
    LIBERPY_DICT_STATUS_UNLOADED = 0,
    LIBERPY_DICT_STATUS_BUILTIN,
    LIBERPY_DICT_STATUS_FILE,
    LIBERPY_DICT_STATUS_ACCESS_DENIED,
    LIBERPY_DICT_STATUS_CORRUPT,
    LIBERPY_DICT_STATUS_IO_ERROR
} LIBERPY_DICT_STATUS;

typedef struct _LIBERPY_CANDIDATE
{
    WCHAR szText[LIBERPY_MAX_CAND_LEN];
    UINT  uConsumed;
} LIBERPY_CANDIDATE;

typedef VOID (*PFN_LIBERPY_DICT_QUERY)(
    _In_z_ PCSTR pszRawPinyin,
    _Out_writes_(cchDisplay) PWSTR pszDisplay,
    _In_ UINT cchDisplay,
    _Out_writes_(uMaxCands) LIBERPY_CANDIDATE *pCands,
    _In_ UINT uMaxCands,
    _Out_ PUINT puCandCount);

typedef struct _LIBERPY_KEY_EVENT
{
    UINT uVKey;
    BOOL bKeyUp;
    BOOL bRepeat;
    BOOL bShift;
    BOOL bCtrl;
    BOOL bAlt;
    BOOL bCapsLock;
} LIBERPY_KEY_EVENT;

typedef struct _LIBERPY_KEY_RESULT
{
    BOOL  bEaten;
    UINT  uActions;
    WCHAR szCommit[LIBERPY_MAX_PINYIN + 1];
    WCHAR szComp[LIBERPY_MAX_DISPLAY + 1];
} LIBERPY_KEY_RESULT, *PLIBERPY_KEY_RESULT;

typedef struct _LIBERPY_CORE
{
    BOOL  bOpen;
    BOOL  bChineseMode;
    BOOL  bChinesePunct;
    BOOL  bComposing;
    BOOL  bShiftTap;
    BOOL  bDoubleQuoteOpen;
    BOOL  bSingleQuoteOpen;
    UINT  uPinyinLen;
    CHAR  szPinyin[LIBERPY_MAX_PINYIN + 1];
    WCHAR szDisplay[LIBERPY_MAX_DISPLAY + 1];
    UINT  uCandCount;
    UINT  uPageStart;
    UINT  uSelected;
    LIBERPY_CANDIDATE Cands[LIBERPY_MAX_CANDIDATES];
    PFN_LIBERPY_DICT_QUERY pfnDictQuery;
} LIBERPY_CORE, *PLIBERPY_CORE;

typedef struct _LIBERPY_CAND_SNAPSHOT
{
    BOOL  bVisible;
    WCHAR szDisplay[LIBERPY_MAX_DISPLAY + 1];
    UINT  uCandCount;
    UINT  uPageStart;
    UINT  uSelected;
    UINT  uPageCount;
    WCHAR szCands[LIBERPY_PAGE_SIZE][LIBERPY_MAX_CAND_LEN];
} LIBERPY_CAND_SNAPSHOT, *PLIBERPY_CAND_SNAPSHOT;

typedef VOID (*PFN_LIBERPY_CAND_SELECT)(
    _In_opt_ PVOID pUserData,
    _In_ UINT uCandIndex);

typedef struct _LIBERPY_CAND_UI
{
    HINSTANCE hInst;
    HWND      hwndCand;
    HFONT     hFontMain;
    HFONT     hFontBold;
    HFONT     hFontSmall;
    BOOL      bVisible;
    LIBERPY_CAND_SNAPSHOT Snapshot;
    PFN_LIBERPY_CAND_SELECT pfnSelect;
    PVOID     pSelectUserData;
} LIBERPY_CAND_UI, *PLIBERPY_CAND_UI;

/* dict.c */
VOID LiberPyDictInit(VOID);
VOID LiberPyDictShutdown(VOID);
BOOL LiberPyDictAcquire(VOID);
VOID LiberPyDictRelease(VOID);
BOOL LiberPyDictEnsureLoaded(VOID);
LIBERPY_DICT_STATUS LiberPyDictGetLastStatus(VOID);
VOID LiberPyDictQuery(
    _In_z_ PCSTR pszRawPinyin,
    _Out_writes_(cchDisplay) PWSTR pszDisplay,
    _In_ UINT cchDisplay,
    _Out_writes_(uMaxCands) LIBERPY_CANDIDATE *pCands,
    _In_ UINT uMaxCands,
    _Out_ PUINT puCandCount);

/* core.c */
VOID LiberPyCoreInit(
    _Out_ PLIBERPY_CORE pCore,
    _In_opt_ PFN_LIBERPY_DICT_QUERY pfnDictQuery);
BOOL LiberPyCoreTestKey(
    _In_ const LIBERPY_CORE *pCore,
    _In_ const LIBERPY_KEY_EVENT *pKey);
VOID LiberPyCoreCancelShiftTap(
    _Inout_ PLIBERPY_CORE pCore);
VOID LiberPyCoreProcessKey(
    _Inout_ PLIBERPY_CORE pCore,
    _In_ const LIBERPY_KEY_EVENT *pKey,
    _Out_ PLIBERPY_KEY_RESULT pOut);
BOOL LiberPyCoreSelectCandidate(
    _Inout_ PLIBERPY_CORE pCore,
    _In_ UINT uCandIndex,
    _Out_ PLIBERPY_KEY_RESULT pOut);
VOID LiberPyCoreCompleteRaw(
    _Inout_ PLIBERPY_CORE pCore,
    _Out_ PLIBERPY_KEY_RESULT pOut);
VOID LiberPyCoreCancel(
    _Inout_ PLIBERPY_CORE pCore,
    _Out_ PLIBERPY_KEY_RESULT pOut);
VOID LiberPyCoreResetComposition(
    _Inout_ PLIBERPY_CORE pCore);
VOID LiberPyCoreToggleChineseMode(
    _Inout_ PLIBERPY_CORE pCore,
    _In_ BOOL bCommitRawIfComposing,
    _Out_ PLIBERPY_KEY_RESULT pOut);
VOID LiberPyCoreSetChineseMode(
    _Inout_ PLIBERPY_CORE pCore,
    _In_ BOOL bChineseMode,
    _In_ BOOL bCommitRawIfComposing,
    _Out_ PLIBERPY_KEY_RESULT pOut);
VOID LiberPyCoreSetOpen(
    _Inout_ PLIBERPY_CORE pCore,
    _In_ BOOL bOpen,
    _Out_ PLIBERPY_KEY_RESULT pOut);
VOID LiberPyCoreMakeSnapshot(
    _In_ const LIBERPY_CORE *pCore,
    _Out_ PLIBERPY_CAND_SNAPSHOT pSnap);

/* ui.c */
BOOL LiberPyUiRegisterClass(_In_ HINSTANCE hInst);
VOID LiberPyUiUnregisterClass(_In_ HINSTANCE hInst);
BOOL LiberPyUiIsValidAnchorRect(_In_opt_ const RECT *prcAnchor);
VOID LiberPyUiInit(
    _Out_ PLIBERPY_CAND_UI pUi,
    _In_opt_ HINSTANCE hInst,
    _In_opt_ PFN_LIBERPY_CAND_SELECT pfnSelect,
    _In_opt_ PVOID pSelectUserData);
VOID LiberPyUiDestroy(_Inout_ PLIBERPY_CAND_UI pUi);
VOID LiberPyUiHide(_Inout_ PLIBERPY_CAND_UI pUi);
BOOL LiberPyUiUpdate(
    _Inout_ PLIBERPY_CAND_UI pUi,
    _In_ const LIBERPY_CAND_SNAPSHOT *pSnap,
    _In_opt_ const RECT *prcAnchor,
    _In_ BOOL bAnchorValid,
    _In_opt_ HWND hwndOwner);

#ifdef __cplusplus
}
#endif
