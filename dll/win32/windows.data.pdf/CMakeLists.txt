#
# PROJECT:     LiberNT PDF runtime
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build rules of windows.data.pdf.dll
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
#

spec2def(windows.data.pdf.dll windows.data.pdf.spec ADD_IMPORTLIB)

list(APPEND SOURCE
    renderer.c
    ${CMAKE_CURRENT_BINARY_DIR}/windows.data.pdf.def)

add_library(windows_data_pdf MODULE ${SOURCE} windows.data.pdf.rc)
set_target_properties(windows_data_pdf PROPERTIES OUTPUT_NAME "windows.data.pdf")
set_module_type(windows_data_pdf win32dll UNICODE)
target_link_libraries(windows_data_pdf uuid)
add_importlibs(windows_data_pdf msvcrt kernel32 ntdll)
add_dependencies(windows_data_pdf psdk)
add_cd_file(TARGET windows_data_pdf DESTINATION reactos/system32 FOR all)
