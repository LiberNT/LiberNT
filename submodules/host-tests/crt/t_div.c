/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify CRT div() and ldiv() preserve remainder sign and quot*denom+rem==num
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>

#define CDECL
#define div  crt_test_div
#define ldiv crt_test_ldiv
#include "div.c"
#include "ldiv.c"
#undef div
#undef ldiv

static int Checks;
static int Failures;

#define CHECK(cond) \
    do { ++Checks; if (!(cond)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++Failures; } } while (0)

int main(void)
{
    static const struct {
        int num, denom, quot, rem;
    } cases[] = {
        {  3841, -105,  -36,  61 },
        {     7,   -3,   -2,   1 },
        {     1, INT_MIN, 0,   1 },
        {  3841,  105,   36,  61 },
        {     7,    3,    2,   1 },
        { -3841,  105,  -36, -61 },
        {    -7,    3,   -2,  -1 },
        { -3841, -105,   36, -61 },
        {    -7,   -3,    2,  -1 },
        {    42,   -7,   -6,   0 },
        {   -42,    7,   -6,   0 },
        {     0,   -7,    0,   0 },
    };

    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
    {
        div_t d = crt_test_div(cases[i].num, cases[i].denom);
        CHECK(d.quot == cases[i].quot);
        CHECK(d.rem == cases[i].rem);
        CHECK((long long)d.quot * cases[i].denom + d.rem == (long long)cases[i].num);

        ldiv_t ld = crt_test_ldiv((long)cases[i].num, (long)cases[i].denom);
        CHECK(ld.quot == (long)cases[i].quot);
        CHECK(ld.rem == (long)cases[i].rem);
        CHECK((long long)ld.quot * cases[i].denom + ld.rem == (long long)cases[i].num);
    }

    printf("crt.div: %d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
