# PROJECT:     LiberNT API tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the VerifyConsoleIoHandle old-binding caller
# COPYRIGHT:   Copyright 2026 LiberNT

spec2def(kernel32_vcioldimport.dll kernel32_vcioldimport.spec)

add_library(kernel32_vcioldimport MODULE
    vcioldimport.c
    ${CMAKE_CURRENT_BINARY_DIR}/kernel32_vcioldimport.def)
set_module_type(kernel32_vcioldimport win32dll ENTRYPOINT 0)
add_importlibs(kernel32_vcioldimport kernelbase)
add_dependencies(kernel32_vcioldimport psdk)
add_rostests_file(TARGET kernel32_vcioldimport)
