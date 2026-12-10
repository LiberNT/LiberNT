/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared environment and directory validation helpers
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#ifndef UCRTBASE_ENVDIR_TESTLIB_H
#define UCRTBASE_ENVDIR_TESTLIB_H

#include <apitest.h>
#include <direct.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <wctype.h>

static unsigned EnvDirHandlerCalls;
static char EnvDirCwdA[MAX_PATH];
static wchar_t EnvDirCwdW[MAX_PATH];
static char EnvDirWorkA[MAX_PATH];

static inline void __cdecl EnvDirInvalidHandler(const wchar_t *Expression, const wchar_t *Function,
                                                const wchar_t *File, unsigned int Line, uintptr_t Reserved)
{
    (void)Expression; (void)Function; (void)File; (void)Line; (void)Reserved;
    ++EnvDirHandlerCalls;
}

static inline void ResetEnvDirState(void)
{
    errno = 7;
    _doserrno = 7;
    EnvDirHandlerCalls = 0;
}

static inline void CheckEnvDirResult(const char *Label, int Result, int ExpectedResult,
                                     int ExpectedErrno, unsigned long ExpectedDosErrno,
                                     unsigned ExpectedHandlerCalls)
{
    ok(Result == ExpectedResult, "%s result=%d expected=%d\n", Label, Result, ExpectedResult);
    ok(errno == ExpectedErrno, "%s errno=%d expected=%d\n", Label, errno, ExpectedErrno);
    ok((unsigned long)_doserrno == ExpectedDosErrno, "%s doserrno=%lu expected=%lu\n",
       Label, (unsigned long)_doserrno, ExpectedDosErrno);
    ok(EnvDirHandlerCalls == ExpectedHandlerCalls, "%s handler=%u expected=%u\n",
       Label, EnvDirHandlerCalls, ExpectedHandlerCalls);
}

static inline void ParentEnvDirA(const char *Path, char *Parent, size_t Size)
{
    size_t Length;
    snprintf(Parent, Size, "%s", Path);
    Parent[Size - 1] = 0;
    Length = strlen(Parent);
    while (Length && (Parent[Length - 1] == '\\' || Parent[Length - 1] == '/'))
        Parent[--Length] = 0;
    while (Length && Parent[Length - 1] != '\\' && Parent[Length - 1] != '/')
        Parent[--Length] = 0;
    if (Length > 3)
        Parent[Length - 1] = 0;
}

static inline void ParentEnvDirW(const wchar_t *Path, wchar_t *Parent, size_t Count)
{
    size_t Length;
    _snwprintf(Parent, Count, L"%ls", Path);
    Parent[Count - 1] = 0;
    Length = wcslen(Parent);
    while (Length && (Parent[Length - 1] == L'\\' || Parent[Length - 1] == L'/'))
        Parent[--Length] = 0;
    while (Length && Parent[Length - 1] != L'\\' && Parent[Length - 1] != L'/')
        Parent[--Length] = 0;
    if (Length > 3)
        Parent[Length - 1] = 0;
}

static inline void NormalizeEnvDirA(const char *Input, char *Output, size_t Size)
{
    size_t Length = strlen(EnvDirCwdA);
    char Parent[MAX_PATH];

    ParentEnvDirA(EnvDirCwdA, Parent, ARRAYSIZE(Parent));
    if (_strnicmp(Input, EnvDirCwdA, Length) == 0 &&
        (Input[Length] == '\0' || Input[Length] == '\\' || Input[Length] == '/'))
        snprintf(Output, Size, "<CWD>%s", Input + Length);
    else if (_strnicmp(Input, Parent, strlen(Parent)) == 0 &&
             (Input[strlen(Parent)] == '\0' || Input[strlen(Parent)] == '\\' || Input[strlen(Parent)] == '/'))
        snprintf(Output, Size, "<CWPARENT>%s", Input + strlen(Parent));
    else if (Input[0] && Input[1] == ':' && toupper((unsigned char)Input[0]) == toupper((unsigned char)EnvDirCwdA[0]))
        snprintf(Output, Size, "<CDRIVE>%s", Input + 2);
    else
        snprintf(Output, Size, "%s", Input);
    Output[Size - 1] = 0;
}

static inline void NormalizeEnvDirW(const wchar_t *Input, wchar_t *Output, size_t Count)
{
    size_t Length = wcslen(EnvDirCwdW);
    wchar_t Parent[MAX_PATH];

    ParentEnvDirW(EnvDirCwdW, Parent, ARRAYSIZE(Parent));
    if (_wcsnicmp(Input, EnvDirCwdW, Length) == 0 &&
        (Input[Length] == 0 || Input[Length] == L'\\' || Input[Length] == L'/'))
        _snwprintf(Output, Count, L"<CWD>%ls", Input + Length);
    else if (_wcsnicmp(Input, Parent, wcslen(Parent)) == 0 &&
             (Input[wcslen(Parent)] == 0 || Input[wcslen(Parent)] == L'\\' || Input[wcslen(Parent)] == L'/'))
        _snwprintf(Output, Count, L"<CWPARENT>%ls", Input + wcslen(Parent));
    else if (Input[0] && Input[1] == L':' && towupper(Input[0]) == towupper(EnvDirCwdW[0]))
        _snwprintf(Output, Count, L"<CDRIVE>%ls", Input + 2);
    else
        _snwprintf(Output, Count, L"%ls", Input);
    Output[Count - 1] = 0;
}

static inline void CheckEnvDirPathA(const char *Label, const char *Input, const char *Expected)
{
    char Normalized[1024];
    if (!Input)
    {
        ok(0, "%s path is null, expected %s\n", Label, Expected);
        return;
    }
    NormalizeEnvDirA(Input, Normalized, ARRAYSIZE(Normalized));
    ok(!strcmp(Normalized, Expected), "%s path=%s expected=%s\n", Label, Normalized, Expected);
}

static inline void CheckEnvDirPathW(const char *Label, const wchar_t *Input, const wchar_t *Expected)
{
    wchar_t Normalized[1024];
    if (!Input)
    {
        ok(0, "%s path is null\n", Label);
        return;
    }
    NormalizeEnvDirW(Input, Normalized, ARRAYSIZE(Normalized));
    ok(!wcscmp(Normalized, Expected), "%s wide path differs\n", Label);
}

static inline int StartEnvDir(char *OriginalA, size_t OriginalASize,
                              wchar_t *OriginalW, size_t OriginalWCount)
{
    char TempPath[MAX_PATH];

    if (!_getcwd(OriginalA, (int)OriginalASize) || !_wgetcwd(OriginalW, (int)OriginalWCount))
        return FALSE;
    if (!GetTempPathA(ARRAYSIZE(TempPath), TempPath))
        return FALSE;
    if (!GetTempFileNameA(TempPath, "ucd", 0, EnvDirWorkA))
        return FALSE;
    DeleteFileA(EnvDirWorkA);
    if (!CreateDirectoryA(EnvDirWorkA, NULL) || _chdir(EnvDirWorkA))
        return FALSE;
    _getcwd(EnvDirCwdA, ARRAYSIZE(EnvDirCwdA));
    _wgetcwd(EnvDirCwdW, ARRAYSIZE(EnvDirCwdW));
    return TRUE;
}

static inline void EndEnvDir(const wchar_t *OriginalW)
{
    _wchdir(OriginalW);
    RemoveDirectoryA(EnvDirWorkA);
}

static inline void CreateEnvDirFileA(const char *Path)
{
    HANDLE File = CreateFileA(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
}

#endif
