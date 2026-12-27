
spec2def(mpr_apitest.exe mpr_apitest.spec)

list(APPEND SOURCE
    WNetConnection.c
    WNetDialog.c
    WNetEnum.c
    WNetEnumError.c
    WNetFormatNetworkName.c
    WNetGetResourceParentW.c
    WNetGetUser.c
    WNetNames.c
    WNetProviderLoad.c
    WNetRestoreSingleConnectionW.c
    WNetSetConnection.c
    testlist.c)

add_executable(mpr_apitest ${SOURCE} ${CMAKE_CURRENT_BINARY_DIR}/mpr_apitest.def)
set_target_properties(mpr_apitest PROPERTIES ENABLE_EXPORTS TRUE)
target_link_libraries(mpr_apitest wine ${PSEH_LIB})
set_module_type(mpr_apitest win32cui)
add_importlibs(mpr_apitest netapi32 secur32 advapi32 user32 msvcrt kernel32 ntdll)
add_delay_importlibs(mpr_apitest mpr)
add_rostests_file(TARGET mpr_apitest)
