# PROJECT:     LiberNT
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the Windows PowerShell launcher
# COPYRIGHT:   Copyright 2026 LiberNT

list(APPEND SOURCE
    powershell.c
    pscmdline.c
    pssettings.c)

add_executable(powershell ${SOURCE} powershell.rc)
set_module_type(powershell win32cui UNICODE)
target_link_libraries(powershell conutils)
add_importlibs(powershell advapi32 msvcrt kernel32 ntdll)
add_cd_file(TARGET powershell DESTINATION reactos/system32/WindowsPowerShell/v1.0 FOR all)
