/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover fixed-count wide copies with wmemcpy_s
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static unsigned InvalidParameters;

static void __cdecl
CountInvalidParameter(const wchar_t *Expression, const wchar_t *Function,
                      const wchar_t *File, unsigned Line, uintptr_t Reserved)
{
    ++InvalidParameters;
}

static const wchar_t Filled6[6] = {0x5555, 0x5555, 0x5555, 0x5555, 0x5555, 0x5555};
static const wchar_t Basic6[6] = {L'a', L'b', L'c', 0x5555, 0x5555, 0x5555};
static const wchar_t Zero4Fill6[6] = {0, 0, 0, 0, 0x5555, 0x5555};
static const wchar_t Zero2Fill6[6] = {0, 0, 0x5555, 0x5555, 0x5555, 0x5555};
static const wchar_t OverlapRight8[8] = {L'a', L'a', L'b', L'c', L'd', L'f', L'g', L'h'};
static const wchar_t OverlapLeft8[8] = {L'b', L'c', L'd', L'e', L'e', L'f', L'g', L'h'};
static const wchar_t OverlapSame8[8] = {L'a', L'b', L'c', L'd', L'e', L'f', L'g', L'h'};

static void check_error(const char *name, int null_dest, size_t size, int null_source, size_t count,
                    int expected_result, int expected_errno, unsigned expected_handler, const wchar_t *expected)
{
    wchar_t dest[10];
    wchar_t source[10] = L"abcdefghi";
    int result;
    int error;
    for (unsigned int i = 0; i < _countof(dest); ++i) dest[i] = 0x5555;
    InvalidParameters = 0;
    errno = 7;
    result = wmemcpy_s(null_dest ? NULL : dest, size, null_source ? NULL : source, count);
    error = errno;
    ok(result == expected_result, "%s result %d expected %d\n", name, result, expected_result);
    ok(error == expected_errno, "%s errno %d expected %d\n", name, error, expected_errno);
    ok(InvalidParameters == expected_handler, "%s handler count %u expected %u\n", name, InvalidParameters, expected_handler);
    ok(!memcmp(dest, expected, 6 * sizeof(*dest)), "%s bytes differ\n", name);
}

static void check_overlap(const char *name, size_t dest_off, size_t source_off, const wchar_t *expected)
{
    wchar_t buffer[10] = L"abcdefghi";
    int result;
    int error;
    InvalidParameters = 0;
    errno = 7;
    result = wmemcpy_s(buffer + dest_off, 5, buffer + source_off, 4);
    error = errno;
    ok(result == 0, "%s result %d expected 0\n", name, result);
    ok(error == 7, "%s errno %d expected 7\n", name, error);
    ok(InvalidParameters == 0, "%s handler count %u expected 0\n", name, InvalidParameters);
    ok(!memcmp(buffer, expected, 8 * sizeof(*buffer)), "%s bytes differ\n", name);
}

START_TEST(wmemcpy_s)
{
    _invalid_parameter_handler Previous = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);

    check_error("count0-null", 1, 4, 1, 0, 0, 7, 0, Filled6);
    check_error("copy-basic", 0, 4, 0, 3, 0, 7, 0, Basic6);
    check_error("copy-null-source", 0, 4, 1, 3, EINVAL, EINVAL, 1, Zero4Fill6);
    check_error("copy-tight", 0, 2, 0, 3, ERANGE, ERANGE, 1, Zero2Fill6);
    check_error("copy-size0", 0, 0, 0, 1, ERANGE, ERANGE, 1, Filled6);
    check_error("copy-null-dest", 1, 4, 0, 3, EINVAL, EINVAL, 1, Filled6);
    check_overlap("overlap-right", 1, 0, OverlapRight8);
    check_overlap("overlap-left", 0, 1, OverlapLeft8);
    check_overlap("overlap-same", 0, 0, OverlapSame8);
    static const wchar_t source[] = {L'\x03a9', 0, L'\x4e2d', L'z'};
    static const wchar_t before[] = {L'#', L'a', L'b', L'c', L'd', L'#'};
    static const struct
    {
        size_t capacity;
        size_t count;
        wchar_t expected[_countof(before)];
    } cases[] =
    {
        {3, 3, {L'#', L'\x03a9', 0, L'\x4e2d', L'd', L'#'}},
        {4, 2, {L'#', L'\x03a9', 0, L'c', L'd', L'#'}},
        {4, 0, {L'#', L'a', L'b', L'c', L'd', L'#'}},
    };

    for (unsigned int i = 0; i < _countof(cases); ++i)
    {
        wchar_t buffer[_countof(before)];
        memcpy(buffer, before, sizeof(buffer));
        const errno_t result = wmemcpy_s(buffer + 1, cases[i].capacity, source, cases[i].count);
        ok(result == 0, "Case %u returned %d\n", i, result);
        ok(!memcmp(buffer, cases[i].expected, sizeof(buffer)), "Case %u produced unexpected buffer contents\n", i);
    }
    _set_thread_local_invalid_parameter_handler(Previous);

}
