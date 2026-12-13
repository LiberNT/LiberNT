
spec2def(uianimation.dll uianimation.spec)

list(APPEND SOURCE
    main.c
    manager.c
    timer.c
    transition.c)

add_library(uianimation MODULE
    ${SOURCE}
    ${CMAKE_CURRENT_BINARY_DIR}/uianimation_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/uianimation.def)

add_idl_reg_scripts(uianimation registry uianimation_reg.idl)
set_module_type(uianimation win32dll)
target_link_libraries(uianimation wine wine_dll_register wine_dll_canunload uuid)
add_importlibs(uianimation user32 ole32 msvcrt kernel32 ntdll)
add_cd_file(TARGET uianimation DESTINATION reactos/system32 FOR all)
target_compile_definitions(uianimation PRIVATE __WINESRC__)
set_wine_module(uianimation)
