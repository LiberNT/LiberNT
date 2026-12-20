#define STANDALONE
#include <apitest.h>

extern void func_packageerror(void);
extern void func_repair(void);
extern void func_repair_versions(void);
extern void func_repair_redist(void);
extern void func_repair_redist_paths(void);
extern void func_repair_redist_prefix(void);
extern void func_restart(void);

const struct test winetest_testlist[] =
{
    { "packageerror", func_packageerror },
    { "repair", func_repair },
    { "repair_versions", func_repair_versions },
    { "repair_redist", func_repair_redist },
    { "repair_redist_paths", func_repair_redist_paths },
    { "repair_redist_prefix", func_repair_redist_prefix },
    { "restart", func_restart },
    { 0, 0 }
};
