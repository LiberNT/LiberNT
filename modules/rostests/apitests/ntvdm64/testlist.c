/*
 * PROJECT:     LiberNT API Tests (modules/rostests/apitests/ntvdm64)
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 */

#define STANDALONE
#include <wine/test.h>

extern void func_wow16_msgthunk(void);
extern void func_x86jit_multiarch(void);

const struct test winetest_testlist[] =
{
    { "wow16_msgthunk",     func_wow16_msgthunk },
    { "x86jit_multiarch",   func_x86jit_multiarch },
    { 0, 0 }
};
