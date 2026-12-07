/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for secure character conversion validation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <limits.h>
#include <locale.h>
#include <stdlib.h>
#include <wchar.h>

static unsigned InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

static void ResetBuffer(char *Buffer)
{
    Buffer[0] = 0x55;
    Buffer[1] = 0x55;
    Buffer[2] = 0x55;
    Buffer[3] = 0x55;
    Buffer[4] = 0x55;
}

static int BufferIs(const char *Buffer, int B0, int B1, int B2, int B3)
{
    return (unsigned char)Buffer[0] == B0 &&
           (unsigned char)Buffer[1] == B1 &&
           (unsigned char)Buffer[2] == B2 &&
           (unsigned char)Buffer[3] == B3 &&
           (unsigned char)Buffer[4] == 0x55;
}

static void CheckWctomb(const char *Label, int NullReturn, int NullDestination,
                        size_t Count, wchar_t Wide, errno_t ExpectedStatus,
                        int ExpectedErrno, unsigned ExpectedHandlers, int ExpectedReturn,
                        int B0, int B1, int B2, int B3)
{
    int ReturnValue = 777;
    char Buffer[5];
    errno_t Status;
    int Error;

    ResetBuffer(Buffer);
    InvalidParameters = 0;
    errno = 7;
    Status = wctomb_s(NullReturn ? NULL : &ReturnValue,
                      NullDestination ? NULL : Buffer, Count, Wide);
    Error = errno;

    ok(Status == ExpectedStatus, "wt-%s status %d expected %d\n",
       Label, Status, ExpectedStatus);
    ok(Error == ExpectedErrno, "wt-%s errno %d expected %d\n",
       Label, Error, ExpectedErrno);
    ok(InvalidParameters == ExpectedHandlers, "wt-%s handlers %u expected %u\n",
       Label, InvalidParameters, ExpectedHandlers);
    if (!NullReturn)
        ok(ReturnValue == ExpectedReturn, "wt-%s return-value %d expected %d\n",
           Label, ReturnValue, ExpectedReturn);
    if (!NullDestination)
        ok(BufferIs(Buffer, B0, B1, B2, B3), "wt-%s bytes %02x,%02x,%02x,%02x\n",
           Label, (unsigned char)Buffer[0], (unsigned char)Buffer[1],
           (unsigned char)Buffer[2], (unsigned char)Buffer[3]);
}

static void CheckWctombLocale(const char *Label, _locale_t Locale,
                              size_t Count, wchar_t Wide, errno_t ExpectedStatus,
                              int ExpectedErrno, unsigned ExpectedHandlers, int ExpectedReturn,
                              int B0, int B1, int B2, int B3)
{
    int ReturnValue = 777;
    char Buffer[5];
    errno_t Status;
    int Error;

    ResetBuffer(Buffer);
    InvalidParameters = 0;
    errno = 7;
    Status = _wctomb_s_l(&ReturnValue, Buffer, Count, Wide, Locale);
    Error = errno;

    ok(Status == ExpectedStatus, "wtl-%s status %d expected %d\n",
       Label, Status, ExpectedStatus);
    ok(Error == ExpectedErrno, "wtl-%s errno %d expected %d\n",
       Label, Error, ExpectedErrno);
    ok(InvalidParameters == ExpectedHandlers, "wtl-%s handlers %u expected %u\n",
       Label, InvalidParameters, ExpectedHandlers);
    ok(ReturnValue == ExpectedReturn, "wtl-%s return-value %d expected %d\n",
       Label, ReturnValue, ExpectedReturn);
    ok(BufferIs(Buffer, B0, B1, B2, B3), "wtl-%s bytes %02x,%02x,%02x,%02x\n",
       Label, (unsigned char)Buffer[0], (unsigned char)Buffer[1],
       (unsigned char)Buffer[2], (unsigned char)Buffer[3]);
}

static void CheckWcrtomb(const char *Label, int NullReturn, int NullDestination,
                         size_t Count, wchar_t Wide, int NullState,
                         errno_t ExpectedStatus, int ExpectedErrno,
                         unsigned ExpectedHandlers, size_t ExpectedReturn,
                         unsigned long ExpectedWchar, unsigned short ExpectedByte,
                         unsigned short ExpectedState,
                         int B0, int B1, int B2, int B3)
{
    size_t ReturnValue = 777;
    char Buffer[5];
    mbstate_t State;
    errno_t Status;
    int Error;

    ResetBuffer(Buffer);
    State._Wchar = 123;
    State._Byte = 0xaaaa;
    State._State = 0xbbbb;
    InvalidParameters = 0;
    errno = 7;
    Status = wcrtomb_s(NullReturn ? NULL : &ReturnValue,
                       NullDestination ? NULL : Buffer, Count, Wide,
                       NullState ? NULL : &State);
    Error = errno;

    ok(Status == ExpectedStatus, "wr-%s status %d expected %d\n",
       Label, Status, ExpectedStatus);
    ok(Error == ExpectedErrno, "wr-%s errno %d expected %d\n",
       Label, Error, ExpectedErrno);
    ok(InvalidParameters == ExpectedHandlers, "wr-%s handlers %u expected %u\n",
       Label, InvalidParameters, ExpectedHandlers);
    if (!NullReturn)
        ok(ReturnValue == ExpectedReturn, "wr-%s return-value %I64u expected %I64u\n",
           Label, (unsigned long long)ReturnValue, (unsigned long long)ExpectedReturn);
    if (!NullState)
        ok(State._Wchar == ExpectedWchar && State._Byte == ExpectedByte && State._State == ExpectedState,
           "wr-%s state %lu,%x,%x\n", Label, State._Wchar, State._Byte, State._State);
    if (!NullDestination)
        ok(BufferIs(Buffer, B0, B1, B2, B3), "wr-%s bytes %02x,%02x,%02x,%02x\n",
           Label, (unsigned char)Buffer[0], (unsigned char)Buffer[1],
           (unsigned char)Buffer[2], (unsigned char)Buffer[3]);
}

START_TEST(secure_charcvt)
{
    _invalid_parameter_handler Previous;
    _locale_t CLocale;

    ok(setlocale(LC_CTYPE, "C") != NULL, "could not select the C locale\n");
    Previous = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);
    CLocale = _create_locale(LC_CTYPE, "C");
    ok(CLocale != NULL, "could not create the C locale\n");

    CheckWctomb("statequery", 0, 1, 1, L'A', 0, 7, 0, 0, 0, 0, 0, 0);
    CheckWctomb("statequery-large", 0, 1, (size_t)INT_MAX + 1, L'A', 0, 7, 0, 0, 0, 0, 0, 0);
    CheckWctomb("querysize", 0, 1, 0, L'A', 0, 7, 0, 1, 0, 0, 0, 0);
    CheckWctomb("queryhigh", 0, 1, 0, 0x100, EILSEQ, EILSEQ, 0, -1, 0, 0, 0, 0);
    CheckWctomb("nullret", 1, 0, 1, L'A', 0, 7, 0, 0, 0x41, 0x55, 0x55, 0x55);
    CheckWctomb("count0", 0, 0, 0, L'A', ERANGE, ERANGE, 1, -1, 0x55, 0x55, 0x55, 0x55);
    CheckWctomb("counthuge", 0, 0, (size_t)INT_MAX + 1, L'A', EINVAL, EINVAL, 1, -1, 0x55, 0x55, 0x55, 0x55);
    CheckWctomb("ascii1", 0, 0, 1, L'A', 0, 7, 0, 1, 0x41, 0x55, 0x55, 0x55);
    CheckWctomb("ascii4", 0, 0, 4, L'A', 0, 7, 0, 1, 0x41, 0x55, 0x55, 0x55);
    CheckWctomb("nul", 0, 0, 1, L'\0', 0, 7, 0, 1, 0x00, 0x55, 0x55, 0x55);
    CheckWctomb("byteff", 0, 0, 1, 0xff, 0, 7, 0, 1, 0xff, 0x55, 0x55, 0x55);
    CheckWctomb("high4", 0, 0, 4, 0x100, EILSEQ, EILSEQ, 0, -1, 0x00, 0x00, 0x00, 0x00);
    CheckWctomb("high0", 0, 0, 0, 0x100, EILSEQ, EILSEQ, 0, -1, 0x55, 0x55, 0x55, 0x55);
    CheckWctomb("surrogate", 0, 0, 4, 0xd800, EILSEQ, EILSEQ, 0, -1, 0x00, 0x00, 0x00, 0x00);

    if (CLocale)
    {
        CheckWctombLocale("c-ascii", CLocale, 1, L'A', 0, 7, 0, 1, 0x41, 0x55, 0x55, 0x55);
        CheckWctombLocale("c-high", CLocale, 4, 0x100, EILSEQ, EILSEQ, 0, -1, 0x00, 0x00, 0x00, 0x00);
    }
    CheckWctombLocale("null-locale", NULL, 1, L'A', 0, 7, 0, 1, 0x41, 0x55, 0x55, 0x55);

    CheckWcrtomb("nulldest-count", 0, 1, 1, L'A', 0, EINVAL, EINVAL, 1, 777,
                 123, 0xaaaa, 0xbbbb, 0, 0, 0, 0);
    CheckWcrtomb("query", 0, 1, 0, L'A', 0, 0, 7, 0, 1,
                 0, 0xaaaa, 0xbbbb, 0, 0, 0, 0);
    CheckWcrtomb("queryhigh", 0, 1, 0, 0x100, 0, EILSEQ, EILSEQ, 0, (size_t)-1,
                 0, 0xaaaa, 0xbbbb, 0, 0, 0, 0);
    CheckWcrtomb("nullret", 1, 0, 1, L'A', 0, 0, 7, 0, 0,
                 0, 0xaaaa, 0xbbbb, 0x41, 0x55, 0x55, 0x55);
    CheckWcrtomb("nullstate", 0, 0, 1, L'A', 1, 0, 7, 0, 1,
                 123, 0xaaaa, 0xbbbb, 0x41, 0x55, 0x55, 0x55);
    CheckWcrtomb("count0", 0, 0, 0, L'A', 0, 0, 7, 0, 1,
                 0, 0xaaaa, 0xbbbb, 0x41, 0x55, 0x55, 0x55);
    CheckWcrtomb("ascii1", 0, 0, 1, L'A', 0, 0, 7, 0, 1,
                 0, 0xaaaa, 0xbbbb, 0x41, 0x55, 0x55, 0x55);
    CheckWcrtomb("ascii4", 0, 0, 4, L'A', 0, 0, 7, 0, 1,
                 0, 0xaaaa, 0xbbbb, 0x41, 0x55, 0x55, 0x55);
    CheckWcrtomb("nul", 0, 0, 1, L'\0', 0, 0, 7, 0, 1,
                 0, 0xaaaa, 0xbbbb, 0x00, 0x55, 0x55, 0x55);
    CheckWcrtomb("byteff", 0, 0, 1, 0xff, 0, 0, 7, 0, 1,
                 0, 0xaaaa, 0xbbbb, 0xff, 0x55, 0x55, 0x55);
    CheckWcrtomb("high4", 0, 0, 4, 0x100, 0, EILSEQ, EILSEQ, 0, (size_t)-1,
                 0, 0xaaaa, 0xbbbb, 0x55, 0x55, 0x55, 0x55);
    CheckWcrtomb("high0", 0, 0, 0, 0x100, 0, EILSEQ, EILSEQ, 0, (size_t)-1,
                 0, 0xaaaa, 0xbbbb, 0x55, 0x55, 0x55, 0x55);
    CheckWcrtomb("surrogate", 0, 0, 4, 0xd800, 0, EILSEQ, EILSEQ, 0, (size_t)-1,
                 0, 0xaaaa, 0xbbbb, 0x55, 0x55, 0x55, 0x55);

    if (CLocale)
        _free_locale(CLocale);
    _set_thread_local_invalid_parameter_handler(Previous);
}
