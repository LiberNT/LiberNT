#define STANDALONE
#include <apitest.h>

extern void func_ChooseFont(void);
extern void func_PickFolders(void);

const struct test winetest_testlist[] =
{
    { "ChooseFont", func_ChooseFont },
    { "PickFolders", func_PickFolders },
    { 0, 0 }
};
