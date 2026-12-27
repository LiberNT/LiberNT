#define STANDALONE
#include <apitest.h>

extern void func_AacEncoder(void);
extern void func_DxgiSurfaceLength(void);
extern void func_MediaBufferWrapper(void);

const struct test winetest_testlist[] =
{
    { "AacEncoder", func_AacEncoder },
    { "DxgiSurfaceLength", func_DxgiSurfaceLength },
    { "MediaBufferWrapper", func_MediaBufferWrapper },
    { 0, 0 }
};
