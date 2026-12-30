# PROJECT:     LiberNT Hostname Command
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the hostname command
# COPYRIGHT:   Copyright 2026 LiberNT

add_executable(hostname hostname.c hostname.rc)
set_module_type(hostname win32cui UNICODE)
add_importlibs(hostname ws2_32 msvcrt kernel32 user32)
add_cd_file(TARGET hostname DESTINATION reactos/system32 FOR all)
