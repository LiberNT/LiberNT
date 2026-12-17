#define STANDALONE
#include <apitest.h>

extern void func_KsCreate2(void);
extern void func_SizedList(void);
extern void func_SysAudioPin(void);
extern void func_WaveRTPin(void);

const struct test winetest_testlist[] =
{
    { "KsCreate2", func_KsCreate2 },
    { "SizedList", func_SizedList },
    { "SysAudioPin", func_SysAudioPin },
    { "WaveRTPin", func_WaveRTPin },

    { 0, 0 }
};
