#[=[
PROJECT:     LiberNT Previous Versions Shell Extension
LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
PURPOSE:     Build twext
COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
]=]

spec2def(twext.dll twext.spec)

list(APPEND SOURCE
    twext.cpp
    versions.c)

add_library(twext MODULE
    ${SOURCE}
    twext.rc
    ${CMAKE_CURRENT_BINARY_DIR}/twext.def)

set_module_type(twext win32dll UNICODE)
target_link_libraries(twext uuid cpprt atl_classes)
add_delay_importlibs(twext mpr)
add_importlibs(twext comctl32 shell32 shlwapi ole32 oleaut32 user32 advapi32 msvcrt kernel32 ntdll)
add_cd_file(TARGET twext DESTINATION reactos/system32 FOR all)
