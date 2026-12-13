#include <apitest.h>
#include <math.h>

typedef float (__cdecl *PMODFF)(float, float *);

START_TEST(modff_split)
{
    static const struct
    {
        float Input, Integer, Fraction;
    } Cases[] =
    {
        { -3.0f, -3.0f, -0.0f },
        { -1.0f, -1.0f, -0.0f },
        { -0.0f, -0.0f, -0.0f },
        { 1.0f, 1.0f, 0.0f },
        { -3.5f, -3.0f, -0.5f },
        { 3.5f, 3.0f, 0.5f },
        { -0x1p23f, -0x1p23f, -0.0f },
        { 0x1p23f, 0x1p23f, 0.0f },
        { -INFINITY, -INFINITY, -0.0f },
        { INFINITY, INFINITY, 0.0f },
        { -0x1p-149f, -0.0f, -0x1p-149f },
        { 0x1p-149f, 0.0f, 0x1p-149f },
    };
    HMODULE Module = GetModuleHandleW(L"ucrtbase.dll");
    PMODFF Split;
    unsigned int Index;
    float Integer, Fraction;

    ok(Module != NULL, "ucrtbase.dll is not loaded\n");
    if (!Module)
        return;

    Split = (PMODFF)(PVOID)GetProcAddress(Module, "modff");
    if (!Split)
    {
        win_skip("The target CRT does not export modff\n");
        return;
    }

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        Integer = 42.0f;
        Fraction = Split(Cases[Index].Input, &Integer);
        ok(Integer == Cases[Index].Integer && !!signbit(Integer) == !!signbit(Cases[Index].Integer),
           "modff case %u stored %.9g with sign %d\n", Index, Integer, !!signbit(Integer));
        ok(Fraction == Cases[Index].Fraction && !!signbit(Fraction) == !!signbit(Cases[Index].Fraction),
           "modff case %u returned %.9g with sign %d\n", Index, Fraction, !!signbit(Fraction));
    }

    Integer = 42.0f;
    Fraction = Split(NAN, &Integer);
    ok(isnan(Integer), "modff did not store NaN for a NaN input\n");
    ok(isnan(Fraction), "modff did not return NaN for a NaN input\n");
}
