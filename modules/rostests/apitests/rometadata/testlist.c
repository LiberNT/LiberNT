#define STANDALONE
#include <apitest.h>

extern void func_ColumnTokens(void);
extern void func_DamagedFiles(void);
extern void func_FindNames(void);
extern void func_NameEncoding(void);
extern void func_TableSizes(void);

const struct test winetest_testlist[] =
{
    { "ColumnTokens", func_ColumnTokens },
    { "DamagedFiles", func_DamagedFiles },
    { "FindNames", func_FindNames },
    { "NameEncoding", func_NameEncoding },
    { "TableSizes", func_TableSizes },
    { 0, 0 }
};
