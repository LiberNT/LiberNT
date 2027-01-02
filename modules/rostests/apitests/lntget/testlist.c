#define STANDALONE
#include <apitest.h>

extern void func_agreements(void);
extern void func_dependency(void);
extern void func_dependencyagreements(void);
extern void func_exe(void);
extern void func_gui(void);
extern void func_guiagreements(void);
extern void func_guiinstalllock(void);
extern void func_guimsix(void);
extern void func_guiuninstall(void);
extern void func_guiunregistered(void);
extern void func_guiupdate(void);
extern void func_inno(void);
extern void func_installlock(void);
extern void func_msix(void);
extern void func_msixclassic(void);
extern void func_nullsoft(void);
extern void func_nullsoftdirectory(void);
extern void func_options(void);
extern void func_portable(void);
extern void func_portablefiles(void);
extern void func_upgrade(void);
extern void func_upgradeall(void);
extern void func_wix(void);

const struct test winetest_testlist[] =
{
    { "agreements", func_agreements },
    { "dependency", func_dependency },
    { "dependencyagreements", func_dependencyagreements },
    { "exe", func_exe },
    { "gui", func_gui },
    { "guiagreements", func_guiagreements },
    { "guiinstalllock", func_guiinstalllock },
    { "guimsix", func_guimsix },
    { "guiuninstall", func_guiuninstall },
    { "guiunregistered", func_guiunregistered },
    { "guiupdate", func_guiupdate },
    { "inno", func_inno },
    { "installlock", func_installlock },
    { "msix", func_msix },
    { "msixclassic", func_msixclassic },
    { "nullsoft", func_nullsoft },
    { "nullsoftdirectory", func_nullsoftdirectory },
    { "options", func_options },
    { "portable", func_portable },
    { "portablefiles", func_portablefiles },
    { "upgrade", func_upgrade },
    { "upgradeall", func_upgradeall },
    { "wix", func_wix },
    { 0, 0 }
};
