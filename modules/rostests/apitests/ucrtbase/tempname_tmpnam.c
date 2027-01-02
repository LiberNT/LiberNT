/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test plain tmpnam temporary path generation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <direct.h>
#include <errno.h>
#include <io.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

typedef DWORD (WINAPI *PFN_GETTEMPPATH2A)(DWORD, LPSTR);
typedef DWORD (WINAPI *PFN_GETTEMPPATH2W)(DWORD, LPWSTR);

static void Base36(unsigned long Value, char Out[16])
{
    static const char Digits[] = "0123456789abcdefghijklmnopqrstuvwxyz";
    char Reverse[16];
    size_t Count = 0;
    size_t i;

    do
    {
        Reverse[Count++] = Digits[Value % 36];
        Value /= 36;
    } while (Value != 0);
    for (i = 0; i < Count; i++)
        Out[i] = Reverse[Count - i - 1];
    Out[Count] = 0;
}

static void CheckTmpnamPath8(PFN_GETTEMPPATH2A pGetTempPath2A, const char *Name, const char *Path,
                             char Marker, const char *Unique)
{
    char Temp[MAX_PATH];
    char Pid[16];
    const char *Tail;
    DWORD Length;

    Length = pGetTempPath2A(ARRAY_SIZE(Temp), Temp);
    ok(Length != 0 && Length < ARRAY_SIZE(Temp), "%s temp path length %lu\n", Name, (unsigned long)Length);
    ok(strncmp(Path, Temp, Length) == 0, "%s temp prefix mismatch\n", Name);
    Tail = Path + Length;
    Base36(GetCurrentProcessId(), Pid);
    ok(Tail[0] == Marker, "%s marker %02x\n", Name, (unsigned char)Tail[0]);
    {
        char Expected[32];
        sprintf(Expected, "%c%s.%s", Marker, Pid, Unique);
        ok(strcmp(Tail, Expected) == 0, "%s name suffix mismatch\n", Name);
    }
    ok(_access(Path, 0) == -1, "%s file exists\n", Name);
}

static void CheckTmpnamPathW(PFN_GETTEMPPATH2W pGetTempPath2W, const char *Name, const wchar_t *Path,
                             wchar_t Marker, const wchar_t *Unique)
{
    wchar_t Temp[MAX_PATH];
    char Pid[16];
    const wchar_t *Tail;
    DWORD Length;
    size_t i;

    Length = pGetTempPath2W(ARRAY_SIZE(Temp), Temp);
    ok(Length != 0 && Length < ARRAY_SIZE(Temp), "%s temp path length %lu\n", Name, (unsigned long)Length);
    ok(wcsncmp(Path, Temp, Length) == 0, "%s temp prefix mismatch\n", Name);
    Tail = Path + Length;
    Base36(GetCurrentProcessId(), Pid);
    ok(Tail[0] == Marker, "%s marker %04x\n", Name, (unsigned)Tail[0]);
    {
        wchar_t Expected[32];
        char NarrowExpected[32];
        sprintf(NarrowExpected, "%c%s.", Marker == L'v' ? 'v' : '?', Pid);
        for (i = 0; NarrowExpected[i]; i++) Expected[i] = (wchar_t)NarrowExpected[i];
        Expected[i] = 0;
        wcscat(Expected, Unique);
        ok(wcscmp(Tail, Expected) == 0, "%s name suffix mismatch\n", Name);
    }
    ok(_waccess(Path, 0) == -1, "%s file exists\n", Name);
}

START_TEST(tempname_tmpnam)
{
    char Narrow[L_tmpnam];
    wchar_t Wide[L_tmpnam];
    const char *StaticFirst;
    const char *StaticSecond;
    char *Result;
    wchar_t *WideResult;
    int i;
    HMODULE Kernel32 = GetModuleHandleW(L"kernel32.dll");
    PFN_GETTEMPPATH2A pGetTempPath2A = (PFN_GETTEMPPATH2A)GetProcAddress(Kernel32, "GetTempPath2A");
    PFN_GETTEMPPATH2W pGetTempPath2W = (PFN_GETTEMPPATH2W)GetProcAddress(Kernel32, "GetTempPath2W");

    if (!pGetTempPath2A || !pGetTempPath2W)
    {
        skip("GetTempPath2A/W are not exported\n");
        return;
    }

    _mkdir("tn-env");
    _putenv("TMP=tn-env");

    errno = 7;
    StaticFirst = tmpnam(NULL);
    ok(StaticFirst != NULL, "narrow null first result\n");
    ok(errno == 7, "narrow null first errno %d\n", errno);
    if (StaticFirst)
        CheckTmpnamPath8(pGetTempPath2A, "narrow-null-first", StaticFirst, 's', "0");

    memset(Narrow, 0x55, sizeof(Narrow));
    errno = 7;
    Result = tmpnam(Narrow);
    ok(Result == Narrow, "narrow buffer result %p expected %p\n", Result, Narrow);
    ok(errno == 7, "narrow buffer errno %d\n", errno);
    CheckTmpnamPath8(pGetTempPath2A, "narrow-buffer", Narrow, 's', "1");
    ok(StaticFirst == NULL || strcmp(StaticFirst, Narrow) != 0, "narrow names not unique\n");

    errno = 7;
    StaticSecond = tmpnam(NULL);
    ok(StaticSecond != NULL, "narrow null second result\n");
    ok(StaticSecond == StaticFirst, "narrow static buffers differ\n");
    ok(errno == 7, "narrow null second errno %d\n", errno);
    if (StaticSecond)
        CheckTmpnamPath8(pGetTempPath2A, "narrow-null-second", StaticSecond, 's', "2");

    errno = 7;
    WideResult = _wtmpnam(NULL);
    ok(WideResult != NULL, "wide null first result\n");
    ok(errno == 7, "wide null first errno %d\n", errno);
    if (WideResult)
        CheckTmpnamPathW(pGetTempPath2W, "wide-null-first", WideResult, L'v', L"0");

    for (i = 0; i < L_tmpnam; i++)
        Wide[i] = 0x5555;
    errno = 7;
    WideResult = _wtmpnam(Wide);
    ok(WideResult == Wide, "wide buffer result %p expected %p\n", WideResult, Wide);
    ok(errno == 7, "wide buffer errno %d\n", errno);
    CheckTmpnamPathW(pGetTempPath2W, "wide-buffer", Wide, L'v', L"1");

    _rmdir("tn-env");
}
