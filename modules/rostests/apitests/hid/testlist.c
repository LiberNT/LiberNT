#define STANDALONE
#include <apitest.h>

extern void func_ReportFields(void);

const struct test winetest_testlist[] =
{
    { "ReportFields", func_ReportFields },
    { 0, 0 }
};
