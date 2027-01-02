# PROJECT:     LiberNT API tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build file of the video codec API tests
# COPYRIGHT:   Copyright 2026 LiberNT

add_executable(msvfw32_apitest CinepakFrames.c RleInputDepth.c YuvFrames.c testlist.c)
set_module_type(msvfw32_apitest win32cui)
add_importlibs(msvfw32_apitest msvfw32 msvcrt kernel32)
add_rostests_file(TARGET msvfw32_apitest)
