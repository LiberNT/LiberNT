#define STANDALONE
#include <apitest.h>

extern void func_MediaBufferWrapper(void);

const struct test winetest_testlist[] =
{
    { "MediaBufferWrapper", func_MediaBufferWrapper },
    { 0, 0 }
};
