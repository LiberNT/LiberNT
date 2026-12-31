
add_rc_deps(iexplore.rc
    ${CMAKE_CURRENT_SOURCE_DIR}/resource.h
    ${CMAKE_CURRENT_SOURCE_DIR}/lang/en-US.rc
    ${CMAKE_CURRENT_SOURCE_DIR}/res/google.ico
    ${CMAKE_CURRENT_SOURCE_DIR}/res/duckduckgo.ico
    ${REACTOS_SOURCE_DIR}/base/shell/shellframe/res/icons/ic_fluent_dismiss_12_regular.svg)
add_executable(iexplore
    main.c
    bookmarks.c
    browser.c
    console.c
    downloads.c
    html.c
    glyph.cpp
    plainview.c
    recent.c
    startpage.c
    iexplore.rc)
set_module_type(iexplore win32gui UNICODE)
target_link_libraries(iexplore shellframe cpprt)
add_importlibs(iexplore winhttp gdiplus uxtheme dwmapi comctl32 comdlg32 shlwapi user32 gdi32 shell32 msvcrt kernel32 ole32)
target_link_libraries(iexplore uuid)
add_cd_file(TARGET iexplore DESTINATION "Program Files/Internet Explorer" FOR all)
