#[=[
PROJECT:     LiberNT API tests
LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
PURPOSE:     Build the aclui API tests
COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
]=]
list(APPEND SOURCE
    SelectNames.c
    testlist.c)

add_executable(objsel_apitest ${SOURCE})
target_link_libraries(objsel_apitest wine uuid)
set_module_type(objsel_apitest win32cui)
add_importlibs(objsel_apitest netapi32 user32 comctl32 ole32 oleaut32 advapi32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET objsel_apitest)
