# PROJECT:     LiberNT More Command
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the more command
# COPYRIGHT:   Copyright 2026 LiberNT

add_executable(more more.c more.rc)
set_module_type(more win32cui UNICODE)
add_importlibs(more advapi32 msvcrt kernel32 user32)
set_target_properties(more PROPERTIES SUFFIX ".com")
add_cd_file(TARGET more DESTINATION reactos/system32 FOR all)
