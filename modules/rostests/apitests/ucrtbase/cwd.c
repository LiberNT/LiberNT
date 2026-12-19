/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for narrow and wide current-working-directory queries
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include "envdir_testlib.h"

#define CWD_SENTINEL (-999)

static void CheckCwdA(const char *Label, int Drive, char *Buffer, int Count,
                      int ExpectedKind, int ExpectedErrno, unsigned long ExpectedDosErrno,
                      unsigned ExpectedHandlerCalls, const char *ExpectedPath, int ExpectedFirst)
{
    char *Result;
    int Kind;

    ResetEnvDirState();
    Result = Drive == CWD_SENTINEL ? _getcwd(Buffer, Count) : _getdcwd(Drive, Buffer, Count);
    Kind = !Result ? 0 : (Result == Buffer ? 1 : 2);
    ok(Kind == ExpectedKind, "%s kind=%d expected=%d\n", Label, Kind, ExpectedKind);
    ok(errno == ExpectedErrno, "%s errno=%d expected=%d\n", Label, errno, ExpectedErrno);
    ok((unsigned long)_doserrno == ExpectedDosErrno, "%s doserrno=%lu expected=%lu\n",
       Label, (unsigned long)_doserrno, ExpectedDosErrno);
    ok(EnvDirHandlerCalls == ExpectedHandlerCalls, "%s handler=%u expected=%u\n",
       Label, EnvDirHandlerCalls, ExpectedHandlerCalls);
    if (ExpectedPath)
        CheckEnvDirPathA(Label, Result, ExpectedPath);
    else
        ok(Result == NULL, "%s result is not null\n", Label);
    if (Buffer && ExpectedFirst >= 0)
        ok((unsigned char)Buffer[0] == ExpectedFirst, "%s first=%02x expected=%02x\n",
           Label, (unsigned char)Buffer[0], ExpectedFirst);
    if (Result && Result != Buffer)
        free(Result);
}

static void CheckCwdW(const char *Label, int Drive, wchar_t *Buffer, int Count,
                      int ExpectedKind, int ExpectedErrno, unsigned long ExpectedDosErrno,
                      unsigned ExpectedHandlerCalls, const wchar_t *ExpectedPath, int ExpectedFirst)
{
    wchar_t *Result;
    int Kind;

    ResetEnvDirState();
    Result = Drive == CWD_SENTINEL ? _wgetcwd(Buffer, Count) : _wgetdcwd(Drive, Buffer, Count);
    Kind = !Result ? 0 : (Result == Buffer ? 1 : 2);
    ok(Kind == ExpectedKind, "%s kind=%d expected=%d\n", Label, Kind, ExpectedKind);
    ok(errno == ExpectedErrno, "%s errno=%d expected=%d\n", Label, errno, ExpectedErrno);
    ok((unsigned long)_doserrno == ExpectedDosErrno, "%s doserrno=%lu expected=%lu\n",
       Label, (unsigned long)_doserrno, ExpectedDosErrno);
    ok(EnvDirHandlerCalls == ExpectedHandlerCalls, "%s handler=%u expected=%u\n",
       Label, EnvDirHandlerCalls, ExpectedHandlerCalls);
    if (ExpectedPath)
        CheckEnvDirPathW(Label, Result, ExpectedPath);
    else
        ok(Result == NULL, "%s result is not null\n", Label);
    if (Buffer && ExpectedFirst >= 0)
        ok((unsigned)Buffer[0] == (unsigned)ExpectedFirst, "%s first=%04x expected=%04x\n",
           Label, (unsigned)Buffer[0], (unsigned)ExpectedFirst);
    if (Result && Result != Buffer)
        free(Result);
}

START_TEST(cwd)
{
    _invalid_parameter_handler OldHandler;
    char OriginalA[MAX_PATH];
    wchar_t OriginalW[MAX_PATH];
    char Buffer[512];
    wchar_t WBuffer[512];
    int Length;
    int Drive;

    OldHandler = _set_invalid_parameter_handler(EnvDirInvalidHandler);
    if (!StartEnvDir(OriginalA, ARRAYSIZE(OriginalA), OriginalW, ARRAYSIZE(OriginalW)))
    {
        ok(0, "failed to create a controlled directory\n");
        _set_invalid_parameter_handler(OldHandler);
        return;
    }
    if (_mkdir("ucrtdir") || _mkdir("ucrtdir\\sub") || _wmkdir(L"ucrtwdir"))
    {
        ok(0, "failed to create cwd test directories\n");
        EndEnvDir(OriginalW);
        _set_invalid_parameter_handler(OldHandler);
        return;
    }

    memset(Buffer, 'X', sizeof(Buffer));
    CheckCwdA("cwd-rootbuf", CWD_SENTINEL, Buffer, ARRAYSIZE(Buffer), 1, 7, 7, 0, "<CWD>", -1);
    Length = (int)strlen(Buffer);

    memset(Buffer, 'X', sizeof(Buffer));
    CheckCwdA("cwd-exact", CWD_SENTINEL, Buffer, Length, 0, ERANGE, 7, 0, NULL, 0);
    memset(Buffer, 'X', sizeof(Buffer));
    CheckCwdA("cwd-exactplus", CWD_SENTINEL, Buffer, Length + 1, 1, 7, 7, 0, "<CWD>", -1);
    memset(Buffer, 'X', sizeof(Buffer));
    CheckCwdA("cwd-exactplus2", CWD_SENTINEL, Buffer, Length + 2, 1, 7, 7, 0, "<CWD>", -1);
    memset(Buffer, 'X', sizeof(Buffer));
    CheckCwdA("cwd-short", CWD_SENTINEL, Buffer, Length - 1, 0, ERANGE, 7, 0, NULL, 0);
    memset(Buffer, 'X', sizeof(Buffer));
    CheckCwdA("cwd-zero", CWD_SENTINEL, Buffer, 0, 0, EINVAL, 7, 1, NULL, 'X');
    CheckCwdA("cwd-alloc", CWD_SENTINEL, NULL, MAX_PATH, 2, 7, 7, 0, "<CWD>", -1);
    CheckCwdA("cwd-alloczero", CWD_SENTINEL, NULL, 0, 2, 7, 7, 0, "<CWD>", -1);

    Drive = toupper((unsigned char)EnvDirCwdA[0]) - 'A' + 1;
    CheckCwdA("dcwd-zero", 0, NULL, MAX_PATH, 2, 7, 7, 0, "<CWD>", -1);
    CheckCwdA("dcwd-current", Drive, NULL, MAX_PATH, 2, 7, 7, 0, "<CWD>", -1);
    CheckCwdA("dcwd-invalid27", 27, NULL, MAX_PATH, 0, EACCES, 15, 2, NULL, -1);
    CheckCwdA("dcwd-negative", -1, NULL, MAX_PATH, 0, EACCES, 15, 2, NULL, -1);

    memset(WBuffer, 'X', sizeof(WBuffer));
    CheckCwdW("wcwd-rootbuf", CWD_SENTINEL, WBuffer, ARRAYSIZE(WBuffer), 1, 7, 7, 0, L"<CWD>", -1);
    Length = (int)wcslen(WBuffer);
    memset(WBuffer, 'X', sizeof(WBuffer));
    CheckCwdW("wcwd-exact", CWD_SENTINEL, WBuffer, Length, 0, ERANGE, 7, 0, NULL, 0);
    memset(WBuffer, 'X', sizeof(WBuffer));
    CheckCwdW("wcwd-exactplus", CWD_SENTINEL, WBuffer, Length + 1, 0, ERANGE, 7, 0, NULL, 0);
    memset(WBuffer, 'X', sizeof(WBuffer));
    CheckCwdW("wcwd-exactplus2", CWD_SENTINEL, WBuffer, Length + 2, 0, ERANGE, 7, 0, NULL, 0);
    memset(WBuffer, 'X', sizeof(WBuffer));
    CheckCwdW("wcwd-exactplus3", CWD_SENTINEL, WBuffer, Length + 3, 1, 7, 7, 0, L"<CWD>", -1);
    memset(WBuffer, 'X', sizeof(WBuffer));
    CheckCwdW("wcwd-short", CWD_SENTINEL, WBuffer, Length - 1, 0, ERANGE, 7, 0, NULL, 0);
    CheckCwdW("wcwd-alloc", CWD_SENTINEL, NULL, MAX_PATH, 2, 7, 7, 0, L"<CWD>", -1);
    CheckCwdW("wdcwd-current", Drive, NULL, MAX_PATH, 2, 7, 7, 0, L"<CWD>", -1);
    CheckCwdW("wdcwd-invalid27", 27, NULL, MAX_PATH, 0, EACCES, 15, 2, NULL, -1);

    if (_chdir("ucrtdir\\sub") == 0)
    {
        memset(Buffer, 'X', sizeof(Buffer));
        CheckCwdA("cwd-sub", CWD_SENTINEL, Buffer, ARRAYSIZE(Buffer), 1, 7, 7, 0, "<CWD>\\ucrtdir\\sub", -1);
    }
    else
        ok(0, "failed to enter ucrtdir\\sub\n");

    if (_chdir("..") == 0 && _wchdir(L"..\\ucrtwdir") == 0)
    {
        memset(WBuffer, 'X', sizeof(WBuffer));
        CheckCwdW("wcwd-wide", CWD_SENTINEL, WBuffer, ARRAYSIZE(WBuffer), 1, 7, 7, 0, L"<CWD>\\ucrtwdir", -1);
    }
    else
        ok(0, "failed to enter ucrtwdir\n");

    if (_wchdir(L"\\") == 0)
    {
        memset(Buffer, 'X', sizeof(Buffer));
        CheckCwdA("cwd-driveroot", CWD_SENTINEL, Buffer, ARRAYSIZE(Buffer), 1, 7, 7, 0, "<CDRIVE>\\", -1);
        Length = (int)strlen(Buffer);
        memset(Buffer, 'X', sizeof(Buffer));
        CheckCwdA("cwd-rootexact", CWD_SENTINEL, Buffer, Length, 0, ERANGE, 7, 0, NULL, 0);
        memset(Buffer, 'X', sizeof(Buffer));
        CheckCwdA("cwd-rootexactplus", CWD_SENTINEL, Buffer, Length + 1, 1, 7, 7, 0, "<CDRIVE>\\", -1);

        memset(WBuffer, 'X', sizeof(WBuffer));
        CheckCwdW("wcwd-driveroot", CWD_SENTINEL, WBuffer, ARRAYSIZE(WBuffer), 1, 7, 7, 0, L"<CDRIVE>\\", -1);
        Length = (int)wcslen(WBuffer);
        memset(WBuffer, 'X', sizeof(WBuffer));
        CheckCwdW("wcwd-rootexact", CWD_SENTINEL, WBuffer, Length, 0, ERANGE, 7, 0, NULL, 0);
        memset(WBuffer, 'X', sizeof(WBuffer));
        CheckCwdW("wcwd-rootexactplus", CWD_SENTINEL, WBuffer, Length + 1, 0, ERANGE, 7, 0, NULL, 0);
        memset(WBuffer, 'X', sizeof(WBuffer));
        CheckCwdW("wcwd-rootexactplus2", CWD_SENTINEL, WBuffer, Length + 2, 1, 7, 7, 0, L"<CDRIVE>\\", -1);
    }
    else
        ok(0, "failed to enter the drive root\n");

    _chdir(EnvDirCwdA);
    RemoveDirectoryA("ucrtdir\\sub");
    RemoveDirectoryA("ucrtdir");
    RemoveDirectoryA("ucrtwdir");
    EndEnvDir(OriginalW);
    _set_invalid_parameter_handler(OldHandler);
}
