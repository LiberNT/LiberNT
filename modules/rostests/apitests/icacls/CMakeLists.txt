# PROJECT:     LiberNT
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the icacls test
# COPYRIGHT:   Copyright 2026 LiberNT

add_executable(icacls_apitest icacls.c testlist.c)
target_include_directories(icacls_apitest PRIVATE ${REACTOS_SOURCE_DIR}/modules/rostests/apitests/include)
set_module_type(icacls_apitest win32cui)
add_importlibs(icacls_apitest advapi32 msvcrt kernel32)
add_rostests_file(TARGET icacls_apitest)
