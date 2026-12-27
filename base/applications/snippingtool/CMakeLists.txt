# SPDX-License-Identifier: GPL-3.0-or-later

project(snippingtool)

list(APPEND SOURCE
    theme.c
    render.c
    icons.c
    controls.c
    menu.c
    dialogs.c
    capture.c
    canvas.c
    options.c
    main.c
    app.h)

file(GLOB snippingtool_icon_deps
    res/icons/*.ico
    res/icons/light/*.ico
    res/icons/dark/*.ico)

add_rc_deps(snippingtool.rc
    ${CMAKE_CURRENT_SOURCE_DIR}/resource.h
    ${CMAKE_CURRENT_SOURCE_DIR}/res/snippingtool.exe.manifest
    ${snippingtool_icon_deps})

add_executable(snippingtool ${SOURCE} snippingtool.rc)
set_module_type(snippingtool win32gui UNICODE)
target_link_libraries(snippingtool uuid)
add_importlibs(snippingtool advapi32 user32 gdi32 gdiplus shlwapi ole32 comctl32 comdlg32 dwmapi uxtheme msvcrt kernel32 ntdll)
add_pch(snippingtool app.h SOURCE)
add_cd_file(TARGET snippingtool DESTINATION reactos/system32 FOR all)
