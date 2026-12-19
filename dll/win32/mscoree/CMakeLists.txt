
spec2def(mscoree.dll mscoree.spec)

list(APPEND SOURCE
    shim.c)

if(ARCH STREQUAL "i386")
    list(APPEND SOURCE i386/thunks.c)
else()
    list(APPEND SOURCE generic.c)
endif()

add_library(mscoree MODULE
    ${SOURCE}
    mscoree.rc
    ${CMAKE_CURRENT_BINARY_DIR}/mscoree.def)

set_module_type(mscoree win32dll UNICODE)
add_idl_reg_scripts(mscoree registry mscoree_classes.idl)
target_link_libraries(mscoree wine)
add_importlibs(mscoree advapi32 user32 msvcrt kernel32 ntdll)
add_cd_file(TARGET mscoree DESTINATION reactos/system32 FOR all)
