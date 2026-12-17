#define STANDALONE
#include <apitest.h>

extern void func_disabled(void);
extern void func_reports(void);
extern void func_syntax(void);

const struct test winetest_testlist[] =
{
    { "disabled", func_disabled },
    { "reports", func_reports },
    { "syntax", func_syntax },
    { 0, 0 }
};
