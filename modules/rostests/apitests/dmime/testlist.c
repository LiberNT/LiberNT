#define STANDALONE
#include <apitest.h>

extern void func_LyricsTrack(void);

const struct test winetest_testlist[] =
{
    { "LyricsTrack", func_LyricsTrack },
    { 0, 0 }
};
