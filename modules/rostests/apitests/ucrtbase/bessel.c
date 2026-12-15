/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Legacy Bessel function results and error contracts
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <math.h>
#include <string.h>

double __cdecl _j0(double);
double __cdecl _j1(double);
double __cdecl _jn(int, double);
double __cdecl _y0(double);
double __cdecl _y1(double);
double __cdecl _yn(int, double);

typedef double (__cdecl *BESSEL1)(double);
typedef double (__cdecl *BESSELN)(int, double);

typedef struct { unsigned long long Input, Expected; int ExpectedErrno; } CASE1;
typedef struct { int Order; unsigned long long Input, Expected; int ExpectedErrno; } CASEN;

static double FromBits(unsigned long long Bits)
{
    double Value;
    memcpy(&Value, &Bits, sizeof(Value));
    return Value;
}

static unsigned long long Bits(double Value)
{
    unsigned long long Result;
    memcpy(&Result, &Value, sizeof(Result));
    return Result;
}

static int ExactCase(unsigned long long Input, unsigned long long Expected)
{
    unsigned long long Magnitude = Input & 0x7fffffffffffffffULL;
    return Magnitude == 0 || Magnitude >= 0x7ff0000000000000ULL ||
           (Expected & 0x7ff0000000000000ULL) == 0x7ff0000000000000ULL;
}

static unsigned long long UlpDistance(unsigned long long Actual, unsigned long long Expected)
{
    unsigned long long AMagnitude = Actual & 0x7fffffffffffffffULL;
    unsigned long long EMagnitude = Expected & 0x7fffffffffffffffULL;
    if ((Actual ^ Expected) & 0x8000000000000000ULL)
        return AMagnitude + EMagnitude;
    return AMagnitude > EMagnitude ? AMagnitude - EMagnitude : EMagnitude - AMagnitude;
}

static int CloseEnough(double Actual, double Expected)
{
    return UlpDistance(Bits(Actual), Bits(Expected)) <= 256;
}

static void CheckOne(const char *Name, BESSEL1 Call, const CASE1 *Cases, unsigned int Count)
{
    unsigned int Index;
    for (Index = 0; Index < Count; Index++)
    {
        double Result;
        int Error;
        errno = 7;
        Result = Call(FromBits(Cases[Index].Input));
        Error = errno;
        if (ExactCase(Cases[Index].Input, Cases[Index].Expected))
            ok(Bits(Result) == Cases[Index].Expected, "%s case %u returned %llx\n", Name, Index, Bits(Result));
        else
            ok(CloseEnough(Result, FromBits(Cases[Index].Expected)), "%s case %u returned %llx instead of %llx within 256 ulps\n", Name, Index, Bits(Result), Cases[Index].Expected);
        ok(Error == Cases[Index].ExpectedErrno, "%s case %u set errno to %d\n", Name, Index, Error);
    }
}

static void CheckOrder(const char *Name, BESSELN Call, const CASEN *Cases, unsigned int Count)
{
    unsigned int Index;
    for (Index = 0; Index < Count; Index++)
    {
        double Result;
        int Error;
        errno = 7;
        Result = Call(Cases[Index].Order, FromBits(Cases[Index].Input));
        Error = errno;
        if (ExactCase(Cases[Index].Input, Cases[Index].Expected))
            ok(Bits(Result) == Cases[Index].Expected, "%s case %u returned %llx\n", Name, Index, Bits(Result));
        else
            ok(CloseEnough(Result, FromBits(Cases[Index].Expected)), "%s case %u returned %llx instead of %llx within 256 ulps\n", Name, Index, Bits(Result), Cases[Index].Expected);
        ok(Error == Cases[Index].ExpectedErrno, "%s case %u set errno to %d\n", Name, Index, Error);
    }
}

static const CASE1 J0Cases[] =
{
    { 0x0000000000000000ULL, 0x3ff0000000000000ULL, 7 },
    { 0x8000000000000000ULL, 0x3ff0000000000000ULL, 7 },
    { 0x0000000000000001ULL, 0x3ff0000000000000ULL, 7 },
    { 0x8000000000000001ULL, 0x3ff0000000000000ULL, 7 },
    { 0x01dcd65000000000ULL, 0x3ff0000000000000ULL, 7 },
    { 0x3fb999999999999aULL, 0x3fefeb8865590ab4ULL, 7 },
    { 0x3fe0000000000000ULL, 0x3fee07f1d54c3f34ULL, 7 },
    { 0x3ff0000000000000ULL, 0x3fe87c7fdbd7b8efULL, 7 },
    { 0x4000000000000000ULL, 0x3fcca873fb24cef6ULL, 7 },
    { 0x4004000000000000ULL, 0xbfa8c5c2232cff30ULL, 7 },
    { 0x4024000000000000ULL, 0xbfcf7ad2b89e1e51ULL, 7 },
    { 0xc024000000000000ULL, 0xbfcf7ad2b89e1e51ULL, 7 },
    { 0x4059000000000000ULL, 0x3f94772bb5c1efadULL, 7 },
    { 0x7ff0000000000000ULL, 0xfff8000000000000ULL, 33 },
    { 0xfff0000000000000ULL, 0xfff8000000000000ULL, 33 },
    { 0x7ff8000000000123ULL, 0x7ff8000000000123ULL, 7 },
    { 0x7ff0000000000123ULL, 0x7ff8000000000123ULL, 7 },
};

static const CASE1 J1Cases[] =
{
    { 0x0000000000000000ULL, 0x0ULL, 7 },
    { 0x8000000000000000ULL, 0x8000000000000000ULL, 7 },
    { 0x0000000000000001ULL, 0x0ULL, 7 },
    { 0x8000000000000001ULL, 0x8000000000000000ULL, 7 },
    { 0x01dcd65000000000ULL, 0x1ccd65000000000ULL, 7 },
    { 0x3fb999999999999aULL, 0x3fa9916952566dfdULL, 7 },
    { 0x3fe0000000000000ULL, 0x3fcf02a71f4870d6ULL, 7 },
    { 0x3ff0000000000000ULL, 0x3fdc29c9ee970c6dULL, 7 },
    { 0x4000000000000000ULL, 0x3fe27487958371f0ULL, 7 },
    { 0x4004000000000000ULL, 0x3fdfd063c84795feULL, 7 },
    { 0x4024000000000000ULL, 0x3fa6420f4e20090eULL, 7 },
    { 0xc024000000000000ULL, 0xbfa6420f4e20090eULL, 7 },
    { 0x4059000000000000ULL, 0xbfb3bfcc3bf0639dULL, 7 },
    { 0x7ff0000000000000ULL, 0xfff8000000000000ULL, 33 },
    { 0xfff0000000000000ULL, 0xfff8000000000000ULL, 33 },
    { 0x7ff8000000000123ULL, 0x7ff8000000000123ULL, 7 },
    { 0x7ff0000000000123ULL, 0x7ff8000000000123ULL, 7 },
};

static const CASE1 Y0Cases[] =
{
    { 0x0000000000000000ULL, 0xfff0000000000000ULL, 34 },
    { 0x8000000000000000ULL, 0xfff0000000000000ULL, 34 },
    { 0x0000000000000001ULL, 0xc07d9ffc3469e1b3ULL, 7 },
    { 0x8000000000000001ULL, 0xfff8000000000000ULL, 33 },
    { 0x01dcd65000000000ULL, 0xc07b652862e51ad5ULL, 7 },
    { 0x3fb999999999999aULL, 0xbff88c3dd3fcf18dULL, 7 },
    { 0x3fe0000000000000ULL, 0xbfdc72feb3b7b8a2ULL, 7 },
    { 0x3ff0000000000000ULL, 0x3fb6980226f358deULL, 7 },
    { 0x4000000000000000ULL, 0x3fe054ff5cd68c8dULL, 7 },
    { 0x4004000000000000ULL, 0x3fdfe0628069e15cULL, 7 },
    { 0x4024000000000000ULL, 0x3fac80ee65a05c77ULL, 7 },
    { 0xc024000000000000ULL, 0xfff8000000000000ULL, 33 },
    { 0x4059000000000000ULL, 0xbfb3c64887b47b62ULL, 7 },
    { 0x7ff0000000000000ULL, 0xfff8000000000000ULL, 33 },
    { 0xfff0000000000000ULL, 0xfff8000000000000ULL, 33 },
    { 0x7ff8000000000123ULL, 0x7ff8000000000123ULL, 7 },
    { 0x7ff0000000000123ULL, 0x7ff8000000000123ULL, 7 },
};

static const CASE1 Y1Cases[] =
{
    { 0x0000000000000000ULL, 0xfff0000000000000ULL, 34 },
    { 0x8000000000000000ULL, 0xfff0000000000000ULL, 34 },
    { 0x0000000000000001ULL, 0xfff0000000000000ULL, 7 },
    { 0x8000000000000001ULL, 0xfff8000000000000ULL, 33 },
    { 0x01dcd65000000000ULL, 0xfdf69b301b8aa98bULL, 7 },
    { 0x3fb999999999999aULL, 0xc019d5f74698d59dULL, 7 },
    { 0x3fe0000000000000ULL, 0xbff78b26a2b7c4dfULL, 7 },
    { 0x3ff0000000000000ULL, 0xbfe8ffb207d66b94ULL, 7 },
    { 0x4000000000000000ULL, 0xbfbb667a39146646ULL, 7 },
    { 0x4004000000000000ULL, 0x3fc2ad720f3af3aaULL, 7 },
    { 0x4024000000000000ULL, 0x3fcfdfbcc7958f3dULL, 7 },
    { 0xc024000000000000ULL, 0xfff8000000000000ULL, 33 },
    { 0x4059000000000000ULL, 0xbf94dc7ab72edb96ULL, 7 },
    { 0x7ff0000000000000ULL, 0xfff8000000000000ULL, 33 },
    { 0xfff0000000000000ULL, 0xfff8000000000000ULL, 33 },
    { 0x7ff8000000000123ULL, 0x7ff8000000000123ULL, 7 },
    { 0x7ff0000000000123ULL, 0x7ff8000000000123ULL, 7 },
};

static const CASEN JNCases[] =
{
    { -3, 0x0000000000000000ULL, 0x0ULL, 7 },
    { -3, 0x8000000000000000ULL, 0x0ULL, 7 },
    { -3, 0x3fb999999999999aULL, 0xbef5d4e93442db3dULL, 7 },
    { -3, 0x3fe0000000000000ULL, 0xbf6500880f70db5aULL, 7 },
    { -3, 0x3ff0000000000000ULL, 0xbf94086a7638f7a3ULL, 7 },
    { -3, 0x4004000000000000ULL, 0xbfcbb98fc5e82aacULL, 7 },
    { -3, 0x4024000000000000ULL, 0xbfade3e6e9c0cc06ULL, 7 },
    { -3, 0xc024000000000000ULL, 0x3fade3e6e9c0cc06ULL, 7 },
    { -3, 0x4059000000000000ULL, 0xbfb3875c87971d73ULL, 7 },
    { -3, 0x7ff0000000000000ULL, 0xfff8000000000000ULL, 33 },
    { -3, 0xfff0000000000000ULL, 0xfff8000000000000ULL, 33 },
    { -3, 0x7ff8000000000123ULL, 0xfff8000000000123ULL, 7 },
    { -3, 0x7ff0000000000123ULL, 0xfff8000000000123ULL, 7 },
    { -1, 0x0000000000000000ULL, 0x8000000000000000ULL, 7 },
    { -1, 0x8000000000000000ULL, 0x0ULL, 7 },
    { -1, 0x3fb999999999999aULL, 0xbfa9916952566dfdULL, 7 },
    { -1, 0x3fe0000000000000ULL, 0xbfcf02a71f4870d6ULL, 7 },
    { -1, 0x3ff0000000000000ULL, 0xbfdc29c9ee970c6dULL, 7 },
    { -1, 0x4004000000000000ULL, 0xbfdfd063c84795feULL, 7 },
    { -1, 0x4024000000000000ULL, 0xbfa6420f4e20090eULL, 7 },
    { -1, 0xc024000000000000ULL, 0x3fa6420f4e20090eULL, 7 },
    { -1, 0x4059000000000000ULL, 0x3fb3bfcc3bf0639dULL, 7 },
    { -1, 0x7ff0000000000000ULL, 0xfff8000000000000ULL, 33 },
    { -1, 0xfff0000000000000ULL, 0xfff8000000000000ULL, 33 },
    { -1, 0x7ff8000000000123ULL, 0xfff8000000000123ULL, 7 },
    { -1, 0x7ff0000000000123ULL, 0xfff8000000000123ULL, 7 },
    { 0, 0x0000000000000000ULL, 0x3ff0000000000000ULL, 7 },
    { 0, 0x8000000000000000ULL, 0x3ff0000000000000ULL, 7 },
    { 0, 0x3fb999999999999aULL, 0x3fefeb8865590ab4ULL, 7 },
    { 0, 0x3fe0000000000000ULL, 0x3fee07f1d54c3f34ULL, 7 },
    { 0, 0x3ff0000000000000ULL, 0x3fe87c7fdbd7b8efULL, 7 },
    { 0, 0x4004000000000000ULL, 0xbfa8c5c2232cff30ULL, 7 },
    { 0, 0x4024000000000000ULL, 0xbfcf7ad2b89e1e51ULL, 7 },
    { 0, 0xc024000000000000ULL, 0xbfcf7ad2b89e1e51ULL, 7 },
    { 0, 0x4059000000000000ULL, 0x3f94772bb5c1efadULL, 7 },
    { 0, 0x7ff0000000000000ULL, 0xfff8000000000000ULL, 33 },
    { 0, 0xfff0000000000000ULL, 0xfff8000000000000ULL, 33 },
    { 0, 0x7ff8000000000123ULL, 0x7ff8000000000123ULL, 7 },
    { 0, 0x7ff0000000000123ULL, 0x7ff8000000000123ULL, 7 },
    { 1, 0x0000000000000000ULL, 0x0ULL, 7 },
    { 1, 0x8000000000000000ULL, 0x8000000000000000ULL, 7 },
    { 1, 0x3fb999999999999aULL, 0x3fa9916952566dfdULL, 7 },
    { 1, 0x3fe0000000000000ULL, 0x3fcf02a71f4870d6ULL, 7 },
    { 1, 0x3ff0000000000000ULL, 0x3fdc29c9ee970c6dULL, 7 },
    { 1, 0x4004000000000000ULL, 0x3fdfd063c84795feULL, 7 },
    { 1, 0x4024000000000000ULL, 0x3fa6420f4e20090eULL, 7 },
    { 1, 0xc024000000000000ULL, 0xbfa6420f4e20090eULL, 7 },
    { 1, 0x4059000000000000ULL, 0xbfb3bfcc3bf0639dULL, 7 },
    { 1, 0x7ff0000000000000ULL, 0xfff8000000000000ULL, 33 },
    { 1, 0xfff0000000000000ULL, 0xfff8000000000000ULL, 33 },
    { 1, 0x7ff8000000000123ULL, 0x7ff8000000000123ULL, 7 },
    { 1, 0x7ff0000000000123ULL, 0x7ff8000000000123ULL, 7 },
    { 2, 0x0000000000000000ULL, 0x0ULL, 7 },
    { 2, 0x8000000000000000ULL, 0x0ULL, 7 },
    { 2, 0x3fb999999999999aULL, 0x3f54768325fd91e2ULL, 7 },
    { 2, 0x3fe0000000000000ULL, 0x3f9f56a93f863444ULL, 7 },
    { 2, 0x3ff0000000000000ULL, 0x3fbd6a5095fa9be6ULL, 7 },
    { 2, 0x4004000000000000ULL, 0x3fdc8c3b4b054b18ULL, 7 },
    { 2, 0x4024000000000000ULL, 0x3fd04bdcf1764296ULL, 7 },
    { 2, 0xc024000000000000ULL, 0x3fd04bdcf1764296ULL, 7 },
    { 2, 0x4059000000000000ULL, 0xbf960ba272df6849ULL, 7 },
    { 2, 0x7ff0000000000000ULL, 0xfff8000000000000ULL, 33 },
    { 2, 0xfff0000000000000ULL, 0xfff8000000000000ULL, 33 },
    { 2, 0x7ff8000000000123ULL, 0x7ff8000000000123ULL, 7 },
    { 2, 0x7ff0000000000123ULL, 0x7ff8000000000123ULL, 7 },
    { 5, 0x0000000000000000ULL, 0x0ULL, 7 },
    { 5, 0x8000000000000000ULL, 0x0ULL, 7 },
    { 5, 0x3fb999999999999aULL, 0x3e265c3cc5e1b588ULL, 7 },
    { 5, 0x3fe0000000000000ULL, 0x3ee0e3c219865119ULL, 7 },
    { 5, 0x3ff0000000000000ULL, 0x3f305e3d487e8376ULL, 7 },
    { 5, 0x4004000000000000ULL, 0x3f93f83be8afa8ebULL, 7 },
    { 5, 0x4024000000000000ULL, 0xbfcdf5ba68683324ULL, 7 },
    { 5, 0xc024000000000000ULL, 0x3fcdf5ba68683324ULL, 7 },
    { 5, 0x4059000000000000ULL, 0xbfb2fe7de7c3e48aULL, 7 },
    { 5, 0x7ff0000000000000ULL, 0xfff8000000000000ULL, 33 },
    { 5, 0xfff0000000000000ULL, 0xfff8000000000000ULL, 33 },
    { 5, 0x7ff8000000000123ULL, 0x7ff8000000000123ULL, 7 },
    { 5, 0x7ff0000000000123ULL, 0x7ff8000000000123ULL, 7 },
};

static const CASEN YNCases[] =
{
    { -3, 0x0000000000000000ULL, 0xfff8000000000000ULL, 34 },
    { -3, 0x8000000000000000ULL, 0xfff8000000000000ULL, 34 },
    { -3, 0x3fb999999999999aULL, 0x40b3eb5516c3c852ULL, 7 },
    { -3, 0x3fe0000000000000ULL, 0x4045079d82668b2eULL, 7 },
    { -3, 0x3ff0000000000000ULL, 0x4017493be94ad3b0ULL, 7 },
    { -3, 0x4004000000000000ULL, 0x3fe8319b4c1093e0ULL, 7 },
    { -3, 0x4024000000000000ULL, 0x3fd0165366029350ULL, 7 },
    { -3, 0xc024000000000000ULL, 0xfff8000000000000ULL, 33 },
    { -3, 0x4059000000000000ULL, 0xbf98022c1c363182ULL, 7 },
    { -3, 0x7ff0000000000000ULL, 0xfff8000000000000ULL, 33 },
    { -3, 0xfff0000000000000ULL, 0xfff8000000000000ULL, 33 },
    { -3, 0x7ff8000000000123ULL, 0x7ff8000000000123ULL, 7 },
    { -3, 0x7ff0000000000123ULL, 0x7ff8000000000123ULL, 7 },
    { -1, 0x0000000000000000ULL, 0x7ff0000000000000ULL, 34 },
    { -1, 0x8000000000000000ULL, 0x7ff0000000000000ULL, 34 },
    { -1, 0x3fb999999999999aULL, 0x4019d5f74698d59dULL, 7 },
    { -1, 0x3fe0000000000000ULL, 0x3ff78b26a2b7c4dfULL, 7 },
    { -1, 0x3ff0000000000000ULL, 0x3fe8ffb207d66b94ULL, 7 },
    { -1, 0x4004000000000000ULL, 0xbfc2ad720f3af3aaULL, 7 },
    { -1, 0x4024000000000000ULL, 0xbfcfdfbcc7958f3dULL, 7 },
    { -1, 0xc024000000000000ULL, 0xfff8000000000000ULL, 33 },
    { -1, 0x4059000000000000ULL, 0x3f94dc7ab72edb96ULL, 7 },
    { -1, 0x7ff0000000000000ULL, 0xfff8000000000000ULL, 33 },
    { -1, 0xfff0000000000000ULL, 0xfff8000000000000ULL, 33 },
    { -1, 0x7ff8000000000123ULL, 0x7ff8000000000123ULL, 7 },
    { -1, 0x7ff0000000000123ULL, 0x7ff8000000000123ULL, 7 },
    { 0, 0x0000000000000000ULL, 0xfff0000000000000ULL, 34 },
    { 0, 0x8000000000000000ULL, 0xfff0000000000000ULL, 34 },
    { 0, 0x3fb999999999999aULL, 0xbff88c3dd3fcf18dULL, 7 },
    { 0, 0x3fe0000000000000ULL, 0xbfdc72feb3b7b8a2ULL, 7 },
    { 0, 0x3ff0000000000000ULL, 0x3fb6980226f358deULL, 7 },
    { 0, 0x4004000000000000ULL, 0x3fdfe0628069e15cULL, 7 },
    { 0, 0x4024000000000000ULL, 0x3fac80ee65a05c77ULL, 7 },
    { 0, 0xc024000000000000ULL, 0xfff8000000000000ULL, 33 },
    { 0, 0x4059000000000000ULL, 0xbfb3c64887b47b62ULL, 7 },
    { 0, 0x7ff0000000000000ULL, 0xfff8000000000000ULL, 33 },
    { 0, 0xfff0000000000000ULL, 0xfff8000000000000ULL, 33 },
    { 0, 0x7ff8000000000123ULL, 0x7ff8000000000123ULL, 7 },
    { 0, 0x7ff0000000000123ULL, 0x7ff8000000000123ULL, 7 },
    { 1, 0x0000000000000000ULL, 0xfff0000000000000ULL, 34 },
    { 1, 0x8000000000000000ULL, 0xfff0000000000000ULL, 34 },
    { 1, 0x3fb999999999999aULL, 0xc019d5f74698d59dULL, 7 },
    { 1, 0x3fe0000000000000ULL, 0xbff78b26a2b7c4dfULL, 7 },
    { 1, 0x3ff0000000000000ULL, 0xbfe8ffb207d66b94ULL, 7 },
    { 1, 0x4004000000000000ULL, 0x3fc2ad720f3af3aaULL, 7 },
    { 1, 0x4024000000000000ULL, 0x3fcfdfbcc7958f3dULL, 7 },
    { 1, 0xc024000000000000ULL, 0xfff8000000000000ULL, 33 },
    { 1, 0x4059000000000000ULL, 0xbf94dc7ab72edb96ULL, 7 },
    { 1, 0x7ff0000000000000ULL, 0xfff8000000000000ULL, 33 },
    { 1, 0xfff0000000000000ULL, 0xfff8000000000000ULL, 33 },
    { 1, 0x7ff8000000000123ULL, 0x7ff8000000000123ULL, 7 },
    { 1, 0x7ff0000000000123ULL, 0x7ff8000000000123ULL, 7 },
    { 2, 0x0000000000000000ULL, 0xfff8000000000000ULL, 34 },
    { 2, 0x8000000000000000ULL, 0x7ff0000000000000ULL, 34 },
    { 2, 0x3fb999999999999aULL, 0xc05fe94420ef173eULL, 7 },
    { 2, 0x3fe0000000000000ULL, 0xc015c3f6b77c4955ULL, 7 },
    { 2, 0x3ff0000000000000ULL, 0xbffa69322a45a122ULL, 7 },
    { 2, 0x4004000000000000ULL, 0xbfd867ce7a524cb2ULL, 7 },
    { 2, 0x4024000000000000ULL, 0xbf78092162df4ef8ULL, 7 },
    { 2, 0xc024000000000000ULL, 0xfff8000000000000ULL, 33 },
    { 2, 0x4059000000000000ULL, 0x3fb3ab94b76dd901ULL, 7 },
    { 2, 0x7ff0000000000000ULL, 0xfff8000000000000ULL, 33 },
    { 2, 0xfff0000000000000ULL, 0xfff8000000000000ULL, 33 },
    { 2, 0x7ff8000000000123ULL, 0x7ff8000000000123ULL, 7 },
    { 2, 0x7ff0000000000123ULL, 0x7ff8000000000123ULL, 7 },
    { 5, 0x0000000000000000ULL, 0xfff8000000000000ULL, 34 },
    { 5, 0x8000000000000000ULL, 0xfff8000000000000ULL, 34 },
    { 5, 0x3fb999999999999aULL, 0xc177540ac8096fd6ULL, 7 },
    { 5, 0x3fe0000000000000ULL, 0xc0bf0a4d2db7128aULL, 7 },
    { 5, 0x3ff0000000000000ULL, 0xc070467e6e00c66cULL, 7 },
    { 5, 0x4004000000000000ULL, 0xc00ea43350a8d848ULL, 7 },
    { 5, 0x4024000000000000ULL, 0x3fc154e316cd6194ULL, 7 },
    { 5, 0xc024000000000000ULL, 0xfff8000000000000ULL, 33 },
    { 5, 0x4059000000000000ULL, 0xbf9e300e7ba338dcULL, 7 },
    { 5, 0x7ff0000000000000ULL, 0xfff8000000000000ULL, 33 },
    { 5, 0xfff0000000000000ULL, 0xfff8000000000000ULL, 33 },
    { 5, 0x7ff8000000000123ULL, 0x7ff8000000000123ULL, 7 },
    { 5, 0x7ff0000000000123ULL, 0x7ff8000000000123ULL, 7 },
};

START_TEST(bessel_j01)
{
    CheckOne("_j0", _j0, J0Cases, ARRAYSIZE(J0Cases));
    CheckOne("_j1", _j1, J1Cases, ARRAYSIZE(J1Cases));
}

START_TEST(bessel_jn)
{
    CheckOrder("_jn", _jn, JNCases, ARRAYSIZE(JNCases));
}

START_TEST(bessel_y)
{
    CheckOne("_y0", _y0, Y0Cases, ARRAYSIZE(Y0Cases));
    CheckOne("_y1", _y1, Y1Cases, ARRAYSIZE(Y1Cases));
    CheckOrder("_yn", _yn, YNCases, ARRAYSIZE(YNCases));
}
