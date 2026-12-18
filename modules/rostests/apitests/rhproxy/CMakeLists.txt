# PROJECT:     LiberNT API tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the Resource Hub proxy API tests
# COPYRIGHT:   Copyright 2026 LiberNT

list(APPEND SOURCE
    rhproxy.c
    testlist.c)

add_executable(rhproxy_apitest ${SOURCE})
set_module_type(rhproxy_apitest win32cui)
add_importlibs(rhproxy_apitest cfgmgr32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET rhproxy_apitest)
