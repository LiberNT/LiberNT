# PROJECT:     LiberNT API tests
# LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
# PURPOSE:     Build the msvcr120 API tests
# COPYRIGHT:   Copyright 2026 LiberNT

list(APPEND SOURCE
    X64Exports.c
    testlist.c)

add_executable(msvcr120_apitest ${SOURCE})
set_module_type(msvcr120_apitest win32cui)
add_importlibs(msvcr120_apitest msvcrt kernel32)
add_rostests_file(TARGET msvcr120_apitest)
