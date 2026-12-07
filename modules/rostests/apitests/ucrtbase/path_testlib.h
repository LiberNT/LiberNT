/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Shared plain path validation helpers
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#ifndef UCRTBASE_PATH_TESTLIB_H
#define UCRTBASE_PATH_TESTLIB_H

#include <apitest.h>
#include <direct.h>
#include <errno.h>
#include <mbctype.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <wctype.h>

static unsigned PathHandlerCalls;
static char PathCwdA[MAX_PATH];
static wchar_t PathCwdW[MAX_PATH];

static inline void __cdecl PathInvalidHandler(const wchar_t *Expression, const wchar_t *Function,
                                       const wchar_t *File, unsigned int Line, uintptr_t Reserved)
{
    (void)Expression; (void)Function; (void)File; (void)Line; (void)Reserved;
    ++PathHandlerCalls;
}

static inline void ResetPathState(void)
{
    errno = 7;
    PathHandlerCalls = 0;
}

static inline void ParentPathA(const char *Path, char *Parent, size_t Size)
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

static inline void ParentPathW(const wchar_t *Path, wchar_t *Parent, size_t Count)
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

static inline void NormalizePathA(const char *Input, char *Output, size_t Size)
{
    size_t Length = strlen(PathCwdA);
    char Parent[MAX_PATH];

    ParentPathA(PathCwdA, Parent, ARRAYSIZE(Parent));
    if (_strnicmp(Input, PathCwdA, Length) == 0 &&
        (Input[Length] == '\0' || Input[Length] == '\\' || Input[Length] == '/'))
        snprintf(Output, Size, "<CWD>%s", Input + Length);
    else if (_strnicmp(Input, Parent, strlen(Parent)) == 0 &&
             (Input[strlen(Parent)] == '\0' || Input[strlen(Parent)] == '\\' || Input[strlen(Parent)] == '/'))
        snprintf(Output, Size, "<CWPARENT>%s", Input + strlen(Parent));
    else if (Input[0] && Input[1] == ':' && toupper((unsigned char)Input[0]) == toupper((unsigned char)PathCwdA[0]))
        snprintf(Output, Size, "<CDRIVE>%s", Input + 2);
    else
        snprintf(Output, Size, "%s", Input);
    Output[Size - 1] = 0;
}

static inline void NormalizePathW(const wchar_t *Input, wchar_t *Output, size_t Count)
{
    size_t Length = wcslen(PathCwdW);
    wchar_t Parent[MAX_PATH];

    ParentPathW(PathCwdW, Parent, ARRAYSIZE(Parent));
    if (_wcsnicmp(Input, PathCwdW, Length) == 0 &&
        (Input[Length] == 0 || Input[Length] == L'\\' || Input[Length] == L'/'))
        _snwprintf(Output, Count, L"<CWD>%ls", Input + Length);
    else if (_wcsnicmp(Input, Parent, wcslen(Parent)) == 0 &&
             (Input[wcslen(Parent)] == 0 || Input[wcslen(Parent)] == L'\\' || Input[wcslen(Parent)] == L'/'))
        _snwprintf(Output, Count, L"<CWPARENT>%ls", Input + wcslen(Parent));
    else if (Input[0] && Input[1] == L':' && towupper(Input[0]) == towupper(PathCwdW[0]))
        _snwprintf(Output, Count, L"<CDRIVE>%ls", Input + 2);
    else
        _snwprintf(Output, Count, L"%ls", Input);
    Output[Count - 1] = 0;
}

static char PathWorkA[MAX_PATH];

static inline int StartPathDirectoryA(char *Original, size_t OriginalSize)
{
    char TempPath[MAX_PATH];
    UINT TempResult;

    if (!_getcwd(Original, (int)OriginalSize))
        return FALSE;
    if (!GetTempPathA(ARRAYSIZE(TempPath), TempPath))
        return FALSE;
    TempResult = GetTempFileNameA(TempPath, "ucp", 0, PathWorkA);
    if (!TempResult)
        return FALSE;
    DeleteFileA(PathWorkA);
    if (!CreateDirectoryA(PathWorkA, NULL) || _chdir(PathWorkA))
        return FALSE;
    _getcwd(PathCwdA, ARRAYSIZE(PathCwdA));
    _wgetcwd(PathCwdW, ARRAYSIZE(PathCwdW));
    return TRUE;
}

static inline void EndPathDirectoryA(const char *Original)
{
    _chdir(Original);
    RemoveDirectoryA(PathWorkA);
}

static inline void CreateProbeFileA(const char *Path)
{
    HANDLE File = CreateFileA(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
}

static inline void CleanupSearchDirectoryA(const char *Original)
{
    DeleteFileA("curhit.txt");
    DeleteFileA("bothhit.txt");
    DeleteFileA("sd\\dirhit.txt");
    DeleteFileA("sd\\bothhit.txt");
    DeleteFileA("se\\secondhit.txt");
    RemoveDirectoryA("se");
    RemoveDirectoryA("sd");
    EndPathDirectoryA(Original);
}

#endif
