#define STANDALONE
#include <apitest.h>

extern void func_EditVerbs(void);
extern void func_SddlOutput(void);

const struct test winetest_testlist[] =
{
    { "EditVerbs", func_EditVerbs },
    { "SddlOutput", func_SddlOutput },
    { 0, 0 }
};
