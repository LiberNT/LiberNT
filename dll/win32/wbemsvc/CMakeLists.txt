
add_definitions(-D__WINESRC__)
add_definitions(-DWINE_REGISTER_DLL)
spec2def(wbemsvc.dll wbemsvc.spec)
add_rpcproxy_files(wbemsvc.idl)

list(APPEND SOURCE
    ${CMAKE_CURRENT_BINARY_DIR}/wbemsvc_p.c
    ${CMAKE_CURRENT_BINARY_DIR}/proxy.dlldata.c)

add_library(wbemsvc MODULE
    ${SOURCE}
    wbemsvc.rc
    ${CMAKE_CURRENT_BINARY_DIR}/wbemsvc.def)

set_source_files_properties(wbemsvc.rc PROPERTIES OBJECT_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/wbemsvc.rgs)
set_module_type(wbemsvc win32dll)
target_link_libraries(wbemsvc uuid wine wine_dll_register ${PSEH_LIB})
add_importlibs(wbemsvc rpcrt4 ole32 oleaut32 advapi32 msvcrt kernel32 ntdll)
add_cd_file(TARGET wbemsvc DESTINATION reactos/system32/wbem FOR all)
