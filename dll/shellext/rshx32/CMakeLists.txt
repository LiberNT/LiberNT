#[=[
PROJECT:     LiberNT Security Shell Extension
LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
PURPOSE:     Build rshx32
COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
]=]

spec2def(rshx32.dll rshx32.spec)

list(APPEND SOURCE
    filerights.c
    rshx32.cpp)

add_library(rshx32 MODULE
    ${SOURCE}
    rshx32.rc
    ${CMAKE_CURRENT_BINARY_DIR}/rshx32.def)

set_module_type(rshx32 win32dll UNICODE)
target_link_libraries(rshx32 uuid cpprt atl_classes)
add_delay_importlibs(rshx32 mpr)
add_importlibs(rshx32 aclui comctl32 shell32 shlwapi ole32 oleaut32 user32 advapi32 msvcrt kernel32)
add_cd_file(TARGET rshx32 DESTINATION reactos/system32 FOR all)
