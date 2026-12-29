
set(SUDOKU_DIR ${REACTOS_SOURCE_DIR}/base/applications/sudoku)

include_directories(${SUDOKU_DIR})

add_executable(sudoku_apitest
    launch.cpp
    playing.cpp
    puzzles.cpp
    space.cpp
    testlist.c
    ${SUDOKU_DIR}/board.cpp
    ${SUDOKU_DIR}/game.cpp
    ${SUDOKU_DIR}/layout.cpp
    ${SUDOKU_DIR}/painter.cpp
    ${SUDOKU_DIR}/scene.cpp)
set_module_type(sudoku_apitest win32cui)
target_link_libraries(sudoku_apitest plutovg cpprt uuid)
add_importlibs(sudoku_apitest advapi32 user32 gdi32 msvcrt kernel32)
add_rostests_file(TARGET sudoku_apitest)
