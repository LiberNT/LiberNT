/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the application compatibility exports that no header has
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define KEPT 0xdead

static PVOID
Find(PCSTR Name, BOOL Base)
{
    PVOID Function = GetProcAddress(GetModuleHandleW(L"kernel32.dll"), Name);

    ok(Function != NULL, "kernel32 has no %s\n", Name);
    ok(!GetProcAddress(GetModuleHandleW(L"kernelbase.dll"), Name) == !Base, "%s in kernelbase\n", Name);
    return Function;
}

#define ok_call(Call, Expected) \
    do \
    { \
        BOOL Result; \
        SetLastError(KEPT); \
        Result = (Call); \
        ok(Result == (Expected), #Call " gave %d\n", Result); \
        ok(GetLastError() == KEPT, #Call ": error %lu\n", GetLastError()); \
    } while (0)

START_TEST(AppCompatCache)
{
    static const PCSTR Missing[] = { "BaseCheckRunApp", "BasepCheckBadapp", "BaseReadAppCompatDataForProcess", "BaseFreeAppCompatDataForProcess" };
    BOOL (WINAPI *pCheck)(PCWSTR, HANDLE, PCWSTR, PULONG) = Find("BaseCheckAppcompatCache", TRUE);
    BOOL (WINAPI *pUpdate)(PCWSTR, HANDLE, BOOL) = Find("BaseUpdateAppcompatCache", TRUE);
    BOOL (WINAPI *pInit)(void) = Find("BaseInitAppcompatCacheSupport", TRUE);
    BOOL (WINAPI *pCleanup)(BOOL) = Find("BaseCleanupAppcompatCacheSupport", TRUE);
    BOOL (WINAPI *pFlush)(void) = Find("BaseFlushAppcompatCache", TRUE);
    BOOL (WINAPI *pDump)(void) = Find("BaseDumpAppcompatCache", TRUE);
    BOOL (WINAPI *pDisabled)(void) = Find("BaseIsAppcompatInfrastructureDisabled", TRUE);
    BOOL (WINAPI *pSetMode)(BOOL) = Find("SetTermsrvAppInstallMode", FALSE);
    WCHAR Path[MAX_PATH];
    ULONG Reason = 77, i;
    HANDLE File;

    for (i = 0; i < RTL_NUMBER_OF(Missing); i++)
        ok(!GetProcAddress(GetModuleHandleW(L"kernel32.dll"), Missing[i]), "kernel32 has %s\n", Missing[i]);
    if (!pCheck || !pUpdate || !pInit || !pCleanup || !pFlush || !pDump || !pDisabled || !pSetMode)
        return;

    GetModuleFileNameW(NULL, Path, RTL_NUMBER_OF(Path));
    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());

    ok_call(pCheck(Path, File, NULL, &Reason), FALSE);
    ok_call(pCheck(Path, File, L"__COMPAT_LAYER=WinXP\0", &Reason), FALSE);
    ok_call(pCheck(Path, File, NULL, NULL), FALSE);
    ok_call(pCheck(NULL, File, NULL, &Reason), FALSE);
    ok_call(pCheck(L"nosuch", INVALID_HANDLE_VALUE, NULL, &Reason), FALSE);
    ok_long(Reason, 77);
    ok_call(pUpdate(Path, File, FALSE), FALSE);
    ok_call(pUpdate(Path, File, TRUE), TRUE);
    ok_call(pUpdate(NULL, File, FALSE), FALSE);
    ok_call(pInit(), TRUE);
    ok_call(pCleanup(FALSE), TRUE);
    ok_call(pCleanup(TRUE), TRUE);
    ok_call(pFlush(), TRUE);
    ok_call(pDump(), TRUE);
    ok_call(pDisabled(), FALSE);
    ok_call(pSetMode(TRUE), FALSE);
    ok_call(pSetMode(FALSE), FALSE);
    CloseHandle(File);
}
