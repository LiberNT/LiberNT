/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for narrow and wide directory creation, change, and removal
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include "envdir_testlib.h"

static void CheckMkdirA(const char *Label, const char *Path, int ExpectedResult,
                        int ExpectedErrno, unsigned long ExpectedDosErrno,
                        unsigned ExpectedHandlerCalls)
{
    int Result;
    ResetEnvDirState();
    Result = _mkdir(Path);
    CheckEnvDirResult(Label, Result, ExpectedResult, ExpectedErrno, ExpectedDosErrno, ExpectedHandlerCalls);
}

static void CheckMkdirW(const char *Label, const wchar_t *Path, int ExpectedResult,
                        int ExpectedErrno, unsigned long ExpectedDosErrno,
                        unsigned ExpectedHandlerCalls)
{
    int Result;
    ResetEnvDirState();
    Result = _wmkdir(Path);
    CheckEnvDirResult(Label, Result, ExpectedResult, ExpectedErrno, ExpectedDosErrno, ExpectedHandlerCalls);
}

static void CheckChdirA(const char *Label, const char *Path, int ExpectedResult,
                        int ExpectedErrno, unsigned long ExpectedDosErrno,
                        unsigned ExpectedHandlerCalls)
{
    int Result;
    ResetEnvDirState();
    Result = _chdir(Path);
    CheckEnvDirResult(Label, Result, ExpectedResult, ExpectedErrno, ExpectedDosErrno, ExpectedHandlerCalls);
}

static void CheckChdirW(const char *Label, const wchar_t *Path, int ExpectedResult,
                        int ExpectedErrno, unsigned long ExpectedDosErrno,
                        unsigned ExpectedHandlerCalls)
{
    int Result;
    ResetEnvDirState();
    Result = _wchdir(Path);
    CheckEnvDirResult(Label, Result, ExpectedResult, ExpectedErrno, ExpectedDosErrno, ExpectedHandlerCalls);
}

static void CheckRmdirA(const char *Label, const char *Path, int ExpectedResult,
                        int ExpectedErrno, unsigned long ExpectedDosErrno,
                        unsigned ExpectedHandlerCalls)
{
    int Result;
    ResetEnvDirState();
    Result = _rmdir(Path);
    CheckEnvDirResult(Label, Result, ExpectedResult, ExpectedErrno, ExpectedDosErrno, ExpectedHandlerCalls);
}

static void CheckRmdirW(const char *Label, const wchar_t *Path, int ExpectedResult,
                        int ExpectedErrno, unsigned long ExpectedDosErrno,
                        unsigned ExpectedHandlerCalls)
{
    int Result;
    ResetEnvDirState();
    Result = _wrmdir(Path);
    CheckEnvDirResult(Label, Result, ExpectedResult, ExpectedErrno, ExpectedDosErrno, ExpectedHandlerCalls);
}

START_TEST(directory)
{
    _invalid_parameter_handler OldHandler;
    char OriginalA[MAX_PATH];
    wchar_t OriginalW[MAX_PATH];

    OldHandler = _set_invalid_parameter_handler(EnvDirInvalidHandler);
    if (!StartEnvDir(OriginalA, ARRAYSIZE(OriginalA), OriginalW, ARRAYSIZE(OriginalW)))
    {
        ok(0, "failed to create a controlled directory\n");
        _set_invalid_parameter_handler(OldHandler);
        return;
    }

    CheckMkdirA("mkdir-null", NULL, -1, ENOENT, 3, 0);
    CheckMkdirA("mkdir-empty", "", -1, ENOENT, 3, 0);
    CheckMkdirA("mkdir-base", "ucrtdir", 0, 7, 7, 0);
    CheckMkdirA("mkdir-existing", "ucrtdir", -1, EEXIST, 183, 0);
    CheckMkdirA("mkdir-missingparent", "missing\\child", -1, ENOENT, 3, 0);

    CheckMkdirW("wmkdir-null", NULL, -1, ENOENT, 3, 0);
    CheckMkdirW("wmkdir-empty", L"", -1, ENOENT, 3, 0);
    CheckMkdirW("wmkdir-wide", L"ucrtwdir", 0, 7, 7, 0);
    CheckMkdirW("wmkdir-existing", L"ucrtwdir", -1, EEXIST, 183, 0);

    CheckMkdirA("mkdir-sub", "ucrtdir\\sub", 0, 7, 7, 0);
    CreateEnvDirFileA("ucrtfile");
    CheckMkdirA("mkdir-filecollision", "ucrtfile", -1, EEXIST, 183, 0);

    CheckChdirA("chdir-null", NULL, -1, EINVAL, 0, 1);
    CheckChdirA("chdir-empty", "", -1, EINVAL, 123, 0);
    CheckChdirA("chdir-missing", "missing", -1, ENOENT, 2, 0);
    CheckChdirA("chdir-file", "ucrtfile", -1, EINVAL, 267, 0);
    CheckChdirA("chdir-sub", "ucrtdir\\sub", 0, 7, 7, 0);
    CheckChdirA("chdir-dotdot", "..", 0, 7, 7, 0);
    CheckChdirW("wchdir-wide", L"..\\ucrtwdir", 0, 7, 7, 0);
    CheckChdirW("wchdir-cwd", L"..", 0, 7, 7, 0);

    CheckRmdirA("rmdir-null", NULL, -1, ENOENT, 3, 0);
    CheckRmdirA("rmdir-empty", "", -1, ENOENT, 3, 0);
    CheckRmdirA("rmdir-missing", "missing", -1, ENOENT, 2, 0);
    CheckRmdirA("rmdir-nonempty", "ucrtdir", -1, ENOTEMPTY, 145, 0);
    CheckRmdirA("rmdir-sub", "ucrtdir\\sub", 0, 7, 7, 0);
    CheckRmdirA("rmdir-dir", "ucrtdir", 0, 7, 7, 0);
    CheckRmdirW("wrmdir-wide", L"ucrtwdir", 0, 7, 7, 0);
    CheckRmdirA("rmdir-file", "ucrtfile", -1, EINVAL, 267, 0);

    DeleteFileA("ucrtfile");
    RemoveDirectoryA("ucrtdir");
    RemoveDirectoryA("ucrtwdir");
    EndEnvDir(OriginalW);
    _set_invalid_parameter_handler(OldHandler);
}
