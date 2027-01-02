# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     DirectComposition host tests
# COPYRIGHT:   Copyright 2026 LiberNT

add_executable(dcomp_expression t_expression.c)
target_include_directories(dcomp_expression PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include ${REACTOS_HOST_SOURCE_ROOT}/dll/directx/wine/dcomp)
target_compile_options(dcomp_expression PRIVATE -std=gnu11 -g -O1 -fshort-wchar -Wall)
target_link_libraries(dcomp_expression PRIVATE m)
add_test(NAME dcomp.expression COMMAND dcomp_expression)
set_tests_properties(dcomp.expression PROPERTIES TIMEOUT 60)

host_c_test(NAME dcomp.composition SOURCE t_composition.c COMPONENT dcomp
            SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/dll/directx/wine/dcomp/expression.c
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/winrt DEFINES _WINSOCKAPI_ _WINSOCK2API_ __WINE_D3DUKMDT_H LIBS m)
