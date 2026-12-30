#define STANDALONE
#include <apitest.h>

extern void func_LinePattern(void);
extern void func_createwindow(void);

const struct test winetest_testlist[] =
{
    { "LinePattern", func_LinePattern },
    { "createwindow", func_createwindow },

    { 0, 0 }
};
