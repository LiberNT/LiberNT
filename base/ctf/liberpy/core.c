/*
 * PROJECT:     LiberNT Simplified Chinese Pinyin TIP
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Pure Pinyin input state machine decoupled from UI, IMM32, and COM
 * COPYRIGHT:   Copyright 2026 Chenghao Liu <linkmecry@gmail.com>
 *              Copyright 2026 LiberNT
 */

#include "liberpy.h"
#include <string.h>

static
BOOL
IsShiftKey(_In_ UINT uVKey)
{
    UINT vk = LOBYTE(uVKey);
    return (vk == VK_SHIFT || vk == VK_LSHIFT || vk == VK_RSHIFT);
}

static
BOOL
IsChinesePunctuationKey(_In_ UINT vk, _In_ BOOL bShift)
{
    switch (vk)
    {
        case VK_OEM_COMMA:
        case VK_OEM_PERIOD:
        case VK_OEM_1:
        case VK_OEM_7:
            return TRUE;

        case VK_OEM_2:
        case '1':
        case '9':
        case '0':
            return bShift;

        case VK_OEM_4:
        case VK_OEM_6:
        case VK_OEM_5:
            return !bShift;

        default:
            return FALSE;
    }
}

static
BOOL
MapChinesePunctuation(
    _In_ UINT vk,
    _In_ BOOL bShift,
    _Inout_ PLIBERPY_CORE pCore,
    _Out_writes_(4) PWSTR pwszOut)
{
    pwszOut[0] = UNICODE_NULL;

    switch (vk)
    {
        case VK_OEM_COMMA:
            StringCchCopyW(pwszOut, 4, bShift ? L"《" : L"，");
            return TRUE;

        case VK_OEM_PERIOD:
            StringCchCopyW(pwszOut, 4, bShift ? L"》" : L"。");
            return TRUE;

        case VK_OEM_1:
            StringCchCopyW(pwszOut, 4, bShift ? L"：" : L"；");
            return TRUE;

        case VK_OEM_2:
            if (bShift)
            {
                StringCchCopyW(pwszOut, 4, L"？");
                return TRUE;
            }
            return FALSE;

        case VK_OEM_4:
            if (!bShift)
            {
                StringCchCopyW(pwszOut, 4, L"【");
                return TRUE;
            }
            return FALSE;

        case VK_OEM_6:
            if (!bShift)
            {
                StringCchCopyW(pwszOut, 4, L"】");
                return TRUE;
            }
            return FALSE;

        case VK_OEM_5:
            if (!bShift)
            {
                StringCchCopyW(pwszOut, 4, L"、");
                return TRUE;
            }
            return FALSE;

        case VK_OEM_7:
            if (bShift)
            {
                pCore->bDoubleQuoteOpen = !pCore->bDoubleQuoteOpen;
                StringCchCopyW(pwszOut, 4, pCore->bDoubleQuoteOpen ? L"“" : L"”");
            }
            else
            {
                pCore->bSingleQuoteOpen = !pCore->bSingleQuoteOpen;
                StringCchCopyW(pwszOut, 4, pCore->bSingleQuoteOpen ? L"‘" : L"’");
            }
            return TRUE;

        case '1':
            if (bShift)
            {
                StringCchCopyW(pwszOut, 4, L"！");
                return TRUE;
            }
            return FALSE;

        case '9':
            if (bShift)
            {
                StringCchCopyW(pwszOut, 4, L"（");
                return TRUE;
            }
            return FALSE;

        case '0':
            if (bShift)
            {
                StringCchCopyW(pwszOut, 4, L"）");
                return TRUE;
            }
            return FALSE;

        default:
            return FALSE;
    }
}

static
VOID
RefreshCandidates(_Inout_ PLIBERPY_CORE pCore)
{
    PFN_LIBERPY_DICT_QUERY pfnQuery;

    pCore->uCandCount = 0;
    pCore->uPageStart = 0;
    pCore->uSelected = 0;
    pCore->szDisplay[0] = UNICODE_NULL;

    if (pCore->uPinyinLen == 0)
        return;

    pfnQuery = pCore->pfnDictQuery ? pCore->pfnDictQuery : LiberPyDictQuery;
    pfnQuery(pCore->szPinyin,
             pCore->szDisplay,
             _countof(pCore->szDisplay),
             pCore->Cands,
             LIBERPY_MAX_CANDIDATES,
             &pCore->uCandCount);

    if (pCore->uCandCount > LIBERPY_MAX_CANDIDATES)
        pCore->uCandCount = LIBERPY_MAX_CANDIDATES;
}

static
VOID
ConsumePinyinPrefix(_Inout_ PLIBERPY_CORE pCore, _In_ UINT uConsumeChars)
{
    UINT src = 0;
    UINT letters = 0;
    UINT dst = 0;

    while (src < pCore->uPinyinLen && letters < uConsumeChars)
    {
        if (pCore->szPinyin[src] != '\'')
            ++letters;
        ++src;
    }
    while (src < pCore->uPinyinLen && pCore->szPinyin[src] == '\'')
        ++src;

    while (src < pCore->uPinyinLen)
        pCore->szPinyin[dst++] = pCore->szPinyin[src++];

    pCore->szPinyin[dst] = ANSI_NULL;
    pCore->uPinyinLen = dst;
}

static
VOID
CopyRawPinyinW(
    _In_ const LIBERPY_CORE *pCore,
    _Out_writes_(cchOut) PWSTR pwszOut,
    _In_ UINT cchOut)
{
    UINT i;
    UINT uLimit;

    if (cchOut == 0)
        return;

    uLimit = pCore->uPinyinLen;
    if (uLimit >= cchOut)
        uLimit = cchOut - 1;

    for (i = 0; i < uLimit; ++i)
        pwszOut[i] = (WCHAR)(BYTE)pCore->szPinyin[i];
    pwszOut[uLimit] = UNICODE_NULL;
}

VOID
LiberPyCoreResetComposition(_Inout_ PLIBERPY_CORE pCore)
{
    if (!pCore)
        return;

    pCore->bComposing = FALSE;
    pCore->uPinyinLen = 0;
    pCore->szPinyin[0] = ANSI_NULL;
    pCore->szDisplay[0] = UNICODE_NULL;
    pCore->uCandCount = 0;
    pCore->uPageStart = 0;
    pCore->uSelected = 0;
}

VOID
LiberPyCoreInit(
    _Out_ PLIBERPY_CORE pCore,
    _In_opt_ PFN_LIBERPY_DICT_QUERY pfnDictQuery)
{
    if (!pCore)
        return;

    ZeroMemory(pCore, sizeof(*pCore));
    pCore->bOpen = TRUE;
    pCore->bChineseMode = TRUE;
    pCore->bChinesePunct = TRUE;
    pCore->pfnDictQuery = pfnDictQuery;
}

VOID
LiberPyCoreCancelShiftTap(_Inout_ PLIBERPY_CORE pCore)
{
    if (pCore)
        pCore->bShiftTap = FALSE;
}

BOOL
LiberPyCoreTestKey(
    _In_ const LIBERPY_CORE *pCore,
    _In_ const LIBERPY_KEY_EVENT *pKey)
{
    UINT vk;

    if (!pCore || !pKey || !pCore->bOpen)
        return FALSE;

    vk = LOBYTE(pKey->uVKey);

    if (IsShiftKey(vk))
    {
        if (pKey->bCtrl || pKey->bAlt)
            return FALSE;
        if (!pKey->bKeyUp)
            return (!pKey->bRepeat && !pCore->bShiftTap) || (pKey->bRepeat && pCore->bShiftTap);
        return pCore->bShiftTap;
    }

    if (pKey->bKeyUp || pKey->bCtrl || pKey->bAlt)
        return FALSE;

    if (!pCore->bChineseMode)
        return FALSE;

    if (!pCore->bComposing)
    {
        if (pKey->bCapsLock)
            return FALSE;

        if (vk >= 'A' && vk <= 'Z' && !pKey->bShift)
            return TRUE;

        if (pCore->bChinesePunct && IsChinesePunctuationKey(vk, pKey->bShift))
            return TRUE;

        return FALSE;
    }

    if ((vk >= 'A' && vk <= 'Z' && !pKey->bShift) ||
        (vk >= '1' && vk <= '9' && !pKey->bShift) ||
        (vk == VK_OEM_7 && !pKey->bShift))
    {
        return TRUE;
    }

    switch (vk)
    {
        case VK_BACK:
        case VK_ESCAPE:
        case VK_RETURN:
        case VK_SPACE:
        case VK_OEM_MINUS:
        case VK_OEM_PLUS:
        case VK_OEM_COMMA:
        case VK_OEM_PERIOD:
        case VK_PRIOR:
        case VK_NEXT:
        case VK_LEFT:
        case VK_RIGHT:
        case VK_UP:
        case VK_DOWN:
        case VK_TAB:
            return TRUE;

        default:
            return FALSE;
    }
}

BOOL
LiberPyCoreSelectCandidate(
    _Inout_ PLIBERPY_CORE pCore,
    _In_ UINT uCandIndex,
    _Out_ PLIBERPY_KEY_RESULT pOut)
{
    WCHAR szSelected[LIBERPY_MAX_CAND_LEN];
    UINT uConsumed;

    if (pOut)
        ZeroMemory(pOut, sizeof(*pOut));

    if (!pCore || !pOut || !pCore->bComposing || uCandIndex >= pCore->uCandCount)
        return FALSE;

    StringCchCopyW(szSelected, _countof(szSelected), pCore->Cands[uCandIndex].szText);
    uConsumed = pCore->Cands[uCandIndex].uConsumed;
    if (uConsumed == 0)
        uConsumed = pCore->uPinyinLen;

    ConsumePinyinPrefix(pCore, uConsumed);
    StringCchCopyW(pOut->szCommit, _countof(pOut->szCommit), szSelected);
    pOut->bEaten = TRUE;

    if (pCore->uPinyinLen == 0)
    {
        LiberPyCoreResetComposition(pCore);
        pOut->uActions = LIBERPY_ACTION_COMMIT_TEXT | LIBERPY_ACTION_END_COMP | LIBERPY_ACTION_CLOSE_CANDIDATES;
    }
    else
    {
        RefreshCandidates(pCore);
        StringCchCopyW(pOut->szComp, _countof(pOut->szComp), pCore->szDisplay);
        pOut->uActions = LIBERPY_ACTION_COMMIT_TEXT | LIBERPY_ACTION_UPDATE_COMP | LIBERPY_ACTION_UPDATE_CANDIDATES;
    }

    return TRUE;
}

VOID
LiberPyCoreCompleteRaw(
    _Inout_ PLIBERPY_CORE pCore,
    _Out_ PLIBERPY_KEY_RESULT pOut)
{
    if (pOut)
        ZeroMemory(pOut, sizeof(*pOut));

    if (!pCore || !pOut || !pCore->bComposing)
        return;

    CopyRawPinyinW(pCore, pOut->szCommit, _countof(pOut->szCommit));
    LiberPyCoreResetComposition(pCore);
    pOut->bEaten = TRUE;
    pOut->uActions = LIBERPY_ACTION_END_COMP | LIBERPY_ACTION_CLOSE_CANDIDATES;
    if (pOut->szCommit[0] != UNICODE_NULL)
        pOut->uActions |= LIBERPY_ACTION_COMMIT_TEXT;
    else
        pOut->uActions |= LIBERPY_ACTION_CANCEL_COMP;
}

VOID
LiberPyCoreCancel(
    _Inout_ PLIBERPY_CORE pCore,
    _Out_ PLIBERPY_KEY_RESULT pOut)
{
    if (pOut)
        ZeroMemory(pOut, sizeof(*pOut));

    if (!pCore || !pOut || !pCore->bComposing)
        return;

    LiberPyCoreResetComposition(pCore);
    pOut->bEaten = TRUE;
    pOut->uActions = LIBERPY_ACTION_CANCEL_COMP | LIBERPY_ACTION_END_COMP | LIBERPY_ACTION_CLOSE_CANDIDATES;
}

VOID
LiberPyCoreToggleChineseMode(
    _Inout_ PLIBERPY_CORE pCore,
    _In_ BOOL bCommitRawIfComposing,
    _Out_ PLIBERPY_KEY_RESULT pOut)
{
    if (pOut)
        ZeroMemory(pOut, sizeof(*pOut));

    if (!pCore || !pOut)
        return;

    pCore->bShiftTap = FALSE;
    if (pCore->bComposing)
    {
        if (bCommitRawIfComposing)
            LiberPyCoreCompleteRaw(pCore, pOut);
        else
            LiberPyCoreCancel(pCore, pOut);
    }

    pCore->bChineseMode = !pCore->bChineseMode;
    pOut->bEaten = TRUE;
    pOut->uActions |= LIBERPY_ACTION_MODE_CHANGED;
}

VOID
LiberPyCoreSetChineseMode(
    _Inout_ PLIBERPY_CORE pCore,
    _In_ BOOL bChineseMode,
    _In_ BOOL bCommitRawIfComposing,
    _Out_ PLIBERPY_KEY_RESULT pOut)
{
    BOOL bNewMode = (bChineseMode != FALSE);

    if (pOut)
        ZeroMemory(pOut, sizeof(*pOut));

    if (!pCore || !pOut)
        return;

    if (pCore->bChineseMode == bNewMode)
        return;

    pCore->bShiftTap = FALSE;
    if (!bNewMode && pCore->bComposing)
    {
        if (bCommitRawIfComposing)
            LiberPyCoreCompleteRaw(pCore, pOut);
        else
            LiberPyCoreCancel(pCore, pOut);
    }

    pCore->bChineseMode = bNewMode;
    pOut->uActions |= LIBERPY_ACTION_MODE_CHANGED;
}

VOID
LiberPyCoreSetOpen(
    _Inout_ PLIBERPY_CORE pCore,
    _In_ BOOL bOpen,
    _Out_ PLIBERPY_KEY_RESULT pOut)
{
    BOOL bNewOpen = (bOpen != FALSE);

    if (pOut)
        ZeroMemory(pOut, sizeof(*pOut));

    if (!pCore || !pOut)
        return;

    if (pCore->bOpen == bNewOpen)
        return;

    pCore->bShiftTap = FALSE;
    if (!bNewOpen && pCore->bComposing)
        LiberPyCoreCancel(pCore, pOut);

    pCore->bOpen = bNewOpen;
    pOut->uActions |= LIBERPY_ACTION_MODE_CHANGED;
}

VOID
LiberPyCoreProcessKey(
    _Inout_ PLIBERPY_CORE pCore,
    _In_ const LIBERPY_KEY_EVENT *pKey,
    _Out_ PLIBERPY_KEY_RESULT pOut)
{
    UINT vk;

    if (pOut)
        ZeroMemory(pOut, sizeof(*pOut));

    if (!pCore || !pKey || !pOut || !pCore->bOpen)
        return;

    vk = LOBYTE(pKey->uVKey);

    if (IsShiftKey(vk))
    {
        if (pKey->bCtrl || pKey->bAlt)
        {
            pCore->bShiftTap = FALSE;
            return;
        }
        if (!pKey->bKeyUp)
        {
            if (!pKey->bRepeat && !pCore->bShiftTap)
            {
                pCore->bShiftTap = TRUE;
                pOut->bEaten = TRUE;
            }
            else if (pKey->bRepeat && pCore->bShiftTap)
            {
                pCore->bShiftTap = FALSE;
                pOut->bEaten = TRUE;
            }
            return;
        }
        if (pCore->bShiftTap)
        {
            LiberPyCoreToggleChineseMode(pCore, TRUE, pOut);
        }
        return;
    }

    if (!pKey->bKeyUp)
        pCore->bShiftTap = FALSE;

    if (!LiberPyCoreTestKey(pCore, pKey))
        return;

    pOut->bEaten = TRUE;

    if (!pCore->bComposing)
    {
        if (vk >= 'A' && vk <= 'Z' && !pKey->bShift)
        {
            pCore->bComposing = TRUE;
            pCore->uPinyinLen = 1;
            pCore->szPinyin[0] = (CHAR)('a' + (vk - 'A'));
            pCore->szPinyin[1] = ANSI_NULL;

            RefreshCandidates(pCore);
            StringCchCopyW(pOut->szComp, _countof(pOut->szComp), pCore->szDisplay);
            pOut->uActions = LIBERPY_ACTION_START_COMP | LIBERPY_ACTION_UPDATE_COMP | LIBERPY_ACTION_UPDATE_CANDIDATES;
        }
        else if (pCore->bChinesePunct)
        {
            WCHAR szPunct[4];
            if (MapChinesePunctuation(vk, pKey->bShift, pCore, szPunct))
            {
                StringCchCopyW(pOut->szCommit, _countof(pOut->szCommit), szPunct);
                pOut->uActions = LIBERPY_ACTION_COMMIT_TEXT;
            }
        }
        return;
    }

    if ((vk >= 'A' && vk <= 'Z' && !pKey->bShift) || (vk == VK_OEM_7 && !pKey->bShift))
    {
        if (pCore->uPinyinLen < LIBERPY_MAX_PINYIN)
        {
            CHAR ch = (vk == VK_OEM_7) ? '\'' : (CHAR)('a' + (vk - 'A'));
            if (ch != '\'' || (pCore->uPinyinLen > 0 && pCore->szPinyin[pCore->uPinyinLen - 1] != '\''))
            {
                pCore->szPinyin[pCore->uPinyinLen++] = ch;
                pCore->szPinyin[pCore->uPinyinLen] = ANSI_NULL;
            }
        }
        RefreshCandidates(pCore);
        StringCchCopyW(pOut->szComp, _countof(pOut->szComp), pCore->szDisplay);
        pOut->uActions = LIBERPY_ACTION_UPDATE_COMP | LIBERPY_ACTION_UPDATE_CANDIDATES;
    }
    else if (vk == VK_BACK && pCore->uPinyinLen > 1)
    {
        pCore->szPinyin[--pCore->uPinyinLen] = ANSI_NULL;
        RefreshCandidates(pCore);
        StringCchCopyW(pOut->szComp, _countof(pOut->szComp), pCore->szDisplay);
        pOut->uActions = LIBERPY_ACTION_UPDATE_COMP | LIBERPY_ACTION_UPDATE_CANDIDATES;
    }
    else if (vk == VK_BACK || vk == VK_ESCAPE)
    {
        LiberPyCoreCancel(pCore, pOut);
    }
    else if (vk == VK_SPACE && pCore->uSelected < pCore->uCandCount)
    {
        LiberPyCoreSelectCandidate(pCore, pCore->uSelected, pOut);
    }
    else if (vk == VK_RETURN || vk == VK_SPACE)
    {
        LiberPyCoreCompleteRaw(pCore, pOut);
    }
    else if (vk >= '1' && vk <= '9' && !pKey->bShift)
    {
        UINT idx = pCore->uPageStart + (vk - '1');
        if (idx < pCore->uCandCount)
            LiberPyCoreSelectCandidate(pCore, idx, pOut);
    }
    else if (vk == VK_OEM_PLUS || vk == VK_OEM_PERIOD || vk == VK_NEXT || vk == VK_TAB)
    {
        if (pCore->uPageStart + LIBERPY_PAGE_SIZE < pCore->uCandCount)
        {
            pCore->uPageStart += LIBERPY_PAGE_SIZE;
            pCore->uSelected = pCore->uPageStart;
            pOut->uActions = LIBERPY_ACTION_UPDATE_CANDIDATES;
        }
    }
    else if (vk == VK_OEM_MINUS || vk == VK_OEM_COMMA || vk == VK_PRIOR)
    {
        if (pCore->uPageStart >= LIBERPY_PAGE_SIZE)
        {
            pCore->uPageStart -= LIBERPY_PAGE_SIZE;
            pCore->uSelected = pCore->uPageStart;
            pOut->uActions = LIBERPY_ACTION_UPDATE_CANDIDATES;
        }
    }
    else if (vk == VK_RIGHT || vk == VK_DOWN)
    {
        if (pCore->uSelected + 1 < pCore->uCandCount)
        {
            pCore->uSelected++;
            pCore->uPageStart = (pCore->uSelected / LIBERPY_PAGE_SIZE) * LIBERPY_PAGE_SIZE;
            pOut->uActions = LIBERPY_ACTION_UPDATE_CANDIDATES;
        }
    }
    else if (vk == VK_LEFT || vk == VK_UP)
    {
        if (pCore->uSelected > 0)
        {
            pCore->uSelected--;
            pCore->uPageStart = (pCore->uSelected / LIBERPY_PAGE_SIZE) * LIBERPY_PAGE_SIZE;
            pOut->uActions = LIBERPY_ACTION_UPDATE_CANDIDATES;
        }
    }
}

VOID
LiberPyCoreMakeSnapshot(
    _In_ const LIBERPY_CORE *pCore,
    _Out_ PLIBERPY_CAND_SNAPSHOT pSnap)
{
    UINT i;
    UINT uCount = 0;

    if (!pSnap)
        return;

    ZeroMemory(pSnap, sizeof(*pSnap));
    if (!pCore || !pCore->bOpen || !pCore->bChineseMode || !pCore->bComposing || pCore->uPinyinLen == 0)
        return;

    pSnap->bVisible = TRUE;
    StringCchCopyW(pSnap->szDisplay, _countof(pSnap->szDisplay), pCore->szDisplay);
    pSnap->uCandCount = (pCore->uCandCount <= LIBERPY_MAX_CANDIDATES) ? pCore->uCandCount : LIBERPY_MAX_CANDIDATES;
    pSnap->uPageStart = (pSnap->uCandCount > 0 && pCore->uPageStart < pSnap->uCandCount) ? pCore->uPageStart : 0;
    pSnap->uSelected = (pSnap->uCandCount > 0 && pCore->uSelected < pSnap->uCandCount) ? pCore->uSelected : 0;

    for (i = pSnap->uPageStart; i < pSnap->uCandCount && uCount < LIBERPY_PAGE_SIZE; ++i)
    {
        StringCchCopyW(pSnap->szCands[uCount], _countof(pSnap->szCands[uCount]), pCore->Cands[i].szText);
        ++uCount;
    }
    pSnap->uPageCount = uCount;
}
