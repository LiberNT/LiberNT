# PROJECT:     LiberNT API tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build file of the DirectMusic synthesizer API tests
# COPYRIGHT:   Copyright 2026 LiberNT

add_executable(dmsynth_apitest WaveDownload.c testlist.c)
set_module_type(dmsynth_apitest win32cui)
target_link_libraries(dmsynth_apitest uuid)
add_importlibs(dmsynth_apitest ole32 msvcrt kernel32)
add_rostests_file(TARGET dmsynth_apitest)
