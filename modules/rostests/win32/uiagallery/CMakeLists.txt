# PROJECT:     LiberNT regression tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Standard-control gallery and UI Automation tree dumper
# COPYRIGHT:   Copyright 2026 LiberNT

add_executable(uiagallery uiagallery.c uiagallery.rc)
set_module_type(uiagallery win32gui UNICODE)
add_importlibs(uiagallery uiautomationcore comctl32 oleacc oleaut32 ole32 shell32 user32 gdi32 msvcrt kernel32)
target_link_libraries(uiagallery uuid)
add_rostests_file(TARGET uiagallery SUBDIR suppl)
