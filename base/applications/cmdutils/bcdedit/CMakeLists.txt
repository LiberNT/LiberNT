# PROJECT:     LiberNT Boot Configuration Data Store Editor
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Builds the bcdedit command line tool
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

add_executable(bcdedit bcdedit.c bcdedit.rc)
set_module_type(bcdedit win32cui UNICODE)
target_link_libraries(bcdedit conutils bcddev)
add_importlibs(bcdedit advapi32 ole32 msvcrt kernel32 ntdll)
add_cd_file(TARGET bcdedit DESTINATION reactos/system32 FOR all)
