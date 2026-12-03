/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for fabs NaN sign and payload behavior
 * COPYRIGHT:   Copyright 2026 Devin <158243242+devin-ai-integration[bot]@users.noreply.github.com>
 */

#include <apitest.h>
#include <errno.h>
#include <float.h>
#include <math.h>
#include <string.h>

static double double_from_bits(unsigned long long bits)
{
    double value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

static unsigned long long bits_from_double(double value)
{
    unsigned long long bits;
    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

START_TEST(fabs_special)
{
    static const struct
    {
        const char *Name;
        unsigned long long Input;
        unsigned long long Expected;
    } Cases[] =
    {
        { "negative-quiet-nan", 0xfff8000000000000ULL, 0x7ff8000000000000ULL },
        { "negative-quiet-nan-payload", 0xfff8000000001234ULL, 0x7ff8000000001234ULL },
        { "negative-signaling-nan", 0xfff0000000000001ULL, 0x7ff0000000000001ULL },
        { "positive-quiet-nan-payload", 0x7ff8000000001234ULL, 0x7ff8000000001234ULL },
        { "negative-zero", 0x8000000000000000ULL, 0x0000000000000000ULL },
        { "negative-normal", 0xbff0000000000000ULL, 0x3ff0000000000000ULL },
        { "negative-infinity", 0xfff0000000000000ULL, 0x7ff0000000000000ULL },
    };
    unsigned int Index;
    SYSTEM_INFO system;

    GetSystemInfo(&system);

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        double Input = double_from_bits(Cases[Index].Input);
        double Result;
        unsigned int Status;
        unsigned long long Expected = Cases[Index].Expected;

        if (system.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_INTEL &&
            (Expected & 0x7ff0000000000000ULL) == 0x7ff0000000000000ULL &&
            (Expected & 0x000fffffffffffffULL))
            Expected |= 0x0008000000000000ULL;

        errno = 0;
        _clearfp();
        Result = fabs(Input);
        Status = _statusfp();
        ok(bits_from_double(Result) == Expected,
           "%s bits=%I64x expected=%I64x\n", Cases[Index].Name,
           bits_from_double(Result), Expected);
        ok(errno == 0, "%s errno=%d\n", Cases[Index].Name, errno);
        ok(Status == 0, "%s status=%x\n", Cases[Index].Name, Status);
    }
}
