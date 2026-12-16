#define STANDALONE
#include <apitest.h>

extern void func_OperationQueue(void);

const struct test winetest_testlist[] =
{
    { "OperationQueue", func_OperationQueue },
    { 0, 0 }
};
