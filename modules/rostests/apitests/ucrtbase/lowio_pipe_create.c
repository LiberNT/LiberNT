/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test lowio pipe creation and validation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>

static unsigned InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

static void CheckInvalidMode(const char *Name, int Mode)
{
    int Fds[2];
    int Result;

    Fds[0] = 123;
    Fds[1] = 456;
    InvalidParameters = 0;
    errno = 7;
    _doserrno = 5;
    Result = _pipe(Fds, 4096, Mode);
    ok(Result == -1, "%s result %d\n", Name, Result);
    ok(errno == EINVAL, "%s errno %d\n", Name, errno);
    ok(_doserrno == 0, "%s doserrno %lu\n", Name, (unsigned long)_doserrno);
    ok(InvalidParameters == 1, "%s handlers %u\n", Name, InvalidParameters);
    ok(Fds[0] == -1, "%s read output %d\n", Name, Fds[0]);
    ok(Fds[1] == -1, "%s write output %d\n", Name, Fds[1]);
}

static void ClosePipe(int Fds[2])
{
    if (Fds[0] >= 0)
        ok(_close(Fds[0]) == 0, "pipe read close failed\n");
    if (Fds[1] >= 0)
        ok(_close(Fds[1]) == 0, "pipe write close failed\n");
}

static void CheckCreate(const char *Name, unsigned Size, int Mode, unsigned long ExpectedInherit)
{
    int Fds[2];
    int Result;
    DWORD Flags;

    Fds[0] = 123;
    Fds[1] = 456;
    InvalidParameters = 0;
    errno = 7;
    _doserrno = 0;
    Result = _pipe(Fds, Size, Mode);
    ok(Result == 0, "%s result %d\n", Name, Result);
    ok(errno == 7, "%s errno %d\n", Name, errno);
    ok(_doserrno == 0, "%s doserrno %lu\n", Name, (unsigned long)_doserrno);
    ok(InvalidParameters == 0, "%s handlers %u\n", Name, InvalidParameters);
    ok(Fds[0] >= 0, "%s read descriptor %d\n", Name, Fds[0]);
    ok(Fds[1] >= 0, "%s write descriptor %d\n", Name, Fds[1]);
    ok(Fds[0] != Fds[1], "%s descriptors not distinct\n", Name);
    if (Result != 0)
        return;

    Flags = 0;
    ok(GetHandleInformation((HANDLE)_get_osfhandle(Fds[0]), &Flags) != 0, "%s read handle information failed\n", Name);
    ok((Flags & HANDLE_FLAG_INHERIT) == ExpectedInherit, "%s read inherit flags %lx\n", Name, (unsigned long)Flags);
    Flags = 0;
    ok(GetHandleInformation((HANDLE)_get_osfhandle(Fds[1]), &Flags) != 0, "%s write handle information failed\n", Name);
    ok((Flags & HANDLE_FLAG_INHERIT) == ExpectedInherit, "%s write inherit flags %lx\n", Name, (unsigned long)Flags);
    ClosePipe(Fds);
}

START_TEST(lowio_pipe_create)
{
    _invalid_parameter_handler Previous;
    int Result;

    Previous = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);
    InvalidParameters = 0;
    errno = 7;
    _doserrno = 5;
    Result = _pipe(NULL, 4096, _O_BINARY);
    ok(Result == -1, "null result %d\n", Result);
    ok(errno == EINVAL, "null errno %d\n", errno);
    ok(_doserrno == 0, "null doserrno %lu\n", (unsigned long)_doserrno);
    ok(InvalidParameters == 1, "null handlers %u\n", InvalidParameters);

    CheckInvalidMode("both-modes", _O_BINARY | _O_TEXT);
    CheckInvalidMode("unknown-mode", 0x200000);
    CheckCreate("binary-noinherit", 4096, _O_BINARY | _O_NOINHERIT, 0);
    CheckCreate("text-inherit", 1, _O_TEXT, HANDLE_FLAG_INHERIT);
    CheckCreate("size-zero", 0, _O_BINARY | _O_NOINHERIT, 0);
    _set_thread_local_invalid_parameter_handler(Previous);
}
