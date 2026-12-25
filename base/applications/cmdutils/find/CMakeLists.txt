# PROJECT:     LiberNT Find Command
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the find command
# COPYRIGHT:   Copyright 2026 LiberNT

add_executable(find find.c find.rc)
set_module_type(find win32cui UNICODE)
add_importlibs(find msvcrt kernel32 user32 advapi32)
add_cd_file(TARGET find DESTINATION reactos/system32 FOR all)
