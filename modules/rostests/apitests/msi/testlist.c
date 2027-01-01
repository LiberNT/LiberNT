#define STANDALONE
#include <apitest.h>

extern void func_basicui(void);
extern void func_columnsize(void);
extern void func_createdfolder(void);
extern void func_database(void);
extern void func_estimatedsize(void);
extern void func_exeaction(void);
extern void func_filesource(void);
extern void func_installend(void);
extern void func_logfile(void);
extern void func_logpolicy(void);
extern void func_msgbox(void);
extern void func_multisz(void);
extern void func_packageshare(void);
extern void func_protectedfile(void);
extern void func_reboot(void);
extern void func_shareddll(void);
extern void func_targetdir(void);
extern void func_textcolor(void);
extern void func_uiphase(void);

const struct test winetest_testlist[] =
{
    { "basicui", func_basicui },
    { "columnsize", func_columnsize },
    { "createdfolder", func_createdfolder },
    { "database", func_database },
    { "estimatedsize", func_estimatedsize },
    { "exeaction", func_exeaction },
    { "filesource", func_filesource },
    { "installend", func_installend },
    { "logfile", func_logfile },
    { "logpolicy", func_logpolicy },
    { "msgbox", func_msgbox },
    { "multisz", func_multisz },
    { "packageshare", func_packageshare },
    { "protectedfile", func_protectedfile },
    { "reboot", func_reboot },
    { "shareddll", func_shareddll },
    { "targetdir", func_targetdir },
    { "textcolor", func_textcolor },
    { "uiphase", func_uiphase },
    { 0, 0 }
};
