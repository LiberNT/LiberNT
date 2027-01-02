/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin the lgamma/lgammaf/tgamma edge behavior of Windows 11
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * The table pins Windows 11 result bits, errno after the call with
 * errno preloaded to 7, and the fp status word after the call with all
 * exception flags cleared beforehand.
 *
 * The NaN rows pin the Windows pass-through: sign, payload and
 * signaling-ness are preserved bit-exact, no exception flags are raised
 * and errno is untouched. On i386 the x87 load of a signaling NaN quiets
 * its payload bit like every other NaN-consuming x87 instruction, so the
 * i386 bits of the snan rows carry the quiet bit set; amd64 passes the
 * input payload through unmodified.
 *
 * Rows with Ulp = 1 are finite non-integer evaluations where the
 * implementation-family approximation differs from Windows by one to
 * four ULP on both architectures; the result is asserted within four
 * ULP of the Windows bits there, plus errno and the exception flags.
 */

#include <apitest.h>
#include <errno.h>
#include <float.h>
#include <math.h>
#include <string.h>

/* ARM64 has no denormal status. There a small input raises underflow only while
   its product with one minus the Euler-Mascheroni constant underflows. */
static unsigned int ExpectedDoubleFp(unsigned long long Input, unsigned int Flags)
{
#ifdef _M_ARM64
    Input &= 0x7fffffffffffffffull;
    Flags &= ~_EM_DENORMAL;
    if (Input == 0x0020000000000000ull || (Input >= 0x0022ec13c9dd1862ull && Input < 0x0120000000000000ull))
        Flags &= ~_EM_UNDERFLOW;
#endif
    return Flags;
}

static unsigned int ExpectedFloatFp(unsigned int Input, unsigned int Flags)
{
#ifdef _M_ARM64
    Input &= 0x7fffffffu;
    Flags &= ~_EM_DENORMAL;
    if (Input == 0x00800000u || Input == 0x01000000u || (Input >= 0x0117609fu && Input < 0x03e00000u))
        Flags &= ~_EM_UNDERFLOW;
#endif
    return Flags;
}

static double DoubleBits(unsigned long long Value)
{
    double Result;
    memcpy(&Result, &Value, sizeof(Result));
    return Result;
}

static unsigned long long DoubleUnbits(double Value)
{
    unsigned long long Result;
    memcpy(&Result, &Value, sizeof(Result));
    return Result;
}

static unsigned int FloatUnbits(float Value)
{
    unsigned int Result;
    memcpy(&Result, &Value, sizeof(Result));
    return Result;
}

static int DoubleBitsWithinUlp(unsigned long long Bits, unsigned long long Expected, unsigned long long MaxUlp)
{
    unsigned long long Diff;

    if (((Bits ^ Expected) & 0x8000000000000000ull) != 0)
        return 0;
    Diff = Bits > Expected ? Bits - Expected : Expected - Bits;
    return Diff <= MaxUlp;
}

static int FloatBitsWithinUlp(unsigned int Bits, unsigned int Expected, unsigned int MaxUlp)
{
    unsigned int Diff;

    if (((Bits ^ Expected) & 0x80000000u) != 0)
        return 0;
    Diff = Bits > Expected ? Bits - Expected : Expected - Bits;
    return Diff <= MaxUlp;
}

typedef struct
{
    const char *Name;
    unsigned long long Input;
    unsigned long long LgammaBits64;
    unsigned long long LgammaBits32;
    int LgammaErrno;
    unsigned int LgammaFp;
    unsigned int LgammafBits;
    int LgammafErrno;
    unsigned int LgammafFp;
    unsigned long long TgammaBits64;
    unsigned long long TgammaBits32;
    int TgammaErrno;
    unsigned int TgammaFp;
    unsigned int TgammafBits;
    int TgammafErrno;
    unsigned int TgammafFp;
    int Ulp;
} GAMMA_ROW;

static const GAMMA_ROW Rows[] =
{
    { "one", 0x3ff0000000000000ull,
      0x0000000000000000ull, 0x0000000000000000ull, 7, 0x1u,
      0x00000000u, 7, 0x1u,
      0x3ff0000000000000ull, 0x3ff0000000000000ull, 7, 0x1u,
      0x3f800000u, 7, 0x1u,
      0 },
    { "half", 0x3fe0000000000000ull,
      0x3fe250d048e7a1bdull, 0x3fe250d048e7a1bdull, 7, 0x1u,
      0x3f128682u, 7, 0x1u,
      0x3ffc5bf891b4ef6bull, 0x3ffc5bf891b4ef6bull, 7, 0x1u,
      0x3fe2dfc5u, 7, 0x1u,
      1 },
    { "two", 0x4000000000000000ull,
      0x0000000000000000ull, 0x0000000000000000ull, 7, 0x1u,
      0x00000000u, 7, 0x1u,
      0x3ff0000000000000ull, 0x3ff0000000000000ull, 7, 0x1u,
      0x3f800000u, 7, 0x1u,
      0 },
    { "half3", 0x3ff8000000000000ull,
      0xbfbeeb95b094c190ull, 0xbfbeeb95b094c190ull, 7, 0x1u,
      0xbdf75cacu, 7, 0x1u,
      0x3fec5bf891b4ef6bull, 0x3fec5bf891b4ef6bull, 7, 0x1u,
      0x3f62dfc5u, 7, 0x1u,
      1 },
    { "neghalf", 0xbfe0000000000000ull,
      0x3ff43f89a3f0edd6ull, 0x3ff43f89a3f0edd6ull, 7, 0x1u,
      0x3fa1fc4du, 7, 0x1u,
      0xc00c5bf891b4ef6bull, 0xc00c5bf891b4ef6bull, 7, 0x1u,
      0xc062dfc5u, 7, 0x1u,
      0 },
    { "neg1half", 0xbff8000000000000ull,
      0x3feb858151820f86ull, 0x3feb858151820f86ull, 7, 0x1u,
      0x3f5c2c0bu, 7, 0x1u,
      0x4002e7fb0bcdf4f2ull, 0x4002e7fb0bcdf4f2ull, 7, 0x1u,
      0x40173fd8u, 7, 0x1u,
      1 },
    { "negquarter", 0xbfd0000000000000ull,
      0x3ff96ee685defb2dull, 0x3ff96ee685defb2dull, 7, 0x1u,
      0x3fcb7734u, 7, 0x1u,
      0xc0139b4e8b50f62cull, 0xc0139b4e8b50f62cull, 7, 0x1u,
      0xc09cda74u, 7, 0x1u,
      1 },
    { "negthreequarter", 0xbfe8000000000000ull,
      0x3ff93616060ea5e0ull, 0x3ff93616060ea5e0ull, 7, 0x1u,
      0x3fc9b0b0u, 7, 0x1u,
      0xc013562a82ff49f1ull, 0xc013562a82ff49f1ull, 7, 0x1u,
      0xc09ab154u, 7, 0x1u,
      1 },
    { "neg1quarter", 0xbff4000000000000ull,
      0x3ff5dce78ceba7e9ull, 0x3ff5dce78ceba7e9ull, 7, 0x1u,
      0x3faee73cu, 7, 0x1u,
      0x400f5ee4121b237aull, 0x400f5ee4121b237aull, 7, 0x1u,
      0x407af720u, 7, 0x1u,
      1 },
    { "neg1threequarter", 0xbffc000000000000ull,
      0x3ff041e656d68578ull, 0x3ff041e656d68578ull, 7, 0x1u,
      0x3f820f33u, 7, 0x1u,
      0x4006195527ff2fefull, 0x4006195527ff2fefull, 7, 0x1u,
      0x4030caa9u, 7, 0x1u,
      1 },
    { "posquarter", 0x3fd0000000000000ull,
      0x3ff49bbd81c16efbull, 0x3ff49bbd81c16efbull, 7, 0x1u,
      0x3fa4ddecu, 7, 0x1u,
      0x400d013fc47eeeeaull, 0x400d013fc47eeeeaull, 7, 0x1u,
      0x406809feu, 7, 0x1u,
      1 },
    { "posthreequarter", 0x3fe8000000000000ull,
      0x3fca051c372609eeull, 0x3fca051c372609eeull, 7, 0x1u,
      0x3e5028e2u, 7, 0x1u,
      0x3ff39b4e8b50f62cull, 0x3ff39b4e8b50f62cull, 7, 0x1u,
      0x3f9cda74u, 7, 0x1u,
      1 },
    { "neg375", 0xbfd8000000000000ull,
      0x3ff5776f29f33e10ull, 0x3ff5776f29f33e10ull, 7, 0x1u,
      0x3fabbb79u, 7, 0x1u,
      0xc00e9a62b6d6488cull, 0xc00e9a62b6d6488cull, 7, 0x1u,
      0xc074d315u, 7, 0x1u,
      1 },
    { "neg625", 0xbfe4000000000000ull,
      0x3ff554493087e1edull, 0x3ff554493087e1edull, 7, 0x1u,
      0x3faaa24au, 7, 0x1u,
      0xc00e5771fe7759f4ull, 0xc00e5771fe7759f4ull, 7, 0x1u,
      0xc072bb90u, 7, 0x1u,
      1 },
    { "neg1375", 0xbff6000000000000ull,
      0x3ff05f0c396c265full, 0x3ff05f0c396c265full, 7, 0x1u,
      0x3f82f862u, 7, 0x1u,
      0x400641bc27e1a920ull, 0x400641bc27e1a920ull, 7, 0x1u,
      0x40320de1u, 7, 0x1u,
      1 },
    { "neg1625", 0xbffa000000000000ull,
      0x3feb1f4ab1384064ull, 0x3feb1f4ab1384064ull, 7, 0x1u,
      0x3f58fa55u, 7, 0x1u,
      0x4002abf761848620ull, 0x4002abf761848620ull, 7, 0x1u,
      0x40155fbbu, 7, 0x1u,
      1 },
    { "zero", 0x0000000000000000ull,
      0x7ff0000000000000ull, 0x7ff0000000000000ull, 34, 0x8u,
      0x7f800000u, 34, 0x8u,
      0x7ff0000000000000ull, 0x7ff0000000000000ull, 34, 0x8u,
      0x7f800000u, 34, 0x8u,
      0 },
    { "negzero", 0x8000000000000000ull,
      0x7ff0000000000000ull, 0x7ff0000000000000ull, 34, 0x8u,
      0x7f800000u, 34, 0x8u,
      0xfff0000000000000ull, 0xfff0000000000000ull, 34, 0x8u,
      0xff800000u, 34, 0x8u,
      0 },
    { "negone", 0xbff0000000000000ull,
      0x7ff0000000000000ull, 0x7ff0000000000000ull, 34, 0x8u,
      0x7f800000u, 34, 0x8u,
      0x7ff8000000000000ull, 0x7ff8000000000000ull, 33, 0x10u,
      0x7fc00000u, 33, 0x10u,
      0 },
    { "negtwo", 0xc000000000000000ull,
      0x7ff0000000000000ull, 0x7ff0000000000000ull, 34, 0x8u,
      0x7f800000u, 34, 0x8u,
      0x7ff8000000000000ull, 0x7ff8000000000000ull, 33, 0x10u,
      0x7fc00000u, 33, 0x10u,
      0 },
    { "negthree", 0xc008000000000000ull,
      0x7ff0000000000000ull, 0x7ff0000000000000ull, 34, 0x8u,
      0x7f800000u, 34, 0x8u,
      0x7ff8000000000000ull, 0x7ff8000000000000ull, 33, 0x10u,
      0x7fc00000u, 33, 0x10u,
      0 },
    { "big171", 0x4065700000000000ull,
      0x4086292532a8beaaull, 0x4086292532a8beaaull, 7, 0x1u,
      0x4431492au, 7, 0x1u,
      0x7fe0e1863dcad789ull, 0x7fe0e1863dcad789ull, 7, 0x1u,
      0x7f800000u, 34, 0x5u,
      1 },
    { "big172", 0x4065800000000000ull,
      0x40863db7c229538bull, 0x40863db7c229538bull, 7, 0x1u,
      0x4431edbeu, 7, 0x1u,
      0x7ff0000000000000ull, 0x7ff0000000000000ull, 34, 0x5u,
      0x7f800000u, 34, 0x5u,
      0 },
    { "huge", 0x7fefffffffffffffull,
      0x7ff0000000000000ull, 0x7ff0000000000000ull, 34, 0x80007u,
      0x7f800000u, 7, 0x0u,
      0x7ff0000000000000ull, 0x7ff0000000000000ull, 34, 0x5u,
      0x7f800000u, 7, 0x0u,
      0 },
    { "inf", 0x7ff0000000000000ull,
      0x7ff0000000000000ull, 0x7ff0000000000000ull, 7, 0x0u,
      0x7f800000u, 7, 0x0u,
      0x7ff0000000000000ull, 0x7ff0000000000000ull, 7, 0x0u,
      0x7f800000u, 7, 0x0u,
      0 },
    { "neginf", 0xfff0000000000000ull,
      0x7ff0000000000000ull, 0x7ff0000000000000ull, 7, 0x0u,
      0x7f800000u, 7, 0x0u,
      0x7ff8000000000000ull, 0x7ff8000000000000ull, 33, 0x10u,
      0x7fc00000u, 33, 0x10u,
      0 },
    { "qnan", 0x7ff8000000000000ull,
      0x7ff8000000000000ull, 0x7ff8000000000000ull, 7, 0x0u,
      0x7fc00000u, 7, 0x0u,
      0x7ff8000000000000ull, 0x7ff8000000000000ull, 7, 0x0u,
      0x7fc00000u, 7, 0x0u,
      0 },
    { "snan", 0x7ff0000000000001ull,
      0x7ff0000000000001ull, 0x7ff8000000000001ull, 7, 0x0u,
      0x7fc00000u, 7, 0x0u,
      0x7ff0000000000001ull, 0x7ff8000000000001ull, 7, 0x0u,
      0x7fc00000u, 7, 0x0u,
      0 },
    { "snanhi", 0x7ff0000010000000ull,
      0x7ff0000010000000ull, 0x7ff8000010000000ull, 7, 0x0u,
      0x7fc00000u, 7, 0x0u,
      0x7ff0000010000000ull, 0x7ff8000010000000ull, 7, 0x0u,
      0x7fc00000u, 7, 0x0u,
      0 },
    { "qnanpay", 0x7ff8000000000123ull,
      0x7ff8000000000123ull, 0x7ff8000000000123ull, 7, 0x0u,
      0x7fc00000u, 7, 0x0u,
      0x7ff8000000000123ull, 0x7ff8000000000123ull, 7, 0x0u,
      0x7fc00000u, 7, 0x0u,
      0 },
    { "qnanneg", 0xfff8000000000000ull,
      0xfff8000000000000ull, 0xfff8000000000000ull, 7, 0x0u,
      0xffc00000u, 7, 0x0u,
      0xfff8000000000000ull, 0xfff8000000000000ull, 7, 0x0u,
      0xffc00000u, 7, 0x0u,
      0 },
    { "submin", 0x0000000000000001ull,
      0x40874385446d71c3ull, 0x40874385446d71c3ull, 7, 0x80003u,
      0x7f800000u, 34, 0x8u,
      0x7ff0000000000000ull, 0x7ff0000000000000ull, 34, 0x80007u,
      0x7f800000u, 34, 0x8u,
      0 },
    { "small", 0x3cb0000000000000ull,
      0x404205966f2b4f12ull, 0x404205966f2b4f12ull, 7, 0x1u,
      0x42102cb4u, 7, 0x1u,
      0x432ffffffffffffeull, 0x432ffffffffffffeull, 7, 0x1u,
      0x59800000u, 7, 0x1u,
      1 },
};

typedef struct
{
    const char *Name;
    unsigned long long Input;
    unsigned long long LgammaBits;
    int LgammaErrno;
    unsigned int LgammaFp;
    unsigned long long TgammaBits;
    int TgammaErrno;
    unsigned int TgammaFp;
} GAMMA_DOUBLE_BOUNDARY_ROW;

static const GAMMA_DOUBLE_BOUNDARY_ROW DoubleBoundaryRows[] =
{
    { "sub-min", 0x0000000000000001ull,
      0x40874385446d71c3ull, 7, 0x80003u,
      0x7ff0000000000000ull, 34, 0x80007u },
    { "sub-lowmax", 0x00000000ffffffffull,
      0x408692132c75a7f4ull, 7, 0x80003u,
      0x7ff0000000000000ull, 34, 0x80007u },
    { "sub-high", 0x0000000100000000ull,
      0x408692132c759ff4ull, 7, 0x80003u,
      0x7ff0000000000000ull, 34, 0x80007u },
    { "sub-max", 0x000fffffffffffffull,
      0x4086232bdd7abcd2ull, 7, 0x80003u,
      0x7fd0000000000001ull, 7, 0x80003u },
    { "normal-min", 0x0010000000000000ull,
      0x4086232bdd7abcd2ull, 7, 0x80003u,
      0x7fd0000000000000ull, 7, 0x80003u },
    { "normal-min-plus1", 0x0010000000000001ull,
      0x4086232bdd7abcd2ull, 7, 0x80003u,
      0x7fcffffffffffffeull, 7, 0x80003u },
    { "neg-sub-high", 0x8000000100000000ull,
      0x408692132c759ff4ull, 7, 0x80003u,
      0xfff0000000000000ull, 34, 0x80007u },
    { "neg-sub-max", 0x800fffffffffffffull,
      0x4086232bdd7abcd2ull, 7, 0x80003u,
      0xffd0000000000001ull, 7, 0x80003u },
    { "neg-normal-min", 0x8010000000000000ull,
      0x4086232bdd7abcd2ull, 7, 0x80003u,
      0xffd0000000000000ull, 7, 0x80003u },
    { "neg-normal-min-plus1", 0x8010000000000001ull,
      0x4086232bdd7abcd2ull, 7, 0x80003u,
      0xffcffffffffffffeull, 7, 0x80003u },
    { "small-exact-pos", 0x0110000000000000ull,
      0x4085ca72d17ed3ebull, 7, 0x80001u,
      0x7ed0000000000000ull, 7, 0x80001u },
    { "small-exact-plus1-pos", 0x0110000000000001ull,
      0x4085ca72d17ed3ebull, 7, 0x80003u,
      0x7ecffffffffffffeull, 7, 0x80003u },
    { "small-upper-pos", 0x0116000000000000ull,
      0x4085c7e6a006905full, 7, 0x1u,
      0x7ec745d1745d1746ull, 7, 0x1u },
    { "small-exact-neg", 0x8110000000000000ull,
      0x4085ca72d17ed3ebull, 7, 0x80001u,
      0xfed0000000000000ull, 7, 0x80001u },
    { "small-exact-plus1-neg", 0x8110000000000001ull,
      0x4085ca72d17ed3ebull, 7, 0x80003u,
      0xfecffffffffffffeull, 7, 0x80003u },
    { "small-upper-neg", 0x8116000000000000ull,
      0x4085c7e6a006905full, 7, 0x1u,
      0xfec745d1745d1746ull, 7, 0x1u },
    { "small-dui-pos", 0x01147a004fd7e3caull,
      0x4085c879979abb11ull, 7, 0x80003u,
      0x7ec90112aa521928ull, 7, 0x80003u },
    { "small-ui-pos", 0x01147a004fd7e3cbull,
      0x4085c879979abb11ull, 7, 0x3u,
      0x7ec90112aa521926ull, 7, 0x3u },
    { "small-i-pos", 0x01147a004fd7e3ccull,
      0x4085c879979abb11ull, 7, 0x1u,
      0x7ec90112aa521925ull, 7, 0x1u },
    { "small-dui-neg", 0x81147a004fd7e3caull,
      0x4085c879979abb11ull, 7, 0x80003u,
      0xfec90112aa521928ull, 7, 0x80003u },
    { "small-ui-neg", 0x81147a004fd7e3cbull,
      0x4085c879979abb11ull, 7, 0x3u,
      0xfec90112aa521926ull, 7, 0x3u },
    { "small-i-neg", 0x81147a004fd7e3ccull,
      0x4085c879979abb11ull, 7, 0x1u,
      0xfec90112aa521925ull, 7, 0x1u },
    { "reciprocal-exact-pos", 0x1000000000000000ull,
      0x40809d26ae7bece5ull, 7, 0x1u,
      0x6fe0000000000000ull, 7, 0x1u },
    { "reciprocal-exact-neg", 0x9000000000000000ull,
      0x40809d26ae7bece5ull, 7, 0x1u,
      0xefe0000000000000ull, 7, 0x1u },
    { "normal-min-plus2-pos", 0x0010000000000002ull,
      0x4086232bdd7abcd2ull, 7, 0x80003u,
      0x7fcffffffffffffcull, 7, 0x80003u },
    { "normal-min-plus2-neg", 0x8010000000000002ull,
      0x4086232bdd7abcd2ull, 7, 0x80003u,
      0xffcffffffffffffcull, 7, 0x80003u },
    { "split-minus1-pos", 0x010fffffffffffffull,
      0x4085ca72d17ed3ebull, 7, 0x80003u,
      0x7ed0000000000001ull, 7, 0x80003u },
    { "split-minus1-neg", 0x810fffffffffffffull,
      0x4085ca72d17ed3ebull, 7, 0x80003u,
      0xfed0000000000001ull, 7, 0x80003u },
    { "product-exact-pos", 0x0020000000000000ull,
      0x40861da04cbafe44ull, 7, 0x80003u,
      0x7fc0000000000000ull, 7, 0x80003u },
    { "product-exact-neg", 0x8020000000000000ull,
      0x40861da04cbafe44ull, 7, 0x80003u,
      0xffc0000000000000ull, 7, 0x80003u },
    { "product-inexact-pos", 0x0020000000000001ull,
      0x40861da04cbafe44ull, 7, 0x80003u,
      0x7fbffffffffffffeull, 7, 0x80003u },
    { "product-inexact-neg", 0x8020000000000001ull,
      0x40861da04cbafe44ull, 7, 0x80003u,
      0xffbffffffffffffeull, 7, 0x80003u },
    { "product-last-pos", 0x0022ec13c9dd1861ull,
      0x40861c48c19204c4ull, 7, 0x80003u,
      0x7fbb0ee6072093ceull, 7, 0x80003u },
    { "product-last-neg", 0x8022ec13c9dd1861ull,
      0x40861c48c19204c4ull, 7, 0x80003u,
      0xffbb0ee6072093ceull, 7, 0x80003u },
    { "product-past-pos", 0x0022ec13c9dd1862ull,
      0x40861c48c19204c4ull, 7, 0x80003u,
      0x7fbb0ee6072093cdull, 7, 0x80003u },
    { "product-past-neg", 0x8022ec13c9dd1862ull,
      0x40861c48c19204c4ull, 7, 0x80003u,
      0xffbb0ee6072093cdull, 7, 0x80003u },
};

typedef struct
{
    const char *Name;
    unsigned int Input;
    unsigned int LgammaBits64;
    unsigned int LgammaBits32;
    int LgammaErrno;
    unsigned int LgammaFp;
    unsigned int LgammaFp32;
    unsigned int LgammaUlp;
    unsigned int TgammaBits64;
    unsigned int TgammaBits32;
    int TgammaErrno;
    unsigned int TgammaFp;
    unsigned int TgammaFp32;
    unsigned int TgammaUlp;
} GAMMA_FLOAT_ROW;

static const GAMMA_FLOAT_ROW FloatRows[] =
{
    { "psnan", 0x7f800001u,
      0x7f800001u, 0x7fc00001u, 7, 0x0u, 0x10u, 0,
      0x7f800001u, 0x7fc00001u, 7, 0x0u, 0x10u, 0 },
    { "nsnan", 0xff800001u,
      0xff800001u, 0xffc00001u, 7, 0x0u, 0x10u, 0,
      0xff800001u, 0xffc00001u, 7, 0x0u, 0x10u, 0 },
    { "psnan-highpay", 0x7fa00000u,
      0x7fa00000u, 0x7fe00000u, 7, 0x0u, 0x10u, 0,
      0x7fa00000u, 0x7fe00000u, 7, 0x0u, 0x10u, 0 },
    { "pqnan-payload", 0x7fc00123u,
      0x7fc00123u, 0x7fc00123u, 7, 0x0u, 0x0u, 0,
      0x7fc00123u, 0x7fc00123u, 7, 0x0u, 0x0u, 0 },
    { "nqnan-payload", 0xffc00123u,
      0xffc00123u, 0xffc00123u, 7, 0x0u, 0x0u, 0,
      0xffc00123u, 0xffc00123u, 7, 0x0u, 0x0u, 0 },
    { "sub-min", 0x00000001u,
      0x42ce8ecfu, 0x42ce8ecfu, 7, 0x80003u, 0x80003u, 1,
      0x7f800000u, 0x7f800000u, 34, 0x80007u, 0x80007u, 0 },
    { "sub-max", 0x007fffffu,
      0x42aeac50u, 0x42aeac50u, 7, 0x80003u, 0x80003u, 0,
      0x7e800001u, 0x7e800001u, 7, 0x80003u, 0x80003u, 0 },
    { "normal-min", 0x00800000u,
      0x42aeac4fu, 0x42aeac4fu, 7, 0x80003u, 0x80003u, 1,
      0x7e800000u, 0x7e800000u, 7, 0x80003u, 0x80003u, 0 },
    { "normal-min-plus1", 0x00800001u,
      0x42aeac4fu, 0x42aeac4fu, 7, 0x80003u, 0x80003u, 1,
      0x7e7ffffeu, 0x7e7ffffeu, 7, 0x80003u, 0x80003u, 0 },
    { "neg-sub-max", 0x807fffffu,
      0x42aeac50u, 0x42aeac50u, 7, 0x80003u, 0x80003u, 0,
      0xfe800001u, 0xfe800001u, 7, 0x80003u, 0x80003u, 0 },
    { "neg-normal-min-plus1", 0x80800001u,
      0x42aeac4fu, 0x42aeac4fu, 7, 0x80003u, 0x80003u, 1,
      0xfe7ffffeu, 0xfe7ffffeu, 7, 0x80003u, 0x80003u, 0 },
    { "normal-min-plus2-pos", 0x00800002u,
      0x42aeac4fu, 0x42aeac4fu, 7, 0x80003u, 0x80003u, 1,
      0x7e7ffffcu, 0x7e7ffffcu, 7, 0x80003u, 0x80003u, 0 },
    { "neg-normal-min-plus2", 0x80800002u,
      0x42aeac4fu, 0x42aeac4fu, 7, 0x80003u, 0x80003u, 1,
      0xfe7ffffcu, 0xfe7ffffcu, 7, 0x80003u, 0x80003u, 0 },
    { "small-exact-pos", 0x03c00000u,
      0x42a58b5du, 0x42a58b5du, 7, 0x80001u, 0x80001u, 1,
      0x7b2aaaabu, 0x7b2aaaabu, 7, 0x80001u, 0x80001u, 0 },
    { "small-exact-plus1-pos", 0x03c00001u,
      0x42a58b5du, 0x42a58b5du, 7, 0x80003u, 0x80003u, 1,
      0x7b2aaaaau, 0x7b2aaaaau, 7, 0x80003u, 0x80003u, 0 },
    { "small-upper-pos", 0x03d40000u,
      0x42a558a1u, 0x42a558a1u, 7, 0x1u, 0x1u, 1,
      0x7b1a90e8u, 0x7b1a90e8u, 7, 0x1u, 0x1u, 0 },
    { "small-exact-neg", 0x83c00000u,
      0x42a58b5du, 0x42a58b5du, 7, 0x80001u, 0x80001u, 1,
      0xfb2aaaabu, 0xfb2aaaabu, 7, 0x80001u, 0x80001u, 0 },
    { "small-exact-plus1-neg", 0x83c00001u,
      0x42a58b5du, 0x42a58b5du, 7, 0x80003u, 0x80003u, 1,
      0xfb2aaaaau, 0xfb2aaaaau, 7, 0x80003u, 0x80003u, 0 },
    { "small-upper-neg", 0x83d40000u,
      0x42a558a1u, 0x42a558a1u, 7, 0x1u, 0x1u, 1,
      0xfb1a90e8u, 0xfb1a90e8u, 7, 0x1u, 0x1u, 0 },
    { "small-dui-pos", 0x03d3e691u,
      0x42a558deu, 0x42a558deu, 7, 0x80003u, 0x80003u, 1,
      0x7b1aa375u, 0x7b1aa375u, 7, 0x80003u, 0x80003u, 0 },
    { "small-ui-pos", 0x03d3e692u,
      0x42a558deu, 0x42a558deu, 7, 0x3u, 0x3u, 1,
      0x7b1aa374u, 0x7b1aa374u, 7, 0x3u, 0x3u, 0 },
    { "small-i-pos", 0x03d3e693u,
      0x42a558deu, 0x42a558deu, 7, 0x1u, 0x1u, 1,
      0x7b1aa374u, 0x7b1aa374u, 7, 0x1u, 0x1u, 0 },
    { "small-dui-neg", 0x83d3e691u,
      0x42a558deu, 0x42a558deu, 7, 0x80003u, 0x80003u, 1,
      0xfb1aa375u, 0xfb1aa375u, 7, 0x80003u, 0x80003u, 0 },
    { "small-ui-neg", 0x83d3e692u,
      0x42a558deu, 0x42a558deu, 7, 0x3u, 0x3u, 1,
      0xfb1aa374u, 0xfb1aa374u, 7, 0x3u, 0x3u, 0 },
    { "small-i-neg", 0x83d3e693u,
      0x42a558deu, 0x42a558deu, 7, 0x1u, 0x1u, 1,
      0xfb1aa374u, 0xfb1aa374u, 7, 0x1u, 0x1u, 0 },
    { "neg-normal-min", 0x80800000u,
      0x42aeac4fu, 0x42aeac4fu, 7, 0x80003u, 0x80003u, 1,
      0xfe800000u, 0xfe800000u, 7, 0x80003u, 0x80003u, 0 },
    { "split-minus1-pos", 0x03bfffffu,
      0x42a58b5du, 0x42a58b5du, 7, 0x80003u, 0x80003u, 1,
      0x7b2aaaacu, 0x7b2aaaacu, 7, 0x80003u, 0x80003u, 0 },
    { "split-minus1-neg", 0x83bfffffu,
      0x42a58b5du, 0x42a58b5du, 7, 0x80003u, 0x80003u, 1,
      0xfb2aaaacu, 0xfb2aaaacu, 7, 0x80003u, 0x80003u, 0 },
    { "product-exact-pos", 0x01000000u,
      0x42ad496bu, 0x42ad496bu, 7, 0x80003u, 0x80003u, 1,
      0x7e000000u, 0x7e000000u, 7, 0x80003u, 0x80003u, 0 },
    { "product-exact-neg", 0x81000000u,
      0x42ad496bu, 0x42ad496bu, 7, 0x80003u, 0x80003u, 1,
      0xfe000000u, 0xfe000000u, 7, 0x80003u, 0x80003u, 0 },
    { "product-inexact-pos", 0x01000001u,
      0x42ad496bu, 0x42ad496bu, 7, 0x80003u, 0x80003u, 1,
      0x7dfffffeu, 0x7dfffffeu, 7, 0x80003u, 0x80003u, 0 },
    { "product-inexact-neg", 0x81000001u,
      0x42ad496bu, 0x42ad496bu, 7, 0x80003u, 0x80003u, 1,
      0xfdfffffeu, 0xfdfffffeu, 7, 0x80003u, 0x80003u, 0 },
    { "product-last-pos", 0x0117609eu,
      0x42acf389u, 0x42acf389u, 7, 0x80003u, 0x80003u, 1,
      0x7dd87731u, 0x7dd87731u, 7, 0x80003u, 0x80003u, 0 },
    { "product-last-neg", 0x8117609eu,
      0x42acf389u, 0x42acf389u, 7, 0x80003u, 0x80003u, 1,
      0xfdd87731u, 0xfdd87731u, 7, 0x80003u, 0x80003u, 0 },
    { "product-past-pos", 0x0117609fu,
      0x42acf389u, 0x42acf389u, 7, 0x80003u, 0x80003u, 1,
      0x7dd8772fu, 0x7dd8772fu, 7, 0x80003u, 0x80003u, 0 },
    { "product-past-neg", 0x8117609fu,
      0x42acf389u, 0x42acf389u, 7, 0x80003u, 0x80003u, 1,
      0xfdd8772fu, 0xfdd8772fu, 7, 0x80003u, 0x80003u, 0 },
};

START_TEST(gamma_fp)
{
    unsigned int i;

    for (i = 0; i < ARRAYSIZE(Rows); i++)
    {
        const GAMMA_ROW *Row = &Rows[i];
        double x = DoubleBits(Row->Input);
        float fx = (float)x;
        unsigned long long Bits, Expected;
        unsigned int FBits;
        int Error;
        unsigned int Fp;

        errno = 7;
        _clearfp();
        Bits = DoubleUnbits(lgamma(x));
        Error = errno;
        Fp = _statusfp();
#ifdef _M_IX86
        Expected = Row->LgammaBits32;
#else
        Expected = Row->LgammaBits64;
#endif
        if (!Row->Ulp)
            ok(Bits == Expected, "lgamma %s returned bits 0x%I64x, expected 0x%I64x\n", Row->Name, Bits, Expected);
        else
            ok(DoubleBitsWithinUlp(Bits, Expected, 4), "lgamma %s returned bits 0x%I64x, expected within 4 ulp of 0x%I64x\n", Row->Name, Bits, Expected);
        ok(Error == Row->LgammaErrno, "lgamma %s errno %d, expected %d\n", Row->Name, Error, Row->LgammaErrno);
        ok(Fp == ExpectedDoubleFp(Row->Input, Row->LgammaFp), "lgamma %s fp 0x%x, expected 0x%x\n", Row->Name, Fp, ExpectedDoubleFp(Row->Input, Row->LgammaFp));

        errno = 7;
        _clearfp();
        FBits = FloatUnbits(lgammaf(fx));
        Error = errno;
        Fp = _statusfp();
        if (!Row->Ulp)
            ok(FBits == Row->LgammafBits, "lgammaf %s returned bits 0x%x, expected 0x%x\n", Row->Name, FBits, Row->LgammafBits);
        else
            ok(FloatBitsWithinUlp(FBits, Row->LgammafBits, 4), "lgammaf %s returned bits 0x%x, expected within 4 ulp of 0x%x\n", Row->Name, FBits, Row->LgammafBits);
        ok(Error == Row->LgammafErrno, "lgammaf %s errno %d, expected %d\n", Row->Name, Error, Row->LgammafErrno);
        ok(Fp == ExpectedFloatFp(FloatUnbits(fx), Row->LgammafFp), "lgammaf %s fp 0x%x, expected 0x%x\n", Row->Name, Fp, ExpectedFloatFp(FloatUnbits(fx), Row->LgammafFp));

        errno = 7;
        _clearfp();
        Bits = DoubleUnbits(tgamma(x));
        Error = errno;
        Fp = _statusfp();
#ifdef _M_IX86
        Expected = Row->TgammaBits32;
#else
        Expected = Row->TgammaBits64;
#endif
        if (!Row->Ulp)
            ok(Bits == Expected, "tgamma %s returned bits 0x%I64x, expected 0x%I64x\n", Row->Name, Bits, Expected);
        else
            ok(DoubleBitsWithinUlp(Bits, Expected, 4), "tgamma %s returned bits 0x%I64x, expected within 4 ulp of 0x%I64x\n", Row->Name, Bits, Expected);
        ok(Error == Row->TgammaErrno, "tgamma %s errno %d, expected %d\n", Row->Name, Error, Row->TgammaErrno);
        ok(Fp == ExpectedDoubleFp(Row->Input, Row->TgammaFp), "tgamma %s fp 0x%x, expected 0x%x\n", Row->Name, Fp, ExpectedDoubleFp(Row->Input, Row->TgammaFp));

        errno = 7;
        _clearfp();
        FBits = FloatUnbits(tgammaf(fx));
        Error = errno;
        Fp = _statusfp();
        if (!Row->Ulp)
            ok(FBits == Row->TgammafBits, "tgammaf %s returned bits 0x%x, expected 0x%x\n", Row->Name, FBits, Row->TgammafBits);
        else
            ok(FloatBitsWithinUlp(FBits, Row->TgammafBits, 4), "tgammaf %s returned bits 0x%x, expected within 4 ulp of 0x%x\n", Row->Name, FBits, Row->TgammafBits);
        ok(Error == Row->TgammafErrno, "tgammaf %s errno %d, expected %d\n", Row->Name, Error, Row->TgammafErrno);
        ok(Fp == ExpectedFloatFp(FloatUnbits(fx), Row->TgammafFp), "tgammaf %s fp 0x%x, expected 0x%x\n", Row->Name, Fp, ExpectedFloatFp(FloatUnbits(fx), Row->TgammafFp));
    }

    for (i = 0; i < ARRAYSIZE(DoubleBoundaryRows); i++)
    {
        const GAMMA_DOUBLE_BOUNDARY_ROW *Row = &DoubleBoundaryRows[i];
        double x = DoubleBits(Row->Input);
        unsigned long long Bits;
        int Error;
        unsigned int Fp;

        errno = 7;
        _clearfp();
        Bits = DoubleUnbits(lgamma(x));
        Error = errno;
        Fp = _statusfp();
        ok(Bits == Row->LgammaBits, "lgamma %s returned bits 0x%I64x, expected 0x%I64x\n", Row->Name, Bits, Row->LgammaBits);
        ok(Error == Row->LgammaErrno, "lgamma %s errno %d, expected %d\n", Row->Name, Error, Row->LgammaErrno);
        ok(Fp == ExpectedDoubleFp(Row->Input, Row->LgammaFp), "lgamma %s fp 0x%x, expected 0x%x\n", Row->Name, Fp, ExpectedDoubleFp(Row->Input, Row->LgammaFp));

        errno = 7;
        _clearfp();
        Bits = DoubleUnbits(tgamma(x));
        Error = errno;
        Fp = _statusfp();
        ok(Bits == Row->TgammaBits, "tgamma %s returned bits 0x%I64x, expected 0x%I64x\n", Row->Name, Bits, Row->TgammaBits);
        ok(Error == Row->TgammaErrno, "tgamma %s errno %d, expected %d\n", Row->Name, Error, Row->TgammaErrno);
        ok(Fp == ExpectedDoubleFp(Row->Input, Row->TgammaFp), "tgamma %s fp 0x%x, expected 0x%x\n", Row->Name, Fp, ExpectedDoubleFp(Row->Input, Row->TgammaFp));
    }

    for (i = 0; i < ARRAYSIZE(FloatRows); i++)
    {
        const GAMMA_FLOAT_ROW *Row = &FloatRows[i];
        float x;
        unsigned int Bits, Expected, ExpectedFp;
        int Error;
        unsigned int Fp;

        memcpy(&x, &Row->Input, sizeof(x));
        errno = 7;
        _clearfp();
        Bits = FloatUnbits(lgammaf(x));
        Error = errno;
        Fp = _statusfp();
#ifdef _M_IX86
        Expected = Row->LgammaBits32;
        ExpectedFp = ExpectedFloatFp(Row->Input, Row->LgammaFp32);
#else
        Expected = Row->LgammaBits64;
        ExpectedFp = ExpectedFloatFp(Row->Input, Row->LgammaFp);
#endif
        if (!Row->LgammaUlp)
            ok(Bits == Expected, "lgammaf %s returned bits 0x%x, expected 0x%x\n", Row->Name, Bits, Expected);
        else
            ok(FloatBitsWithinUlp(Bits, Expected, Row->LgammaUlp), "lgammaf %s returned bits 0x%x, expected within %u ulp of 0x%x\n", Row->Name, Bits, Row->LgammaUlp, Expected);
        ok(Error == Row->LgammaErrno, "lgammaf %s errno %d, expected %d\n", Row->Name, Error, Row->LgammaErrno);
        ok(Fp == ExpectedFp, "lgammaf %s fp 0x%x, expected 0x%x\n", Row->Name, Fp, ExpectedFp);

        memcpy(&x, &Row->Input, sizeof(x));
        errno = 7;
        _clearfp();
        Bits = FloatUnbits(tgammaf(x));
        Error = errno;
        Fp = _statusfp();
#ifdef _M_IX86
        Expected = Row->TgammaBits32;
        ExpectedFp = ExpectedFloatFp(Row->Input, Row->TgammaFp32);
#else
        Expected = Row->TgammaBits64;
        ExpectedFp = ExpectedFloatFp(Row->Input, Row->TgammaFp);
#endif
        if (!Row->TgammaUlp)
            ok(Bits == Expected, "tgammaf %s returned bits 0x%x, expected 0x%x\n", Row->Name, Bits, Expected);
        else
            ok(FloatBitsWithinUlp(Bits, Expected, Row->TgammaUlp), "tgammaf %s returned bits 0x%x, expected within %u ulp of 0x%x\n", Row->Name, Bits, Row->TgammaUlp, Expected);
        ok(Error == Row->TgammaErrno, "tgammaf %s errno %d, expected %d\n", Row->Name, Error, Row->TgammaErrno);
        ok(Fp == ExpectedFp, "tgammaf %s fp 0x%x, expected 0x%x\n", Row->Name, Fp, ExpectedFp);
    }
}
