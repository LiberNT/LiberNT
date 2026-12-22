# PROJECT:     LiberNT API tests
# LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
# PURPOSE:     Build the msvcp140 API tests
# COPYRIGHT:   Copyright 2026 LiberNT

list(APPEND SOURCE
    LocaleIds.c
    testlist.c)

add_executable(msvcp140_apitest ${SOURCE})
set_module_type(msvcp140_apitest win32cui)
add_importlibs(msvcp140_apitest msvcrt kernel32)
add_rostests_file(TARGET msvcp140_apitest)
