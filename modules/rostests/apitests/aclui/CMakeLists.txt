#[=[
PROJECT:     LiberNT API tests
LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
PURPOSE:     Build the aclui API tests
COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
]=]

list(APPEND SOURCE
    regedit.c
    FileSecurity.c
    RegeditSecurity.c
    SecurityPage.c
    testlist.c)

set_source_files_properties(regedit.c PROPERTIES
    INCLUDE_DIRECTORIES ${REACTOS_SOURCE_DIR}/base/applications/regedit
    COMPILE_DEFINITIONS "UNICODE;_UNICODE")
add_executable(aclui_apitest ${SOURCE})
target_link_libraries(aclui_apitest wine uuid ${PSEH_LIB})
set_module_type(aclui_apitest win32cui)
add_importlibs(aclui_apitest aclui shell32 comctl32 gdi32 ole32 user32 advapi32 msvcrt kernel32)
add_rostests_file(TARGET aclui_apitest)
