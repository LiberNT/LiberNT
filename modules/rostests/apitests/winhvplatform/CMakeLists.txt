#
# PROJECT:     LiberNT API tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build rules of the Windows Hypervisor Platform tests
# COPYRIGHT:   Copyright 2026 LiberNT
#

list(APPEND SOURCE
    RunVirtualProcessor.c
    testlist.c)

add_rostests_file(TARGET winhvplatform_apitest)
add_executable(winhvplatform_apitest ${SOURCE})
set_module_type(winhvplatform_apitest win32cui)
add_importlibs(winhvplatform_apitest winhvplatform msvcrt kernel32 ntdll)
