#define STANDALONE
#include <apitest.h>

extern void func_AnsiDriver(void);
extern void func_AnsiNames(void);
extern void func_ConnectString(void);
extern void func_PassedText(void);
extern void func_WideDriver(void);

const struct test winetest_testlist[] =
{
    { "AnsiDriver", func_AnsiDriver },
    { "AnsiNames", func_AnsiNames },
    { "ConnectString", func_ConnectString },
    { "PassedText", func_PassedText },
    { "WideDriver", func_WideDriver },
    { 0, 0 }
};
