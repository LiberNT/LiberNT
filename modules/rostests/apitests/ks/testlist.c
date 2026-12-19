#define STANDALONE
#include <apitest.h>

extern void func_JackInfo(void);
extern void func_KsCreate2(void);
extern void func_SizedList(void);
extern void func_SoftwareBus(void);
extern void func_StreamingDevice(void);
extern void func_VolumeNodes(void);
extern void func_WaveRTPin(void);

const struct test winetest_testlist[] =
{
    { "JackInfo", func_JackInfo },
    { "KsCreate2", func_KsCreate2 },
    { "SizedList", func_SizedList },
    { "SoftwareBus", func_SoftwareBus },
    { "StreamingDevice", func_StreamingDevice },
    { "VolumeNodes", func_VolumeNodes },
    { "WaveRTPin", func_WaveRTPin },

    { 0, 0 }
};
