# PROJECT:     LiberNT API tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build file of the AVI file library API tests
# COPYRIGHT:   Copyright 2026 LiberNT

add_executable(avifil32_apitest AcmStream.c AviHeaders.c PaletteChanges.c StreamTime.c WaveFormat.c WaveWrite.c testlist.c)
target_link_libraries(avifil32_apitest ${PSEH_LIB})
set_module_type(avifil32_apitest win32cui)
add_importlibs(avifil32_apitest avifil32 ole32 msvcrt kernel32)
add_rostests_file(TARGET avifil32_apitest)
