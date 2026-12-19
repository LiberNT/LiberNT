/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for perror and _wperror
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include "runtime_system_testlib.h"

typedef void (__cdecl *PFN_PERROR)(const char *);
typedef void (__cdecl *PFN_WPERROR)(const wchar_t *);

static PFN_PERROR Perror;
static PFN_WPERROR WPerror;

static int CapturePerror(const char *WorkDir, int Wide, int Error, const void *Prefix, unsigned char *Output, int Capacity, int *ErrnoAfter)
{
    static int Sequence;
    char Path[MAX_PATH];
    int CaptureFd = -1, SavedFd = -1, ReadFd = -1, Count = -1;

    *ErrnoAfter = -9999;
    memset(Output, 0, Capacity);
    {
        char Name[64];
        int Written = snprintf(Name, sizeof(Name), "misc-perror-capture-%d.tmp", ++Sequence);

        if (Written < 0 || (size_t)Written >= sizeof(Name) ||
            !JoinRuntimeSystemPath(Path, sizeof(Path), WorkDir, Name))
        {
            ok(0, "perror capture path is too long for the private directory\n");
            return -1;
        }
    }
    DeleteFileA(Path);

    CaptureFd = _open(Path, _O_BINARY | _O_CREAT | _O_TRUNC | _O_WRONLY, _S_IREAD | _S_IWRITE);
    SavedFd = _dup(2);
    if (CaptureFd < 0 || SavedFd < 0)
        goto Cleanup;

    fflush(stderr);
    if (_dup2(CaptureFd, 2) != 0)
        goto Cleanup;

    errno = Error;
    if (Wide)
        WPerror((const wchar_t *)Prefix);
    else
        Perror((const char *)Prefix);
    *ErrnoAfter = errno;

    fflush(stderr);
    if (_dup2(SavedFd, 2) != 0)
        goto Cleanup;

    _close(SavedFd);
    SavedFd = -1;
    _close(CaptureFd);
    CaptureFd = -1;

    ReadFd = _open(Path, _O_BINARY | _O_RDONLY);
    if (ReadFd >= 0)
    {
        Count = _read(ReadFd, Output, Capacity - 1);
        _close(ReadFd);
        ReadFd = -1;
    }

Cleanup:
    if (SavedFd >= 0)
    {
        _dup2(SavedFd, 2);
        _close(SavedFd);
    }
    if (CaptureFd >= 0)
        _close(CaptureFd);
    if (ReadFd >= 0)
        _close(ReadFd);
    DeleteFileA(Path);
    return Count;
}

static const char *PerrorText(int Error)
{
    switch (Error)
    {
        case 0: return "No error";
        case EDOM: return "Domain error";
        case ENOENT: return "No such file or directory";
        default: return "Unknown error";
    }
}

static void TestNarrowCase(const char *WorkDir, int Error, const char *Prefix, unsigned PrefixIndex)
{
    unsigned char Output[256];
    char Expected[160];
    int ErrnoAfter;
    int Count;

    if (Prefix == NULL || Prefix[0] == 0)
        snprintf(Expected, sizeof(Expected), "%s\n", PerrorText(Error));
    else
        snprintf(Expected, sizeof(Expected), "%s: %s\n", Prefix, PerrorText(Error));

    Count = CapturePerror(WorkDir, 0, Error, Prefix, Output, sizeof(Output), &ErrnoAfter);
    ok(Count == (int)strlen(Expected) && memcmp(Output, Expected, Count) == 0 && ErrnoAfter == Error,
       "perror errno %d prefix %u: expected count %d/errno %d/text <%s>, got count %d/errno %d/text <%s>\n",
       Error, PrefixIndex, (int)strlen(Expected), Error, Expected, Count, ErrnoAfter, Output);
}

static void TestWideCase(const char *WorkDir, const wchar_t *Prefix, unsigned PrefixIndex)
{
    unsigned char Output[256];
    char Expected[160];
    char Narrow[80];
    int ErrnoAfter;
    int Count;
    size_t Index;

    Index = 0;
    if (Prefix != NULL)
    {
        for (; Prefix[Index] != 0; ++Index)
            Narrow[Index] = (char)Prefix[Index];
    }
    Narrow[Index] = 0;
    snprintf(Expected, sizeof(Expected), "%s%s%s\n", Narrow, Narrow[0] ? ": " : "", PerrorText(EDOM));

    Count = CapturePerror(WorkDir, 1, EDOM, Prefix, Output, sizeof(Output), &ErrnoAfter);
    ok(Count == (int)strlen(Expected) && memcmp(Output, Expected, Count) == 0 && ErrnoAfter == EDOM,
       "_wperror prefix %u: expected count %d/errno %d/text <%s>, got count %d/errno %d/text <%s>\n",
       PrefixIndex, (int)strlen(Expected), EDOM, Expected, Count, ErrnoAfter, Output);
}

START_TEST(misc_perror)
{
    static const int Errors[] = { 0, EDOM, ENOENT, 9999, -1 };
    static const char *NarrowPrefixes[] = { NULL, "", "x" };
    static const wchar_t *WidePrefixes[] = { NULL, L"", L"x", L"pre fix" };
    HMODULE Ucrtbase = GetModuleHandleA("ucrtbase.dll");
    char WorkDir[MAX_PATH];
    size_t ErrorIndex, PrefixIndex;
    unsigned char Output[256];
    int ErrnoAfter, Count;

    ok(Ucrtbase != NULL, "ucrtbase.dll is not loaded\n");
    if (Ucrtbase == NULL)
        return;

    Perror = (PFN_PERROR)GetProcAddress(Ucrtbase, "perror");
    WPerror = (PFN_WPERROR)GetProcAddress(Ucrtbase, "_wperror");
    ok(Perror != NULL, "perror is not exported\n");
    ok(WPerror != NULL, "_wperror is not exported\n");
    if (Perror == NULL || WPerror == NULL)
        return;

    if (!CreateRuntimeSystemWorkDir("perror", WorkDir, sizeof(WorkDir)))
    {
        ok(0, "failed to create a private perror capture directory, error %lu\n", GetLastError());
        return;
    }

    for (ErrorIndex = 0; ErrorIndex < ARRAYSIZE(Errors); ++ErrorIndex)
        for (PrefixIndex = 0; PrefixIndex < ARRAYSIZE(NarrowPrefixes); ++PrefixIndex)
            TestNarrowCase(WorkDir, Errors[ErrorIndex], NarrowPrefixes[PrefixIndex], (unsigned)PrefixIndex);

    for (PrefixIndex = 0; PrefixIndex < ARRAYSIZE(WidePrefixes); ++PrefixIndex)
        TestWideCase(WorkDir, WidePrefixes[PrefixIndex], (unsigned)PrefixIndex);

    Count = CapturePerror(WorkDir, 1, EDOM, L"\x20acx", Output, sizeof(Output), &ErrnoAfter);
    ok(Count == 0 && ErrnoAfter == EILSEQ,
       "_wperror unconvertible prefix: expected count 0/errno %d, got count %d/errno %d\n",
       EILSEQ, Count, ErrnoAfter);
    RemoveDirectoryA(WorkDir);
}
