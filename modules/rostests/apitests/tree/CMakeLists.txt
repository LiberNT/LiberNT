# PROJECT:     LiberNT API tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     tree.com API tests
# COPYRIGHT:   Copyright 2026 LiberNT

set(TREE_SOURCE_DIR ${REACTOS_SOURCE_DIR}/base/applications/cmdutils/tree)
file(GLOB tree_rc_deps ${TREE_SOURCE_DIR}/lang/*.*)
add_rc_deps(${TREE_SOURCE_DIR}/tree.rc ${tree_rc_deps})

if(MSVC)
    set(TREE_FORCE_INCLUDE "/FI${CMAKE_CURRENT_SOURCE_DIR}/tree_instrumented.h")
else()
    set(TREE_FORCE_INCLUDE -include ${CMAKE_CURRENT_SOURCE_DIR}/tree_instrumented.h)
endif()
set_source_files_properties(${TREE_SOURCE_DIR}/tree.c PROPERTIES COMPILE_OPTIONS "${TREE_FORCE_INCLUDE}")

add_executable(tree_apitest
    ownership.c
    testlist.c
    treealloc.c
    ${TREE_SOURCE_DIR}/tree.c
    ${TREE_SOURCE_DIR}/tree.rc)

target_include_directories(tree_apitest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${TREE_SOURCE_DIR})
set_module_type(tree_apitest win32cui)
target_compile_definitions(tree_apitest PRIVATE UNICODE _UNICODE)
add_importlibs(tree_apitest user32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET tree_apitest)
