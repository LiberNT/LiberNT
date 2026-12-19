#define STANDALONE
#include <apitest.h>

extern void func_chkdsk(void);
extern void func_choice(void);
extern void func_forfiles(void);
extern void func_format(void);
extern void func_robocopy(void);
extern void func_setx(void);
extern void func_takeown(void);

const struct test winetest_testlist[] =
{
    { "chkdsk", func_chkdsk },
    { "choice", func_choice },
    { "forfiles", func_forfiles },
    { "format", func_format },
    { "robocopy", func_robocopy },
    { "setx", func_setx },
    { "takeown", func_takeown },
    { 0, 0 }
};
