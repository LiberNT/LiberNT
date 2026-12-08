#define STANDALONE
#include <apitest.h>

extern void func_DesktopIcon(void);
extern void func_Registration(void);

const struct test winetest_testlist[] =
{
    { "DesktopIcon", func_DesktopIcon },
    { "Registration", func_Registration },

    { 0, 0 }
};
