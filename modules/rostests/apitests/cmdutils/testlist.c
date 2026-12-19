#define STANDALONE
#include <apitest.h>

extern void func_choice(void);
extern void func_forfiles(void);
extern void func_robocopy(void);
extern void func_setx(void);
extern void func_takeown(void);
extern void func_wmic(void);

const struct test winetest_testlist[] =
{
    { "choice", func_choice },
    { "forfiles", func_forfiles },
    { "robocopy", func_robocopy },
    { "setx", func_setx },
    { "takeown", func_takeown },
    { "wmic", func_wmic },
    { 0, 0 }
};
