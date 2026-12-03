#define STANDALONE
#include <apitest.h>

extern void func_TransientObject(void);

const struct test winetest_testlist[] =
{
    { "TransientObject", func_TransientObject },
    { 0, 0 }
};
