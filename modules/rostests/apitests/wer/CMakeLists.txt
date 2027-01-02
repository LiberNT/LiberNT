#[[
PROJECT:     LiberNT API tests
LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
PURPOSE:     Build the API tests of wer.dll
COPYRIGHT:   Copyright 2027 LiberNT
]]

add_executable(wer_apitest
    ApplicationErrorEvent.c
    testlist.c)
set_module_type(wer_apitest win32cui)
add_importlibs(wer_apitest msvcrt kernel32 ntdll)
add_rostests_file(TARGET wer_apitest)
