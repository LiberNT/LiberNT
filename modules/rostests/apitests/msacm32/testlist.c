#define STANDALONE
#include <apitest.h>

extern void func_DriverLoad(void);
extern void func_G711Formats(void);
extern void func_ImaAdpcm(void);
extern void func_Mp3Size(void);
extern void func_MsAdpcm(void);
extern void func_MsAdpcmBadBlock(void);
extern void func_PcmFormats(void);

const struct test winetest_testlist[] =
{
    { "DriverLoad", func_DriverLoad },
    { "G711Formats", func_G711Formats },
    { "ImaAdpcm", func_ImaAdpcm },
    { "Mp3Size", func_Mp3Size },
    { "MsAdpcm", func_MsAdpcm },
    { "MsAdpcmBadBlock", func_MsAdpcmBadBlock },
    { "PcmFormats", func_PcmFormats },
    { 0, 0 }
};
