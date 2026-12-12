#define STANDALONE
#include <apitest.h>

extern void func_LinePattern(void);
extern void func_createwindow(void);

extern void func_fallback_gate(void);

const struct test winetest_testlist[] =
{
    { "LinePattern", func_LinePattern },
    { "createwindow", func_createwindow },

    { "fallback_gate", func_fallback_gate },
    { 0, 0 }
};
