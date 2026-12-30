#include <apitest.h>
#include <winternl.h>
#include <ntstatus.h>
#include <errno.h>
#include <fenv.h>
#include <math.h>

static void PrepareCall(void)
{
    int ClearStatus = feclearexcept(FE_ALL_EXCEPT);

    ok(ClearStatus == 0, "feclearexcept returned %d\n", ClearStatus);
    errno = 0;
}

static void CheckResult(const char *Name, unsigned int Index, double Remainder, double Expected,
                        int Quotient, int ExpectedQuotient, int Error, int ExpectedError,
                        int Flags, int ExpectedFlags)
{
    if (isnan(Expected))
        ok(isnan(Remainder), "%s case %u returned %.17g, expected NaN\n", Name, Index, Remainder);
    else
        ok(Remainder == Expected && !!signbit(Remainder) == !!signbit(Expected),
           "%s case %u returned %.17g, expected %.17g with the same sign\n", Name, Index, Remainder, Expected);
    ok(Quotient == ExpectedQuotient, "%s case %u stored %d, expected %d\n", Name, Index, Quotient, ExpectedQuotient);
    ok(Error == ExpectedError, "%s case %u set errno to %d, expected %d\n", Name, Index, Error, ExpectedError);
    ok(Flags == ExpectedFlags, "%s case %u set flags to %#x, expected %#x\n", Name, Index, Flags, ExpectedFlags);
}

START_TEST(remquo)
{
    static const struct
    {
        double Numerator, Denominator, Remainder;
        float NumeratorF, DenominatorF, RemainderF;
        int Quotient, Error, Flags;
    } Cases[] =
    {
        { 7.0, 2.0, -1.0, 7.0f, 2.0f, -1.0f, 4, 0, 0 },
        { 5.0, 2.0, 1.0, 5.0f, 2.0f, 1.0f, 2, 0, 0 },
        { -7.0, 2.0, 1.0, -7.0f, 2.0f, 1.0f, -4, 0, 0 },
        { 7.0, -2.0, -1.0, 7.0f, -2.0f, -1.0f, -4, 0, 0 },
        { -4.0, 2.0, -0.0, -4.0f, 2.0f, -0.0f, -2, 0, 0 },
        { -0.0, 2.0, -0.0, -0.0f, 2.0f, -0.0f, 0, 0, 0 },
        { -1.0, INFINITY, -1.0, -1.0f, INFINITY, -1.0f, 0, 0, 0 },
        { 1.0, 0.0, NAN, 1.0f, 0.0f, NAN, 0, EDOM, FE_INVALID },
        { INFINITY, 1.0, NAN, INFINITY, 1.0f, NAN, 0, EDOM, FE_INVALID },
        { NAN, 1.0, NAN, NAN, 1.0f, NAN, 0, 0, 0 },
        { 1.0, NAN, NAN, 1.0f, NAN, NAN, 0, 0, 0 },
        { 0x1p31, 1.0, 0.0, 0x1p31f, 1.0f, 0.0f, 0, 0, 0 },
        { 0x1p31 + 512.0, 1.0, 0.0, 0x1p31f + 512.0f, 1.0f, 0.0f, 512, 0, 0 },
        { 0x1p34, 3.0, 1.0, 0x1p34f, 3.0f, 1.0f, 1431655765, 0, 0 },
        { -0x1p34, 3.0, -1.0, -0x1p34f, 3.0f, -1.0f, -1431655765, 0, 0 },
        { 0x1p70, 3.0, 1.0, 0x1p70f, 3.0f, 1.0f, 1431655765, 0, 0 },
        { 0x1p-100, 0x1p-130, 0.0, 0x1p-100f, 0x1p-130f, 0.0f, 1073741824, 0, 0 },
        { 0x1p-1074, 0x1p-1073, 0x1p-1074, 0x1p-149f, 0x1p-148f, 0x1p-149f, 0, 0, 0 },
        { -0x1p-1074, 0x1p-1074, -0.0, -0x1p-149f, 0x1p-149f, -0.0f, -1, 0, 0 },
        { 0x1p1023, 1.0, 0.0, 0x1p127f, 1.0f, 0.0f, 0, 0, 0 },
    };
    unsigned int Index;
    int SavedErrno = errno;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        StartSeh()
        {
            int Quotient = 0x5a5a;
            int Error, Flags;
            double Remainder;

            PrepareCall();
            Remainder = remquo(Cases[Index].Numerator, Cases[Index].Denominator, &Quotient);
            Error = errno;
            Flags = fetestexcept(FE_ALL_EXCEPT);
            CheckResult("remquo", Index, Remainder, Cases[Index].Remainder, Quotient,
                        Cases[Index].Quotient, Error, Cases[Index].Error, Flags, Cases[Index].Flags);
        }
        EndSeh(STATUS_SUCCESS);

        StartSeh()
        {
            int Quotient = 0x5a5a;
            int Error, Flags;
            float Remainder;

            PrepareCall();
            Remainder = remquof(Cases[Index].NumeratorF, Cases[Index].DenominatorF, &Quotient);
            Error = errno;
            Flags = fetestexcept(FE_ALL_EXCEPT);
            CheckResult("remquof", Index, Remainder, Cases[Index].RemainderF, Quotient,
                        Cases[Index].Quotient, Error, Cases[Index].Error, Flags, Cases[Index].Flags);
        }
        EndSeh(STATUS_SUCCESS);
    }

    errno = SavedErrno;
}
