#define STANDALONE
#include <apitest.h>

extern void func_D3DClick(void);
extern void func_DDLost(void);
extern void func_D3DMark(void);
extern void func_D3DStats(void);
extern void func_DriverFiles(void);
extern void func_DriverModel(void);
extern void func_Report(void);

const struct test winetest_testlist[] =
{
    { "D3DClick", func_D3DClick },
    { "DDLost", func_DDLost },
    { "D3DMark", func_D3DMark },
    { "D3DStats", func_D3DStats },
    { "DriverFiles", func_DriverFiles },
    { "DriverModel", func_DriverModel },
    { "Report", func_Report },
    { 0, 0 }
};
