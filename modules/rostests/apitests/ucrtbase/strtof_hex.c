#include <apitest.h>
#include <errno.h>
#include <float.h>
#include <math.h>
#include <stdlib.h>

START_TEST(strtof_hex)
{
    static const struct
    {
        const char *Text;
        unsigned int Length;
        float Expected;
    } Cases[] =
    {
        { "0x1.8p+2!", 8, 6.0f },
        { "-0x0p+0x", 7, -0.0f },
        { "  +0x1p-149x", 11, 0x1p-149f },
        { "0x1.000001p+0,", 13, 1.0f },
        { "0X1.FFFFFEP+127/", 15, FLT_MAX },
        { "0x1.8p+!", 5, 1.5f },
        { "-0x1p-?", 4, -1.0f },
        { "+0X.8P/", 5, 0.5f },
        { "-0x0P+?", 4, -0.0f },
    };
    static const char Overflow[] = "0x1p128!";
    unsigned int Index;
    char *End;
    float Result;
    int Error;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        Result = strtof(Cases[Index].Text, &End);
        ok(Result == Cases[Index].Expected && !!signbit(Result) == !!signbit(Cases[Index].Expected),
           "strtof case %u returned %.9g with sign %d\n", Index, Result, !!signbit(Result));
        ok_ptr(End, Cases[Index].Text + Cases[Index].Length);
    }

    errno = 0;
    Result = strtof(Overflow, &End);
    Error = errno;
    ok(Result == INFINITY, "strtof on overflow returned %.9g\n", Result);
    ok_ptr(End, Overflow + sizeof(Overflow) - 2);
    ok_int(Error, ERANGE);
}
