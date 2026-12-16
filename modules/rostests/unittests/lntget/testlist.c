#define STANDALONE
#include <apitest.h>

extern void func_OperationQueue(void);
extern void func_ScrollClip(void);

const struct test winetest_testlist[] =
{
    { "OperationQueue", func_OperationQueue },
    { "ScrollClip", func_ScrollClip },
    { 0, 0 }
};
