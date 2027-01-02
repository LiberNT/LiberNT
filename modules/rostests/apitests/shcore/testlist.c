
#define STANDALONE
#include <apitest.h>

extern void func_CopyScaleEvents(void);
extern void func_FeatureStaging(void);
extern void func_ForwardedOrdinals(void);
extern void func_IsOSDomainMember(void);

extern void func_RandomAccessStreams(void);
extern void func_RegistryHelpers(void);
extern void func_SiteServices(void);
extern void func_StreamWinRtContract(void);
extern void func_StringStreamsThreads(void);

extern void func_Win81ExportSurface(void);

const struct test winetest_testlist[] =
{
    { "CopyScaleEvents", func_CopyScaleEvents },
    { "FeatureStaging", func_FeatureStaging },
    { "ForwardedOrdinals", func_ForwardedOrdinals },
    { "IsOSDomainMember", func_IsOSDomainMember },
    { "RandomAccessStreams", func_RandomAccessStreams },
    { "RegistryHelpers", func_RegistryHelpers },
    { "SiteServices", func_SiteServices },
    { "StreamWinRtContract", func_StreamWinRtContract },
    { "StringStreamsThreads", func_StringStreamsThreads },
    { "Win81ExportSurface", func_Win81ExportSurface },
    { 0, 0 }
};
