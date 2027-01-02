
add_definitions(-DWINETEST_USE_DBGSTR_LONGLONG)

include_directories(
    ${LIBERNT_SOURCE_DIR}/sdk/include/libernt/libs/zlib
)

list(APPEND SOURCE
    DebugFileNames.c
    LegacyHelpers.c
    LongImageName.c
    LongPaths.c
    MakePath.c
    MiniDumpModules.c
    MiniDumpSelf.c
    MiniDumpSnapshot.c
    MiniDumpThreads.c
    pdb.c
    SymGetSymbolFile.c
    SymSessions.c
    TypeFromName.c
    data.c
    testlist.c)

add_executable(dbghelp_apitest ${SOURCE} resource.rc)
set_module_type(dbghelp_apitest win32cui)
target_link_libraries(dbghelp_apitest zlib ${PSEH_LIB})
add_delay_importlibs(dbghelp_apitest dbghelp)
add_importlibs(dbghelp_apitest version msvcrt kernel32 ntdll)
add_rostests_file(TARGET dbghelp_apitest)
