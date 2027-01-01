# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
# PURPOSE:     DirectComposition host tests
# COPYRIGHT:   Copyright 2026 LiberNT

add_executable(dcomp_expression t_expression.c)
target_include_directories(dcomp_expression PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include ${REACTOS_HOST_SOURCE_ROOT}/dll/directx/wine/dcomp)
target_compile_options(dcomp_expression PRIVATE -std=gnu11 -g -O1 -fshort-wchar -Wall)
target_link_libraries(dcomp_expression PRIVATE m)
add_test(NAME dcomp.expression COMMAND dcomp_expression)
set_tests_properties(dcomp.expression PROPERTIES TIMEOUT 60)
