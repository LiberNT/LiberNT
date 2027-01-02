#define STANDALONE
#include <apitest.h>

extern void func_AssocGetPerceivedType(void);
extern void func_AssocQueryKey(void);
extern void func_StrCmpCW(void);
extern void func_AssocQueryString(void);
extern void func_PathIsPrefixA(void);
extern void func_CharUpperNoDBCS(void);
extern void func_StrCmpICA(void);
extern void func_IShellFolderHelpers(void);
extern void func_PathIsFileSpecA(void);
extern void func_IsOS(void);
extern void func_StrCmpNCA(void);
extern void func_IsQSForward(void);
extern void func_StrSpnA(void);
extern void func_IStreamPidl(void);
extern void func_StrCmpICW(void);
extern void func_MapWin32ErrorToSTG(void);
extern void func_StrCSpnA(void);
extern void func_NamedExports(void);
extern void func_NextPath(void);
extern void func_StrCmpNCW(void);
extern void func_PathFileExistsDefExtAndAttributesW(void);
extern void func_PathIsPrefixW(void);
extern void func_PathCchRules(void);
extern void func_PathCombineNames(void);
extern void func_PathFindOnPath(void);
extern void func_PathGetDriveNumberA(void);
extern void func_PathGetDriveNumberW(void);
extern void func_PathParseIconLocationA(void);
extern void func_PathIsUNC(void);
extern void func_PathIsFileSpecW(void);
extern void func_PathIsUNCServer(void);
extern void func_PathIsSameRootW(void);
extern void func_PathIsUNCServerShare(void);
extern void func_PathParseIconLocationW(void);
extern void func_PathUnExpandEnvStrings(void);
extern void func_StrCSpnIA(void);
extern void func_PathUnExpandEnvStringsForUser(void);
extern void func_StrCmpNICA(void);
extern void func_QuerySourceCreateFromKey(void);
extern void func_PathIsSameRootA(void);
extern void func_SHAreIconsEqual(void);
extern void func_StrCmpIW(void);
extern void func_SHGetFileDescription(void);
extern void func_StrCmpCA(void);
extern void func_SHGetRestriction(void);
extern void func_StrSpnW(void);
extern void func_SHInvokeCommandsOnContextMenu(void);
extern void func_PathSkipRootW(void);
extern void func_SHLoadIndirectString(void);
extern void func_PathSkipRootA(void);
extern void func_SHLoadRegUIString(void);
extern void func_StrCSpnIW(void);
extern void func_SHPropertyBag(void);
extern void func_StrCmpNICW(void);
extern void func_StrDup(void);
extern void func_StrCmpLogicalW(void);
extern void func_StrFormatByteSizeW(void);
extern void func_StrRChr(void);
extern void func_StrCSpnW(void);
extern void func_StrFormatKBSizeA(void);
extern void func_StrFormatKBSizeW(void);
extern void func_StrFormatByteSizeEx(void);
extern void func_StrToInt(void);

extern void func_UrlGetPartA(void);
extern void func_UrlGetPartW(void);
extern void func_UrlBounds(void);
extern void func_UrlCanonicalizeA(void);
extern void func_UrlCanonicalizeW(void);
extern void func_UrlEscapeA(void);
extern void func_UrlEscapeW(void);
extern void func_UrlUnescapeA(void);
extern void func_UrlUnescapeW(void);
extern void func_StrChrNIW(void);
const struct test winetest_testlist[] =
{
    { "AssocGetPerceivedType", func_AssocGetPerceivedType },
    { "AssocQueryKey", func_AssocQueryKey },
    { "StrCmpCW", func_StrCmpCW },
    { "AssocQueryString", func_AssocQueryString },
    { "PathIsPrefixA", func_PathIsPrefixA },
    { "CharUpperNoDBCS", func_CharUpperNoDBCS },
    { "StrCmpICA", func_StrCmpICA },
    { "IShellFolderHelpers", func_IShellFolderHelpers },
    { "PathIsFileSpecA", func_PathIsFileSpecA },
    { "IsOS", func_IsOS },
    { "StrCmpNCA", func_StrCmpNCA },
    { "IsQSForward", func_IsQSForward },
    { "StrSpnA", func_StrSpnA },
    { "IStreamPidl", func_IStreamPidl },
    { "StrCmpICW", func_StrCmpICW },
    { "MapWin32ErrorToSTG", func_MapWin32ErrorToSTG },
    { "StrCSpnA", func_StrCSpnA },
    { "NamedExports", func_NamedExports },
    { "NextPath", func_NextPath },
    { "StrCmpNCW", func_StrCmpNCW },
    { "PathFileExistsDefExtAndAttributesW", func_PathFileExistsDefExtAndAttributesW },
    { "PathIsPrefixW", func_PathIsPrefixW },
    { "PathCchRules", func_PathCchRules },
    { "PathCombineNames", func_PathCombineNames },
    { "PathFindOnPath", func_PathFindOnPath },
    { "PathGetDriveNumberA", func_PathGetDriveNumberA },
    { "PathGetDriveNumberW", func_PathGetDriveNumberW },
    { "PathParseIconLocationA", func_PathParseIconLocationA },
    { "PathIsUNC", func_PathIsUNC },
    { "PathIsFileSpecW", func_PathIsFileSpecW },
    { "PathIsUNCServer", func_PathIsUNCServer },
    { "PathIsSameRootW", func_PathIsSameRootW },
    { "PathIsUNCServerShare", func_PathIsUNCServerShare },
    { "PathParseIconLocationW", func_PathParseIconLocationW },
    { "PathUnExpandEnvStrings", func_PathUnExpandEnvStrings },
    { "StrCSpnIA", func_StrCSpnIA },
    { "PathUnExpandEnvStringsForUser", func_PathUnExpandEnvStringsForUser },
    { "StrCmpNICA", func_StrCmpNICA },
    { "QuerySourceCreateFromKey", func_QuerySourceCreateFromKey },
    { "PathIsSameRootA", func_PathIsSameRootA },
    { "SHAreIconsEqual", func_SHAreIconsEqual },
    { "StrCmpIW", func_StrCmpIW },
    { "SHGetFileDescription", func_SHGetFileDescription },
    { "StrCmpCA", func_StrCmpCA },
    { "SHGetRestriction", func_SHGetRestriction },
    { "StrSpnW", func_StrSpnW },
    { "SHInvokeCommandsOnContextMenu", func_SHInvokeCommandsOnContextMenu },
    { "PathSkipRootW", func_PathSkipRootW },
    { "SHLoadIndirectString", func_SHLoadIndirectString },
    { "PathSkipRootA", func_PathSkipRootA },
    { "SHLoadRegUIString", func_SHLoadRegUIString },
    { "StrCSpnIW", func_StrCSpnIW },
    { "SHPropertyBag", func_SHPropertyBag },
    { "StrCmpNICW", func_StrCmpNICW },
    { "StrDup", func_StrDup },
    { "StrCmpLogicalW", func_StrCmpLogicalW },
    { "StrFormatByteSizeW", func_StrFormatByteSizeW },
    { "StrRChr", func_StrRChr },
    { "StrCSpnW", func_StrCSpnW },
    { "StrFormatKBSizeA", func_StrFormatKBSizeA },
    { "StrFormatKBSizeW", func_StrFormatKBSizeW },
    { "StrFormatByteSizeEx", func_StrFormatByteSizeEx },
    { "StrToInt", func_StrToInt },
    { "StrChrNIW", func_StrChrNIW },
    { "UrlGetPartA", func_UrlGetPartA },
    { "UrlGetPartW", func_UrlGetPartW },
    { "UrlBounds", func_UrlBounds },
    { "UrlCanonicalizeA", func_UrlCanonicalizeA },
    { "UrlCanonicalizeW", func_UrlCanonicalizeW },
    { "UrlEscapeA", func_UrlEscapeA },
    { "UrlEscapeW", func_UrlEscapeW },
    { "UrlUnescapeA", func_UrlUnescapeA },
    { "UrlUnescapeW", func_UrlUnescapeW },
    { 0, 0 }
};
