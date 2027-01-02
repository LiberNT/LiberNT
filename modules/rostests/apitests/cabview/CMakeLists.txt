# PROJECT:     LiberNT API tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the cabinet folder tests
# COPYRIGHT:   Copyright 2026 LiberNT

add_executable(cabview_apitest ExtractPaths.c LongCabinetName.c SplitCabinet.c testlist.c)
target_link_libraries(cabview_apitest uuid)
set_module_type(cabview_apitest win32cui)
add_importlibs(cabview_apitest shell32 shlwapi ole32 user32 msvcrt kernel32)
add_rostests_file(TARGET cabview_apitest)
