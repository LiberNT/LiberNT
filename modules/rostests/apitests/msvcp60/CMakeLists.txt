# PROJECT:     LiberNT API tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the msvcp60 API tests
# COPYRIGHT:   Copyright 2026 LiberNT

list(APPEND SOURCE
    CharTraits.c
    DataExports.c
    OldNames.c
    testlist.c)

add_executable(msvcp60_apitest ${SOURCE})
set_module_type(msvcp60_apitest win32cui)
target_link_libraries(msvcp60_apitest ${PSEH_LIB})
add_importlibs(msvcp60_apitest msvcrt kernel32)
add_rostests_file(TARGET msvcp60_apitest)
