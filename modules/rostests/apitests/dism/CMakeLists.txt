# PROJECT:     LiberNT API tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the DISM command-line API test
# COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>

add_executable(dism_apitest ServicingHelp.c testlist.c)
set_module_type(dism_apitest win32cui)
add_importlibs(dism_apitest msvcrt kernel32)
add_rostests_file(TARGET dism_apitest)
