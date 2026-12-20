# PROJECT:     LiberNT API tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the tests of the standalone update installer
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

add_executable(wusa_apitest ExitCode.c testlist.c)
set_module_type(wusa_apitest win32cui)
add_importlibs(wusa_apitest msvcrt kernel32)
add_rostests_file(TARGET wusa_apitest)
