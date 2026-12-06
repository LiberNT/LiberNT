/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for secure time-of-day conversion
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <sys/timeb.h>
#include <stddef.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

typedef int (CDECL *FTIME32FN)(struct __timeb32 *);
typedef int (CDECL *FTIME64FN)(struct __timeb64 *);

static FTIME32FN pftime32_s;
static FTIME64FN pftime64_s;
static unsigned InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

static void check_timeb32_tail(struct __timeb32 *timebuf, unsigned char fill)
{
    unsigned char *bytes = (unsigned char *)timebuf;
    size_t tail = offsetof(struct __timeb32, dstflag) + sizeof(timebuf->dstflag);
    size_t i;

    for (i = tail; i < sizeof(*timebuf); i++)
        ok(bytes[i] == fill, "timeb32 tail %u=%02x fill=%02x\n", (unsigned)i, bytes[i], fill);
}

static void check_timeb64_tail(struct __timeb64 *timebuf, unsigned char fill)
{
    unsigned char *bytes = (unsigned char *)timebuf;
    size_t tail = offsetof(struct __timeb64, dstflag) + sizeof(timebuf->dstflag);
    size_t i;

    for (i = tail; i < sizeof(*timebuf); i++)
        ok(bytes[i] == fill, "timeb64 tail %u=%02x fill=%02x\n", (unsigned)i, bytes[i], fill);
}

START_TEST(secure_ftime)
{
    HMODULE m = LoadLibraryA(TEST_DLL_NAME);
    _invalid_parameter_handler Previous;
    struct __timeb32 t32a, t32b;
    struct __timeb64 t64a, t64b;
    long long delta;
    int r32, r64, e32, e64;

    ok(m != NULL, "load failed\n");
    if (!m) return;
    pftime32_s = (FTIME32FN)GetProcAddress(m, "_ftime32_s");
    ok(pftime32_s != NULL, "_ftime32_s missing\n");
    pftime64_s = (FTIME64FN)GetProcAddress(m, "_ftime64_s");
    ok(pftime64_s != NULL, "_ftime64_s missing\n");
    if (!pftime32_s || !pftime64_s)
    {
        skip("secure ftime exports missing\n");
        return;
    }

    Previous = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);

    InvalidParameters = 0;
    errno = 7;
    r32 = pftime32_s(NULL);
    e32 = errno;
    errno = 7;
    r64 = pftime64_s(NULL);
    e64 = errno;
    ok(r32 == EINVAL, "null32 ret=%d\n", r32);
    ok(e32 == EINVAL, "null32 errno=%d\n", e32);
    ok(r64 == EINVAL, "null64 ret=%d\n", r64);
    ok(e64 == EINVAL, "null64 errno=%d\n", e64);
    ok(InvalidParameters == 2, "null handlers=%u\n", InvalidParameters);

    memset(&t32a, 0x55, sizeof(t32a));
    memset(&t64a, 0x55, sizeof(t64a));
    errno = 7;
    r32 = pftime32_s(&t32a);
    e32 = errno;
    errno = 7;
    r64 = pftime64_s(&t64a);
    e64 = errno;
    ok(r32 == 0, "valid32 ret=%d\n", r32);
    ok(e32 == 7, "valid32 errno=%d\n", e32);
    ok(r64 == 0, "valid64 ret=%d\n", r64);
    ok(e64 == 7, "valid64 errno=%d\n", e64);
    ok(t32a.time > 0, "time32 not positive\n");
    ok(t64a.time > 0, "time64 not positive\n");
    ok(t32a.millitm < 1000, "millitm32=%u\n", t32a.millitm);
    ok(t64a.millitm < 1000, "millitm64=%u\n", t64a.millitm);
    ok(t32a.dstflag == 0 || t32a.dstflag == 1, "dst32=%d\n", t32a.dstflag);
    ok(t64a.dstflag == 0 || t64a.dstflag == 1, "dst64=%d\n", t64a.dstflag);
    ok(t32a.timezone == t64a.timezone, "timezone mismatch %d/%d\n", t32a.timezone, t64a.timezone);
    ok(t32a.dstflag == t64a.dstflag, "dst mismatch %d/%d\n", t32a.dstflag, t64a.dstflag);
    check_timeb32_tail(&t32a, 0x55);
    check_timeb64_tail(&t64a, 0x55);
    delta = (long long)t64a.time - (long long)t32a.time;
    ok(delta >= -2 && delta <= 2, "time delta=%d\n", (int)delta);

    memset(&t32b, 0xa5, sizeof(t32b));
    memset(&t64b, 0xa5, sizeof(t64b));
    errno = 7;
    r32 = pftime32_s(&t32b);
    e32 = errno;
    errno = 7;
    r64 = pftime64_s(&t64b);
    e64 = errno;
    ok(r32 == 0, "second32 ret=%d\n", r32);
    ok(e32 == 7, "second32 errno=%d\n", e32);
    ok(r64 == 0, "second64 ret=%d\n", r64);
    ok(e64 == 7, "second64 errno=%d\n", e64);
    ok(t32b.time >= t32a.time, "time32 went backwards\n");
    ok(t64b.time >= t64a.time, "time64 went backwards\n");
    ok(t32b.millitm < 1000, "second millitm32=%u\n", t32b.millitm);
    ok(t64b.millitm < 1000, "second millitm64=%u\n", t64b.millitm);
    check_timeb32_tail(&t32b, 0xa5);
    check_timeb64_tail(&t64b, 0xa5);
    _set_thread_local_invalid_parameter_handler(Previous);
}
