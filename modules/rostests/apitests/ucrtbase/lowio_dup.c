/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test lowio descriptor duplication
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

static void CheckInvalidDup(const char *Name, int Fd)
{
    int Result;

    InvalidParameters = 0;
    errno = 7;
    _doserrno = 5;
    Result = _dup(Fd);
    ok(Result == -1, "%s result %d\n", Name, Result);
    ok(errno == EBADF, "%s errno %d\n", Name, errno);
    ok(_doserrno == 0, "%s doserrno %lu\n", Name, (unsigned long)_doserrno);
    ok(InvalidParameters == 1, "%s handlers %u\n", Name, InvalidParameters);
}

static void Lowio_dupBody(void)
{
    char Path[64];
    int Source;
    int Duplicate = -1;
    int SourceOpen = 0;
    int DuplicateOpen = 0;
    int SeekResult;
    _invalid_parameter_handler OldHandler;

    OldHandler = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);
    Source = CreateLowioDupDataFile("dup", "abcdef", Path, sizeof(Path));
    ok(Source >= 0, "fixture creation failed with errno %d\n", errno);
    if (Source < 0)
    {
        _set_thread_local_invalid_parameter_handler(OldHandler);
        return;
    }
    SourceOpen = 1;

    SeekResult = (int)_lseek(Source, 2, SEEK_SET);
    ok(SeekResult == 2, "initial seek failed\n");
    if (SeekResult == 2)
    {
        InvalidParameters = 0;
        errno = 7;
        _doserrno = 0;
        Duplicate = _dup(Source);
        ok(Duplicate >= 0, "valid result %d\n", Duplicate);
        ok(Duplicate != Source, "valid result reused source descriptor\n");
        ok(errno == 7, "valid errno %d\n", errno);
        ok(_doserrno == 0, "valid doserrno %lu\n", (unsigned long)_doserrno);
        ok(InvalidParameters == 0, "valid handlers %u\n", InvalidParameters);
        if (Duplicate >= 0)
        {
            int WriteResult;
            int RewindResult = -1;

            DuplicateOpen = 1;
            ok(_tell(Source) == 2, "source position %ld\n", _tell(Source));
            ok(_tell(Duplicate) == 2, "duplicate position %ld\n", _tell(Duplicate));
            WriteResult = _write(Duplicate, "Q", 1);
            ok(WriteResult == 1, "duplicate write failed\n");
            if (WriteResult == 1)
            {
                int SourceClose;

                ok(_tell(Source) == 3, "source shared position %ld\n", _tell(Source));
                ok(_tell(Duplicate) == 3, "duplicate shared position %ld\n", _tell(Duplicate));
                SourceClose = _close(Source);
                ok(SourceClose == 0, "source close failed\n");
                if (SourceClose == 0)
                {
                    SourceOpen = 0;
                    ok(_tell(Duplicate) == 3, "duplicate invalidated %ld\n", _tell(Duplicate));
                    RewindResult = (int)_lseek(Duplicate, 0, SEEK_SET);
                    ok(RewindResult == 0, "duplicate rewind failed\n");
                    if (RewindResult == 0)
                    {
                        char Buffer[16];

                        memset(Buffer, 0, sizeof(Buffer));
                        ok(_read(Duplicate, Buffer, 6) == 6, "duplicate read failed\n");
                        ok(memcmp(Buffer, "abQdef", 6) == 0, "duplicate content mismatch\n");
                    }
                }
            }
            if (DuplicateOpen)
            {
                int DuplicateClose = _close(Duplicate);

                ok(DuplicateClose == 0, "duplicate close failed\n");
                if (DuplicateClose == 0)
                    DuplicateOpen = 0;
            }
        }
    }

    CheckInvalidDup("negative", -1);
    if (!SourceOpen)
        CheckInvalidDup("closed", Source);
    CheckInvalidDup("huge", 99999);
    if (DuplicateOpen)
        _close(Duplicate);
    if (SourceOpen)
        _close(Source);
    _unlink(Path);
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

START_TEST(lowio_dup)
{
    RunInPrivateDirectory(Lowio_dupBody, "lowiodup");
}
