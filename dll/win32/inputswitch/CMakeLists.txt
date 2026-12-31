# PROJECT:     LiberNT Input Indicator
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Input indicator of the shell
# COPYRIGHT:   Copyright 2026 LiberNT

add_subdirectory(indicdll)

spec2def(inputswitch.dll inputswitch.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    inputswitch.c
    imemenu.c
    klid.c
    inputswitch.rc
    ${CMAKE_CURRENT_BINARY_DIR}/inputswitch.def)

add_library(inputswitch MODULE ${SOURCE})
set_module_type(inputswitch win32dll UNICODE)
target_link_libraries(inputswitch wine)
add_importlibs(inputswitch advapi32 imm32 user32 shell32 shlwapi gdi32 uxtheme msvcrt kernel32 ntdll)
add_cd_file(TARGET inputswitch DESTINATION libernt/system32 NAME_ON_CD InputSwitch.dll FOR all)

add_dependencies(inputswitch indicdll)
