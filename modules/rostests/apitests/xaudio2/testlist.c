#define STANDALONE
#include <apitest.h>

extern void func_CreateVoice(void);

const struct test winetest_testlist[] =
{
    { "CreateVoice", func_CreateVoice },
    { 0, 0 }
};
