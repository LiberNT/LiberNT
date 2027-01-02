
#define STANDALONE
#include <wine/test.h>

extern void func_DebugFileNames(void);
extern void func_DebugFileNameLimits(void);
extern void func_LegacyHelpers(void);
extern void func_LongImageName(void);
extern void func_LongPaths(void);
extern void func_MakePath(void);
extern void func_MiniDumpModules(void);
extern void func_MiniDumpSelf(void);
extern void func_MiniDumpSnapshot(void);
extern void func_MiniDumpThreads(void);
extern void func_pdb(void);
extern void func_SymGetSymbolFile(void);
extern void func_SymSessions(void);
extern void func_TypeFromName(void);

const struct test winetest_testlist[] =
{
    { "DebugFileNames", func_DebugFileNames },
    { "DebugFileNameLimits", func_DebugFileNameLimits },
    { "LegacyHelpers", func_LegacyHelpers },
    { "LongImageName", func_LongImageName },
    { "LongPaths", func_LongPaths },
    { "MakePath", func_MakePath },
    { "MiniDumpModules", func_MiniDumpModules },
    { "MiniDumpSelf", func_MiniDumpSelf },
    { "MiniDumpSnapshot", func_MiniDumpSnapshot },
    { "MiniDumpThreads", func_MiniDumpThreads },
    { "pdb", func_pdb },
    { "SymGetSymbolFile", func_SymGetSymbolFile },
    { "SymSessions", func_SymSessions },
    { "TypeFromName", func_TypeFromName },
    { 0, 0 }
};
