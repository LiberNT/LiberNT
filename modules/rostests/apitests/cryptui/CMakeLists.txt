# PROJECT:     LiberNT
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the cryptui tests
# COPYRIGHT:   Copyright 2026 LiberNT

add_executable(cryptui_apitest DigitalSign.c testlist.c)
set_module_type(cryptui_apitest win32cui)
add_importlibs(cryptui_apitest cryptui crypt32 ncrypt advapi32 msvcrt kernel32)
add_rostests_file(TARGET cryptui_apitest)
