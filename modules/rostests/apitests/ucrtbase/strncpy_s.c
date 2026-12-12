#include <apitest.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

static unsigned InvalidParameters;
static volatile size_t ZeroSize;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

static unsigned int HexValue(char Value)
{
    if (Value >= '0' && Value <= '9')
        return Value - '0';
    return Value - 'a' + 10;
}

static void CheckBytes(const char *Name, const unsigned char *Got, const char *ExpectedHex)
{
    unsigned char Expected[10];
    size_t Index;

    for (Index = 0; Index < ARRAYSIZE(Expected); ++Index)
        Expected[Index] = (unsigned char)((HexValue(ExpectedHex[Index * 2]) << 4) |
                                          HexValue(ExpectedHex[Index * 2 + 1]));

    ok(memcmp(Got, Expected, sizeof(Expected)) == 0,
       "%s bytes got=%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x expected=%s\n",
       Name, Got[0], Got[1], Got[2], Got[3], Got[4], Got[5], Got[6], Got[7], Got[8], Got[9],
       ExpectedHex);
}

static void CheckCountedCopy(const char *Name,
                             int NullDestination,
                             size_t Size,
                             int NullSource,
                             const char *Source,
                             size_t Count,
                             int ExpectedResult,
                             int ExpectedErrno,
                             unsigned ExpectedInvalidParameters,
                             const char *ExpectedHex)
{
    unsigned char Destination[12];
    int Result;
    int Error;

    memset(Destination, 0x55, sizeof(Destination));
    InvalidParameters = 0;
    errno = 7;
    Result = strncpy_s(NullDestination ? NULL : (char *)Destination,
                       Size,
                       NullSource ? NULL : Source,
                       Count);
    Error = errno;

    ok_int(Result, ExpectedResult);
    ok(Error == ExpectedErrno, "%s errno=%d expected=%d\n", Name, Error, ExpectedErrno);
    ok(InvalidParameters == ExpectedInvalidParameters,
       "%s invalid parameter count=%u expected=%u\n",
       Name, InvalidParameters, ExpectedInvalidParameters);
    CheckBytes(Name, Destination, ExpectedHex);
}

START_TEST(strncpy_s)
{
    _invalid_parameter_handler Previous =
        _set_thread_local_invalid_parameter_handler(CountInvalidParameter);

    CheckCountedCopy("counted", 0, 6, 0, "abcdef", 3, 0, 7, 0, "61626300555555555555");
    CheckCountedCopy("count0-null", 1, 4, 1, "abcdef", 0, EINVAL, EINVAL, 1, "55555555555555555555");
    CheckCountedCopy("nulldest", 1, 4, 0, "abcdef", 1, EINVAL, EINVAL, 1, "55555555555555555555");
    CheckCountedCopy("nullsrc", 0, 4, 1, "abcdef", 3, EINVAL, EINVAL, 1, "00555555555555555555");
    CheckCountedCopy("size0", 0, ZeroSize, 0, "abcdef", 1, EINVAL, EINVAL, 1, "55555555555555555555");
    CheckCountedCopy("tight", 0, 3, 0, "abcdef", 4, ERANGE, ERANGE, 1, "00626355555555555555");
    CheckCountedCopy("truncate", 0, 4, 0, "abcdef", _TRUNCATE, STRUNCATE, 7, 0, "61626300555555555555");
    CheckCountedCopy("longcount", 0, 6, 0, "abc", 5, 0, 7, 0, "61626300555555555555");
    CheckCountedCopy("exact", 0, 4, 0, "abc", _TRUNCATE, 0, 7, 0, "61626300555555555555");

    _set_thread_local_invalid_parameter_handler(Previous);
}
