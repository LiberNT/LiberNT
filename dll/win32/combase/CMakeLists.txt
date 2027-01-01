
remove_definitions(-D_CRT_NON_CONFORMING_SWPRINTFS)
include_directories(${LIBERNT_SOURCE_DIR}/sdk/include/wine)

spec2def(combase.dll combase.spec ADD_IMPORTLIB)
add_idl_headers(combase_idlheader dcom.idl)
add_rpc_files(client irpcss.idl ${LIBERNT_SOURCE_DIR}/sdk/include/libernt/idl/comlaunch.idl)
add_custom_target(combase_comlaunch_c_header DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/comlaunch_c.h)
add_custom_command(
    OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/irpcss_c.c
    DEPENDS ${LIBERNT_SOURCE_DIR}/sdk/include/wine/irot.idl ${LIBERNT_SOURCE_DIR}/sdk/include/wine/irpcss.idl
    APPEND)

list(APPEND SOURCE
    apartment.c
    combase.c
    comcat.c
    errorinfo.c
    hglobalstream.c
    malloc.c
    marshal.c
    parameterizediid.c
    restrictederror.c
    roapi.c
    rpc.c
    string.c
    stubmanager.c
    surrogate.c
    usrmarshal.c
    ${CMAKE_CURRENT_BINARY_DIR}/combase_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/irpcss_c.c
    ${CMAKE_CURRENT_BINARY_DIR}/comlaunch_c.c
)

add_definitions(-Dwcsdup=_wcsdup -Dwcsicmp=_wcsicmp -D_ROAPI_)

add_library(combase MODULE ${SOURCE} ${CMAKE_CURRENT_BINARY_DIR}/combase.def)
set_module_type(combase win32dll)
if(MSVC)
    # Disable warning C4090: 'function': different 'const' qualifiers
    # Disable warning C4312: 'type cast': conversion from 'unsigned int' to 'void *' of greater size
    target_compile_options(combase PRIVATE /wd4090 /wd4312)
endif()
target_link_libraries(combase wine uuid pseh)
add_importlibs(combase advapi32 ole32 oleaut32 user32 gdi32 rpcrt4 msvcrt kernelbase kernel32 ntdll)
add_dependencies(combase combase_idlheader wineheaders rpcss)
add_cd_file(TARGET combase DESTINATION libernt/system32 FOR all)
set_wine_module_FIXME(combase) # CORE-5743: No ARRAY_SIZE macro
