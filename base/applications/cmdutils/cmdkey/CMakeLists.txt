#[=[
PROJECT:     LiberNT Credential Command
LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
PURPOSE:     Build cmdkey
COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
]=]

add_executable(cmdkey cmdkey.c cmdkey.rc)
set_module_type(cmdkey win32cui UNICODE)
target_link_libraries(cmdkey conutils)
add_importlibs(cmdkey advapi32 user32 msvcrt kernel32)
add_cd_file(TARGET cmdkey DESTINATION reactos/system32 FOR all)
