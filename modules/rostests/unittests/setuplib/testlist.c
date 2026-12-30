#define STANDALONE
#include <apitest.h>

extern void func_KeyboardPreviewLog(void);
extern void func_BcdPartitionPresent(void);
extern void func_EfiLoaderFiles(void);
extern void func_ForeignBootManager(void);
extern void func_HiveRootSecurity(void);
extern void func_IsValidInstallDirectory(void);
extern void func_PartitionCommitFailure(void);
extern void func_PartitionListRegions(void);
extern void func_PrepareUpgradeFileCopy(void);
extern void func_SystemPartitionChoice(void);
extern void func_KeyboardLayoutCatalog(void);
extern void func_KeyboardLayoutRegistry(void);

const struct test winetest_testlist[] =
{
    { "KeyboardPreviewLog", func_KeyboardPreviewLog },
    { "BcdPartitionPresent", func_BcdPartitionPresent },
    { "EfiLoaderFiles", func_EfiLoaderFiles },
    { "ForeignBootManager", func_ForeignBootManager },
    { "HiveRootSecurity", func_HiveRootSecurity },
    { "IsValidInstallDirectory", func_IsValidInstallDirectory },
    { "PartitionCommitFailure", func_PartitionCommitFailure },
    { "PartitionListRegions", func_PartitionListRegions },
    { "PrepareUpgradeFileCopy", func_PrepareUpgradeFileCopy },
    { "SystemPartitionChoice", func_SystemPartitionChoice },
    { "KeyboardLayoutCatalog", func_KeyboardLayoutCatalog },
    { "KeyboardLayoutRegistry", func_KeyboardLayoutRegistry },
    { 0, 0 }
};
