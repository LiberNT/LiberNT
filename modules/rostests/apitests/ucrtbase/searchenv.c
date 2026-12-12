/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Validate environment path searching
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include "path_testlib.h"

START_TEST(searchenv)
{
    static const struct { const char *File; const char *Env; int Errno; unsigned Handler; const char *Expected; } Cases[] =
    {
        { "curhit.txt", "PATHPROBEUNSET", 7, 0, "<CWD>\\curhit.txt" },
        { "bothhit.txt", "PPDIR", 7, 0, "<CWD>\\bothhit.txt" },
        { "dirhit.txt", "PPDIR", 7, 0, "sd\\dirhit.txt" },
        { "secondhit.txt", "PPMULTI", 7, 0, "se\\secondhit.txt" },
        { "dirhit.txt", "PPQUOTED", 7, 0, "sd\\dirhit.txt" },
        { "dirhit.txt", "PPSLASH", 7, 0, "sd/dirhit.txt" },
        { "dirhit.txt", "PPBACK", 7, 0, "sd\\dirhit.txt" },
        { "nothere.txt", "PPDIR", ENOENT, 0, "" },
        { "dirhit.txt", "PATHPROBEUNSET", ENOENT, 0, "" },
        { "dirhit.txt", "PPEMPTYVALUE", ENOENT, 0, "" },
        { "sd\\dirhit.txt", "PPDIR", 7, 0, "<CWD>\\sd\\dirhit.txt" },
        { "dirhit.txt", "ppdir", 7, 0, "sd\\dirhit.txt" },
        { "", "PPDIR", ENOENT, 0, "" },
    };
    char Original[MAX_PATH];
    unsigned int Index;

    if (!StartPathDirectoryA(Original, ARRAYSIZE(Original)))
    {
        ok(0, "failed to create a test directory\n");
        return;
    }
    CreateProbeFileA("curhit.txt"); CreateProbeFileA("bothhit.txt");
    CreateDirectoryA("sd", NULL); CreateDirectoryA("se", NULL);
    CreateProbeFileA("sd\\dirhit.txt"); CreateProbeFileA("sd\\bothhit.txt"); CreateProbeFileA("se\\secondhit.txt");
    ok_int(_putenv("PATHPROBEUNSET="), 0); ok_int(_putenv("PPDIR=sd"), 0);
    ok_int(_putenv("PPMULTI=;missing;sd;se"), 0); ok_int(_putenv("PPQUOTED=\"sd\""), 0);
    ok_int(_putenv("PPSLASH=sd/"), 0); ok_int(_putenv("PPBACK=sd\\"), 0); ok_int(_putenv("PPEMPTYVALUE="), 0);
    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        char Result[MAX_PATH * 2], Normalized[2048];
        memset(Result, 'X', sizeof(Result));
        ResetPathState();
        _searchenv(Cases[Index].File, Cases[Index].Env, Result);
        ok_int(errno, Cases[Index].Errno);
        ok_int(PathHandlerCalls, Cases[Index].Handler);
        NormalizePathA(Result, Normalized, ARRAYSIZE(Normalized));
        ok_str(Normalized, Cases[Index].Expected);
    }
    CleanupSearchDirectoryA(Original);
}

START_TEST(wsearchenv)
{
    static const struct { const wchar_t *File; const wchar_t *Env; int Errno; unsigned Handler; const wchar_t *Expected; } Cases[] =
    {
        { L"curhit.txt", L"PATHPROBEUNSET", 7, 0, L"<CWD>\\curhit.txt" },
        { L"bothhit.txt", L"PPDIR", 7, 0, L"<CWD>\\bothhit.txt" },
        { L"dirhit.txt", L"PPDIR", 7, 0, L"sd\\dirhit.txt" },
        { L"secondhit.txt", L"PPMULTI", 7, 0, L"se\\secondhit.txt" },
        { L"dirhit.txt", L"PPQUOTED", 7, 0, L"sd\\dirhit.txt" },
        { L"dirhit.txt", L"PPSLASH", 7, 0, L"sd/dirhit.txt" },
        { L"dirhit.txt", L"PPBACK", 7, 0, L"sd\\dirhit.txt" },
        { L"nothere.txt", L"PPDIR", ENOENT, 0, L"" },
        { L"dirhit.txt", L"PATHPROBEUNSET", ENOENT, 0, L"" },
        { L"dirhit.txt", L"PPEMPTYVALUE", ENOENT, 0, L"" },
        { L"sd\\dirhit.txt", L"PPDIR", 7, 0, L"<CWD>\\sd\\dirhit.txt" },
        { L"dirhit.txt", L"ppdir", 7, 0, L"sd\\dirhit.txt" },
        { L"", L"PPDIR", ENOENT, 0, L"" },
    };
    char Original[MAX_PATH];
    unsigned int Index;

    if (!StartPathDirectoryA(Original, ARRAYSIZE(Original)))
    {
        ok(0, "failed to create a test directory\n");
        return;
    }
    CreateProbeFileA("curhit.txt"); CreateProbeFileA("bothhit.txt");
    CreateDirectoryA("sd", NULL); CreateDirectoryA("se", NULL);
    CreateProbeFileA("sd\\dirhit.txt"); CreateProbeFileA("sd\\bothhit.txt"); CreateProbeFileA("se\\secondhit.txt");
    ok_int(_wputenv(L"PATHPROBEUNSET="), 0); ok_int(_wputenv(L"PPDIR=sd"), 0);
    ok_int(_wputenv(L"PPMULTI=;missing;sd;se"), 0); ok_int(_wputenv(L"PPQUOTED=\"sd\""), 0);
    ok_int(_wputenv(L"PPSLASH=sd/"), 0); ok_int(_wputenv(L"PPBACK=sd\\"), 0); ok_int(_wputenv(L"PPEMPTYVALUE="), 0);
    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        wchar_t Result[MAX_PATH * 2], Normalized[2048];
        memset(Result, 'X', sizeof(Result));
        ResetPathState();
        _wsearchenv(Cases[Index].File, Cases[Index].Env, Result);
        ok_int(errno, Cases[Index].Errno);
        ok_int(PathHandlerCalls, Cases[Index].Handler);
        NormalizePathW(Result, Normalized, ARRAYSIZE(Normalized));
        ok_wstr(Normalized, Cases[Index].Expected);
    }
    CleanupSearchDirectoryA(Original);
}
