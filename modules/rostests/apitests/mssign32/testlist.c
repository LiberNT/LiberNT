#define STANDALONE
#include <apitest.h>

extern void func_SignerSign(void);
extern void func_SubjectProvider(void);

const struct test winetest_testlist[] =
{
    { "SignerSign", func_SignerSign },
    { "SubjectProvider", func_SubjectProvider },
    { 0, 0 }
};
