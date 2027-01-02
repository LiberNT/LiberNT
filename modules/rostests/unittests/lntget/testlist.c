#define STANDALONE
#include <apitest.h>

extern void func_CatalogLook(void);
extern void func_OperationQueue(void);
extern void func_PackageCorrelation(void);
extern void func_RowButtons(void);
extern void func_ScrollClip(void);

const struct test winetest_testlist[] =
{
    { "CatalogLook", func_CatalogLook },
    { "OperationQueue", func_OperationQueue },
    { "PackageCorrelation", func_PackageCorrelation },
    { "RowButtons", func_RowButtons },
    { "ScrollClip", func_ScrollClip },
    { 0, 0 }
};
