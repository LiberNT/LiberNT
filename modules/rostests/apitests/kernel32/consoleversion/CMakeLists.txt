# PROJECT:     LiberNT API tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Console application with a Windows 10 manifest for the version checks
# COPYRIGHT:   Copyright 2026 LiberNT

add_executable(kernel32_consoleversion child.c child.rc)
set_module_type(kernel32_consoleversion win32cui SUBSYSTEM_VERSION 6.00)
if(MSVC)
    target_link_options(kernel32_consoleversion PRIVATE /OSVERSION:6.0)
else()
    target_link_options(kernel32_consoleversion PRIVATE -Wl,--major-os-version,6 -Wl,--minor-os-version,0)
endif()
add_importlibs(kernel32_consoleversion msvcrt kernel32 ntdll)
add_rostests_file(TARGET kernel32_consoleversion)
