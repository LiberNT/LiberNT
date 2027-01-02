#define STANDALONE
#include <apitest.h>

extern void func_StringSidEnd(void);
extern void func_TransientObject(void);

const struct test winetest_testlist[] =
{
    { "StringSidEnd", func_StringSidEnd },
    { "TransientObject", func_TransientObject },
    { 0, 0 }
};
