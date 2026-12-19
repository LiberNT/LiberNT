#define STANDALONE
#include <apitest.h>

extern void func_badfile(void);
extern void func_consolefile(void);
extern void func_newconsole(void);
extern void func_toolconsole(void);

const struct test winetest_testlist[] =
{
    { "badfile", func_badfile },
    { "consolefile", func_consolefile },
    { "newconsole", func_newconsole },
    { "toolconsole", func_toolconsole },
    { 0, 0 }
};
