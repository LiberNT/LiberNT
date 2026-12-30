#define STANDALONE
#include <apitest.h>

extern void func_lineConfigDialogEdit(void);

const struct test winetest_testlist[] =
{
    { "lineConfigDialogEdit", func_lineConfigDialogEdit },
    { 0, 0 }
};
