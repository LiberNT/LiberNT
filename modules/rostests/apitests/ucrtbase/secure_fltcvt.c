/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for secure floating-point conversion functions
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

typedef int (CDECL *FCVT_S)(char *, size_t, double, int, int *, int *);
typedef int (CDECL *GCVT_S)(char *, size_t, double, int);
typedef int (CDECL *ECVT_S)(char *, size_t, double, int, int *, int *);
static FCVT_S p_fcvt_s;
static GCVT_S p_gcvt_s;
static ECVT_S p_ecvt_s;

static unsigned InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

enum
{
    BYTES_UNCHANGED,
    BYTES_CLEARED,
    BYTES_DOUBLE_NUL,
    BYTES_SINGLE_NUL,
    BYTES_CLEARED2,
    BYTES_FIRST_ZERO,
    BYTES_ECVT_CLEARED
};

typedef struct _FCVT_ROW {
    const char *Name;
    size_t Size;
    double Value;
    int Digits;
    int Nulls;
    int Preset;
    int Status;
    int Error;
    int DecimalPoint;
    int Sign;
    const char *Output;
    int Bytes;
} FCVT_ROW;

typedef struct _GCVT_ROW {
    const char *Name;
    size_t Size;
    double Value;
    int Digits;
    int NullBuffer;
    int Preset;
    int Status;
    int Error;
    const char *Output;
    int Bytes;
} GCVT_ROW;

typedef struct _ECVT_ROW {
    const char *Name;
    size_t Size;
    double Value;
    int Digits;
    int Preset;
    int Status;
    int Error;
    int DecimalPoint;
    int Sign;
    const char *Output;
    int Bytes;
} ECVT_ROW;

static const FCVT_ROW FRows[] =
{
    { "basic", 12, 123.456, 2, 0, 0, 0, 0, 3, 0, "12346", BYTES_DOUBLE_NUL },
    { "negative", 12, -1.5, 1, 0, 0, 0, 0, 1, 1, "15", BYTES_DOUBLE_NUL },
    { "zero-count0", 12, 0.0, 0, 0, 0, 0, 0, 0, 0, "", BYTES_DOUBLE_NUL },
    { "zero-count2", 12, 0.0, 2, 0, 0, 0, 0, 0, 0, "00", BYTES_DOUBLE_NUL },
    { "small", 12, 0.001234, 2, 0, 0, 0, 0, -2, 0, "", BYTES_DOUBLE_NUL },
    { "small-size1", 1, 0.001234, 2, 0, 0, ERANGE, ERANGE, -777, -777, NULL, BYTES_CLEARED },
    { "small-size2", 2, 0.001234, 2, 0, 0, 0, 0, -2, 0, "", BYTES_DOUBLE_NUL },
    { "carry", 12, 9.99, 1, 0, 0, 0, 0, 2, 0, "100", BYTES_SINGLE_NUL },
    { "carry-size3", 3, 9.99, 1, 0, 0, ERANGE, ERANGE, -777, -777, NULL, BYTES_CLEARED },
    { "carry-size4", 4, 9.99, 1, 0, 0, 0, 0, 2, 0, "100", BYTES_SINGLE_NUL },
    { "carry-size5", 5, 9.99, 1, 0, 0, 0, 0, 2, 0, "100", BYTES_SINGLE_NUL },
    { "negative-count", 12, 123.456, -2, 0, 0, 0, 0, 3, 0, "1", BYTES_DOUBLE_NUL },
    { "negative-count-size2", 2, 123.456, -2, 0, 0, ERANGE, ERANGE, -777, -777, NULL, BYTES_CLEARED },
    { "negative-count-size3", 3, 123.456, -2, 0, 0, 0, 0, 3, 0, "1", BYTES_DOUBLE_NUL },
    { "tiny", 12, 1.0e-20, 2, 0, 0, 0, 0, -20, 0, "", BYTES_DOUBLE_NUL },
    { "exactplus", 7, 123.456, 2, 0, 0, 0, 0, 3, 0, "12346", BYTES_DOUBLE_NUL },
    { "len4-size5", 5, 123.456, 1, 0, 0, ERANGE, ERANGE, -777, -777, NULL, BYTES_CLEARED },
    { "len4-size6", 6, 123.456, 1, 0, 0, 0, 0, 3, 0, "1235", BYTES_DOUBLE_NUL },
    { "empty-size1", 1, 0.0, 0, 0, 0, ERANGE, ERANGE, -777, -777, NULL, BYTES_CLEARED },
    { "empty-size2", 2, 0.0, 0, 0, 0, 0, 0, 0, 0, "", BYTES_DOUBLE_NUL },
    { "size0", 0, 123.456, 2, 0, 0, EINVAL, EINVAL, -777, -777, NULL, BYTES_UNCHANGED },
    { "nullbuf", 12, 123.456, 2, 1, 0, EINVAL, EINVAL, -777, -777, NULL, BYTES_UNCHANGED },
    { "nulldec", 12, 123.456, 2, 2, 0, EINVAL, EINVAL, -777, -777, NULL, BYTES_CLEARED },
    { "nullsign", 12, 123.456, 2, 4, 0, EINVAL, EINVAL, -777, -777, NULL, BYTES_CLEARED },
    { "errno-success", 12, 123.456, 2, 0, 7, 0, 7, 3, 0, "12346", BYTES_DOUBLE_NUL },
    { "exact", 6, 123.456, 2, 0, 0, ERANGE, ERANGE, -777, -777, NULL, BYTES_CLEARED },
    { "errno-error", 5, 123.456, 1, 0, 7, ERANGE, ERANGE, -777, -777, NULL, BYTES_CLEARED },
};

static const GCVT_ROW GRows[] =
{
    { "basic", 12, 123.456, 4, 0, 0, 0, 0, "123.5", BYTES_DOUBLE_NUL },
    { "negative", 12, -1.5, 3, 0, 0, 0, 0, "-1.5", BYTES_DOUBLE_NUL },
    { "zero", 12, 0.0, 1, 0, 0, 0, 0, "0.", BYTES_DOUBLE_NUL },
    { "carry", 12, 9.99, 1, 0, 0, 0, 0, "10", BYTES_DOUBLE_NUL },
    { "digits0", 12, 123.456, 0, 0, 0, 0, 0, "e+002", BYTES_DOUBLE_NUL },
    { "digitsneg", 12, 123.456, -1, 0, 0, ERANGE, ERANGE, NULL, BYTES_CLEARED },
    { "exact", 6, 123.456, 4, 0, 0, 0, 0, "123.5", BYTES_DOUBLE_NUL },
    { "negative-short", 6, -123.456, 4, 0, 0, ERANGE, ERANGE, NULL, BYTES_CLEARED2 },
    { "negative-exact", 7, -123.456, 4, 0, 0, 0, 0, "-123.5", BYTES_DOUBLE_NUL },
    { "exponent-short", 6, 123456.0, 4, 0, 0, ERANGE, ERANGE, NULL, BYTES_CLEARED2 },
    { "exponent-size11", 11, 123456.0, 4, 0, 0, ERANGE, ERANGE, NULL, BYTES_FIRST_ZERO },
    { "exponent-size12", 12, 123456.0, 4, 0, 0, ERANGE, ERANGE, NULL, BYTES_FIRST_ZERO },
    { "exponent-size13", 13, 123456.0, 4, 0, 0, 0, 0, "1.235e+005", BYTES_DOUBLE_NUL },
    { "exponent-size16", 16, 123456.0, 4, 0, 0, 0, 0, "1.235e+005", BYTES_DOUBLE_NUL },
    { "exponent-size20", 20, 123456.0, 4, 0, 0, 0, 0, "1.235e+005", BYTES_DOUBLE_NUL },
    { "short", 5, 123.456, 4, 0, 0, ERANGE, ERANGE, NULL, BYTES_CLEARED },
    { "size1", 1, 123.456, 4, 0, 0, ERANGE, ERANGE, NULL, BYTES_CLEARED },
    { "nullbuf", 12, 123.456, 4, 1, 0, EINVAL, EINVAL, NULL, BYTES_UNCHANGED },
    { "size0digits0", 0, 123.456, 0, 0, 0, EINVAL, EINVAL, NULL, BYTES_UNCHANGED },
    { "size0digits1", 0, 123.456, 1, 0, 0, EINVAL, EINVAL, NULL, BYTES_UNCHANGED },
    { "errno-success", 12, 123.456, 4, 0, 7, 0, 7, "123.5", BYTES_DOUBLE_NUL },
    { "errno-error", 5, 123.456, 4, 0, 7, ERANGE, ERANGE, NULL, BYTES_CLEARED },
    { "digits-eq-size", 4, 1.0, 4, 0, 0, ERANGE, ERANGE, NULL, BYTES_CLEARED },
    { "digitsless", 5, 1.0, 4, 0, 0, ERANGE, ERANGE, NULL, BYTES_CLEARED },
    { "many", 12, 1.2345678901234567, 30, 0, 0, ERANGE, ERANGE, NULL, BYTES_CLEARED },
};

static const ECVT_ROW ERows[] =
{
    { "errno-success", 12, 123.456, 4, 7, 0, 7, 3, 0, "1235", BYTES_DOUBLE_NUL },
    { "errno-error", 5, 123.456, 4, 7, ERANGE, ERANGE, -777, -777, NULL, BYTES_ECVT_CLEARED },
    { "size6-count4", 6, 123.456, 4, 0, 0, 0, 3, 0, "1235", BYTES_DOUBLE_NUL },
    { "size5-count4", 5, 123.456, 4, 0, ERANGE, ERANGE, -777, -777, NULL, BYTES_ECVT_CLEARED },
    { "size4-count4", 4, 123.456, 4, 0, ERANGE, ERANGE, -777, -777, NULL, BYTES_ECVT_CLEARED },
    { "size3-count1", 3, 123.456, 1, 0, 0, 0, 3, 0, "1", BYTES_DOUBLE_NUL },
    { "size2-count1", 2, 123.456, 1, 0, ERANGE, ERANGE, -777, -777, NULL, BYTES_ECVT_CLEARED },
    { "negative-count-exact", 2, 123.456, -2, 0, 0, 0, 3, 0, "", BYTES_DOUBLE_NUL },
    { "negative-count-short", 1, 123.456, -2, 0, ERANGE, ERANGE, -777, -777, NULL, BYTES_ECVT_CLEARED },
    { "many", 12, 1.2345678901234567, 30, 0, ERANGE, ERANGE, -777, -777, NULL, BYTES_ECVT_CLEARED },
};

static void expected_bytes(unsigned char Expected[8], const char *Output, int Mode, size_t Size)
{
    size_t Length;

    memset(Expected, 0x55, 8);
    if (Mode == BYTES_UNCHANGED)
        return;
    if (Mode == BYTES_FIRST_ZERO)
    {
        Expected[0] = 0;
        return;
    }
    if (Mode == BYTES_CLEARED || Mode == BYTES_CLEARED2 || Mode == BYTES_ECVT_CLEARED)
    {
        Expected[0] = 0;
        if (Mode == BYTES_CLEARED2)
            Expected[1] = 0;
        if (Mode == BYTES_ECVT_CLEARED && Size >= 2 && Size - 2 < 8)
            Expected[Size - 2] = 0;
        return;
    }

    Length = strlen(Output);
    if (Length + 2 > 8)
        return;
    memcpy(Expected, Output, Length);
    Expected[Length] = 0;
    if (Mode == BYTES_DOUBLE_NUL)
        Expected[Length + 1] = 0;
}

static void check_bytes(const char *Name, const char *Buffer, const char *Output, int Mode, size_t Size)
{
    unsigned char Expected[8];

    if (Mode == BYTES_FIRST_ZERO)
    {
        ok((unsigned char)Buffer[0] == 0,
           "%s first byte got=%02x expected=00\n",
           Name, (unsigned char)Buffer[0]);
        return;
    }

    expected_bytes(Expected, Output, Mode, Size);
    ok(memcmp(Buffer, Expected, 8) == 0,
       "%s bytes got=%02x,%02x,%02x,%02x,%02x,%02x,%02x,%02x expected=%02x,%02x,%02x,%02x,%02x,%02x,%02x,%02x\n",
       Name,
       (unsigned char)Buffer[0], (unsigned char)Buffer[1], (unsigned char)Buffer[2], (unsigned char)Buffer[3],
       (unsigned char)Buffer[4], (unsigned char)Buffer[5], (unsigned char)Buffer[6], (unsigned char)Buffer[7],
       Expected[0], Expected[1], Expected[2], Expected[3], Expected[4], Expected[5], Expected[6], Expected[7]);
}

static void check_f(const FCVT_ROW *Row)
{
    char Buffer[16];
    int DecimalPoint = -777;
    int Sign = -777;
    int Status;
    int Error;

    memset(Buffer, 0x55, sizeof(Buffer));
    InvalidParameters = 0;
    errno = Row->Preset;
    Status = p_fcvt_s((Row->Nulls & 1) ? NULL : Buffer, Row->Size, Row->Value, Row->Digits,
                      (Row->Nulls & 2) ? NULL : &DecimalPoint,
                      (Row->Nulls & 4) ? NULL : &Sign);
    Error = errno;
    ok(Status == Row->Status, "fcvt-%s status %d expected %d\n", Row->Name, Status, Row->Status);
    ok(Error == Row->Error, "fcvt-%s errno %d expected %d\n", Row->Name, Error, Row->Error);
    ok(InvalidParameters == (Row->Status != 0), "fcvt-%s handlers %u expected %u\n",
       Row->Name, InvalidParameters, Row->Status != 0);
    ok(DecimalPoint == Row->DecimalPoint && Sign == Row->Sign,
       "fcvt-%s dec/sign %d/%d expected %d/%d\n", Row->Name,
       DecimalPoint, Sign, Row->DecimalPoint, Row->Sign);
    check_bytes(Row->Name, Buffer, Row->Output, Row->Bytes, Row->Size);
}

static void check_g(const GCVT_ROW *Row)
{
    char Buffer[16];
    int Status;
    int Error;

    memset(Buffer, 0x55, sizeof(Buffer));
    InvalidParameters = 0;
    errno = Row->Preset;
    Status = p_gcvt_s(Row->NullBuffer ? NULL : Buffer, Row->Size, Row->Value, Row->Digits);
    Error = errno;
    ok(Status == Row->Status, "gcvt-%s status %d expected %d\n", Row->Name, Status, Row->Status);
    ok(Error == Row->Error, "gcvt-%s errno %d expected %d\n", Row->Name, Error, Row->Error);
    ok(InvalidParameters == (Row->Status != 0), "gcvt-%s handlers %u expected %u\n",
       Row->Name, InvalidParameters, Row->Status != 0);
    if (Row->Output)
    {
        size_t Length = strlen(Row->Output) + 1;
        ok(memcmp(Buffer, Row->Output, Length) == 0,
           "gcvt-%s output bytes %02x,%02x,%02x,%02x,%02x,%02x expected <%s>\n", Row->Name,
           (unsigned char)Buffer[0], (unsigned char)Buffer[1], (unsigned char)Buffer[2],
           (unsigned char)Buffer[3], (unsigned char)Buffer[4], (unsigned char)Buffer[5], Row->Output);
    }
    else
    {
        check_bytes(Row->Name, Buffer, NULL, Row->Bytes, Row->Size);
    }
}

static void check_e(const ECVT_ROW *Row)
{
    char Buffer[16];
    int DecimalPoint = -777;
    int Sign = -777;
    int Status;
    int Error;

    memset(Buffer, 0x55, sizeof(Buffer));
    InvalidParameters = 0;
    errno = Row->Preset;
    Status = p_ecvt_s(Buffer, Row->Size, Row->Value, Row->Digits, &DecimalPoint, &Sign);
    Error = errno;
    ok(Status == Row->Status, "ecvt-%s status %d expected %d\n", Row->Name, Status, Row->Status);
    ok(Error == Row->Error, "ecvt-%s errno %d expected %d\n", Row->Name, Error, Row->Error);
    ok(InvalidParameters == (Row->Status != 0), "ecvt-%s handlers %u expected %u\n",
       Row->Name, InvalidParameters, Row->Status != 0);
    ok(DecimalPoint == Row->DecimalPoint && Sign == Row->Sign,
       "ecvt-%s dec/sign %d/%d expected %d/%d\n", Row->Name,
       DecimalPoint, Sign, Row->DecimalPoint, Row->Sign);
    check_bytes(Row->Name, Buffer, Row->Output, Row->Bytes, Row->Size);
}

START_TEST(secure_fltcvt)
{
    HMODULE m = LoadLibraryA(TEST_DLL_NAME);
    unsigned int i;
    _invalid_parameter_handler Previous;

    ok(m != NULL, "load failed\n");
    if (!m)
        return;
    Previous = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);
    p_fcvt_s = (FCVT_S)GetProcAddress(m, "_fcvt_s");
    p_gcvt_s = (GCVT_S)GetProcAddress(m, "_gcvt_s");
    p_ecvt_s = (ECVT_S)GetProcAddress(m, "_ecvt_s");
    ok(p_fcvt_s != NULL, "_fcvt_s missing\n");
    ok(p_gcvt_s != NULL, "_gcvt_s missing\n");
    ok(p_ecvt_s != NULL, "_ecvt_s missing\n");
    if (!p_fcvt_s || !p_gcvt_s || !p_ecvt_s)
    {
        skip("secure floating conversion exports missing\n");
        return;
    }

    for (i = 0; i < ARRAY_SIZE(FRows); i++)
        check_f(&FRows[i]);
    for (i = 0; i < ARRAY_SIZE(GRows); i++)
        check_g(&GRows[i]);
    for (i = 0; i < ARRAY_SIZE(ERows); i++)
        check_e(&ERows[i]);
    _set_thread_local_invalid_parameter_handler(Previous);
}
