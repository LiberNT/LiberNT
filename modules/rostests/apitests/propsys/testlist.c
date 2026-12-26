
#define STANDALONE
#include <apitest.h>

extern void func_PropertyDescriptionList(void);
extern void func_PropertySchemaDump(void);
extern void func_CanonicalValue(void);
extern void func_ElementHelpers(void);
extern void func_PropertyChange(void);
extern void func_PSPropertyBag(void);
extern void func_PropertyValue(void);
extern void func_PropVariantInt(void);
extern void func_SetStorageStores(void);
extern void func_StoreHelpers(void);
extern void func_VectorHelpers(void);
extern void func_StringVectorBuffer(void);

const struct test winetest_testlist[] =
{
    { "PropertyDescriptionList", func_PropertyDescriptionList },
    { "PropertySchemaDump", func_PropertySchemaDump },
    { "CanonicalValue", func_CanonicalValue },
    { "ElementHelpers", func_ElementHelpers },
    { "PropertyChange", func_PropertyChange },
    { "PSPropertyBag", func_PSPropertyBag },
    { "PropertyValue", func_PropertyValue },
    { "PropVariantInt", func_PropVariantInt },
    { "SetStorageStores", func_SetStorageStores },
    { "StoreHelpers", func_StoreHelpers },
    { "VectorHelpers", func_VectorHelpers },
    { "StringVectorBuffer", func_StringVectorBuffer },
    { 0, 0 }
};
