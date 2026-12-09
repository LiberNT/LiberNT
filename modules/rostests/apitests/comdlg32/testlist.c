#define STANDALONE
#include <apitest.h>

extern void func_ChooseFont(void);
extern void func_PickFolders(void);
extern void func_SaveExtension(void);

const struct test winetest_testlist[] =
{
    { "ChooseFont", func_ChooseFont },
    { "PickFolders", func_PickFolders },
    { "SaveExtension", func_SaveExtension },
    { 0, 0 }
};
