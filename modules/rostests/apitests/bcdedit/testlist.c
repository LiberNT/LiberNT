#define STANDALONE
#include <apitest.h>

extern void func_bcdedit(void);
extern void func_bcdedit_switches(void);

const struct test winetest_testlist[] =
{
    { "bcdedit", func_bcdedit },
    { "bcdedit_switches", func_bcdedit_switches },
    { 0, 0 }
};
