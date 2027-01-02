#define STANDALONE
#include <apitest.h>

extern void func_ChooseFont(void);
extern void func_DialogTitle(void);
extern void func_ExpandIcons(void);
extern void func_FileNameDialog(void);
extern void func_FileNameSelection(void);
extern void func_ListKeyboard(void);
extern void func_PickFolders(void);
extern void func_PickFoldersNavigation(void);
extern void func_SaveExtension(void);

const struct test winetest_testlist[] =
{
    { "ChooseFont", func_ChooseFont },
    { "DialogTitle", func_DialogTitle },
    { "ExpandIcons", func_ExpandIcons },
    { "FileNameDialog", func_FileNameDialog },
    { "FileNameSelection", func_FileNameSelection },
    { "ListKeyboard", func_ListKeyboard },
    { "PickFolders", func_PickFolders },
    { "PickFoldersNavigation", func_PickFoldersNavigation },
    { "SaveExtension", func_SaveExtension },
    { 0, 0 }
};
