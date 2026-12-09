#define STANDALONE
#include <apitest.h>

extern void func_ChooseFont(void);
extern void func_FileNameDialog(void);
extern void func_PickFolders(void);
extern void func_SaveExtension(void);

const struct test winetest_testlist[] =
{
    { "ChooseFont", func_ChooseFont },
    { "FileNameDialog", func_FileNameDialog },
    { "PickFolders", func_PickFolders },
    { "SaveExtension", func_SaveExtension },
    { 0, 0 }
};
