# PROJECT:     LiberNT API tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build file of the DirectMusic interactive engine API tests
# COPYRIGHT:   Copyright 2026 LiberNT

add_executable(dmime_apitest LyricsTrack.c WaveFile.c testlist.c)
target_link_libraries(dmime_apitest uuid)
set_module_type(dmime_apitest win32cui)
add_importlibs(dmime_apitest ole32 msvcrt kernel32)
add_rostests_file(TARGET dmime_apitest)
