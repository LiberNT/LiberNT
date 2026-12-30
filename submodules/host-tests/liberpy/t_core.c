/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise the pure LiberPy core state machine with mock and built-in dictionaries
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define WIN32_LEAN_AND_MEAN
#include "base/ctf/liberpy/dict.c"
#include "base/ctf/liberpy/core.c"

static UINT Checks, Failures;
#define CHECK(e) do { \
    ++Checks; \
    if (!(e)) { \
        ++Failures; \
        fprintf(stderr, "%d: check failed: %s\n", __LINE__, #e); \
    } \
} while (0)

/* Minimal stubs so dict.c falls back to built-in vocabulary in Part B. */
VOID WINAPI InitializeCriticalSection(LPCRITICAL_SECTION Lock) { (void)Lock; }
VOID WINAPI DeleteCriticalSection(LPCRITICAL_SECTION Lock) { (void)Lock; }
VOID WINAPI EnterCriticalSection(LPCRITICAL_SECTION Lock) { (void)Lock; }
VOID WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Lock) { (void)Lock; }
DWORD WINAPI GetLastError(VOID) { return ERROR_FILE_NOT_FOUND; }
HANDLE WINAPI GetCurrentProcess(VOID) { return (HANDLE)(ULONG_PTR)-1; }
BOOL WINAPI IsWow64Process(HANDLE Process, PBOOL Wow64)
{
    (void)Process;
    if (!Wow64)
        return FALSE;
    *Wow64 = FALSE;
    return TRUE;
}
UINT WINAPI GetSystemDirectoryW(LPWSTR Path, UINT Size)
{
    if (Size < 4)
        return 0;
    wcscpy(Path, L"sys");
    return 3;
}
UINT WINAPI GetSystemWindowsDirectoryW(LPWSTR Path, UINT Size)
{
    if (Size < 4)
        return 0;
    wcscpy(Path, L"win");
    return 3;
}
HANDLE WINAPI CreateFileW(LPCWSTR Name, DWORD Access, DWORD Share, LPSECURITY_ATTRIBUTES Attr,
                          DWORD Mode, DWORD Flags, HANDLE Template)
{
    (void)Name; (void)Access; (void)Share; (void)Attr; (void)Mode; (void)Flags; (void)Template;
    return INVALID_HANDLE_VALUE;
}
BOOL WINAPI GetFileSizeEx(HANDLE File, PLARGE_INTEGER Size) { (void)File; (void)Size; return FALSE; }
HANDLE WINAPI CreateFileMappingW(HANDLE File, LPSECURITY_ATTRIBUTES Attr, DWORD Protect,
                                 DWORD High, DWORD Low, LPCWSTR Name)
{
    (void)File; (void)Attr; (void)Protect; (void)High; (void)Low; (void)Name;
    return NULL;
}
LPVOID WINAPI MapViewOfFile(HANDLE Mapping, DWORD Access, DWORD High, DWORD Low, SIZE_T Size)
{
    (void)Mapping; (void)Access; (void)High; (void)Low; (void)Size;
    return NULL;
}
BOOL WINAPI UnmapViewOfFile(LPCVOID View) { (void)View; return TRUE; }
BOOL WINAPI CloseHandle(HANDLE Handle) { (void)Handle; return TRUE; }

static VOID MockDictQuery(
    _In_z_ PCSTR Raw,
    _Out_writes_(Capacity) PWSTR Display,
    _In_ UINT Capacity,
    _Out_writes_(Limit) LIBERPY_CANDIDATE *Candidates,
    _In_ UINT Limit,
    _Out_ PUINT Count)
{
    static const LIBERPY_CANDIDATE Ni[] = {
        { L"你", 2 }, { L"尼", 2 }, { L"泥", 2 }, { L"拟", 2 }, { L"妮", 2 }, { L"倪", 2 },
        { L"逆", 2 }, { L"腻", 2 }, { L"霓", 2 }, { L"匿", 2 }, { L"溺", 2 }
    };
    static const LIBERPY_CANDIDATE Phrase[] = { { L"你好", 5 }, { L"你", 2 } };
    UINT i;

    for (i = 0; Raw[i] && i + 1 < Capacity; ++i)
        Display[i] = (WCHAR)(BYTE)Raw[i];
    Display[i] = UNICODE_NULL;
    *Count = 0;

    if (!strcmp(Raw, "ni") && Limit >= _countof(Ni))
    {
        memcpy(Candidates, Ni, sizeof(Ni));
        *Count = _countof(Ni);
    }
    else if ((!strcmp(Raw, "ni'hao") || !strcmp(Raw, "nihao")) && Limit >= _countof(Phrase))
    {
        StringCchCopyW(Display, Capacity, L"ni'hao");
        memcpy(Candidates, Phrase, sizeof(Phrase));
        *Count = _countof(Phrase);
    }
    else if (!strcmp(Raw, "hao") && Limit >= 1)
    {
        Candidates[0] = (LIBERPY_CANDIDATE){ L"好", 3 };
        *Count = 1;
    }
}

static LIBERPY_KEY_EVENT MakeKey(UINT vk, BOOL keyUp, BOOL shift, BOOL ctrl, BOOL alt, BOOL caps)
{
    LIBERPY_KEY_EVENT ev;
    ZeroMemory(&ev, sizeof(ev));
    ev.uVKey = vk;
    ev.bKeyUp = keyUp;
    ev.bShift = shift;
    ev.bCtrl = ctrl;
    ev.bAlt = alt;
    ev.bCapsLock = caps;
    return ev;
}

static LIBERPY_KEY_RESULT SendKey(PLIBERPY_CORE pCore, UINT vk)
{
    LIBERPY_KEY_EVENT ev = MakeKey(vk, FALSE, FALSE, FALSE, FALSE, FALSE);
    LIBERPY_KEY_RESULT res;
    BOOL tested = LiberPyCoreTestKey(pCore, &ev);
    LiberPyCoreProcessKey(pCore, &ev, &res);
    CHECK(tested == res.bEaten);
    return res;
}

static VOID TypeWord(PLIBERPY_CORE pCore, PCSTR psz)
{
    UINT i;
    for (i = 0; psz[i]; ++i)
    {
        UINT vk = (psz[i] == '\'') ? VK_OEM_7 : (UINT)psz[i];
        LIBERPY_KEY_RESULT res = SendKey(pCore, vk);
        CHECK(res.bEaten);
        CHECK((res.uActions & LIBERPY_ACTION_COMMIT_TEXT) == 0);
    }
}

static VOID TestMockCore(VOID)
{
    LIBERPY_CORE Core;
    LIBERPY_KEY_EVENT ev;
    LIBERPY_KEY_RESULT res;
    LIBERPY_CAND_SNAPSHOT snap;
    UINT i;

    LiberPyCoreInit(&Core, MockDictQuery);

    /* Ignored modifiers and key-up */
    ev = MakeKey('N', TRUE, FALSE, FALSE, FALSE, FALSE);
    CHECK(!LiberPyCoreTestKey(&Core, &ev));
    ev = MakeKey('N', FALSE, FALSE, TRUE, FALSE, FALSE);
    CHECK(!LiberPyCoreTestKey(&Core, &ev));
    ev = MakeKey('N', FALSE, FALSE, FALSE, TRUE, FALSE);
    CHECK(!LiberPyCoreTestKey(&Core, &ev));
    ev = MakeKey('N', FALSE, FALSE, FALSE, FALSE, TRUE);
    CHECK(!LiberPyCoreTestKey(&Core, &ev));
    ev = MakeKey('N', FALSE, TRUE, FALSE, FALSE, FALSE);
    CHECK(!LiberPyCoreTestKey(&Core, &ev));

    /* Full typing, paging, navigation, and Space commit */
    res = SendKey(&Core, 'N');
    CHECK(res.uActions == (LIBERPY_ACTION_START_COMP | LIBERPY_ACTION_UPDATE_COMP | LIBERPY_ACTION_UPDATE_CANDIDATES));
    CHECK(!wcscmp(res.szComp, L"n"));

    res = SendKey(&Core, 'I');
    CHECK(res.uActions == (LIBERPY_ACTION_UPDATE_COMP | LIBERPY_ACTION_UPDATE_CANDIDATES));
    CHECK(!wcscmp(res.szComp, L"ni"));
    CHECK(Core.uCandCount == 11 && Core.uPageStart == 0 && Core.uSelected == 0);

    LiberPyCoreMakeSnapshot(&Core, &snap);
    CHECK(snap.bVisible && snap.uPageCount == LIBERPY_PAGE_SIZE && !wcscmp(snap.szCands[0], L"你"));

    res = SendKey(&Core, VK_NEXT);
    CHECK(res.uActions == LIBERPY_ACTION_UPDATE_CANDIDATES);
    CHECK(Core.uPageStart == 9 && Core.uSelected == 9);
    LiberPyCoreMakeSnapshot(&Core, &snap);
    CHECK(snap.uPageCount == 2 && !wcscmp(snap.szCands[0], L"匿") && !wcscmp(snap.szCands[1], L"溺"));

    /* At last page: Next stays eaten without changing state; out-of-range digit eaten without commit */
    res = SendKey(&Core, VK_NEXT);
    CHECK(res.bEaten && res.uActions == LIBERPY_ACTION_NONE);
    res = SendKey(&Core, '3');
    CHECK(res.bEaten && res.uActions == LIBERPY_ACTION_NONE && Core.bComposing);

    res = SendKey(&Core, VK_PRIOR);
    CHECK(res.uActions == LIBERPY_ACTION_UPDATE_CANDIDATES && Core.uPageStart == 0 && Core.uSelected == 0);
    res = SendKey(&Core, VK_PRIOR);
    CHECK(res.bEaten && res.uActions == LIBERPY_ACTION_NONE);

    res = SendKey(&Core, VK_RIGHT);
    CHECK(res.uActions == LIBERPY_ACTION_UPDATE_CANDIDATES && Core.uSelected == 1);
    res = SendKey(&Core, VK_SPACE);
    CHECK(res.uActions == (LIBERPY_ACTION_COMMIT_TEXT | LIBERPY_ACTION_END_COMP | LIBERPY_ACTION_CLOSE_CANDIDATES));
    CHECK(!wcscmp(res.szCommit, L"尼") && !Core.bComposing);

    /* Digit selection on page 2 */
    TypeWord(&Core, "NI");
    res = SendKey(&Core, VK_OEM_PLUS);
    CHECK(res.uActions == LIBERPY_ACTION_UPDATE_CANDIDATES && Core.uPageStart == 9);
    res = SendKey(&Core, '2');
    CHECK(!wcscmp(res.szCommit, L"溺") && !Core.bComposing);

    /* Segmented commit with manual apostrophe: commit "你" while continuing "hao" */
    TypeWord(&Core, "NI'HAO");
    res = SendKey(&Core, '2');
    CHECK(res.uActions == (LIBERPY_ACTION_COMMIT_TEXT | LIBERPY_ACTION_UPDATE_COMP | LIBERPY_ACTION_UPDATE_CANDIDATES));
    CHECK(!wcscmp(res.szCommit, L"你") && !wcscmp(res.szComp, L"hao") && Core.bComposing);
    res = SendKey(&Core, VK_SPACE);
    CHECK(res.uActions == (LIBERPY_ACTION_COMMIT_TEXT | LIBERPY_ACTION_END_COMP | LIBERPY_ACTION_CLOSE_CANDIDATES));
    CHECK(!wcscmp(res.szCommit, L"好") && !Core.bComposing);

    /* Segmented commit then Esc: cancels only remaining "hao" */
    TypeWord(&Core, "NI'HAO");
    res = SendKey(&Core, '2');
    CHECK(!wcscmp(res.szCommit, L"你") && !wcscmp(res.szComp, L"hao"));
    res = SendKey(&Core, VK_ESCAPE);
    CHECK(res.uActions == (LIBERPY_ACTION_CANCEL_COMP | LIBERPY_ACTION_END_COMP | LIBERPY_ACTION_CLOSE_CANDIDATES));
    CHECK(res.szCommit[0] == UNICODE_NULL && !Core.bComposing);

    /* Enter commits raw user string without auto-inserted apostrophes */
    TypeWord(&Core, "NIHAO");
    CHECK(!wcscmp(Core.szDisplay, L"ni'hao"));
    res = SendKey(&Core, VK_RETURN);
    CHECK(res.uActions == (LIBERPY_ACTION_COMMIT_TEXT | LIBERPY_ACTION_END_COMP | LIBERPY_ACTION_CLOSE_CANDIDATES));
    CHECK(!wcscmp(res.szCommit, L"nihao"));

    /* Enter preserves manual apostrophe typed by user */
    TypeWord(&Core, "NI'HAO");
    res = SendKey(&Core, VK_RETURN);
    CHECK(!wcscmp(res.szCommit, L"ni'hao"));

    /* Duplicate apostrophes are ignored */
    TypeWord(&Core, "NI''HAO");
    CHECK(!strcmp(Core.szPinyin, "ni'hao"));
    res = SendKey(&Core, VK_ESCAPE);
    CHECK(!Core.bComposing);

    /* Backspace shrinks then cancels on last character */
    TypeWord(&Core, "NI");
    res = SendKey(&Core, VK_BACK);
    CHECK(res.uActions == (LIBERPY_ACTION_UPDATE_COMP | LIBERPY_ACTION_UPDATE_CANDIDATES));
    CHECK(!wcscmp(res.szComp, L"n"));
    res = SendKey(&Core, VK_BACK);
    CHECK(res.uActions == (LIBERPY_ACTION_CANCEL_COMP | LIBERPY_ACTION_END_COMP | LIBERPY_ACTION_CLOSE_CANDIDATES));
    CHECK(!Core.bComposing);

    /* Max pinyin length cap */
    for (i = 0; i < LIBERPY_MAX_PINYIN + 6; ++i)
        SendKey(&Core, 'A');
    CHECK(Core.uPinyinLen == LIBERPY_MAX_PINYIN && Core.szPinyin[LIBERPY_MAX_PINYIN] == ANSI_NULL);
    SendKey(&Core, VK_ESCAPE);
    CHECK(!Core.bComposing);

    /* Chinese punctuation including paired quotes */
    res = SendKey(&Core, VK_OEM_COMMA);
    CHECK(res.uActions == LIBERPY_ACTION_COMMIT_TEXT && !wcscmp(res.szCommit, L"，"));
    res = SendKey(&Core, VK_OEM_PERIOD);
    CHECK(!wcscmp(res.szCommit, L"。"));
    ev = MakeKey(VK_OEM_7, FALSE, TRUE, FALSE, FALSE, FALSE);
    LiberPyCoreProcessKey(&Core, &ev, &res);
    CHECK(res.bEaten && !wcscmp(res.szCommit, L"“"));
    LiberPyCoreProcessKey(&Core, &ev, &res);
    CHECK(res.bEaten && !wcscmp(res.szCommit, L"”"));
    ev = MakeKey('1', FALSE, TRUE, FALSE, FALSE, FALSE);
    LiberPyCoreProcessKey(&Core, &ev, &res);
    CHECK(res.bEaten && !wcscmp(res.szCommit, L"！"));

    /* Single-tap Shift toggles once; repeated TestKeyUp does not mutate state */
    TypeWord(&Core, "NI");
    ev = MakeKey(VK_SHIFT, FALSE, TRUE, FALSE, FALSE, FALSE);
    CHECK(LiberPyCoreTestKey(&Core, &ev));
    CHECK(!Core.bShiftTap);
    LiberPyCoreProcessKey(&Core, &ev, &res);
    CHECK(res.bEaten && Core.bShiftTap && Core.bChineseMode);
    ev = MakeKey(VK_SHIFT, TRUE, FALSE, FALSE, FALSE, FALSE);
    CHECK(LiberPyCoreTestKey(&Core, &ev));
    CHECK(LiberPyCoreTestKey(&Core, &ev));
    CHECK(Core.bChineseMode && Core.bComposing);
    LiberPyCoreProcessKey(&Core, &ev, &res);
    CHECK(res.bEaten && !Core.bChineseMode && !Core.bComposing);
    CHECK(!wcscmp(res.szCommit, L"ni"));
    CHECK((res.uActions & LIBERPY_ACTION_MODE_CHANGED) != 0);

    /* English mode passes letters through */
    ev = MakeKey('N', FALSE, FALSE, FALSE, FALSE, FALSE);
    CHECK(!LiberPyCoreTestKey(&Core, &ev));

    /* Tap Shift again -> back to Chinese mode */
    ev = MakeKey(VK_SHIFT, FALSE, TRUE, FALSE, FALSE, FALSE);
    LiberPyCoreProcessKey(&Core, &ev, &res);
    ev = MakeKey(VK_SHIFT, TRUE, FALSE, FALSE, FALSE, FALSE);
    LiberPyCoreProcessKey(&Core, &ev, &res);
    CHECK(Core.bChineseMode);

    /* Shift + A cancels Shift tap and does not toggle mode */
    ev = MakeKey(VK_SHIFT, FALSE, TRUE, FALSE, FALSE, FALSE);
    LiberPyCoreProcessKey(&Core, &ev, &res);
    CHECK(Core.bShiftTap);
    ev = MakeKey('A', FALSE, TRUE, FALSE, FALSE, FALSE);
    LiberPyCoreProcessKey(&Core, &ev, &res);
    CHECK(!res.bEaten && !Core.bShiftTap);
    ev = MakeKey(VK_SHIFT, TRUE, FALSE, FALSE, FALSE, FALSE);
    CHECK(!LiberPyCoreTestKey(&Core, &ev));
    CHECK(Core.bChineseMode);

    /* Close cancels active composition while preserving bChineseMode */
    TypeWord(&Core, "NI");
    LiberPyCoreSetOpen(&Core, FALSE, &res);
    CHECK(!Core.bOpen && Core.bChineseMode && !Core.bComposing && (res.uActions & LIBERPY_ACTION_CANCEL_COMP));
    CHECK(!LiberPyCoreTestKey(&Core, &ev));

    /* SetChineseMode while closed keeps bOpen == FALSE */
    LiberPyCoreSetChineseMode(&Core, FALSE, TRUE, &res);
    CHECK(!Core.bOpen && !Core.bChineseMode && (res.uActions & LIBERPY_ACTION_MODE_CHANGED));
    /* Idempotent SetChineseMode is a no-op */
    LiberPyCoreSetChineseMode(&Core, FALSE, TRUE, &res);
    CHECK(!Core.bOpen && !Core.bChineseMode && res.uActions == LIBERPY_ACTION_NONE);

    /* Reopen preserves bChineseMode == FALSE */
    LiberPyCoreSetOpen(&Core, TRUE, &res);
    CHECK(Core.bOpen && !Core.bChineseMode && (res.uActions & LIBERPY_ACTION_MODE_CHANGED));
    ev = MakeKey('N', FALSE, FALSE, FALSE, FALSE, FALSE);
    CHECK(!LiberPyCoreTestKey(&Core, &ev));

    /* SetChineseMode(TRUE) while open re-enables Chinese input; switching to FALSE mid-composition commits raw */
    LiberPyCoreSetChineseMode(&Core, TRUE, TRUE, &res);
    CHECK(Core.bOpen && Core.bChineseMode && (res.uActions & LIBERPY_ACTION_MODE_CHANGED));
    TypeWord(&Core, "NI");
    LiberPyCoreSetChineseMode(&Core, FALSE, TRUE, &res);
    CHECK(Core.bOpen && !Core.bChineseMode && !Core.bComposing);
    CHECK(!wcscmp(res.szCommit, L"ni") && (res.uActions & LIBERPY_ACTION_COMMIT_TEXT) && (res.uActions & LIBERPY_ACTION_MODE_CHANGED));
}

static VOID TestBuiltinRealDict(VOID)
{
    LIBERPY_CORE Core;
    LIBERPY_KEY_RESULT res;

    LiberPyDictInit();
    CHECK(LiberPyDictAcquire());
    LiberPyCoreInit(&Core, NULL);

    TypeWord(&Core, "NIHAO");
    CHECK(!wcscmp(Core.szDisplay, L"ni'hao"));
    res = SendKey(&Core, VK_SPACE);
    CHECK(!wcscmp(res.szCommit, L"你好") && !Core.bComposing);

    TypeWord(&Core, "NH");
    res = SendKey(&Core, VK_SPACE);
    CHECK(!wcscmp(res.szCommit, L"你好") && !Core.bComposing);

    TypeWord(&Core, "ZHONGWEN");
    res = SendKey(&Core, VK_SPACE);
    CHECK(!wcscmp(res.szCommit, L"中文") && !Core.bComposing);

    TypeWord(&Core, "SRF");
    res = SendKey(&Core, VK_SPACE);
    CHECK(!wcscmp(res.szCommit, L"输入法") && !Core.bComposing);

    TypeWord(&Core, "NIHAOSHIJIE");
    res = SendKey(&Core, VK_SPACE);
    CHECK(!wcscmp(res.szCommit, L"你好世界") && !Core.bComposing);

    TypeWord(&Core, "XI'AN");
    res = SendKey(&Core, '1');
    CHECK(!wcscmp(res.szCommit, L"西") && !wcscmp(res.szComp, L"an") && Core.bComposing);
    res = SendKey(&Core, VK_ESCAPE);
    CHECK(!Core.bComposing && res.szCommit[0] == UNICODE_NULL);

    LiberPyDictRelease();
    LiberPyDictShutdown();
}

int main(void)
{
    TestMockCore();
    TestBuiltinRealDict();
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
