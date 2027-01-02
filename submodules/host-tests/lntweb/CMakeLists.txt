# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Web view page script host test (QuickJS, linkedom and the browser bootstrap)
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

set(QUICKJS_DIR ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/3rdparty/quickjs)
add_executable(lntweb_script
    test.c
    ${QUICKJS_DIR}/dtoa.c
    ${QUICKJS_DIR}/libregexp.c
    ${QUICKJS_DIR}/libunicode.c
    ${QUICKJS_DIR}/quickjs.c)
target_include_directories(lntweb_script PRIVATE ${QUICKJS_DIR} ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/lntweb)
target_compile_definitions(lntweb_script PRIVATE _GNU_SOURCE)
set_source_files_properties(${QUICKJS_DIR}/dtoa.c ${QUICKJS_DIR}/libregexp.c ${QUICKJS_DIR}/libunicode.c
    ${QUICKJS_DIR}/quickjs.c PROPERTIES COMPILE_OPTIONS -w)
set_source_files_properties(test.c PROPERTIES COMPILE_OPTIONS "-Wall;-Wextra")
find_library(MATH_LIBRARY m)
if(MATH_LIBRARY)
    target_link_libraries(lntweb_script PRIVATE ${MATH_LIBRARY})
endif()
find_package(Threads REQUIRED)
target_link_libraries(lntweb_script PRIVATE Threads::Threads)

find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(LNTWEB_DIR ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/lntweb)
set(LNTWEB_LAYOUT ${CMAKE_CURRENT_BINARY_DIR}/ielayout.json)
set(LNTWEB_IDL ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/psdk/mshtml.idl)
file(GLOB LNTWEB_LAYOUT_SOURCES CONFIGURE_DEPENDS ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/mshtml/*.c)
file(GLOB LNTWEB_LAYOUT_IDLS CONFIGURE_DEPENDS ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/mshtml/*.idl)
add_custom_command(
    OUTPUT ${LNTWEB_LAYOUT}
    COMMAND ${Python3_EXECUTABLE} ${LNTWEB_DIR}/genbridges.py --layout ${LNTWEB_LAYOUT} ${LNTWEB_LAYOUT_SOURCES} -- ${LNTWEB_IDL} ${LNTWEB_LAYOUT_IDLS}
    DEPENDS ${LNTWEB_DIR}/genbridges.py ${LNTWEB_DIR}/ielayout_extra.txt ${LNTWEB_LAYOUT_SOURCES} ${LNTWEB_IDL} ${LNTWEB_LAYOUT_IDLS})
add_custom_target(lntweb_layout DEPENDS ${LNTWEB_LAYOUT})
add_dependencies(lntweb_script lntweb_layout)
add_test(NAME lntweb.script COMMAND lntweb_script
    ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/3rdparty/linkedom/linkedom.js ${LNTWEB_DIR}/bootstrap.js ${LNTWEB_LAYOUT})

enable_language(CXX)
host_c_test(NAME lntweb.gate SOURCE gate-test.cpp COMPONENT explorer)

add_executable(lntweb_limit limit-test.cpp)
target_include_directories(lntweb_limit PRIVATE ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/lntweb)
target_compile_features(lntweb_limit PRIVATE cxx_std_17)
target_compile_options(lntweb_limit PRIVATE -Wall -Wextra)
add_test(NAME lntweb.limit COMMAND lntweb_limit)
add_subdirectory(engine)
add_subdirectory(vector)

add_executable(lntweb_picture picture-test.cpp)
target_include_directories(lntweb_picture PRIVATE ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/lntweb)
target_compile_features(lntweb_picture PRIVATE cxx_std_17)
target_compile_options(lntweb_picture PRIVATE -Wall -Wextra)
add_test(NAME lntweb.picture COMMAND lntweb_picture)

add_executable(lntweb_ahead ahead-test.cpp)
target_include_directories(lntweb_ahead PRIVATE ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/lntweb)
target_compile_features(lntweb_ahead PRIVATE cxx_std_17)
target_compile_options(lntweb_ahead PRIVATE -Wall -Wextra)
add_test(NAME lntweb.ahead COMMAND lntweb_ahead)

add_executable(lntweb_address address-test.cpp)
target_include_directories(lntweb_address PRIVATE ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/lntweb)
target_compile_features(lntweb_address PRIVATE cxx_std_17)
target_compile_options(lntweb_address PRIVATE -Wall -Wextra)
add_test(NAME lntweb.address COMMAND lntweb_address)

add_executable(lntweb_request request-test.cpp)
target_include_directories(lntweb_request PRIVATE ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/lntweb)
target_compile_features(lntweb_request PRIVATE cxx_std_17)
target_compile_options(lntweb_request PRIVATE -Wall -Wextra)
add_test(NAME lntweb.request COMMAND lntweb_request)

add_executable(lntweb_pace pace-test.cpp)
target_include_directories(lntweb_pace PRIVATE ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/lntweb)
target_compile_features(lntweb_pace PRIVATE cxx_std_17)
target_compile_options(lntweb_pace PRIVATE -Wall -Wextra)
add_test(NAME lntweb.pace COMMAND lntweb_pace)

add_executable(lntweb_measured measured-test.cpp)
target_include_directories(lntweb_measured PRIVATE ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/lntweb)
target_compile_features(lntweb_measured PRIVATE cxx_std_17)
target_compile_options(lntweb_measured PRIVATE -Wall -Wextra)
add_test(NAME lntweb.measured COMMAND lntweb_measured)

add_executable(lntweb_timers timers-test.cpp)
target_include_directories(lntweb_timers PRIVATE ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/lntweb)
target_compile_features(lntweb_timers PRIVATE cxx_std_17)
target_compile_options(lntweb_timers PRIVATE -Wall -Wextra)
add_test(NAME lntweb.timers COMMAND lntweb_timers)

add_executable(lntweb_width width-test.cpp)
target_include_directories(lntweb_width PRIVATE ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/lntweb)
target_compile_features(lntweb_width PRIVATE cxx_std_17)
target_compile_options(lntweb_width PRIVATE -Wall -Wextra)
add_test(NAME lntweb.width COMMAND lntweb_width)

add_executable(lntweb_field field-test.cpp)
target_include_directories(lntweb_field PRIVATE ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/lntweb)
target_compile_features(lntweb_field PRIVATE cxx_std_17)
target_compile_options(lntweb_field PRIVATE -Wall -Wextra)
add_test(NAME lntweb.field COMMAND lntweb_field)

add_executable(lntweb_pagescripts pagescripts-test.cpp)
target_include_directories(lntweb_pagescripts PRIVATE ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/lntweb)
target_compile_features(lntweb_pagescripts PRIVATE cxx_std_17)
target_compile_options(lntweb_pagescripts PRIVATE -Wall -Wextra)
add_test(NAME lntweb.pagescripts COMMAND lntweb_pagescripts)

set(LITEHTML_DIR ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/3rdparty/litehtml)
file(GLOB LITEHTML_SOURCES CONFIGURE_DEPENDS ${LITEHTML_DIR}/src/*.cpp ${LITEHTML_DIR}/src/gumbo/src/*.c)
set_source_files_properties(${LITEHTML_SOURCES} PROPERTIES COMPILE_OPTIONS -w)
add_executable(lntweb_page layout-test.cpp ${LITEHTML_SOURCES})
target_include_directories(lntweb_page PRIVATE ${LITEHTML_DIR}/include ${LITEHTML_DIR}/include/litehtml ${LITEHTML_DIR}/src
    ${LITEHTML_DIR}/src/gumbo/src ${LNTWEB_DIR})
target_compile_features(lntweb_page PRIVATE cxx_std_17)
target_compile_options(lntweb_page PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-include$<SEMICOLON>cstdlib>)
add_test(NAME lntweb.layout COMMAND lntweb_page)

set(PLUTOVG_DIR ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/3rdparty/plutovg)
set(LUNASVG_DIR ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/3rdparty/lunasvg)
file(GLOB PLUTOVG_SOURCES CONFIGURE_DEPENDS ${PLUTOVG_DIR}/source/*.c)
file(GLOB LUNASVG_SOURCES CONFIGURE_DEPENDS ${LUNASVG_DIR}/source/*.cpp)
set_source_files_properties(${PLUTOVG_SOURCES} ${LUNASVG_SOURCES} PROPERTIES COMPILE_OPTIONS -w)
add_executable(lntweb_drawing paint-test.cpp ${LNTWEB_DIR}/effects.cpp ${LITEHTML_SOURCES} ${PLUTOVG_SOURCES} ${LUNASVG_SOURCES})
target_include_directories(lntweb_drawing PRIVATE ${LITEHTML_DIR}/include ${LITEHTML_DIR}/include/litehtml ${LITEHTML_DIR}/src
    ${LITEHTML_DIR}/src/gumbo/src ${LNTWEB_DIR} ${PLUTOVG_DIR}/include ${PLUTOVG_DIR}/source ${LUNASVG_DIR}/include
    ${LUNASVG_DIR}/source)
target_compile_definitions(lntweb_drawing PRIVATE PLUTOVG_BUILD PLUTOVG_BUILD_STATIC LUNASVG_BUILD LUNASVG_BUILD_STATIC
    PLUTOVG_DISABLE_FONT_FACE_CACHE_LOAD LUNASVG_DISABLE_LOAD_SYSTEM_FONTS)
target_compile_features(lntweb_drawing PRIVATE cxx_std_17)
target_compile_options(lntweb_drawing PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-include$<SEMICOLON>cstdlib>)
if(MATH_LIBRARY)
    target_link_libraries(lntweb_drawing PRIVATE ${MATH_LIBRARY})
endif()
add_test(NAME lntweb.paint COMMAND lntweb_drawing)
