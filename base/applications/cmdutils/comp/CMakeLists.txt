# PROJECT:     LiberNT Comp Utility
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the comp utility
# COPYRIGHT:   Copyright 2026 LiberNT

add_executable(comp comp.c comp.rc)
set_module_type(comp win32cui UNICODE)
add_importlibs(comp msvcrt kernel32 user32)
add_cd_file(TARGET comp DESTINATION reactos/system32 FOR all)
