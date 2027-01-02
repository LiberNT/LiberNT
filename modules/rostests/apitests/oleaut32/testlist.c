#define STANDALONE
#include <apitest.h>

extern void func_NullObject(void);
extern void func_OaBuildVersion(void);
extern void func_ReleaseOrder(void);
extern void func_SafeArrayLimits(void);
extern void func_TypeInfoCustData(void);
extern void func_TypeLibValues(void);
extern void func_usrmarshal64(void);
extern void func_safearray_iid(void);

const struct test winetest_testlist[] =
{
    { "NullObject", func_NullObject },
    { "OaBuildVersion", func_OaBuildVersion },
    { "ReleaseOrder", func_ReleaseOrder },
    { "SafeArrayLimits", func_SafeArrayLimits },
    { "TypeInfoCustData", func_TypeInfoCustData },
    { "TypeLibValues", func_TypeLibValues },
    { "usrmarshal64", func_usrmarshal64 },
    { "safearray_iid", func_safearray_iid },
    { 0, 0 }
};
