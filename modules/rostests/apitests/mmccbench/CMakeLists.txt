# PROJECT:     LiberNT API tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the mmccbench command tests
# COPYRIGHT:   Copyright 2026 Michael Burch <me@michaelburch.net>

add_executable(mmccbench_apitest commandline.c testlist.c)
set_module_type(mmccbench_apitest win32cui)
add_importlibs(mmccbench_apitest msvcrt kernel32)
add_rostests_file(TARGET mmccbench_apitest)
