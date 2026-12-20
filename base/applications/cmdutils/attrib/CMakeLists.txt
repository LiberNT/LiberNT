# PROJECT:     LiberNT Attrib Utility
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the attrib utility
# COPYRIGHT:   Copyright 2026 LiberNT

add_executable(attrib attrib.c attrib.rc)
set_module_type(attrib win32cui UNICODE)
add_importlibs(attrib lntcmd msvcrt kernel32)
add_cd_file(TARGET attrib DESTINATION reactos/system32 FOR all)
