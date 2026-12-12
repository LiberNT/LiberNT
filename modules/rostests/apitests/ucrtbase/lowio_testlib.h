/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared lowio validation helpers
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#ifndef UCRTBASE_LOWIO_TESTLIB_H
#define UCRTBASE_LOWIO_TESTLIB_H

#include <apitest.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned LowioHandlerCalls;

static inline void __cdecl LowioInvalidHandler(const wchar_t *Expression, const wchar_t *Function,
                                               const wchar_t *File, unsigned int Line, uintptr_t Reserved)
{
    (void)Expression; (void)Function; (void)File; (void)Line; (void)Reserved;
    ++LowioHandlerCalls;
}

static inline void ResetLowioState(void)
{
    errno = 7;
    _doserrno = 7;
    LowioHandlerCalls = 0;
}

static inline void CheckLowioResult(const char *Label, long long Result, long long ExpectedResult,
                                    int ExpectedErrno, unsigned long ExpectedDosErrno,
                                    unsigned ExpectedHandlerCalls)
{
    int ActualErrno = errno;
    unsigned long ActualDosErrno = (unsigned long)_doserrno;
    unsigned ActualHandlerCalls = LowioHandlerCalls;

    ok(Result == ExpectedResult, "%s result=%lld expected=%lld\n", Label, Result, ExpectedResult);
    ok(ActualErrno == ExpectedErrno, "%s errno=%d expected=%d\n", Label, ActualErrno, ExpectedErrno);
    ok(ActualDosErrno == ExpectedDosErrno, "%s doserrno=%lu expected=%lu\n",
       Label, ActualDosErrno, ExpectedDosErrno);
    ok(ActualHandlerCalls == ExpectedHandlerCalls, "%s handler=%u expected=%u\n",
       Label, ActualHandlerCalls, ExpectedHandlerCalls);
}

#define CheckLowioCall(Label, Result, ExpectedResult, ExpectedErrno, ExpectedDosErrno, ExpectedHandlerCalls) \
    CheckLowioResult((Label), (Result), (ExpectedResult), (ExpectedErrno), (ExpectedDosErrno), (ExpectedHandlerCalls))

static inline int CreateLowioFile(const char *Tag, const void *Data, size_t Size,
                                  char *Path, size_t PathSize)
{
    int Attempt;

    for (Attempt = 0; Attempt < 100; ++Attempt)
    {
        int Length = snprintf(Path, PathSize, "lowio-%lu-%s-%d.tmp",
                              (unsigned long)GetCurrentProcessId(), Tag, Attempt);
        int Fd;

        if (Length < 0 || (size_t)Length >= PathSize)
            return -1;

        errno = 0;
        Fd = _open(Path, _O_RDWR | _O_CREAT | _O_EXCL | _O_BINARY, 0600);
        if (Fd >= 0)
        {
            if (Size && _write(Fd, Data, (unsigned int)Size) != (int)Size)
            {
                _close(Fd);
                _unlink(Path);
                return -1;
            }
            if (_lseek(Fd, 0, SEEK_SET) != 0)
            {
                _close(Fd);
                _unlink(Path);
                return -1;
            }
            return Fd;
        }
        if (errno != EEXIST)
            break;
    }
    return -1;
}

#endif
