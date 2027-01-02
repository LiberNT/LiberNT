# Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
# SPDX-License-Identifier: GPL-3.0-or-later

spec2def(dwmcore.dll dwmcore.spec ADD_IMPORTLIB)

add_library(dwmcore MODULE
    dwmcore.c
    ../../../base/system/dwm/presenttrace.c
    ../../../base/system/dwm/dwm.c
    ../../../base/system/dwm/framebuttons.c
    ../../../base/system/dwm/settings.c
    ../../../base/system/dwm/windowthread.c
    ../../../base/system/dwm/compinfo.c
    ../../../base/system/dwm/dxsurface.c
    ../../../base/system/dwm/dxreadback.cpp
    ../../../base/system/dwm/gpucomp.c
    ../../../base/system/dwm/gpud3d.cpp
    ../../../base/system/dwm/backdrop.cpp
    ../../../base/system/dwm/chrome.cpp
    ../../../base/system/dwm/visualtree.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/dwmcore.def)

target_include_directories(dwmcore PRIVATE
    ${LIBERNT_SOURCE_DIR}/base/system/dwm)

set_module_type(dwmcore win32dll UNICODE)
if(CMAKE_C_COMPILER_ID STREQUAL "GNU" OR CMAKE_C_COMPILER_ID STREQUAL "Clang")
    # Every composed frame runs its pixel loops over the changed parts of the display
    set_property(SOURCE ../../../base/system/dwm/dwm.c APPEND PROPERTY COMPILE_OPTIONS -O2)
endif()
if(CMAKE_C_COMPILER_ID MATCHES "Clang")
    target_link_options(dwmcore PRIVATE
        -Wl,-Xlink=/version:10.0
        -Wl,--major-subsystem-version,10
        -Wl,--minor-subsystem-version,0)
endif()
target_link_libraries(dwmcore uuid dx10guid dwmkclient)
add_importlibs(dwmcore win32u advapi32 user32 gdi32 msvcrt kernel32 ntdll)
add_cd_file(TARGET dwmcore DESTINATION libernt/system32 FOR all)
