# PROJECT:     LiberNT API tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the VerifyConsoleIoHandle old-binding caller
# COPYRIGHT:   Copyright 2026 LiberNT

spec2def(kernel32_vcioldimport.dll kernel32_vcioldimport.spec)

# The fixture imports VerifyConsoleIoHandle from kernelbase.dll by name the way
# binaries built against pre-change LiberNT import libraries did. The symbol is
# private to the kernelbase binary now, so the import library no longer carries
# it and the fixture generates the historical import surface it links against.
generate_import_lib(libvcioldcompat kernelbase.dll kernelbase_vcioldcompat.spec "" "")

add_library(kernel32_vcioldimport MODULE
    vcioldimport.c
    ${CMAKE_CURRENT_BINARY_DIR}/kernel32_vcioldimport.def)
set_module_type(kernel32_vcioldimport win32dll ENTRYPOINT 0)
target_link_libraries(kernel32_vcioldimport libvcioldcompat)
add_dependencies(kernel32_vcioldimport psdk)
add_rostests_file(TARGET kernel32_vcioldimport)
