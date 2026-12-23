/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _ecvt_s
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

typedef int (__cdecl *PFN_ECVT_S)(char *, size_t, double, int, int *, int *);

typedef struct _ECVT_S_CASE {
    double Value;
    int Count;
    const char *Expected;
    int DecimalPoint;
    int Sign;
} ECVT_S_CASE;

static const ECVT_S_CASE Cases[] =
{
    { 0.0, 0, "", 0, 0 },
    { 0.0, 1, "0", 0, 0 },
    { -0.0, 2, "00", 0, 1 },
    { 1.0, 0, "", 1, 0 },
    { 1.0, 1, "1", 1, 0 },
    { 1.0, 5, "10000", 1, 0 },
    { -1.0, 3, "100", 1, 1 },
    { 1.5, 1, "2", 1, 0 },
    { 0.5, 1, "5", 0, 0 },
    { 123.456, 1, "1", 3, 0 },
    { 123.456, 4, "1235", 3, 0 },
    { 123.456, 8, "12345600", 3, 0 },
    { -123.456, 4, "1235", 3, 1 },
    { 9.99, 1, "1", 2, 0 },
    { 9.99, 2, "10", 2, 0 },
    { 9.99, 3, "999", 1, 0 },
    { 999.5, 3, "100", 4, 0 },
    { 0.0012345, 2, "12", -2, 0 },
    { 1.0e-20, 2, "10", -19, 0 },
    { 1.0e20, 2, "10", 21, 0 },
    { 1.2345678901234567, 17, "12345678901234567", 1, 0 },
    { 1.2345678901234567, 30, "123456789012345670000000000000", 1, 0 },
    { 1.5, -1, "", 1, 0 },
    { 123.456, -2, "", 3, 0 },
};

START_TEST(_ecvt_s)
{
    HMODULE Msvcrt = GetModuleHandleA("msvcrt.dll");
    PFN_ECVT_S p_ecvt_s = (PFN_ECVT_S)GetProcAddress(Msvcrt, "_ecvt_s");

    ok(p_ecvt_s != NULL, "_ecvt_s is not exported\n");
    if (!p_ecvt_s)
        return;

    for (unsigned int i = 0; i < ARRAY_SIZE(Cases); i++)
    {
        char Buffer[96];
        int DecimalPoint = -777;
        int Sign = -777;
        int Status;

        memset(Buffer, 'X', sizeof(Buffer));
        *_errno() = 0;
        Status = p_ecvt_s(Buffer, sizeof(Buffer), Cases[i].Value, Cases[i].Count,
                          &DecimalPoint, &Sign);
        ok(Status == 0, "case %u status %d\n", i + 1, Status);
        ok(strcmp(Buffer, Cases[i].Expected) == 0,
           "case %u output <%s>, expected <%s>\n", i + 1, Buffer, Cases[i].Expected);
        ok(DecimalPoint == Cases[i].DecimalPoint && Sign == Cases[i].Sign,
           "case %u decpt %d sign %d, expected %d/%d\n", i + 1,
           DecimalPoint, Sign, Cases[i].DecimalPoint, Cases[i].Sign);
        ok(*_errno() == 0, "case %u errno %d\n", i + 1, *_errno());
    }

    {
        char Buffer[8];
        int DecimalPoint;
        int Sign;
        int Status;

        memset(Buffer, 'X', sizeof(Buffer));
        DecimalPoint = Sign = -777;
        *_errno() = 0;
        Status = p_ecvt_s(Buffer, 6, 123.456, 4, &DecimalPoint, &Sign);
        ok(Status == 0 && strcmp(Buffer, "1235") == 0 &&
           DecimalPoint == 3 && Sign == 0 && *_errno() == 0,
           "exact-size conversion mismatch: status %d output <%s> decpt %d sign %d errno %d\n",
           Status, Buffer, DecimalPoint, Sign, *_errno());
        ok(Buffer[5] == '\0' && Buffer[7] == 'X',
           "exact-size conversion tail mismatch: %02x %02x\n",
           (unsigned char)Buffer[5], (unsigned char)Buffer[7]);

        memset(Buffer, 'X', sizeof(Buffer));
        DecimalPoint = Sign = -777;
        *_errno() = 0;
        Status = p_ecvt_s(Buffer, 5, 123.456, 4, &DecimalPoint, &Sign);
        ok(Status == ERANGE, "short buffer status %d\n", Status);
        ok(*_errno() == ERANGE, "short buffer errno %d\n", *_errno());
        ok(Buffer[0] == '\0' && Buffer[1] == 'X',
           "short buffer output mismatch: %02x %02x\n",
           (unsigned char)Buffer[0], (unsigned char)Buffer[1]);
        ok(DecimalPoint == -777 && Sign == -777,
           "short buffer outputs changed: %d %d\n", DecimalPoint, Sign);

        memset(Buffer, 'X', sizeof(Buffer));
        DecimalPoint = Sign = -777;
        *_errno() = 0;
        Status = p_ecvt_s(Buffer, 1, 0.0, 0, &DecimalPoint, &Sign);
        ok(Status == ERANGE && *_errno() == ERANGE && Buffer[0] == '\0' &&
           DecimalPoint == -777 && Sign == -777,
           "size-one zero-count mismatch: status %d errno %d buffer %02x decpt %d sign %d\n",
           Status, *_errno(), (unsigned char)Buffer[0], DecimalPoint, Sign);

        memset(Buffer, 'X', sizeof(Buffer));
        DecimalPoint = Sign = -777;
        *_errno() = 0;
        Status = p_ecvt_s(Buffer, 2, 0.0, 0, &DecimalPoint, &Sign);
        ok(Status == 0 && *_errno() == 0 && Buffer[0] == '\0' && Buffer[1] == '\0' &&
           DecimalPoint == 0 && Sign == 0,
           "size-two zero-count mismatch: status %d errno %d buffer %02x decpt %d sign %d\n",
           Status, *_errno(), (unsigned char)Buffer[0], DecimalPoint, Sign);
    }

    {
        char Buffer[4] = { 'a', 'b', 'c', 'd' };
        int DecimalPoint = -777;
        int Sign = -777;

        *_errno() = 0;
        ok(p_ecvt_s(NULL, 4, 1.0, 1, &DecimalPoint, &Sign) == EINVAL,
           "null buffer status mismatch\n");
        ok(*_errno() == EINVAL, "null buffer errno %d\n", *_errno());

        *_errno() = 0;
        ok(p_ecvt_s(Buffer, 0, 1.0, 1, &DecimalPoint, &Sign) == EINVAL,
           "zero-size status mismatch\n");
        ok(*_errno() == EINVAL && memcmp(Buffer, "abcd", 4) == 0,
           "zero-size errno/output mismatch: %d %.4s\n", *_errno(), Buffer);

        *_errno() = 0;
        ok(p_ecvt_s(Buffer, sizeof(Buffer), 1.0, 1, NULL, &Sign) == EINVAL,
           "null decpt status mismatch\n");
        ok(*_errno() == EINVAL && Buffer[0] == '\0',
           "null decpt errno/output mismatch: %d %02x\n", *_errno(), (unsigned char)Buffer[0]);

        *_errno() = 0;
        ok(p_ecvt_s(Buffer, sizeof(Buffer), 1.0, 1, &DecimalPoint, NULL) == EINVAL,
           "null sign status mismatch\n");
        ok(*_errno() == EINVAL && Buffer[0] == '\0',
           "null sign errno/output mismatch: %d %02x\n", *_errno(), (unsigned char)Buffer[0]);
    }
}
