#define STANDALONE
#include <apitest.h>

extern void func_LinePattern(void);
extern void func_createwindow(void);
extern void func_present_interval(void);
extern void func_translation(void);

const struct test winetest_testlist[] =
{
    { "LinePattern", func_LinePattern },
    { "createwindow", func_createwindow },
    { "present_interval", func_present_interval },
    { "translation", func_translation },

    { 0, 0 }
};
