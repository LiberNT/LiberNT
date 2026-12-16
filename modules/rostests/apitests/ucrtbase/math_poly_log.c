/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for internal polynomial and logarithm helpers
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

#ifdef _WIN64
/* NaN payloads propagate unchanged through the 64-bit CRT helpers. */
#define DNANQ1 0x7ff0000000000001ULL
#define FPNANQ1 0x7f800001U
#else
/* The 32-bit CRT arithmetic quiets NaN payloads on propagation. */
#define DNANQ1 0x7ff8000000000001ULL
#define FPNANQ1 0x7fc00001U
#endif

static double D(uint64_t Bits)
{
    double Value;
    memcpy(&Value, &Bits, sizeof(Value));
    return Value;
}

static float F(uint32_t Bits)
{
    float Value;
    memcpy(&Value, &Bits, sizeof(Value));
    return Value;
}

static uint64_t DB(double Value)
{
    uint64_t Bits;
    memcpy(&Bits, &Value, sizeof(Bits));
    return Bits;
}

static uint32_t FB(float Value)
{
    uint32_t Bits;
    memcpy(&Bits, &Value, sizeof(Bits));
    return Bits;
}

static void CheckDpoly(uint64_t Input, int Count, uint64_t Expected, int ExpectedErrno)
{
    static const double Table[] = {1.0, 2.0, 3.0, 4.0};
    double Result;

    errno = 7;
    Result = _dpoly(D(Input), Table, Count);
    ok_eq_hex64(DB(Result), Expected);
    ok_eq_int(errno, ExpectedErrno);
}

static void CheckFdpoly(uint32_t Input, int Count, uint32_t Expected, int ExpectedErrno)
{
    static const float Table[] = {1.0f, 2.0f, 3.0f, 4.0f};
    float Result;

    errno = 7;
    Result = _fdpoly(F(Input), Table, Count);
    ok_eq_hex(FB(Result), Expected);
    ok_eq_int(errno, ExpectedErrno);
}

static void CheckDlog(uint64_t Input, int Baseflag, uint64_t Expected, int ExpectedErrno)
{
    double Result;

    errno = 7;
    Result = _dlog(D(Input), Baseflag);
    ok_eq_hex64(DB(Result), Expected);
    ok_eq_int(errno, ExpectedErrno);
}

static void CheckFdlog(uint32_t Input, int Baseflag, uint32_t Expected, int ExpectedErrno)
{
    float Result;

    errno = 7;
    Result = _fdlog(F(Input), Baseflag);
    ok_eq_hex(FB(Result), Expected);
    ok_eq_int(errno, ExpectedErrno);
}

START_TEST(math_poly_log)
{
    CheckDpoly(0x4000000000000000ULL, -1, 0x3ff0000000000000ULL, 7);
    CheckDpoly(0x4000000000000000ULL, 0, 0x3ff0000000000000ULL, 7);
    CheckDpoly(0x4000000000000000ULL, 1, 0x4010000000000000ULL, 7);
    CheckDpoly(0x4000000000000000ULL, 2, 0x4026000000000000ULL, 7);
    CheckDpoly(0x7ff0000000000000ULL, 2, 0x7ff0000000000000ULL, 7);
    CheckDpoly(0xfff0000000000000ULL, 1, 0xfff0000000000000ULL, 7);
    CheckDpoly(0x7ff8000000000001ULL, 2, 0x7ff8000000000001ULL, 7);
    CheckDpoly(0x7ff0000000000001ULL, 0, 0x3ff0000000000000ULL, 7);
    CheckDpoly(0x7ff0000000000001ULL, 1, 0x7ff8000000000001ULL, 7);

    CheckFdpoly(0x40000000U, -1, 0x3f800000U, 7);
    CheckFdpoly(0x40000000U, 1, 0x40800000U, 7);
    CheckFdpoly(0x40000000U, 2, 0x41300000U, 7);
    CheckFdpoly(0xff800000U, 1, 0xff800000U, 7);
    CheckFdpoly(0x7fc00001U, 2, 0x7fc00001U, 7);
    CheckFdpoly(0x7f800001U, 0, 0x3f800000U, 7);
    CheckFdpoly(0x7f800001U, 1, 0x7fc00001U, 7);

    CheckDlog(0x0000000000000000ULL, 0, 0xfff0000000000000ULL, ERANGE);
    CheckDlog(0x8000000000000000ULL, 1, 0xfff0000000000000ULL, ERANGE);
    CheckDlog(0xbff0000000000000ULL, 0, 0x7ff8000000000000ULL, EDOM);
    CheckDlog(0xfff0000000000000ULL, -1, 0x7ff8000000000000ULL, EDOM);
    CheckDlog(0x7ff0000000000000ULL, 1, 0x7ff0000000000000ULL, 7);
    CheckDlog(0x7ff8000000000001ULL, 0, 0x7ff8000000000001ULL, 7);
    CheckDlog(0x7ff0000000000001ULL, 1, DNANQ1, 7);
    CheckDlog(0x3ff0000000000000ULL, 0, 0x0000000000000000ULL, 7);
    CheckDlog(0x4000000000000000ULL, -1, 0x3ff0000000000000ULL, 7);
    CheckDlog(0x4024000000000000ULL, 1, 0x3ff0000000000000ULL, 7);
    CheckDlog(0x3fe8000000000000ULL, 0, 0xbfd269621134db92ULL, 7);
    CheckDlog(0x3ff8000000000000ULL, 0, 0x3fd9f323ecbf984cULL, 7);
    CheckDlog(0x401c000000000000ULL, 0, 0x3fff2272ae325a57ULL, 7);
    CheckDlog(0x3fb999999999999aULL, 0, 0xc0026bb1bbb55515ULL, 7);
    CheckDlog(0x4004000000000000ULL, 0, 0x3fed5240f0e0e078ULL, 7);
    CheckDlog(0x405edd3c07fb4b99ULL, 0, 0x40134378fc230894ULL, 7);
    CheckDlog(0x3f50624dd2f1a9fcULL, 0, 0xc01ba18a998fffa0ULL, 7);
    CheckDlog(0x3feffffde0543d2eULL, 0, 0xbeb0fd5ea6e34959ULL, 7);
    CheckDlog(0x3ff0000cf7b5ce26ULL, 0, 0x3ee9ef6119c5f335ULL, 7);
    CheckDlog(0x3ff0000000000001ULL, 0, 0x3cafffffffffffffULL, 7);
    CheckDlog(0x3fefffffffffffffULL, 0, 0xbca0000000000000ULL, 7);
    CheckDlog(0x0000000000000001ULL, 0, 0xc0874385446d71c3ULL, 7);
    CheckDlog(0x000fffffffffffffULL, 0, 0xc086232bdd7abcd2ULL, 7);
    CheckDlog(0x7fefffffffffffffULL, 0, 0x40862e42fefa39efULL, 7);
    CheckDlog(0x4008000000000000ULL, -1, 0x3ff95c01a39fbd68ULL, 7);
    CheckDlog(0x3fe8000000000000ULL, -1, 0xbfda8ff971810a5eULL, 7);
    CheckDlog(0x3ff8000000000000ULL, -1, 0x3fe2b803473f7ad1ULL, 7);
    CheckDlog(0x401c000000000000ULL, -1, 0x400675767f54042dULL, 7);
    CheckDlog(0x3fb999999999999aULL, -1, 0xc00a934f0979a371ULL, 7);
    CheckDlog(0x4004000000000000ULL, -1, 0x3ff5269e12f346e3ULL, 7);
    CheckDlog(0x405edd3c07fb4b99ULL, -1, 0x401bca9c6e7477eeULL, 7);
    CheckDlog(0x3f50624dd2f1a9fcULL, -1, 0xc023ee7b471b3a95ULL, 7);
    CheckDlog(0x3feffffde0543d2eULL, -1, 0xbeb882d06be361d5ULL, 7);
    CheckDlog(0x3ff0000cf7b5ce26ULL, -1, 0x3ef2b54cbf5d7033ULL, 7);
    CheckDlog(0x3ff0000000000001ULL, -1, 0x3cb71547652b82fdULL, 7);
    CheckDlog(0x3fefffffffffffffULL, -1, 0xbca71547652b82feULL, 7);
    CheckDlog(0x0000000000000001ULL, -1, 0xc090c80000000000ULL, 7);
    CheckDlog(0x000fffffffffffffULL, -1, 0xc08ff00000000000ULL, 7);
    CheckDlog(0x7fefffffffffffffULL, -1, 0x4090000000000000ULL, 7);
    CheckDlog(0x4008000000000000ULL, 1, 0x3fde8927964fd5fdULL, 7);
    CheckDlog(0x3fe8000000000000ULL, 1, 0xbfbffbfc2bbc7803ULL, 7);
    CheckDlog(0x3ff8000000000000ULL, 1, 0x3fc68a288b60b7fcULL, 7);
    CheckDlog(0x401c000000000000ULL, 1, 0x3feb0b0b0b78cc3fULL, 7);
    CheckDlog(0x3fb999999999999aULL, 1, 0xbff0000000000000ULL, 7);
    CheckDlog(0x4004000000000000ULL, 1, 0x3fd977d95ec10c02ULL, 7);
    CheckDlog(0x405edd3c07fb4b99ULL, 1, 0x4000bb6c3451c80bULL, 7);
    CheckDlog(0x3f50624dd2f1a9fcULL, 1, 0xc008000000000000ULL, 7);
    CheckDlog(0x3feffffde0543d2eULL, 1, 0xbe9d83a10cc26ba2ULL, 7);
    CheckDlog(0x3ff0000cf7b5ce26ULL, 1, 0x3ed686e43efc5da5ULL, 7);
    CheckDlog(0x3ff0000000000001ULL, 1, 0x3c9bcb7b1526e50dULL, 7);
    CheckDlog(0x3fefffffffffffffULL, 1, 0xbc8bcb7b1526e50fULL, 7);
    CheckDlog(0x0000000000000001ULL, 1, 0xc07434e6420f4374ULL, 7);
    CheckDlog(0x000fffffffffffffULL, 1, 0xc0733a7146f72a42ULL, 7);
    CheckDlog(0x7fefffffffffffffULL, 1, 0x40734413509f79ffULL, 7);

    CheckFdlog(0x00000000U, 0, 0xff800000U, ERANGE);
    CheckFdlog(0x80000000U, 1, 0xff800000U, ERANGE);
    CheckFdlog(0xbf800000U, 0, 0x7fc00000U, EDOM);
    CheckFdlog(0xff800000U, -1, 0x7fc00000U, EDOM);
    CheckFdlog(0x7f800000U, 1, 0x7f800000U, 7);
    CheckFdlog(0x7fc00001U, 0, 0x7fc00001U, 7);
    CheckFdlog(0x7f800001U, 1, FPNANQ1, 7);
    CheckFdlog(0x3f800000U, 0, 0x00000000U, 7);
    CheckFdlog(0x40000000U, -1, 0x3f800000U, 7);
    CheckFdlog(0x41200000U, 1, 0x3f800000U, 7);
    CheckFdlog(0x40400000U, 0, 0x3f8c9f54U, 7);
    CheckFdlog(0x3f400000U, 0, 0xbe934b11U, 7);
    CheckFdlog(0x3fc00000U, 0, 0x3ecf991fU, 7);
    CheckFdlog(0x40200000U, 0, 0x3f6a9208U, 7);
    CheckFdlog(0x42f6e979U, 0, 0x409a1bbaU, 7);
    CheckFdlog(0x3a83126fU, 0, 0xc0dd0c55U, 7);
    CheckFdlog(0x3f7ffffeU, 0, 0xb4000001U, 7);
    CheckFdlog(0x3f800002U, 0, 0x347ffffeU, 7);
    CheckFdlog(0x3f800001U, 0, 0x33ffffffU, 7);
    CheckFdlog(0x3f7fffffU, 0, 0xb3800000U, 7);
    CheckFdlog(0x00000001U, 0, 0xc2ce8ed0U, 7);
    CheckFdlog(0x007fffffU, 0, 0xc2aeac50U, 7);
    CheckFdlog(0x7f7fffffU, 0, 0x42b17218U, 7);
    CheckFdlog(0x40400000U, -1, 0x3fcae00dU, 7);
    CheckFdlog(0x3f400000U, -1, 0xbed47fccU, 7);
    CheckFdlog(0x3fc00000U, -1, 0x3f15c01aU, 7);
    CheckFdlog(0x40e00000U, -1, 0x4033abb4U, 7);
    CheckFdlog(0x3dcccccdU, -1, 0xc0549a78U, 7);
    CheckFdlog(0x42f6e979U, -1, 0x40de54d0U, 7);
    CheckFdlog(0x3a83126fU, -1, 0xc11f73daU, 7);
    CheckFdlog(0x3f7ffffeU, -1, 0xb438aa3cU, 7);
    CheckFdlog(0x3f800002U, -1, 0x34b8aa3aU, 7);
    CheckFdlog(0x3f800001U, -1, 0x3438aa3aU, 7);
    CheckFdlog(0x3f7fffffU, -1, 0xb3b8aa3cU, 7);
    CheckFdlog(0x00000001U, -1, 0xc3150000U, 7);
    CheckFdlog(0x007fffffU, -1, 0xc2fc0000U, 7);
    CheckFdlog(0x7f7fffffU, -1, 0x43000000U, 7);
    CheckFdlog(0x3fc00000U, 1, 0x3e345144U, 7);
    CheckFdlog(0x40e00000U, 1, 0x3f585858U, 7);
    CheckFdlog(0x3dcccccdU, 1, 0xbf800000U, 7);
    CheckFdlog(0x40200000U, 1, 0x3ecbbecbU, 7);
    CheckFdlog(0x42f6e979U, 1, 0x4005db56U, 7);
    CheckFdlog(0x3a83126fU, 1, 0xc0400000U, 7);
    CheckFdlog(0x3f7ffffeU, 1, 0xb35e5bdaU, 7);
    CheckFdlog(0x3f800002U, 1, 0x33de5bd7U, 7);
    CheckFdlog(0x3f800001U, 1, 0x335e5bd8U, 7);
    CheckFdlog(0x3f7fffffU, 1, 0xb2de5bd9U, 7);
    CheckFdlog(0x00000001U, 1, 0xc23369f4U, 7);
    CheckFdlog(0x007fffffU, 1, 0xc217b818U, 7);
    CheckFdlog(0x7f7fffffU, 1, 0x421a209bU, 7);
}
