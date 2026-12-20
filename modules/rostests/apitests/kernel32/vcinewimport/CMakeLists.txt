# PROJECT:     LiberNT API tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the VerifyConsoleIoHandle rebuilt-client caller
# COPYRIGHT:   Copyright 2026 LiberNT

spec2def(kernel32_vcinewimport.dll kernel32_vcinewimport.spec)

add_library(kernel32_vcinewimport MODULE
    vcinewimport.c
    ${CMAKE_CURRENT_BINARY_DIR}/kernel32_vcinewimport.def)
set_module_type(kernel32_vcinewimport win32dll ENTRYPOINT 0)

# kernelbase ahead of kernel32 is the link order fresh console binaries such as
# cmd.exe use; the fixture proves that order still binds kernel32.dll.
add_importlibs(kernel32_vcinewimport kernelbase kernel32)
add_dependencies(kernel32_vcinewimport psdk)
add_rostests_file(TARGET kernel32_vcinewimport)
