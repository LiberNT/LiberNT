#define STANDALONE
#include <apitest.h>

extern void func_DiskImageWmi(void);
extern void func_IsoMount(void);
extern void func_IsoScsi(void);
extern void func_NtfsDamagedVolume(void);
extern void func_NtfsLogMount(void);
extern void func_TxfReplayMount(void);
extern void func_NtfsLogReplay(void);
extern void func_NtfsShrink(void);
extern void func_ShellImageEvents(void);
extern void func_ShellMount(void);
extern void func_SentProbeChild(void);
extern void func_ShellVhdMount(void);
extern void func_StorageDependency(void);
extern void func_VhdForeign(void);
extern void func_VhdLog(void);
extern void func_VhdMount(void);
extern void func_VhdScsi(void);
extern void func_VhdSecurity(void);
extern void func_UdfBridge(void);
extern void func_UdfMount(void);
extern void func_VdiskDiskpart(void);
extern void func_VirtDiskApi(void);
extern void func_VirtDiskHost(void);
extern void func_VirtDiskLetters(void);

const struct test winetest_testlist[] =
{
    { "DiskImageWmi", func_DiskImageWmi },
    { "IsoMount", func_IsoMount },
    { "IsoScsi", func_IsoScsi },
    { "NtfsDamagedVolume", func_NtfsDamagedVolume },
    { "NtfsLogMount", func_NtfsLogMount },
    { "TxfReplayMount", func_TxfReplayMount },
    { "NtfsLogReplay", func_NtfsLogReplay },
    { "NtfsShrink", func_NtfsShrink },
    { "ShellImageEvents", func_ShellImageEvents },
    { "ShellMount", func_ShellMount },
    { "SentProbeChild", func_SentProbeChild },
    { "ShellVhdMount", func_ShellVhdMount },
    { "StorageDependency", func_StorageDependency },
    { "VhdForeign", func_VhdForeign },
    { "VhdLog", func_VhdLog },
    { "VhdMount", func_VhdMount },
    { "VhdScsi", func_VhdScsi },
    { "VhdSecurity", func_VhdSecurity },
    { "UdfBridge", func_UdfBridge },
    { "UdfMount", func_UdfMount },
    { "VdiskDiskpart", func_VdiskDiskpart },
    { "VirtDiskApi", func_VirtDiskApi },
    { "VirtDiskHost", func_VirtDiskHost },
    { "VirtDiskLetters", func_VirtDiskLetters },
    { 0, 0 }
};
