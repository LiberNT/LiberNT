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
    ok(Result == ExpectedResult, "%s result=%lld expected=%lld\n", Label, Result, ExpectedResult);
    ok(errno == ExpectedErrno, "%s errno=%d expected=%d\n", Label, errno, ExpectedErrno);
    ok((unsigned long)_doserrno == ExpectedDosErrno, "%s doserrno=%lu expected=%lu\n",
       Label, (unsigned long)_doserrno, ExpectedDosErrno);
    ok(LowioHandlerCalls == ExpectedHandlerCalls, "%s handler=%u expected=%u\n",
       Label, LowioHandlerCalls, ExpectedHandlerCalls);
}

#define CheckLowioCall(Label, Result, ExpectedResult, ExpectedErrno, ExpectedDosErrno, ExpectedHandlerCalls) \
    CheckLowioResult((Label), (Result), (ExpectedResult), (ExpectedErrno), (ExpectedDosErrno), (ExpectedHandlerCalls))

static inline int CreateLowioFile(const char *Name, const void *Data, size_t Size)
{
    HANDLE File;
    DWORD Written = 0;
    int Fd;

    _unlink(Name);
    File = CreateFileA(Name, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if ((ULONG_PTR)File == (ULONG_PTR)-1)
        return -1;
    if (!WriteFile(File, Data, (DWORD)Size, &Written, NULL) || (size_t)Written != Size)
    {
        CloseHandle(File);
        return -1;
    }
    CloseHandle(File);

    Fd = _open(Name, _O_RDWR | _O_BINARY);
    return Fd;
}

#endif
