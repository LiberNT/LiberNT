
spec2def(imm32.dll imm32.spec ADD_IMPORTLIB)

add_library(imm32 MODULE
    ime.c
    imm.c
    immprivate.c
    textservices.c
    ${CMAKE_CURRENT_BINARY_DIR}/imm32_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/imm32.def)

set_module_type(imm32 win32dll UNICODE ENTRYPOINT DllMain 12)
set_wine_module(imm32)
target_compile_definitions(imm32 PRIVATE __WINESRC__ _W32KCLIENT_)
target_link_libraries(imm32 w32kclient wine uuid ${PSEH_LIB} oldnames)
add_delay_importlibs(imm32 ole32)
add_importlibs(imm32 user32 gdi32 advapi32 kernelbase win32u msvcrt kernel32 ntdll)
add_cd_file(TARGET imm32 DESTINATION libernt/system32 FOR all)
