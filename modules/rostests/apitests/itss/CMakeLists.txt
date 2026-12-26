# PROJECT:     LiberNT API tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build file of the help file API tests
# COPYRIGHT:   Copyright 2026 LiberNT

add_executable(itss_apitest HelpFiles.c testlist.c)
target_link_libraries(itss_apitest uuid)
set_module_type(itss_apitest win32cui)
add_importlibs(itss_apitest ole32 msvcrt kernel32)
add_dependencies(itss_apitest wineheaders)
add_rostests_file(TARGET itss_apitest)
