#[[
PROJECT:     LiberNT API tests
LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
PURPOSE:     Build the API tests of twinapi.dll
COPYRIGHT:   Copyright 2027 LiberNT
]]

add_executable(twinapi_apitest
    FrameworkInputPane.c
    VirtualDesktopManager.c
    testlist.c)
target_link_libraries(twinapi_apitest uuid)
set_module_type(twinapi_apitest win32cui)
add_importlibs(twinapi_apitest ole32 user32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET twinapi_apitest)
