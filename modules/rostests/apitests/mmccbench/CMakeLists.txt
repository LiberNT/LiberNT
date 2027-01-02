# PROJECT:     LiberNT API tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the mmccbench command and error-path tests
# COPYRIGHT:   Copyright 2026 Michael Burch <me@michaelburch.net>
#              Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>

include_directories(${LIBERNT_SOURCE_DIR}/base/applications/cmdutils/mmccbench)

add_executable(mmccbench_apitest
    commandline.c
    ErrorPathCleanup.c
    testlist.c)

set_module_type(mmccbench_apitest win32cui)
add_importlibs(mmccbench_apitest msvcrt kernel32 ntdll)
add_rostests_file(TARGET mmccbench_apitest)
