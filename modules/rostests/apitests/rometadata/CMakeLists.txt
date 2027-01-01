# PROJECT:     LiberNT API tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build file of the metadata library API tests
# COPYRIGHT:   Copyright 2026 LiberNT

add_executable(rometadata_apitest
    ColumnTokens.c
    DamagedFiles.c
    FindNames.c
    image.c
    NameEncoding.c
    TableSizes.c
    testlist.c)
target_link_libraries(rometadata_apitest uuid ${PSEH_LIB})
set_module_type(rometadata_apitest win32cui)
add_importlibs(rometadata_apitest rometadata msvcrt kernel32)
add_rostests_file(TARGET rometadata_apitest)
