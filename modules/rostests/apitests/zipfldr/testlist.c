#define STANDALONE
#include <apitest.h>

extern void func_ArchiveMenu(void);
extern void func_ContextMenu(void);
extern void func_EnumObjects(void);
extern void func_EnumParentDir(void);
extern void func_FileOperation(void);
extern void func_IDataObject(void);

const struct test winetest_testlist[] =
{
    { "ArchiveMenu", func_ArchiveMenu },
    { "ContextMenu", func_ContextMenu },
    { "EnumObjects", func_EnumObjects },
    { "EnumParentDir", func_EnumParentDir },
    { "FileOperation", func_FileOperation },
    { "IDataObject", func_IDataObject },
    { 0, 0 }
};
