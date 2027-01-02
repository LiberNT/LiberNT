# PROJECT:     LiberNT API tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the tapi32.dll API tests
# COPYRIGHT:   Copyright 2026 Piery Garot <piery@garot.net>

list(APPEND SOURCE
    lineConfigDialogEdit.c
    testlist.c)

add_executable(tapi32_apitest ${SOURCE})
target_link_libraries(tapi32_apitest wine ${PSEH_LIB})
set_module_type(tapi32_apitest win32cui)
add_importlibs(tapi32_apitest tapi32 user32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET tapi32_apitest)
