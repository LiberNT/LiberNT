/* Automatically generated file; DO NOT EDIT!! */

#define STANDALONE
#include <wine/test.h>

extern void func_apphelp(void);
extern void func_DamagedDatabase(void);
extern void func_db(void);
extern void func_env(void);
extern void func_layerapi(void);
extern void func_layerrun(void);
extern void func_LayerValues(void);
extern void func_MissingArguments(void);
extern void func_register(void);

const struct test winetest_testlist[] =
{
    { "apphelp", func_apphelp },
    { "DamagedDatabase", func_DamagedDatabase },
    { "db", func_db },
    { "env", func_env },
    { "layerapi", func_layerapi },
    { "layerrun", func_layerrun },
    { "LayerValues", func_LayerValues },
    { "MissingArguments", func_MissingArguments },
    { "register", func_register },
    { 0, 0 }
};
