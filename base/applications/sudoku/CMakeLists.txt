
project(sudoku)

list(APPEND SOURCE
    board.cpp
    game.cpp
    layout.cpp
    main.cpp
    painter.cpp
    scene.cpp)

add_self_test(SOURCE
    apitests/launch.cpp
    apitests/playing.cpp
    apitests/puzzles.cpp
    apitests/space.cpp)

file(GLOB sudoku_rc_deps res/*.* res/icons/*.*)
add_rc_deps(sudoku.rc ${sudoku_rc_deps})
add_executable(sudoku ${SOURCE} sudoku.rc)
set_module_type(sudoku win32gui UNICODE)
target_link_libraries(sudoku plutovg cpprt uuid)
add_importlibs(sudoku advapi32 user32 gdi32 shell32 comctl32 dwmapi uxtheme msvcrt kernel32 ntdll)
add_cd_file(TARGET sudoku DESTINATION libernt/system32 FOR all)
