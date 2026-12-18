# PROJECT:     LiberNT 3D Text Screen Saver
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the 3D text screen saver
# COPYRIGHT:   Copyright 2026 LiberNT

add_rc_deps(text3d.rc ${CMAKE_CURRENT_SOURCE_DIR}/res/icon_3dtext.ico)
add_executable(3dtext options.c scene.c text3d.c text3d.rc)
set_module_type(3dtext win32gui UNICODE)
set_target_properties(3dtext PROPERTIES OUTPUT_NAME "ssText3d" SUFFIX ".scr")
add_importlibs(3dtext opengl32 comdlg32 comctl32 user32 gdi32 advapi32 msvcrt kernel32)
add_cd_file(TARGET 3dtext DESTINATION reactos/system32 FOR all)
