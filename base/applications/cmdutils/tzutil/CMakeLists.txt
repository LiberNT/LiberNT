# PROJECT:     LiberNT Time Zone Utility
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the time zone utility
# COPYRIGHT:   Copyright 2026 LiberNT

add_executable(tzutil tzutil.c tzutil.rc)
set_module_type(tzutil win32cui UNICODE)
add_importlibs(tzutil lntcmd advapi32 msvcrt kernel32)
add_cd_file(TARGET tzutil DESTINATION reactos/system32 FOR all)
