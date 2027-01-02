#include <apitest.h>
#include <math.h>
#include <errno.h>
#include <float.h>
#include <string.h>

static double double_from_bits(unsigned long long bits)
{
    double value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

static float float_from_bits(unsigned int bits)
{
    float value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

static unsigned long long bits_from_double(double value)
{
    unsigned long long bits;
    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

static unsigned int bits_from_float(float value)
{
    unsigned int bits;
    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

START_TEST(minmax)
{
    static const struct
    {
        double First, Second, Minimum, Maximum;
        float FirstF, SecondF, MinimumF, MaximumF;
    } Cases[] =
    {
        { 3.0, -2.0, -2.0, 3.0, 3.0f, -2.0f, -2.0f, 3.0f },
        { -3.0, -2.0, -3.0, -2.0, -3.0f, -2.0f, -3.0f, -2.0f },
        { INFINITY, -INFINITY, -INFINITY, INFINITY, INFINITY, -INFINITY, -INFINITY, INFINITY },
        { NAN, 2.0, 2.0, 2.0, NAN, 2.0f, 2.0f, 2.0f },
        { -0.0, NAN, -0.0, -0.0, -0.0f, NAN, -0.0f, -0.0f },
        { 0x1p-1074, 0.0, 0.0, 0x1p-1074, 0x1p-149f, 0.0f, 0.0f, 0x1p-149f },
        { -0x1p-1074, -0.0, -0x1p-1074, -0.0, -0x1p-149f, -0.0f, -0x1p-149f, -0.0f },
    };
    unsigned int Index;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        double Minimum = fmin(Cases[Index].First, Cases[Index].Second);
        double Maximum = fmax(Cases[Index].First, Cases[Index].Second);
        float MinimumF = fminf(Cases[Index].FirstF, Cases[Index].SecondF);
        float MaximumF = fmaxf(Cases[Index].FirstF, Cases[Index].SecondF);
        long double MinimumL = fminl(Cases[Index].First, Cases[Index].Second);
        long double MaximumL = fmaxl(Cases[Index].First, Cases[Index].Second);

        ok(Minimum == Cases[Index].Minimum && !!signbit(Minimum) == !!signbit(Cases[Index].Minimum),
           "fmin case %u returned %.17g, expected %.17g with the same sign\n", Index, Minimum, Cases[Index].Minimum);
        ok(Maximum == Cases[Index].Maximum && !!signbit(Maximum) == !!signbit(Cases[Index].Maximum),
           "fmax case %u returned %.17g, expected %.17g with the same sign\n", Index, Maximum, Cases[Index].Maximum);
        ok(MinimumF == Cases[Index].MinimumF && !!signbit(MinimumF) == !!signbit(Cases[Index].MinimumF),
           "fminf case %u returned %.9g, expected %.9g with the same sign\n", Index, MinimumF, Cases[Index].MinimumF);
        ok(MaximumF == Cases[Index].MaximumF && !!signbit(MaximumF) == !!signbit(Cases[Index].MaximumF),
           "fmaxf case %u returned %.9g, expected %.9g with the same sign\n", Index, MaximumF, Cases[Index].MaximumF);
        ok(MinimumL == Cases[Index].Minimum && !!signbit(MinimumL) == !!signbit(Cases[Index].Minimum),
           "fminl case %u returned %.17g, expected %.17g with the same sign\n", Index, (double)MinimumL, Cases[Index].Minimum);
        ok(MaximumL == Cases[Index].Maximum && !!signbit(MaximumL) == !!signbit(Cases[Index].Maximum),
           "fmaxl case %u returned %.17g, expected %.17g with the same sign\n", Index, (double)MaximumL, Cases[Index].Maximum);
    }

    ok(isnan(fmin(NAN, NAN)), "fmin did not return NaN for two NaN operands\n");
    ok(isnan(fmax(NAN, NAN)), "fmax did not return NaN for two NaN operands\n");
    ok(isnan(fminf(NAN, NAN)), "fminf did not return NaN for two NaN operands\n");
    ok(isnan(fmaxf(NAN, NAN)), "fmaxf did not return NaN for two NaN operands\n");
    ok(isnan(fminl(NAN, NAN)), "fminl did not return NaN for two NaN operands\n");
    ok(isnan(fmaxl(NAN, NAN)), "fmaxl did not return NaN for two NaN operands\n");

    {
        static const struct
        {
            const char *Name;
            unsigned long long X, Y, Expected;
            int UseMax;
        } BitCases[] =
        {
            { "fmin-negzero-poszero", 0x8000000000000000ULL, 0x0000000000000000ULL, 0x8000000000000000ULL, 0 },
            { "fmin-poszero-negzero", 0x0000000000000000ULL, 0x8000000000000000ULL, 0x8000000000000000ULL, 0 },
            { "fmax-poszero-negzero", 0x0000000000000000ULL, 0x8000000000000000ULL, 0x0000000000000000ULL, 1 },
            { "fmax-negzero-poszero", 0x8000000000000000ULL, 0x0000000000000000ULL, 0x0000000000000000ULL, 1 },
        };
        static const struct
        {
            const char *Name;
            unsigned int X, Y, Expected;
            int UseMax;
        } BitCasesF[] =
        {
            { "fminf-negzero-poszero", 0x80000000U, 0x00000000U, 0x80000000U, 0 },
            { "fminf-poszero-negzero", 0x00000000U, 0x80000000U, 0x80000000U, 0 },
            { "fmaxf-poszero-negzero", 0x00000000U, 0x80000000U, 0x00000000U, 1 },
            { "fmaxf-negzero-poszero", 0x80000000U, 0x00000000U, 0x00000000U, 1 },
        };

        for (Index = 0; Index < ARRAYSIZE(BitCases); Index++)
        {
            double X = double_from_bits(BitCases[Index].X);
            double Y = double_from_bits(BitCases[Index].Y);
            double Result;
            long double ResultL;
            unsigned int Status;

            errno = 0;
            _clearfp();
            Result = BitCases[Index].UseMax ? fmax(X, Y) : fmin(X, Y);
            Status = _statusfp();
            ok(bits_from_double(Result) == BitCases[Index].Expected,
               "%s bits=%I64x expected=%I64x\n", BitCases[Index].Name,
               bits_from_double(Result), BitCases[Index].Expected);
            ok(errno == 0, "%s errno=%d\n", BitCases[Index].Name, errno);
            ok(Status == 0, "%s status=%x\n", BitCases[Index].Name, Status);

            errno = 0;
            _clearfp();
            ResultL = BitCases[Index].UseMax ? fmaxl(X, Y) : fminl(X, Y);
            Status = _statusfp();
            ok(bits_from_double((double)ResultL) == BitCases[Index].Expected,
               "%sl bits=%I64x expected=%I64x\n", BitCases[Index].Name,
               bits_from_double((double)ResultL), BitCases[Index].Expected);
            ok(errno == 0, "%sl errno=%d\n", BitCases[Index].Name, errno);
            ok(Status == 0, "%sl status=%x\n", BitCases[Index].Name, Status);
        }

        for (Index = 0; Index < ARRAYSIZE(BitCasesF); Index++)
        {
            float X = float_from_bits(BitCasesF[Index].X);
            float Y = float_from_bits(BitCasesF[Index].Y);
            float Result;
            unsigned int Status;

            errno = 0;
            _clearfp();
            Result = BitCasesF[Index].UseMax ? fmaxf(X, Y) : fminf(X, Y);
            Status = _statusfp();
            ok(bits_from_float(Result) == BitCasesF[Index].Expected,
               "%s bits=%x expected=%x\n", BitCasesF[Index].Name,
               bits_from_float(Result), BitCasesF[Index].Expected);
            ok(errno == 0, "%s errno=%d\n", BitCasesF[Index].Name, errno);
            ok(Status == 0, "%s status=%x\n", BitCasesF[Index].Name, Status);
        }
    }
}
