#define STANDALONE
#include <apitest.h>

extern void func_LyricsTrack(void);
extern void func_WaveFile(void);

const struct test winetest_testlist[] =
{
    { "LyricsTrack", func_LyricsTrack },
    { "WaveFile", func_WaveFile },
    { 0, 0 }
};
