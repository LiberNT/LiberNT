# PROJECT:     LiberNT Timeout Utility
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the timeout utility
# COPYRIGHT:   Copyright 2026 LiberNT

add_executable(timeout timeout.c timeout.rc)
set_module_type(timeout win32cui UNICODE)
add_importlibs(timeout lntcmd msvcrt kernel32)
add_cd_file(TARGET timeout DESTINATION reactos/system32 FOR all)
