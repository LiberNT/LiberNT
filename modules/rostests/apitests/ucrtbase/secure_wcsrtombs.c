/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for secure restartable wide string conversion validation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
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
    unsigned int i;

    for (i = 0; i < 12; ++i)
        Buffer[i] = 0x55;
}

static int BufferIs(const char *Buffer,
                    int B0, int B1, int B2, int B3,
                    int B4, int B5, int B6, int B7)
{
    return (unsigned char)Buffer[0] == B0 &&
           (unsigned char)Buffer[1] == B1 &&
           (unsigned char)Buffer[2] == B2 &&
           (unsigned char)Buffer[3] == B3 &&
           (unsigned char)Buffer[4] == B4 &&
           (unsigned char)Buffer[5] == B5 &&
           (unsigned char)Buffer[6] == B6 &&
           (unsigned char)Buffer[7] == B7 &&
           (unsigned char)Buffer[8] == 0x55 &&
           (unsigned char)Buffer[9] == 0x55 &&
           (unsigned char)Buffer[10] == 0x55 &&
           (unsigned char)Buffer[11] == 0x55;
}

static void CheckWcsrtombs(const char *Label, int NullReturn, int NullDestination,
                           size_t Count, const wchar_t *Input, size_t Limit,
                           int NullSource, int NullState,
                           errno_t ExpectedStatus, int ExpectedErrno,
                           unsigned ExpectedHandlers, size_t ExpectedReturn,
                           long ExpectedSourcePosition,
                           unsigned long ExpectedWchar, unsigned short ExpectedByte,
                           unsigned short ExpectedState,
                           int B0, int B1, int B2, int B3,
                           int B4, int B5, int B6, int B7)
{
    size_t ReturnValue = 777;
    char Buffer[12];
    const wchar_t *Source = Input;
    mbstate_t State;
    errno_t Status;
    int Error;
    long SourcePosition;

    ResetBuffer(Buffer);
    State._Wchar = 123;
    State._Byte = 0xaaaa;
    State._State = 0xbbbb;
    InvalidParameters = 0;
    errno = 7;
    Status = wcsrtombs_s(NullReturn ? NULL : &ReturnValue,
                         NullDestination ? NULL : Buffer, Count,
                         NullSource ? NULL : &Source, Limit,
                         NullState ? NULL : &State);
    Error = errno;
    SourcePosition = Source == NULL ? -1L : (long)(Source - Input);

    ok(Status == ExpectedStatus, "wrts-%s status %d expected %d\n",
       Label, Status, ExpectedStatus);
    ok(Error == ExpectedErrno, "wrts-%s errno %d expected %d\n",
       Label, Error, ExpectedErrno);
    ok(InvalidParameters == ExpectedHandlers, "wrts-%s handlers %u expected %u\n",
       Label, InvalidParameters, ExpectedHandlers);
    if (!NullReturn)
        ok(ReturnValue == ExpectedReturn, "wrts-%s return-value %I64u expected %I64u\n",
           Label, (unsigned long long)ReturnValue, (unsigned long long)ExpectedReturn);
    ok(SourcePosition == ExpectedSourcePosition, "wrts-%s source-position %ld expected %ld\n",
       Label, SourcePosition, ExpectedSourcePosition);
    if (!NullState)
        ok(State._Wchar == ExpectedWchar && State._Byte == ExpectedByte && State._State == ExpectedState,
           "wrts-%s state %lu,%x,%x\n", Label, State._Wchar, State._Byte, State._State);
    if (!NullDestination)
        ok(BufferIs(Buffer, B0, B1, B2, B3, B4, B5, B6, B7),
           "wrts-%s bytes %02x,%02x,%02x,%02x,%02x,%02x,%02x,%02x\n",
           Label, (unsigned char)Buffer[0], (unsigned char)Buffer[1],
           (unsigned char)Buffer[2], (unsigned char)Buffer[3],
           (unsigned char)Buffer[4], (unsigned char)Buffer[5],
           (unsigned char)Buffer[6], (unsigned char)Buffer[7]);
}

START_TEST(secure_wcsrtombs)
{
    _invalid_parameter_handler Previous;

    ok(setlocale(LC_CTYPE, "C") != NULL, "could not select the C locale\n");
    Previous = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);

    CheckWcsrtombs("query-full", 0, 1, 0, L"abc", 8, 0, 0,
                   0, 7, 0, 4, 0, 0, 0xaaaa, 0xbbbb,
                   0, 0, 0, 0, 0, 0, 0, 0);
    CheckWcsrtombs("query-n0", 0, 1, 0, L"abc", 0, 0, 0,
                   0, 7, 0, 4, 0, 0, 0xaaaa, 0xbbbb,
                   0, 0, 0, 0, 0, 0, 0, 0);
    CheckWcsrtombs("query-high", 0, 1, 0, L"ab\x100x", 8, 0, 0,
                   EILSEQ, EILSEQ, 0, (size_t)-1, 0, 0, 0xaaaa, 0xbbbb,
                   0, 0, 0, 0, 0, 0, 0, 0);
    CheckWcsrtombs("exact", 0, 0, 8, L"abc", 8, 0, 0,
                   0, 7, 0, 4, -1, 0, 0xaaaa, 0xbbbb,
                   0x61, 0x62, 0x63, 0x00, 0x55, 0x55, 0x55, 0x55);
    CheckWcsrtombs("exactcap4", 0, 0, 4, L"abc", 8, 0, 0,
                   0, 7, 0, 4, -1, 0, 0xaaaa, 0xbbbb,
                   0x61, 0x62, 0x63, 0x00, 0x55, 0x55, 0x55, 0x55);
    CheckWcsrtombs("limited2", 0, 0, 8, L"abc", 2, 0, 0,
                   0, 7, 0, 3, 2, 0, 0xaaaa, 0xbbbb,
                   0x61, 0x62, 0x00, 0x55, 0x55, 0x55, 0x55, 0x55);
    CheckWcsrtombs("limited0", 0, 0, 8, L"abc", 0, 0, 0,
                   0, 7, 0, 1, 0, 123, 0xaaaa, 0xbbbb,
                   0x00, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55);
    CheckWcsrtombs("shortcap3", 0, 0, 3, L"abc", 8, 0, 0,
                   ERANGE, ERANGE, 1, (size_t)-1, 3, 0, 0xaaaa, 0xbbbb,
                   0x00, 0x62, 0x63, 0x55, 0x55, 0x55, 0x55, 0x55);
    CheckWcsrtombs("shortcap1", 0, 0, 1, L"abc", 8, 0, 0,
                   ERANGE, ERANGE, 1, (size_t)-1, 1, 0, 0xaaaa, 0xbbbb,
                   0x00, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55);
    CheckWcsrtombs("trunc-cap4", 0, 0, 4, L"abc", _TRUNCATE, 0, 0,
                   0, 7, 0, 4, -1, 0, 0xaaaa, 0xbbbb,
                   0x61, 0x62, 0x63, 0x00, 0x55, 0x55, 0x55, 0x55);
    CheckWcsrtombs("trunc-cap3", 0, 0, 3, L"abc", _TRUNCATE, 0, 0,
                   ERANGE, ERANGE, 1, (size_t)-1, 3, 0, 0xaaaa, 0xbbbb,
                   0x00, 0x62, 0x63, 0x55, 0x55, 0x55, 0x55, 0x55);
    CheckWcsrtombs("trunc-cap2", 0, 0, 2, L"abc", _TRUNCATE, 0, 0,
                   ERANGE, ERANGE, 1, (size_t)-1, 2, 0, 0xaaaa, 0xbbbb,
                   0x00, 0x62, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55);
    CheckWcsrtombs("trunc-nulldest", 0, 1, 0, L"abc", _TRUNCATE, 0, 0,
                   0, 7, 0, 4, 0, 0, 0xaaaa, 0xbbbb,
                   0, 0, 0, 0, 0, 0, 0, 0);
    CheckWcsrtombs("empty", 0, 0, 8, L"", 8, 0, 0,
                   0, 7, 0, 1, -1, 0, 0xaaaa, 0xbbbb,
                   0x00, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55);
    CheckWcsrtombs("byteff", 0, 0, 8, L"\xff", 8, 0, 0,
                   0, 7, 0, 2, -1, 0, 0xaaaa, 0xbbbb,
                   0xff, 0x00, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55);
    CheckWcsrtombs("highfirst", 0, 0, 8, L"\x100x", 8, 0, 0,
                   EILSEQ, EILSEQ, 0, (size_t)-1, 0, 0, 0xaaaa, 0xbbbb,
                   0x00, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55);
    CheckWcsrtombs("highafter", 0, 0, 8, L"ab\x100x", 8, 0, 0,
                   EILSEQ, EILSEQ, 0, (size_t)-1, 2, 0, 0xaaaa, 0xbbbb,
                   0x00, 0x62, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55);
    CheckWcsrtombs("highnotreached", 0, 0, 8, L"ab\x100x", 2, 0, 0,
                   0, 7, 0, 3, 2, 0, 0xaaaa, 0xbbbb,
                   0x61, 0x62, 0x00, 0x55, 0x55, 0x55, 0x55, 0x55);
    CheckWcsrtombs("nullret-success", 1, 0, 8, L"abc", 8, 0, 0,
                   0, 7, 0, 0, -1, 0, 0xaaaa, 0xbbbb,
                   0x61, 0x62, 0x63, 0x00, 0x55, 0x55, 0x55, 0x55);
    CheckWcsrtombs("nullret-error", 1, 0, 8, L"\x100x", 8, 0, 0,
                   EILSEQ, EILSEQ, 0, 0, 0, 0, 0xaaaa, 0xbbbb,
                   0x00, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55);
    CheckWcsrtombs("nulldest-count", 0, 1, 5, L"abc", 8, 0, 0,
                   EINVAL, EINVAL, 1, (size_t)-1, 0, 123, 0xaaaa, 0xbbbb,
                   0, 0, 0, 0, 0, 0, 0, 0);
    CheckWcsrtombs("count0-dest", 0, 0, 0, L"abc", 8, 0, 0,
                   EINVAL, EINVAL, 1, (size_t)-1, 0, 123, 0xaaaa, 0xbbbb,
                   0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55);
    CheckWcsrtombs("nullsource", 0, 0, 8, L"abc", 8, 1, 0,
                   EINVAL, EINVAL, 1, (size_t)-1, 0, 123, 0xaaaa, 0xbbbb,
                   0x00, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55);
    CheckWcsrtombs("nullsource-nulldest", 0, 1, 0, L"abc", 8, 1, 0,
                   EINVAL, EINVAL, 1, (size_t)-1, 0, 123, 0xaaaa, 0xbbbb,
                   0, 0, 0, 0, 0, 0, 0, 0);
    CheckWcsrtombs("nullstate", 0, 0, 8, L"abc", 8, 0, 1,
                   0, 7, 0, 4, -1, 123, 0xaaaa, 0xbbbb,
                   0x61, 0x62, 0x63, 0x00, 0x55, 0x55, 0x55, 0x55);

    _set_thread_local_invalid_parameter_handler(Previous);
}
