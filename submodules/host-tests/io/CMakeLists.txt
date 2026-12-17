# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     I/O manager host-test configuration
# COPYRIGHT:   Copyright 2026 LiberNT

find_program(IO_RESLIST_PYTHON3 NAMES python3 python)

if(IO_RESLIST_PYTHON3)
    set(IO_RESLIST_TEST_SOURCE ${CMAKE_CURRENT_BINARY_DIR}/reslist-generated.c)
    add_custom_command(
        OUTPUT ${IO_RESLIST_TEST_SOURCE}
        COMMAND ${IO_RESLIST_PYTHON3} ${CMAKE_CURRENT_SOURCE_DIR}/make_reslist_harness.py
                ${REACTOS_HOST_SOURCE_ROOT}/sdk/include/libernt/drivers/cmreslist.h
                ${REACTOS_HOST_SOURCE_ROOT}/ntos/io/iomgr/iorsrc.c
                ${CMAKE_CURRENT_SOURCE_DIR}/reslist_prelude.c
                ${CMAKE_CURRENT_SOURCE_DIR}/reslist_main.c
                ${IO_RESLIST_TEST_SOURCE}
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/make_reslist_harness.py
                ${CMAKE_CURRENT_SOURCE_DIR}/reslist_prelude.c
                ${CMAKE_CURRENT_SOURCE_DIR}/reslist_main.c
                ${REACTOS_HOST_SOURCE_ROOT}/sdk/include/libernt/drivers/cmreslist.h
                ${REACTOS_HOST_SOURCE_ROOT}/ntos/io/iomgr/iorsrc.c
        COMMENT "Extracting the resource-list walkers and size computation verbatim")

    add_executable(io_resource_list_size ${IO_RESLIST_TEST_SOURCE})
    target_compile_features(io_resource_list_size PRIVATE c_std_99)
    target_compile_options(io_resource_list_size PRIVATE -fshort-wchar -Wall -Wno-unused-function -Wno-multichar -g
        -O1 -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(io_resource_list_size PRIVATE -fsanitize=address,undefined)
    add_test(NAME io.resource_list_size COMMAND io_resource_list_size)
    set_tests_properties(io.resource_list_size PROPERTIES TIMEOUT 20)
endif()
