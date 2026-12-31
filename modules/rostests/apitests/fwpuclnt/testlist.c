#define STANDALONE
#include <apitest.h>

extern void func_ale(void);
extern void func_DriverOrder(void);
extern void func_FilterGet(void);
extern void func_FilterEnum(void);
extern void func_ProviderContext(void);
extern void func_ProviderGet(void);
extern void func_mpssvc(void);
extern void func_mpssvc_log(void);
extern void func_mpssvc_notify(void);
extern void func_netevent(void);
extern void func_wf_model(void);

const struct test winetest_testlist[] =
{
    { "ale", func_ale },
    { "DriverOrder", func_DriverOrder },
    { "FilterGet", func_FilterGet },
    { "FilterEnum", func_FilterEnum },
    { "ProviderContext", func_ProviderContext },
    { "ProviderGet", func_ProviderGet },
    { "mpssvc", func_mpssvc },
    { "mpssvc_log", func_mpssvc_log },
    { "mpssvc_notify", func_mpssvc_notify },
    { "netevent", func_netevent },
    { "wf_model", func_wf_model },
    { 0, 0 }
};
