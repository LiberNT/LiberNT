#define STANDALONE
#include <apitest.h>

extern void func_choice(void);
extern void func_forfiles(void);
extern void func_reg(void);
extern void func_robocopy(void);
extern void func_setx(void);
extern void func_sort(void);
extern void func_takeown(void);
extern void func_tzutil(void);
extern void func_wmic(void);

const struct test winetest_testlist[] =
{
    { "choice", func_choice },
    { "forfiles", func_forfiles },
    { "reg", func_reg },
    { "robocopy", func_robocopy },
    { "setx", func_setx },
    { "sort", func_sort },
    { "takeown", func_takeown },
    { "tzutil", func_tzutil },
    { "wmic", func_wmic },
    { 0, 0 }
};
