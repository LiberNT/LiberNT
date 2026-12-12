
if(ARCH STREQUAL "amd64")
    set(PRINTER_DRIVER_DIR x64)
elseif(ARCH STREQUAL "arm64")
    set(PRINTER_DRIVER_DIR arm64)
elseif(ARCH STREQUAL "arm")
    set(PRINTER_DRIVER_DIR ARM)
elseif(ARCH STREQUAL "riscv64")
    set(PRINTER_DRIVER_DIR riscv64)
elseif(ARCH STREQUAL "ppc")
    set(PRINTER_DRIVER_DIR w32ppc)
else()
    set(PRINTER_DRIVER_DIR w32x86)
endif()

spec2def(lntfile.dll lntfile.spec)

add_library(lntfile MODULE
    lntfile.c
    lntfile.rc
    ${CMAKE_CURRENT_BINARY_DIR}/lntfile.def)

set_module_type(lntfile win32dll UNICODE)
add_importlibs(lntfile gdi32 winspool msvcrt kernel32 ntdll)
add_cd_file(TARGET lntfile DESTINATION reactos/system32/spool/drivers/${PRINTER_DRIVER_DIR} FOR all)

spec2def(lntfileui.dll lntfileui.spec)

add_library(lntfileui MODULE
    lntfileui.c
    lntfileui.rc
    ${CMAKE_CURRENT_BINARY_DIR}/lntfileui.def)

set_module_type(lntfileui win32dll UNICODE)
add_importlibs(lntfileui winspool user32 msvcrt kernel32 ntdll)
add_cd_file(TARGET lntfileui DESTINATION reactos/system32/spool/drivers/${PRINTER_DRIVER_DIR} FOR all)

add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/lntprint.inf DESTINATION reactos/inf FOR all)
