
add_subdirectory(shlwapi_resource_dll)

# Ensure the resource compiler can find the dll
include_directories($<TARGET_FILE_DIR:shlwapi_resource_dll>)

list(APPEND SOURCE
    AssocGetPerceivedType.c
    AssocQueryKey.c
    StrCmpCW.c
    AssocQueryString.c
    PathIsPrefixA.c
    CharUpperNoDBCS.cpp
    StrCmpICA.c
    IShellFolderHelpers.cpp
    PathIsFileSpecA.c
    IsOS.c
    StrCmpNCA.c
    IsQSForward.cpp
    StrSpnA.c
    IStreamPidl.cpp
    StrCmpICW.c
    MapWin32ErrorToSTG.c
    NamedExports.cpp
    StrCSpnA.c
    NextPath.c
    StrCmpNCW.c
    PathFileExistsDefExtAndAttributesW.c
    PathIsPrefixW.c
    PathCchRules.c
    PathCombineNames.c
    PathFindOnPath.c
    PathGetDriveNumberA.c
    PathGetDriveNumberW.c
    PathParseIconLocationA.c
    PathIsUNC.c
    PathIsFileSpecW.c
    PathIsUNCServer.c
    PathIsSameRootW.c
    PathIsUNCServerShare.c
    PathParseIconLocationW.c
    PathUnExpandEnvStrings.c
    StrCSpnIA.c
    PathUnExpandEnvStringsForUser.c
    StrCmpNICA.c
    QuerySourceCreateFromKey.cpp
    PathIsSameRootA.c
    SHAreIconsEqual.c
    StrCmpIW.c
    SHGetFileDescription.c
    StrCmpCA.c
    SHGetRestriction.c
    StrSpnW.c
    SHInvokeCommandsOnContextMenu.cpp
    PathSkipRootW.c
    SHLoadIndirectString.c
    PathSkipRootA.c
    SHLoadRegUIString.c
    StrCSpnIW.c
    SHPropertyBag.cpp
    StrChrNIW.c
    StrDup.c
    StrCmpLogicalW.c
    StrFormatByteSizeW.c
    StrRChr.c
    StrCSpnW.c
    StrFormatKBSizeA.c
    StrFormatKBSizeW.c
    StrFormatByteSizeEx.c
    StrToInt.c
    StrCmpNICW.c
    testdata.rc
    testlist.c)

# Add a dependency from the resource to the dll
add_rc_deps(testdata.rc ${CMAKE_CURRENT_BINARY_DIR}/shlwapi_resource_dll/shlwapi_resource_dll.dll)

list(APPEND SOURCE
    UrlBounds.c
    UrlCanonicalizeA.c
    UrlCanonicalizeW.c
    UrlEscapeA.c
    UrlEscapeW.c
    UrlGetPartA.c
    UrlGetPartW.c
    UrlUnescapeA.c
    UrlUnescapeW.c
)

add_executable(shlwapi_apitest ${SOURCE})
set_module_type(shlwapi_apitest win32cui)
target_link_libraries(shlwapi_apitest ${PSEH_LIB} uuid cpprt)
add_importlibs(shlwapi_apitest shlwapi oleaut32 ole32 user32 gdi32 advapi32 msvcrt kernel32)
add_dependencies(shlwapi_apitest shlwapi_resource_dll)
add_rostests_file(TARGET shlwapi_apitest)
