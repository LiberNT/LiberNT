#define STANDALONE
#include <apitest.h>

extern void func_choice(void);
extern void func_forfiles(void);
extern void func_setx(void);
extern void func_takeown(void);

const struct test winetest_testlist[] =
{
    { "choice", func_choice },
    { "forfiles", func_forfiles },
    { "setx", func_setx },
    { "takeown", func_takeown },
    { 0, 0 }
};
