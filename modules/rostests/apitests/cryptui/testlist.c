#define STANDALONE
#include <apitest.h>

extern void func_DigitalSign(void);

const struct test winetest_testlist[] =
{
    { "DigitalSign", func_DigitalSign },
    { 0, 0 }
};
