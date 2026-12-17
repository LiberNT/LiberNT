#define STANDALONE
#include <apitest.h>

extern void func_OperationQueue(void);
extern void func_RowButtons(void);

const struct test winetest_testlist[] =
{
    { "OperationQueue", func_OperationQueue },
    { "RowButtons", func_RowButtons },
    { 0, 0 }
};
