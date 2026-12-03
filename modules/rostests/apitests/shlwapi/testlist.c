#define STANDALONE
#include <apitest.h>

extern void func_AssocQueryKey(void);
extern void func_AssocQueryString(void);
extern void func_CharUpperNoDBCS(void);
extern void func_StrCmpICA(void);
extern void func_IShellFolderHelpers(void);
extern void func_IsOS(void);
extern void func_IsQSForward(void);
extern void func_StrSpnA(void);
extern void func_IStreamPidl(void);
extern void func_StrCmpICW(void);
extern void func_MapWin32ErrorToSTG(void);
extern void func_StrCSpnA(void);
extern void func_NextPath(void);
extern void func_PathFileExistsDefExtAndAttributesW(void);
extern void func_PathFindOnPath(void);
extern void func_PathIsUNC(void);
extern void func_PathIsUNCServer(void);
extern void func_PathIsUNCServerShare(void);
extern void func_PathUnExpandEnvStrings(void);
extern void func_StrCSpnIA(void);
extern void func_PathUnExpandEnvStringsForUser(void);
extern void func_StrCmpNICA(void);
extern void func_QuerySourceCreateFromKey(void);
extern void func_SHAreIconsEqual(void);
extern void func_StrCmpIW(void);
extern void func_SHGetFileDescription(void);
extern void func_SHGetRestriction(void);
extern void func_StrSpnW(void);
extern void func_SHInvokeCommandsOnContextMenu(void);
extern void func_SHLoadIndirectString(void);
extern void func_SHLoadRegUIString(void);
extern void func_StrCSpnIW(void);
extern void func_SHPropertyBag(void);
extern void func_StrCmpNICW(void);
extern void func_StrDup(void);
extern void func_StrCmpLogicalW(void);
extern void func_StrFormatByteSizeW(void);
extern void func_StrCSpnW(void);
extern void func_StrToInt(void);

extern void func_StrChrNIW(void);
const struct test winetest_testlist[] =
{
    { "AssocQueryKey", func_AssocQueryKey },
    { "AssocQueryString", func_AssocQueryString },
    { "CharUpperNoDBCS", func_CharUpperNoDBCS },
    { "StrCmpICA", func_StrCmpICA },
    { "IShellFolderHelpers", func_IShellFolderHelpers },
    { "IsOS", func_IsOS },
    { "IsQSForward", func_IsQSForward },
    { "StrSpnA", func_StrSpnA },
    { "IStreamPidl", func_IStreamPidl },
    { "StrCmpICW", func_StrCmpICW },
    { "MapWin32ErrorToSTG", func_MapWin32ErrorToSTG },
    { "StrCSpnA", func_StrCSpnA },
    { "NextPath", func_NextPath },
    { "PathFileExistsDefExtAndAttributesW", func_PathFileExistsDefExtAndAttributesW },
    { "PathFindOnPath", func_PathFindOnPath },
    { "PathIsUNC", func_PathIsUNC },
    { "PathIsUNCServer", func_PathIsUNCServer },
    { "PathIsUNCServerShare", func_PathIsUNCServerShare },
    { "PathUnExpandEnvStrings", func_PathUnExpandEnvStrings },
    { "StrCSpnIA", func_StrCSpnIA },
    { "PathUnExpandEnvStringsForUser", func_PathUnExpandEnvStringsForUser },
    { "StrCmpNICA", func_StrCmpNICA },
    { "QuerySourceCreateFromKey", func_QuerySourceCreateFromKey },
    { "SHAreIconsEqual", func_SHAreIconsEqual },
    { "StrCmpIW", func_StrCmpIW },
    { "SHGetFileDescription", func_SHGetFileDescription },
    { "SHGetRestriction", func_SHGetRestriction },
    { "StrSpnW", func_StrSpnW },
    { "SHInvokeCommandsOnContextMenu", func_SHInvokeCommandsOnContextMenu },
    { "SHLoadIndirectString", func_SHLoadIndirectString },
    { "SHLoadRegUIString", func_SHLoadRegUIString },
    { "StrCSpnIW", func_StrCSpnIW },
    { "SHPropertyBag", func_SHPropertyBag },
    { "StrCmpNICW", func_StrCmpNICW },
    { "StrDup", func_StrDup },
    { "StrCmpLogicalW", func_StrCmpLogicalW },
    { "StrFormatByteSizeW", func_StrFormatByteSizeW },
    { "StrCSpnW", func_StrCSpnW },
    { "StrToInt", func_StrToInt },
    { "StrChrNIW", func_StrChrNIW },
    { 0, 0 }
};
