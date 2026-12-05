#include <apitest.h>
#include <errno.h>
#include <math.h>

START_TEST(ldexp_status)
{
    static const struct
    {
        double Input, Expected;
        int Exponent, ExpectedErrno;
    } Cases[] =
    {
        { 1.0, 0x1p1023, 1023, -1 },
        { 1.0, INFINITY, 1024, ERANGE },
        { -1.0, -INFINITY, 1024, ERANGE },
        { -1.0, -0x1p-1074, -1074, -1 },
        { -1.0, -0.0, -1075, -1 },
        { -0.0, -0.0, 1024, -1 },
        { -INFINITY, -INFINITY, 1024, -1 },
    };
    unsigned int Index;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        double Result;
        int Error;

        errno = -1;
        Result = ldexp(Cases[Index].Input, Cases[Index].Exponent);
        Error = errno;

        ok(Result == Cases[Index].Expected && !!signbit(Result) == !!signbit(Cases[Index].Expected),
           "ldexp case %u returned %.17g with sign %d\n", Index, Result, !!signbit(Result));
        ok(Error == Cases[Index].ExpectedErrno, "ldexp case %u set errno to %d\n", Index, Error);
    }
}
