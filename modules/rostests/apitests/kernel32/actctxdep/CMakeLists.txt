# PROJECT:     LiberNT API tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Application with a private assembly dependency for the process activation context checks
# COPYRIGHT:   Copyright 2026 LiberNT

add_library(kernel32_actctxdep MODULE dep.c dep.rc)
set_module_type(kernel32_actctxdep win32dll)
set_entrypoint(kernel32_actctxdep DllMain 12)
add_importlibs(kernel32_actctxdep kernel32 ntdll)
add_rostests_file(TARGET kernel32_actctxdep)

add_executable(kernel32_actctxchild child.c child.rc)
set_module_type(kernel32_actctxchild win32cui)
add_importlibs(kernel32_actctxchild msvcrt kernel32 ntdll)
add_rostests_file(TARGET kernel32_actctxchild)
