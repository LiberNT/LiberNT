#include <apitest.h>
#include <errno.h>
#include <math.h>
#include <string.h>

static double
FromBits(unsigned long long Bits)
{
    double Value;

    memcpy(&Value, &Bits, sizeof(Value));
    return Value;
}

static unsigned long long
ToBits(double Value)
{
    unsigned long long Bits;

    memcpy(&Bits, &Value, sizeof(Bits));
    return Bits;
}

START_TEST(frexp)
{
    static const struct
    {
        const char *Name;
        unsigned long long Input;
        unsigned long long Expected;
        int Exponent;
        int Error;
    } Cases[] = {
        { "+zero", 0x0000000000000000ULL, 0x0000000000000000ULL, 0, 0 },
        { "-zero", 0x8000000000000000ULL, 0x0000000000000000ULL, 0, 0 },
        { "-eight", 0xC020000000000000ULL, 0xBFE0000000000000ULL, 4, 0 },
        { "smallest subnormal", 0x0000000000000001ULL, 0x3FE0000000000000ULL, -1073, 0 },
        { "+infinity", 0x7FF0000000000000ULL, 0xFFF8000000000000ULL, -1, EDOM },
        { "-infinity", 0xFFF0000000000000ULL, 0xFFF8000000000000ULL, -1, EDOM },
        { "quiet NaN", 0x7FF8000000000042ULL, 0x7FF8000000000042ULL, -1, EDOM },
    };
    unsigned int Index;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        volatile double Input = FromBits(Cases[Index].Input);
        int Exponent = 0x5A5A;
        unsigned long long Result;
        int Error;

        errno = 0;
        Result = ToBits(frexp(Input, &Exponent));
        Error = errno;

        ok(Result == Cases[Index].Expected,
           "frexp(%s) returned 0x%I64x, expected 0x%I64x\n",
           Cases[Index].Name, Result, Cases[Index].Expected);
        ok(Exponent == Cases[Index].Exponent, "frexp(%s) exponent %d, expected %d\n",
           Cases[Index].Name, Exponent, Cases[Index].Exponent);
        ok(Error == Cases[Index].Error, "frexp(%s) errno %d, expected %d\n",
           Cases[Index].Name, Error, Cases[Index].Error);
    }
}
