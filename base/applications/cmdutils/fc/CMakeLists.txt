# PROJECT:     LiberNT File Compare Utility
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the fc utility
# COPYRIGHT:   Copyright 2026 LiberNT

add_executable(fc fc.c fc.rc)
set_module_type(fc win32cui UNICODE)
add_importlibs(fc msvcrt kernel32 user32)
add_cd_file(TARGET fc DESTINATION reactos/system32 FOR all)
