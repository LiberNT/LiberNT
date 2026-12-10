
spec2def(prntvpt.dll prntvpt.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    main.c
    ticket.c)

add_library(prntvpt MODULE
    ${SOURCE}
    ${CMAKE_CURRENT_BINARY_DIR}/prntvpt_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/prntvpt.def)

set_module_type(prntvpt win32dll)
target_link_libraries(prntvpt wine wine_dll_register wine_dll_canunload uuid)
add_importlibs(prntvpt winspool oleaut32 ole32 gdi32 msvcrt kernel32 ntdll)
add_cd_file(TARGET prntvpt DESTINATION reactos/system32 FOR all)
target_compile_definitions(prntvpt PRIVATE __WINESRC__)
set_wine_module(prntvpt)
