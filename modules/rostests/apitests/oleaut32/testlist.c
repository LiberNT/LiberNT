#define STANDALONE
#include <apitest.h>

extern void func_TypeInfoCustData(void);
extern void func_TypeLibValues(void);
extern void func_usrmarshal64(void);
extern void func_safearray_iid(void);

const struct test winetest_testlist[] =
{
    { "TypeInfoCustData", func_TypeInfoCustData },
    { "TypeLibValues", func_TypeLibValues },
    { "usrmarshal64", func_usrmarshal64 },
    { "safearray_iid", func_safearray_iid },
    { 0, 0 }
};
