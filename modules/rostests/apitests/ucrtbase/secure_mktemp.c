/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise secure temporary-name validation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <io.h>
#include <string.h>
#include <wchar.h>

typedef errno_t (__cdecl *Mktemp8Fn)(char *, size_t);
typedef errno_t (__cdecl *MktempWFn)(wchar_t *, size_t);
static Mktemp8Fn p_mktemp_s;
static MktempWFn p_wmktemp_s;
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

static unsigned DigitMask8(const char *s, size_t len)
{
    unsigned mask = 0;
    size_t i;
    if (len < 6) return 0;
    for (i = len - 5; i < len; ++i)
        if (s[i] >= '0' && s[i] <= '9') mask |= 1u << (i - (len - 5));
    return mask;
}

static unsigned DigitMaskW(const wchar_t *s, size_t len)
{
    unsigned mask = 0;
    size_t i;
    if (len < 6) return 0;
    for (i = len - 5; i < len; ++i)
        if (s[i] >= L'0' && s[i] <= L'9') mask |= 1u << (i - (len - 5));
    return mask;
}

static void Hex8(const unsigned char *b, char out[17])
{
    static const char h[] = "0123456789abcdef";
    int i;
    for (i = 0; i < 8; ++i) { out[i*2] = h[b[i] >> 4]; out[i*2+1] = h[b[i] & 15]; }
    out[16] = 0;
}

static void HexW(const wchar_t *b, char out[17])
{
    unsigned char c[8];
    int i;
    for (i = 0; i < 8; ++i) c[i] = (unsigned char)b[i];
    Hex8(c, out);
}

static void Run8(const char *Name, const char *Input, size_t Size, int Unterminated, int NullInput,
                 errno_t ExpectedResult, int ExpectedErrno, unsigned ExpectedHandlers,
                 size_t ExpectedLength, unsigned ExpectedChar, unsigned ExpectedDigitMask,
                 const char *ExpectedHex, int CheckHex)
{
    char b[24], hex[17];
    size_t len;
    errno_t r;
    int error;
    memset(b, 0x55, sizeof(b));
    if (!NullInput)
    {
        if (Unterminated) memset(b, 'X', Size < sizeof(b) ? Size : sizeof(b));
        else strcpy(b, Input);
    }
    InvalidParameters = 0; errno = 7;
    r = p_mktemp_s(NullInput ? NULL : b, Size);
    error = errno;
    len = strnlen(b, sizeof(b));
    Hex8((const unsigned char *)b, hex);
    ok(r == ExpectedResult, "%s result %d expected %d\n", Name, r, ExpectedResult);
    ok(error == ExpectedErrno, "%s errno %d expected %d\n", Name, error, ExpectedErrno);
    ok(InvalidParameters == ExpectedHandlers, "%s handlers %u expected %u\n", Name, InvalidParameters, ExpectedHandlers);
    ok(len == ExpectedLength, "%s length %lu expected %lu\n", Name, (unsigned long)len, (unsigned long)ExpectedLength);
    ok((len >= 6 ? (unsigned char)b[len-6] : 0) == ExpectedChar, "%s letter mismatch\n", Name);
    ok(DigitMask8(b, len) == ExpectedDigitMask, "%s digit mask mismatch\n", Name);
    ok(!CheckHex || strcmp(hex, ExpectedHex) == 0, "%s output bytes mismatch\n", Name);
}

static void RunW(const char *Name, const wchar_t *Input, size_t Size, int Unterminated, int NullInput,
                 errno_t ExpectedResult, int ExpectedErrno, unsigned ExpectedHandlers,
                 size_t ExpectedLength, unsigned ExpectedChar, unsigned ExpectedDigitMask,
                 const char *ExpectedHex, int CheckHex)
{
    wchar_t b[24];
    char hex[17];
    size_t len;
    size_t i;
    errno_t r;
    int error;
    for (i = 0; i < 24; ++i) b[i] = 0x5555;
    if (!NullInput)
    {
        if (Unterminated) for (i = 0; i < (Size < 24 ? Size : 24); ++i) b[i] = L'X';
        else wcscpy(b, Input);
    }
    InvalidParameters = 0; errno = 7;
    r = p_wmktemp_s(NullInput ? NULL : b, Size);
    error = errno;
    len = wcsnlen(b, 24);
    HexW(b, hex);
    ok(r == ExpectedResult, "%s result %d expected %d\n", Name, r, ExpectedResult);
    ok(error == ExpectedErrno, "%s errno %d expected %d\n", Name, error, ExpectedErrno);
    ok(InvalidParameters == ExpectedHandlers, "%s handlers %u expected %u\n", Name, InvalidParameters, ExpectedHandlers);
    ok(len == ExpectedLength, "%s length %lu expected %lu\n", Name, (unsigned long)len, (unsigned long)ExpectedLength);
    ok((len >= 6 ? (unsigned char)b[len-6] : 0) == ExpectedChar, "%s letter mismatch\n", Name);
    ok(DigitMaskW(b, len) == ExpectedDigitMask, "%s digit mask mismatch\n", Name);
    ok(!CheckHex || strcmp(hex, ExpectedHex) == 0, "%s output bytes mismatch\n", Name);
}

START_TEST(secure_mktemp)
{
    HMODULE Ucrt = GetModuleHandleW(L"ucrtbase.dll");
    p_mktemp_s = (Mktemp8Fn)GetProcAddress(Ucrt, "_mktemp_s");
    p_wmktemp_s = (MktempWFn)GetProcAddress(Ucrt, "_wmktemp_s");
    ok(p_mktemp_s != NULL, "_mktemp_s export is missing\n");
    ok(p_wmktemp_s != NULL, "_wmktemp_s export is missing\n");
    if (!p_mktemp_s || !p_wmktemp_s) return;
    _set_invalid_parameter_handler(CountInvalidParameter);

    Run8("valid6", "fnXXXXXX", 16, 0, 0, 0, 7, 0, 8, 0x61u, 0x1fu, "666e613036303132", 0);
    Run8("valid7", "qXXXXXXX", 16, 0, 0, 0, 7, 0, 8, 0x61u, 0x1fu, "7158613036303132", 0);
    Run8("minimum", "XXXXXX", 8, 0, 0, 0, 7, 0, 6, 0x61u, 0x1fu, "6130363031320055", 0);
    Run8("fivex", "fnXXXXX", 16, 0, 0, EINVAL, EINVAL, 1, 0, 0x00u, 0x00u, "006e303630313200", 0);
    Run8("short", "abc", 16, 0, 0, EINVAL, EINVAL, 1, 0, 0x00u, 0x00u, "0062630055555555", 1);
    Run8("empty", "", 16, 0, 0, EINVAL, EINVAL, 1, 0, 0x00u, 0x00u, "0055555555555555", 1);
    Run8("unterminated", NULL, 8, 1, 0, EINVAL, EINVAL, 1, 0, 0x00u, 0x00u, "0058585858585858", 1);
    Run8("trailingz", "abXXXXXZ", 16, 0, 0, EINVAL, EINVAL, 1, 0, 0x00u, 0x00u, "006258585858585a", 1);
    Run8("null", NULL, 16, 0, 1, EINVAL, EINVAL, 1, 24, 0x55u, 0x00u, "5555555555555555", 1);
    Run8("zerosize", "fnXXXXXX", ZeroSize, 0, 0, EINVAL, EINVAL, 1, 8, 0x58u, 0x00u, "666e585858585858", 1);

    RunW("valid6", L"fnXXXXXX", 16, 0, 0, 0, 7, 0, 8, 0x61u, 0x1fu, "666e613036303132", 0);
    RunW("valid7", L"qXXXXXXX", 16, 0, 0, 0, 7, 0, 8, 0x61u, 0x1fu, "7158613036303132", 0);
    RunW("minimum", L"XXXXXX", 8, 0, 0, 0, 7, 0, 6, 0x61u, 0x1fu, "6130363031320055", 0);
    RunW("fivex", L"fnXXXXX", 16, 0, 0, EINVAL, EINVAL, 1, 0, 0x00u, 0x00u, "006e303630313200", 0);
    RunW("short", L"abc", 16, 0, 0, EINVAL, EINVAL, 1, 0, 0x00u, 0x00u, "0062630055555555", 1);
    RunW("empty", L"", 16, 0, 0, EINVAL, EINVAL, 1, 0, 0x00u, 0x00u, "0055555555555555", 1);
    RunW("unterminated", NULL, 8, 1, 0, EINVAL, EINVAL, 1, 0, 0x00u, 0x00u, "0058585858585858", 1);
    RunW("trailingz", L"abXXXXXZ", 16, 0, 0, EINVAL, EINVAL, 1, 0, 0x00u, 0x00u, "006258585858585a", 1);
    RunW("null", NULL, 16, 0, 1, EINVAL, EINVAL, 1, 24, 0x55u, 0x00u, "5555555555555555", 1);
    RunW("zerosize", L"fnXXXXXX", ZeroSize, 0, 0, EINVAL, EINVAL, 1, 8, 0x58u, 0x00u, "666e585858585858", 1);
}
