/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _searchenv and _wsearchenv
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <direct.h>

typedef void (__cdecl *PFN_SEARCHENV)(const char *, const char *, char *);
typedef void (__cdecl *PFN_WSEARCHENV)(const wchar_t *, const wchar_t *, wchar_t *);

static PFN_SEARCHENV p_searchenv;
static PFN_WSEARCHENV p_wsearchenv;
static char CwdA[MAX_PATH];
static wchar_t CwdW[MAX_PATH];

static void create_file_a(const char *Path)
{
    HANDLE File = CreateFileA(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileA(%s) failed, error %lu\n", Path, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
}

static void normalize_a(const char *Input, char *Output, size_t Size)
{
    size_t Length = strlen(CwdA);

    if (strncmp(Input, CwdA, Length) == 0 &&
        (Input[Length] == '\\' || Input[Length] == '/'))
    {
        snprintf(Output, Size, "<CWD>%s", Input + Length);
    }
    else
    {
        snprintf(Output, Size, "%s", Input);
    }
}

static void normalize_w(const wchar_t *Input, wchar_t *Output, size_t Count)
{
    size_t Length = wcslen(CwdW);

    if (wcsncmp(Input, CwdW, Length) == 0 &&
        (Input[Length] == L'\\' || Input[Length] == L'/'))
    {
        _snwprintf(Output, Count, L"<CWD>%ls", Input + Length);
    }
    else
    {
        _snwprintf(Output, Count, L"%ls", Input);
    }
    Output[Count - 1] = 0;
}

static void check_a(unsigned int Case, const char *File, const char *Env, const char *Expected)
{
    char Result[1024];
    char Normalized[1024];

    memset(Result, 'X', sizeof(Result));
    p_searchenv(File, Env, Result);
    Result[sizeof(Result) - 1] = 0;
    normalize_a(Result, Normalized, sizeof(Normalized));
    trace("A case %u file <%s> env <%s> result <%s> expected <%s>\n", Case, File, Env, Normalized, Expected);
    ok(strcmp(Normalized, Expected) == 0,
       "A case %u result <%s>, expected <%s>\n", Case, Normalized, Expected);
}

static void check_w(unsigned int Case, const wchar_t *File, const wchar_t *Env, const wchar_t *Expected)
{
    wchar_t Result[1024];
    wchar_t Normalized[1024];

    memset(Result, 'X', sizeof(Result));
    p_wsearchenv(File, Env, Result);
    Result[ARRAY_SIZE(Result) - 1] = 0;
    normalize_w(Result, Normalized, ARRAY_SIZE(Normalized));
    trace("W case %u file <%ls> env <%ls> result <%ls> expected <%ls>\n", Case, File, Env, Normalized, Expected);
    ok(wcscmp(Normalized, Expected) == 0,
       "W case %u result <%ls>, expected <%ls>\n", Case, Normalized, Expected);
}

START_TEST(_searchenv)
{
    HMODULE Msvcrt = GetModuleHandleA("msvcrt.dll");
    char Original[MAX_PATH], Temp[MAX_PATH], WorkDir[MAX_PATH];
    DWORD Length;
    BOOL Created;

    p_searchenv = (PFN_SEARCHENV)GetProcAddress(Msvcrt, "_searchenv");
    p_wsearchenv = (PFN_WSEARCHENV)GetProcAddress(Msvcrt, "_wsearchenv");
    ok(p_searchenv != NULL, "_searchenv is not exported\n");
    ok(p_wsearchenv != NULL, "_wsearchenv is not exported\n");
    if (!p_searchenv || !p_wsearchenv)
        return;

    Length = GetCurrentDirectoryA(ARRAY_SIZE(Original), Original);
    ok(Length && Length < ARRAY_SIZE(Original), "Cannot save the current directory\n");
    if (!Length || Length >= ARRAY_SIZE(Original))
        return;

    Length = GetTempPathA(ARRAY_SIZE(Temp), Temp);
    Created = Length && Length < ARRAY_SIZE(Temp) &&
              GetTempFileNameA(Temp, "sen", 0, WorkDir) &&
              DeleteFileA(WorkDir) && CreateDirectoryA(WorkDir, NULL);
    ok(Created, "Cannot create a temporary directory: %lu\n", GetLastError());
    if (!Created)
        return;
    if (_chdir(WorkDir) != 0)
    {
        ok(0, "Cannot enter %s\n", WorkDir);
        RemoveDirectoryA(WorkDir);
        return;
    }
    _putenv("SENVUNSET=");
    ok(_getcwd(CwdA, ARRAY_SIZE(CwdA)) != NULL, "_getcwd failed\n");
    ok(_wgetcwd(CwdW, ARRAY_SIZE(CwdW)) != NULL, "_wgetcwd failed\n");

    ok(CreateDirectoryA("sd", NULL) || GetLastError() == ERROR_ALREADY_EXISTS,
       "CreateDirectoryA(sd) failed, error %lu\n", GetLastError());
    ok(CreateDirectoryA("se", NULL) || GetLastError() == ERROR_ALREADY_EXISTS,
       "CreateDirectoryA(se) failed, error %lu\n", GetLastError());
    create_file_a("curhit.txt");
    create_file_a("bothhit.txt");
    create_file_a("sd\\dirhit.txt");
    create_file_a("sd\\bothhit.txt");
    create_file_a("se\\secondhit.txt");

    ok(_putenv("SENVDIR=sd") == 0, "_putenv(SENVDIR) failed\n");
    ok(_putenv("SENVMULTI=;missing;sd;se") == 0, "_putenv(SENVMULTI) failed\n");
    ok(_putenv("SENVQUOTED=\"sd\"") == 0, "_putenv(SENVQUOTED) failed\n");
    ok(_putenv("SENVSLASH=sd/") == 0, "_putenv(SENVSLASH) failed\n");
    ok(_putenv("SENVBACK=sd\\") == 0, "_putenv(SENVBACK) failed\n");
    ok(_putenv("SENVEMPTYVALUE=") == 0, "_putenv(SENVEMPTYVALUE) failed\n");
    ok(_wputenv(L"SENVDIR=sd") == 0, "_wputenv(SENVDIR) failed\n");
    ok(_wputenv(L"SENVMULTI=;missing;sd;se") == 0, "_wputenv(SENVMULTI) failed\n");
    ok(_wputenv(L"SENVQUOTED=\"sd\"") == 0, "_wputenv(SENVQUOTED) failed\n");
    ok(_wputenv(L"SENVSLASH=sd/") == 0, "_wputenv(SENVSLASH) failed\n");
    ok(_wputenv(L"SENVBACK=sd\\") == 0, "_wputenv(SENVBACK) failed\n");
    ok(_wputenv(L"SENVEMPTYVALUE=") == 0, "_wputenv(SENVEMPTYVALUE) failed\n");

    check_a(1, "curhit.txt", "SENVUNSET", "<CWD>\\curhit.txt");
    check_a(2, "bothhit.txt", "SENVDIR", "<CWD>\\bothhit.txt");
    check_a(3, "dirhit.txt", "SENVDIR", "sd\\dirhit.txt");
    check_a(4, "secondhit.txt", "SENVMULTI", "se\\secondhit.txt");
    check_a(5, "dirhit.txt", "SENVQUOTED", "sd\\dirhit.txt");
    check_a(6, "dirhit.txt", "SENVSLASH", "sd/dirhit.txt");
    check_a(7, "dirhit.txt", "SENVBACK", "sd\\dirhit.txt");
    check_a(8, "nothere.txt", "SENVDIR", "");
    check_a(9, "dirhit.txt", "SENVUNSET", "");
    check_a(10, "dirhit.txt", "SENVEMPTYVALUE", "");
    check_a(11, "sd\\dirhit.txt", "SENVDIR", "<CWD>\\sd\\dirhit.txt");
    check_a(12, "dirhit.txt", "senvdir", "sd\\dirhit.txt");

    check_w(1, L"curhit.txt", L"SENVUNSET", L"<CWD>\\curhit.txt");
    check_w(2, L"bothhit.txt", L"SENVDIR", L"<CWD>\\bothhit.txt");
    check_w(3, L"dirhit.txt", L"SENVDIR", L"sd\\dirhit.txt");
    check_w(4, L"secondhit.txt", L"SENVMULTI", L"se\\secondhit.txt");
    check_w(5, L"dirhit.txt", L"SENVQUOTED", L"sd\\dirhit.txt");
    check_w(6, L"dirhit.txt", L"SENVSLASH", L"sd/dirhit.txt");
    check_w(7, L"dirhit.txt", L"SENVBACK", L"sd\\dirhit.txt");
    check_w(8, L"nothere.txt", L"SENVDIR", L"");
    check_w(9, L"dirhit.txt", L"SENVUNSET", L"");
    check_w(10, L"dirhit.txt", L"SENVEMPTYVALUE", L"");
    check_w(11, L"sd\\dirhit.txt", L"SENVDIR", L"<CWD>\\sd\\dirhit.txt");
    check_w(12, L"dirhit.txt", L"senvdir", L"sd\\dirhit.txt");

    ok(DeleteFileA("curhit.txt"), "Cannot remove curhit.txt\n");
    ok(DeleteFileA("bothhit.txt"), "Cannot remove bothhit.txt\n");
    ok(DeleteFileA("sd\\dirhit.txt"), "Cannot remove sd/dirhit.txt\n");
    ok(DeleteFileA("sd\\bothhit.txt"), "Cannot remove sd/bothhit.txt\n");
    ok(DeleteFileA("se\\secondhit.txt"), "Cannot remove se/secondhit.txt\n");
    ok(RemoveDirectoryA("sd"), "Cannot remove sd\n");
    ok(RemoveDirectoryA("se"), "Cannot remove se\n");
    ok(_chdir(Original) == 0, "Cannot restore the current directory\n");
    ok(RemoveDirectoryA(WorkDir), "Cannot remove %s\n", WorkDir);
}
