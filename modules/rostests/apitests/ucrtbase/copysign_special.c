#include <apitest.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

START_TEST(copysign_special)
{
    static const struct
    {
        uint64_t Magnitude, Sign, Expected;
        uint32_t MagnitudeF, SignF, ExpectedF;
    } Cases[] =
    {
        { 0x8000000000000000ULL, 0x3ff0000000000000ULL, 0x0000000000000000ULL,
          0x80000000, 0x3f800000, 0x00000000 },
        { 0x0000000000000000ULL, 0xbff0000000000000ULL, 0x8000000000000000ULL,
          0x00000000, 0xbf800000, 0x80000000 },
        { 0x0000000000000001ULL, 0x8000000000000000ULL, 0x8000000000000001ULL,
          0x00000001, 0x80000000, 0x80000001 },
        { 0xfff0000000000000ULL, 0x0000000000000000ULL, 0x7ff0000000000000ULL,
          0xff800000, 0x00000000, 0x7f800000 },
        { 0x7ff8000000001234ULL, 0xbff0000000000000ULL, 0xfff8000000001234ULL,
          0x7fc01234, 0xbf800000, 0xffc01234 },
        { 0x3ff8000000000000ULL, 0xfff8000000004321ULL, 0xbff8000000000000ULL,
          0x3fc00000, 0xffc04321, 0xbfc00000 },
    };
    unsigned int Index;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        double Magnitude, Sign, Result;
        float MagnitudeF, SignF, ResultF;
        uint64_t ResultBits;
        uint32_t ResultBitsF;

        memcpy(&Magnitude, &Cases[Index].Magnitude, sizeof(Magnitude));
        memcpy(&Sign, &Cases[Index].Sign, sizeof(Sign));
        memcpy(&MagnitudeF, &Cases[Index].MagnitudeF, sizeof(MagnitudeF));
        memcpy(&SignF, &Cases[Index].SignF, sizeof(SignF));
        Result = copysign(Magnitude, Sign);
        ResultF = copysignf(MagnitudeF, SignF);
        memcpy(&ResultBits, &Result, sizeof(ResultBits));
        memcpy(&ResultBitsF, &ResultF, sizeof(ResultBitsF));

        ok(ResultBits == Cases[Index].Expected, "copysign case %u returned bits 0x%I64x, expected 0x%I64x\n",
           Index, (unsigned long long)ResultBits, (unsigned long long)Cases[Index].Expected);
        ok(ResultBitsF == Cases[Index].ExpectedF, "copysignf case %u returned bits 0x%x, expected 0x%x\n",
           Index, (unsigned int)ResultBitsF, (unsigned int)Cases[Index].ExpectedF);
    }
}
