#define STANDALONE
#include <apitest.h>

extern void func_CatalogRules(void);
extern void func_DeviceRules(void);
extern void func_DownloadFolder(void);
extern void func_PageLayout(void);
extern void func_ProtectedFile(void);
extern void func_RemoveDriver(void);
extern void func_TrustRules(void);
extern void func_WindowsUpdate(void);

const struct test winetest_testlist[] =
{
    { "CatalogRules", func_CatalogRules },
    { "DeviceRules", func_DeviceRules },
    { "DownloadFolder", func_DownloadFolder },
    { "PageLayout", func_PageLayout },
    { "ProtectedFile", func_ProtectedFile },
    { "RemoveDriver", func_RemoveDriver },
    { "TrustRules", func_TrustRules },
    { "WindowsUpdate", func_WindowsUpdate },
    { 0, 0 }
};
