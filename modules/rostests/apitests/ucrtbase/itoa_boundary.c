/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Boundary conversion tests for _itoa/_ltoa/_ultoa/_i64toa/_ui64toa/_itow
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 *
 * Every expectation in the case table was harvested from a Windows 11
 * reference run; the table is generated mechanically from that oracle.
 */

#include <apitest.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

typedef struct _ITOA_CASE
{
    const char *Name;
    long long Value;
    int Radix;
    const char *ItoaOut;
    int ItoaErrno;
    const char *LtoaOut;
    int LtoaErrno;
    const char *UltoaOut;
    int UltoaErrno;
    const char *I64toaOut;
    int I64toaErrno;
    const char *Ui64toaOut;
    int Ui64toaErrno;
    const char *ItowOut;
    int ItowErrno;
} ITOA_CASE;

static const ITOA_CASE Cases[] =
{
    { "zero10", 0, 10, "0", 7, "0", 7, "0", 7, "0", 7, "0", 7, "0", 7 },
    { "one10", 1, 10, "1", 7, "1", 7, "1", 7, "1", 7, "1", 7, "1", 7 },
    { "neg1-10", -1, 10, "-1", 7, "-1", 7, "4294967295", 7, "-1", 7, "18446744073709551615", 7, "-1", 7 },
    { "neg1-16", -1, 16, "ffffffff", 7, "ffffffff", 7, "ffffffff", 7, "ffffffffffffffff", 7, "ffffffffffffffff", 7, "ffffffff", 7 },
    { "neg1-2", -1, 2, "11111111111111111111111111111111", 7, "11111111111111111111111111111111", 7, "11111111111111111111111111111111", 7, "1111111111111111111111111111111111111111111111111111111111111111", 7, "1111111111111111111111111111111111111111111111111111111111111111", 7, "11111111111111111111111111111111", 7 },
    { "intmax10", 2147483647, 10, "2147483647", 7, "2147483647", 7, "2147483647", 7, "2147483647", 7, "2147483647", 7, "2147483647", 7 },
    { "intmin10", -2147483648LL, 10, "-2147483648", 7, "-2147483648", 7, "2147483648", 7, "-2147483648", 7, "18446744071562067968", 7, "-2147483648", 7 },
    { "intmin16", -2147483648LL, 16, "80000000", 7, "80000000", 7, "80000000", 7, "ffffffff80000000", 7, "ffffffff80000000", 7, "80000000", 7 },
    { "neg42-10", -42, 10, "-42", 7, "-42", 7, "4294967254", 7, "-42", 7, "18446744073709551574", 7, "-42", 7 },
    { "neg42-16", -42, 16, "ffffffd6", 7, "ffffffd6", 7, "ffffffd6", 7, "ffffffffffffffd6", 7, "ffffffffffffffd6", 7, "ffffffd6", 7 },
    { "neg42-2", -42, 2, "11111111111111111111111111010110", 7, "11111111111111111111111111010110", 7, "11111111111111111111111111010110", 7, "1111111111111111111111111111111111111111111111111111111111010110", 7, "1111111111111111111111111111111111111111111111111111111111010110", 7, "11111111111111111111111111010110", 7 },
    { "hex255", 255, 16, "ff", 7, "ff", 7, "ff", 7, "ff", 7, "ff", 7, "ff", 7 },
    { "hexupper", 0xdeadbeefLL, 16, "deadbeef", 7, "deadbeef", 7, "deadbeef", 7, "deadbeef", 7, "deadbeef", 7, "deadbeef", 7 },
    { "bin5", 5, 2, "101", 7, "101", 7, "101", 7, "101", 7, "101", 7, "101", 7 },
    { "oct8", 8, 8, "10", 7, "10", 7, "10", 7, "10", 7, "10", 7, "10", 7 },
    { "base36", 35, 36, "z", 7, "z", 7, "z", 7, "z", 7, "z", 7, "z", 7 },
    { "base36big", 1295, 36, "zz", 7, "zz", 7, "zz", 7, "zz", 7, "zz", 7, "zz", 7 },
    { "llmax10", 9223372036854775807LL, 10, "-1", 7, "-1", 7, "4294967295", 7, "9223372036854775807", 7, "9223372036854775807", 7, "-1", 7 },
    { "llmin10", -9223372036854775807LL - 1, 10, "0", 7, "0", 7, "0", 7, "-9223372036854775808", 7, "9223372036854775808", 7, "0", 7 },
    { "llmin16", -9223372036854775807LL - 1, 16, "0", 7, "0", 7, "0", 7, "8000000000000000", 7, "8000000000000000", 7, "0", 7 },
};

static void
CheckNarrow(
    const ITOA_CASE *Case,
    const char *Func,
    const char *Got,
    int GotErrno,
    const char *Expected,
    int ExpectedErrno)
{
    size_t ExpectedLen = strlen(Expected);
    int MatchOk = (memcmp(Got, Expected, ExpectedLen) == 0 && Got[ExpectedLen] == '\0');
    int ErrnoOk = (GotErrno == ExpectedErrno);

    ok(MatchOk && ErrnoOk,
       "%s %s radix %d: got [%.70s] errno %d, expected [%s] errno %d\n",
       Case->Name, Func, Case->Radix,
       Got, GotErrno, Expected, ExpectedErrno);
}

START_TEST(itoa_boundary)
{
    size_t i;

    for (i = 0; i < sizeof(Cases) / sizeof(Cases[0]); ++i)
    {
        const ITOA_CASE *Case = &Cases[i];
        char Buf[80];
        wchar_t WBuf[80];
        wchar_t WExpected[80];
        int Error;
        size_t j;

        memset(Buf, 0x55, sizeof(Buf));
        errno = 7;
        _itoa((int)Case->Value, Buf, Case->Radix);
        Error = errno;
        CheckNarrow(Case, "_itoa", Buf, Error, Case->ItoaOut, Case->ItoaErrno);

        memset(Buf, 0x55, sizeof(Buf));
        errno = 7;
        _ltoa((long)Case->Value, Buf, Case->Radix);
        Error = errno;
        CheckNarrow(Case, "_ltoa", Buf, Error, Case->LtoaOut, Case->LtoaErrno);

        memset(Buf, 0x55, sizeof(Buf));
        errno = 7;
        _ultoa((unsigned long)Case->Value, Buf, Case->Radix);
        Error = errno;
        CheckNarrow(Case, "_ultoa", Buf, Error, Case->UltoaOut, Case->UltoaErrno);

        memset(Buf, 0x55, sizeof(Buf));
        errno = 7;
        _i64toa((long long)Case->Value, Buf, Case->Radix);
        Error = errno;
        CheckNarrow(Case, "_i64toa", Buf, Error, Case->I64toaOut, Case->I64toaErrno);

        memset(Buf, 0x55, sizeof(Buf));
        errno = 7;
        _ui64toa((unsigned long long)Case->Value, Buf, Case->Radix);
        Error = errno;
        CheckNarrow(Case, "_ui64toa", Buf, Error, Case->Ui64toaOut, Case->Ui64toaErrno);

        memset(WExpected, 0, sizeof(WExpected));
        for (j = 0; Case->ItowOut[j] != '\0' && j + 1 < sizeof(WExpected) / sizeof(WExpected[0]); ++j)
            WExpected[j] = (wchar_t)Case->ItowOut[j];

        memset(WBuf, 0x55, sizeof(WBuf));
        errno = 7;
        _itow((int)Case->Value, WBuf, Case->Radix);
        Error = errno;
        {
            size_t ExpectedLen = strlen(Case->ItowOut);
            int MatchOk = (wcsncmp(WBuf, WExpected, ExpectedLen) == 0 && WBuf[ExpectedLen] == 0);
            int ErrnoOk = (Error == Case->ItowErrno);
            ok(MatchOk && ErrnoOk,
               "%s _itow radix %d: errno %d expected %d, wide output %s\n",
               Case->Name, Case->Radix, Error, Case->ItowErrno,
               MatchOk ? "matches" : "MISMATCH");
        }
    }
}
