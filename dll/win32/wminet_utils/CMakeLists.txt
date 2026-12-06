
spec2def(wminet_utils.dll wminet_utils.spec)

list(APPEND SOURCE
    wminet_utils.c)

add_library(wminet_utils MODULE
    ${SOURCE}
    wminet_utils.rc
    ${CMAKE_CURRENT_BINARY_DIR}/wminet_utils.def)

set_module_type(wminet_utils win32dll)
target_link_libraries(wminet_utils uuid wine)
add_importlibs(wminet_utils oleaut32 ole32 advapi32 msvcrt kernel32 ntdll)
if(ARCH STREQUAL "i386")
    add_cd_file(TARGET wminet_utils DESTINATION reactos/Microsoft.NET/Framework/v4.0.30319 FOR all)
else()
    add_cd_file(TARGET wminet_utils DESTINATION reactos/Microsoft.NET/Framework64/v4.0.30319 FOR all)
endif()
if(ARCH STREQUAL "arm64")
    add_cd_file(TARGET wminet_utils DESTINATION reactos/Microsoft.NET/FrameworkArm64/v4.0.30319 FOR all)
endif()
