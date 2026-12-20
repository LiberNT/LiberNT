# PROJECT:     LiberNT Sort Utility
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the sort utility
# COPYRIGHT:   Copyright 2026 LiberNT

add_executable(sort sort.c sort.rc)
set_module_type(sort win32cui UNICODE)
add_importlibs(sort lntcmd advapi32 msvcrt kernel32)
add_cd_file(TARGET sort DESTINATION reactos/system32 FOR all)
