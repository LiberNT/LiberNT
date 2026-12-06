#include <apitest.h>
#include <winternl.h>
#include <ntstatus.h>
#include <errno.h>
#include <fenv.h>
#include <float.h>
#include <math.h>

static void PrepareExponent(void)
{
    int ClearStatus = feclearexcept(FE_ALL_EXCEPT);

    ok(ClearStatus == 0, "feclearexcept returned %d\n", ClearStatus);
    errno = ERANGE;
}

static void CheckExponent(const char *Name, unsigned int Index, int Result, int Expected)
{
    int Error = errno;
    int Exceptions = fetestexcept(FE_ALL_EXCEPT);

    ok(Result == Expected, "%s case %u returned %d, expected %d\n", Name, Index, Result, Expected);
    ok(Error == ERANGE, "%s case %u changed errno to %d\n", Name, Index, Error);
    ok(Exceptions == 0, "%s case %u set floating exception flags 0x%x\n", Name, Index, Exceptions);
}

START_TEST(ilogb)
{
    static const struct
    {
        double Input;
        int Expected;
        float InputF;
        int ExpectedF;
    } Cases[] =
    {
        { 1.0, 0, 1.0f, 0 },
        { -8.0, 3, -8.0f, 3 },
        { 0x1.fp-100, -100, 0x1.fp-100f, -100 },
        { 0x1p-1074, -1074, 0x1p-149f, -149 },
        { DBL_MAX, 1023, FLT_MAX, 127 },
        { 0.0, FP_ILOGB0, 0.0f, FP_ILOGB0 },
        { -0.0, FP_ILOGB0, -0.0f, FP_ILOGB0 },
        { INFINITY, FP_ILOGBNAN, INFINITY, FP_ILOGBNAN },
        { -INFINITY, FP_ILOGBNAN, -INFINITY, FP_ILOGBNAN },
        { NAN, FP_ILOGBNAN, NAN, FP_ILOGBNAN },
    };
    unsigned int Index;
    int SavedErrno = errno;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        StartSeh()
        {
            PrepareExponent();
            CheckExponent("ilogb", Index, ilogb(Cases[Index].Input), Cases[Index].Expected);
        }
        EndSeh(STATUS_SUCCESS);

        StartSeh()
        {
            PrepareExponent();
            CheckExponent("ilogbf", Index, ilogbf(Cases[Index].InputF), Cases[Index].ExpectedF);
        }
        EndSeh(STATUS_SUCCESS);

        StartSeh()
        {
            PrepareExponent();
            CheckExponent("ilogbl", Index, ilogbl(Cases[Index].Input), Cases[Index].Expected);
        }
        EndSeh(STATUS_SUCCESS);
    }

    errno = SavedErrno;
}
