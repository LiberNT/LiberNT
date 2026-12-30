#define STANDALONE
#include <apitest.h>

extern void func_EditVerbs(void);
extern void func_Output(void);

const struct test winetest_testlist[] =
{
    { "EditVerbs", func_EditVerbs },
    { "Output", func_Output },
    { 0, 0 }
};
