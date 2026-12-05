#include <apitest.h>
#include <errno.h>
#include <float.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

static unsigned int MathErrorCalls;
static struct _exception LastMathError;

static int __cdecl HandleMathError(struct _exception *Exception)
{
    ++MathErrorCalls;
    LastMathError = *Exception;
    Exception->retval = 17.25;
    return 1;
}

static void CheckFmodfMathError(HMODULE Ucrt, float (__cdecl *Fmodf)(float, float))
{
    static const float Operands[][2] = { {1.0f, 0.0f}, {INFINITY, NAN} };
    void (__cdecl *SetMathError)(int (__cdecl *)(struct _exception *)) =
        (void *)GetProcAddress(Ucrt, "__setusermatherr");
    unsigned int Index;

    ok(SetMathError != NULL, "__setusermatherr export unavailable\n");
    if (!SetMathError)
        return;

    SetMathError(HandleMathError);
    for (Index = 0; Index < ARRAYSIZE(Operands); ++Index)
    {
        float Result;
        int Error;
        unsigned int Status;

        MathErrorCalls = 0;
        LastMathError.name = NULL;
        errno = 0;
        _clearfp();
        Result = Fmodf(Operands[Index][0], Operands[Index][1]);
        Error = errno;
        Status = _statusfp();

        ok(Result == 17.25f, "fmodf callback case %u returned %.9g\n", Index, Result);
        ok(Error == 0, "fmodf callback case %u set errno to %d\n", Index, Error);
        ok(Status == _SW_INVALID, "fmodf callback case %u set status to %#x\n", Index, Status);
        ok(MathErrorCalls == 1, "fmodf callback case %u called the handler %u times\n", Index, MathErrorCalls);
        ok(LastMathError.type == _DOMAIN && LastMathError.name && !strcmp(LastMathError.name, "fmodf"),
           "fmodf callback case %u reported %s with type %d\n", Index,
           LastMathError.name ? LastMathError.name : "(null)", LastMathError.type);
    }
    SetMathError(NULL);
}

static void CheckFmodBits(void)
{
    static const struct
    {
        uint64_t Dividend, Divisor, Expected;
        int Error;
        unsigned int Status;
    } Cases[] =
    {
        { 0x0000000000000000ULL, 0x0000000000000000ULL, 0x7ff8000000000000ULL, EDOM, _SW_INVALID },
        { 0xbff0000000000000ULL, 0x8000000000000000ULL, 0x7ff8000000000000ULL, EDOM, _SW_INVALID },
        { 0x7ff0000000000000ULL, 0x7fefffffffffffffULL, 0x7ff8000000000000ULL, EDOM, _SW_INVALID },
        { 0xfff0000000000000ULL, 0x4000000000000000ULL, 0xfff8000000000000ULL, EDOM, _SW_INVALID },
        { 0x7ff0000000000000ULL, 0xfff0000000000000ULL, 0x7ff8000000000000ULL, EDOM, _SW_INVALID },
        { 0xfff8000000001234ULL, 0x7ff8000000005678ULL, 0x7ff8000000005678ULL, 0, 0 },
        { 0x7ff0000000000000ULL, 0xfff8000000005678ULL, 0xfff8000000005678ULL, 0, 0 },
        { 0x7ff0000000000001ULL, 0x4000000000000000ULL, 0x7ff0000000000001ULL, 0, 0 },
        { 0x4000000000000000ULL, 0xfff0000000000001ULL, 0xfff0000000000001ULL, 0, 0 },
    };
    HMODULE Ucrt = GetModuleHandleW(L"ucrtbase.dll");
    double (__cdecl *Fmod)(double, double) = (void *)GetProcAddress(Ucrt, "fmod");
    float (__cdecl *Fmodf)(float, float) = (void *)GetProcAddress(Ucrt, "fmodf");
    SYSTEM_INFO SystemInfo;
    unsigned int Index, Status;
    int Error;

    GetSystemInfo(&SystemInfo);
    if (SystemInfo.wProcessorArchitecture != PROCESSOR_ARCHITECTURE_AMD64)
        return;

    ok(Fmod != NULL, "fmod export unavailable\n");
    if (!Fmod)
        return;

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        union { uint64_t Bits; double Value; } Dividend = { Cases[Index].Dividend },
                                                Divisor = { Cases[Index].Divisor }, Result;

        errno = 0;
        _clearfp();
        Result.Value = Fmod(Dividend.Value, Divisor.Value);
        Error = errno;
        Status = _statusfp();
        ok(Result.Bits == Cases[Index].Expected, "fmod bits case %u returned %I64x, expected %I64x\n",
           Index, Result.Bits, Cases[Index].Expected);
        ok(Error == Cases[Index].Error, "fmod bits case %u set errno to %d, expected %d\n",
           Index, Error, Cases[Index].Error);
        ok(Status == Cases[Index].Status, "fmod bits case %u set status to %#x, expected %#x\n",
           Index, Status, Cases[Index].Status);
    }

    ok(Fmodf != NULL, "fmodf export unavailable\n");
    if (Fmodf)
    {
        union { uint32_t Bits; float Value; } Dividend = { 0x7f800000U },
                                             Divisor = { 0xffc05678U }, Result;

        errno = 0;
        _clearfp();
        Result.Value = Fmodf(Dividend.Value, Divisor.Value);
        Error = errno;
        Status = _statusfp();
        ok(Result.Bits == 0xffc00000U, "fmodf infinity and NaN returned %#x\n", Result.Bits);
        ok(Error == EDOM, "fmodf infinity and NaN set errno to %d\n", Error);
        ok(Status == _SW_INVALID, "fmodf infinity and NaN set status to %#x\n", Status);

        CheckFmodfMathError(Ucrt, Fmodf);
    }
    _clearfp();
}

START_TEST(fmod_special)
{
    static const struct
    {
        double Dividend, Divisor, Expected;
        int ExpectedErrno;
    } Cases[] =
    {
        { -4.0, 2.0, -0.0, -1 },
        { 4.0, -2.0, 0.0, -1 },
        { -3.0, INFINITY, -3.0, -1 },
        { 3.0, -INFINITY, 3.0, -1 },
        { INFINITY, 2.0, NAN, EDOM },
        { -INFINITY, 2.0, NAN, EDOM },
        { 1.0, 0.0, NAN, EDOM },
        { -1.0, -0.0, NAN, EDOM },
        { NAN, 1.0, NAN, -1 },
        { 1.0, NAN, NAN, -1 },
    };
    unsigned int Index;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        double Expected = Cases[Index].Expected;
        double Result;
        float ResultF;
        int Error, ErrorF;

        errno = -1;
        Result = fmod(Cases[Index].Dividend, Cases[Index].Divisor);
        Error = errno;
        errno = -1;
        ResultF = fmodf((float)Cases[Index].Dividend, (float)Cases[Index].Divisor);
        ErrorF = errno;

        ok(isnan(Expected) ? isnan(Result) : Result == Expected && !!signbit(Result) == !!signbit(Expected),
           "fmod case %u returned %.17g with sign %d\n", Index, Result, !!signbit(Result));
        ok(isnan(Expected) ? isnan(ResultF) : ResultF == (float)Expected && !!signbit(ResultF) == !!signbit(Expected),
           "fmodf case %u returned %.9g with sign %d\n", Index, ResultF, !!signbit(ResultF));
        ok(Error == Cases[Index].ExpectedErrno, "fmod case %u set errno to %d\n", Index, Error);
        ok(ErrorF == Cases[Index].ExpectedErrno, "fmodf case %u set errno to %d\n", Index, ErrorF);
    }

    CheckFmodBits();
}
