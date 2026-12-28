# PROJECT:     LiberNT API tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the EVR API tests
# COPYRIGHT:   Copyright 2026 LiberNT


list(APPEND SOURCE
    FilterRenderService.c
    testlist.c)

add_executable(evr_apitest ${SOURCE})
target_link_libraries(evr_apitest strmiids mfuuid dxguid uuid)
set_module_type(evr_apitest win32cui)
add_importlibs(evr_apitest mfplat d3d9 dxva2 user32 ole32 msvcrt kernel32)
add_rostests_file(TARGET evr_apitest)
