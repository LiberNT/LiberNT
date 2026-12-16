/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test targeted lowio descriptor duplication
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <string.h>
#include <sys/stat.h>
#include "lowio_dup_testlib.h"

static unsigned InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

static int CheckDup2Failure(const char *Name, int Source, int Target)
{
    int Result;

    InvalidParameters = 0;
    errno = 7;
    _doserrno = 5;
    Result = _dup2(Source, Target);
    ok(Result == -1, "%s result %d\n", Name, Result);
    ok(errno == EBADF, "%s errno %d\n", Name, errno);
    ok(_doserrno == 0, "%s doserrno %lu\n", Name, (unsigned long)_doserrno);
    ok(InvalidParameters == 1, "%s handlers %u\n", Name, InvalidParameters);
    return Result;
}

static void Lowio_dup2Body(void)
{
    char SourcePath[64];
    char TargetPath[64];
    char Buffer[16];
    int Source;
    int Target;
    int FreeTarget;
    int HighTarget = 2048;
    int SourceOpen = 0;
    int TargetOpen = 0;
    int SourcePathValid = 0;
    int TargetPathValid = 0;
    int FreeTargetOpen = 0;
    int FreeWriteOk = 0;
    int ContentSetup = 0;
    int Result;
    int CloseResult;
    int WriteResult;
    int SeekResult;
    _invalid_parameter_handler OldHandler;

    OldHandler = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);
    Source = CreateLowioDupDataFile("dup2-source", "abcdef", SourcePath, sizeof(SourcePath));
    Target = CreateLowioDupDataFile("dup2-target", "XYZ", TargetPath, sizeof(TargetPath));
    ok(Source >= 0, "source fixture creation failed with errno %d\n", errno);
    ok(Target >= 0, "target fixture creation failed with errno %d\n", errno);
    if (Source >= 0)
    {
        SourceOpen = 1;
        SourcePathValid = 1;
    }
    if (Target >= 0)
    {
        TargetOpen = 1;
        TargetPathValid = 1;
    }
    if (Source < 0 || Target < 0)
        goto cleanup;

    SeekResult = (int)_lseek(Source, 3, SEEK_SET);
    ok(SeekResult == 3, "source seek failed\n");
    if (SeekResult != 3)
        goto cleanup;

    InvalidParameters = 0;
    errno = 7;
    _doserrno = 0;
    ok(_dup2(Source, Source) == 0, "same-fd result failed\n");
    ok(errno == 7, "same-fd errno %d\n", errno);
    ok(_doserrno == 0, "same-fd doserrno %lu\n", (unsigned long)_doserrno);
    ok(InvalidParameters == 0, "same-fd handlers %u\n", InvalidParameters);
    ok(_tell(Source) == 3, "same-fd position changed\n");

    FreeTarget = Target;
    CloseResult = _close(FreeTarget);
    ok(CloseResult == 0, "free-target preparation close failed\n");
    if (CloseResult == 0)
    {
        TargetOpen = 0;
        errno = 7;
        Result = _dup2(Source, FreeTarget);
        ok(Result == 0, "free-target result failed\n");
        ok(errno == 7, "free-target errno %d\n", errno);
        if (Result == 0)
        {
            FreeTargetOpen = 1;
            ok(_tell(Source) == 3, "free-target source position %ld\n", _tell(Source));
            ok(_tell(FreeTarget) == 3, "free-target position %ld\n", _tell(FreeTarget));
            WriteResult = _write(FreeTarget, "Q", 1);
            ok(WriteResult == 1, "free-target write failed\n");
            if (WriteResult == 1)
            {
                FreeWriteOk = 1;
                ok(_tell(Source) == 4, "free-target shared source position %ld\n", _tell(Source));
            }
            CloseResult = _close(FreeTarget);
            ok(CloseResult == 0, "free-target close failed\n");
            if (CloseResult == 0)
                FreeTargetOpen = 0;
            else
                goto cleanup;
        }
    }

    if (TargetOpen)
    {
        CloseResult = _close(Target);
        ok(CloseResult == 0, "target close before recreation failed\n");
        if (CloseResult == 0)
            TargetOpen = 0;
        else
            goto cleanup;
    }
    Target = OpenLowioDupDataFile(TargetPath, "XYZ");
    ok(Target >= 0, "target recreation failed with errno %d\n", errno);
    if (Target >= 0)
    {
        TargetOpen = 1;
        SeekResult = (int)_lseek(Target, 1, SEEK_SET);
        ok(SeekResult == 1, "target seek failed\n");
        if (SeekResult == 1)
        {
            errno = 7;
            Result = _dup2(Source, Target);
            ok(Result == 0, "open-target result failed\n");
            ok(errno == 7, "open-target errno %d\n", errno);
            if (Result == 0)
            {
                ok(_tell(Target) == 4, "open-target position %ld\n", _tell(Target));
                WriteResult = _write(Target, "R", 1);
                ok(WriteResult == 1, "open-target write failed\n");
                if (WriteResult == 1)
                {
                    ok(_tell(Source) == 5, "open-target shared source position %ld\n", _tell(Source));
                    ContentSetup = FreeWriteOk;
                }
            }
        }
        CloseResult = _close(Target);
        ok(CloseResult == 0, "open-target close failed\n");
        if (CloseResult == 0)
            TargetOpen = 0;
    }

    if (ContentSetup)
    {
        SeekResult = (int)_lseek(Source, 0, SEEK_SET);
        ok(SeekResult == 0, "source rewind failed\n");
        if (SeekResult == 0)
        {
            memset(Buffer, 0, sizeof(Buffer));
            ok(_read(Source, Buffer, 6) == 6, "source read failed\n");
            ok(memcmp(Buffer, "abcQRf", 6) == 0, "duplicated content mismatch\n");
        }
    }

    if (TargetOpen)
    {
        CloseResult = _close(Target);
        ok(CloseResult == 0, "target close before recreation failed\n");
        if (CloseResult == 0)
            TargetOpen = 0;
        else
            goto cleanup;
    }
    Target = OpenLowioDupDataFile(TargetPath, "XYZ");
    ok(Target >= 0, "bad-source target recreation failed with errno %d\n", errno);
    if (Target >= 0)
    {
        TargetOpen = 1;
        SeekResult = (int)_lseek(Target, 1, SEEK_SET);
        ok(SeekResult == 1, "bad-source target seek failed\n");
        if (SeekResult == 1)
        {
            Result = CheckDup2Failure("bad-source", -1, Target);
            if (Result == -1)
                ok(_tell(Target) == 1, "bad-source closed or moved target\n");
        }
        CloseResult = _close(Target);
        ok(CloseResult == 0, "bad-source target close failed\n");
        if (CloseResult == 0)
            TargetOpen = 0;
    }

    CheckDup2Failure("negative-target", Source, -1);
    CheckDup2Failure("huge-target", Source, 99999);
    if (!FreeTargetOpen && !TargetOpen && Target >= 0)
        CheckDup2Failure("closed-source", FreeTarget, Target);

    intptr_t HighHandle;

    errno = 7;
    HighHandle = _get_osfhandle(HighTarget);
    ok(HighHandle == -1 && errno == EBADF, "high-target probe handle %lld errno %d\n", (long long)HighHandle, errno);
    if (HighHandle == -1 && errno == EBADF)
    {
        errno = 7;
        Result = _dup2(Source, HighTarget);
        ok(Result == 0, "high-target result failed\n");
        ok(errno == 7, "high-target errno %d\n", errno);
        if (Result == 0)
        {
            ok(_tell(HighTarget) == _tell(Source), "high-target position mismatch\n");
            CloseResult = _close(HighTarget);
            ok(CloseResult == 0, "high-target close failed\n");
        }
    }

cleanup:
    if (FreeTargetOpen)
        _close(FreeTarget);
    if (TargetOpen)
        _close(Target);
    if (SourceOpen)
        _close(Source);
    if (SourcePathValid)
        _unlink(SourcePath);
    if (TargetPathValid)
        _unlink(TargetPath);
    _set_thread_local_invalid_parameter_handler(OldHandler);
}

static void RunInPrivateDirectory(void (*Body)(void), const char *Tag)
{
    char Original[MAX_PATH];
    char Temp[MAX_PATH];
    char Work[MAX_PATH];
    DWORD Length;
    unsigned int Attempt;

    Length = GetCurrentDirectoryA(ARRAY_SIZE(Original), Original);
    ok(Length && Length < ARRAY_SIZE(Original), "Cannot save working directory\n");
    if (!Length || Length >= ARRAY_SIZE(Original))
        return;
    Length = GetTempPathA(ARRAY_SIZE(Temp), Temp);
    ok(Length && Length + 30 < sizeof(Temp), "Invalid temp path length %lu\n", Length);
    if (!Length || Length + 30 >= sizeof(Temp))
        return;
    for (Attempt = 0; ; ++Attempt)
    {
        snprintf(Work, sizeof(Work), "%s%s-%lx-%u", Temp, Tag, GetCurrentProcessId(), Attempt);
        if (CreateDirectoryA(Work, NULL))
            break;
        if (GetLastError() != ERROR_ALREADY_EXISTS || Attempt == 255)
        {
            ok(0, "Cannot create a private test directory, error %lu\n", GetLastError());
            return;
        }
    }
    if (!SetCurrentDirectoryA(Work))
    {
        ok(0, "Cannot enter private test directory, error %lu\n", GetLastError());
    }
    else
    {
        Body();
        ok(SetCurrentDirectoryA(Original), "Cannot restore working directory, error %lu\n",
           GetLastError());
    }
    ok(RemoveDirectoryA(Work), "Private test directory still contains files, error %lu\n",
       GetLastError());
}

START_TEST(lowio_dup2)
{
    RunInPrivateDirectory(Lowio_dup2Body, "lowiodup2");
}
