# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Help file reader host tests
# COPYRIGHT:   Copyright 2026 LiberNT

set(ITSS_SOURCE_DIR ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/itss)
set(ITSS_STUB_DIR ${CMAKE_CURRENT_BINARY_DIR}/include)
foreach(Header windef.h winbase.h winnls.h)
    file(WRITE ${ITSS_STUB_DIR}/${Header} "#include \"hostwin.h\"\n")
endforeach()

add_library(itss_reader STATIC ${ITSS_SOURCE_DIR}/chm_lib.c ${ITSS_SOURCE_DIR}/lzx.c)
target_include_directories(itss_reader PUBLIC ${ITSS_STUB_DIR} ${CMAKE_CURRENT_SOURCE_DIR} ${ITSS_SOURCE_DIR}
                           ${REACTOS_HOST_SOURCE_ROOT}/modules/rostests/apitests/itss)
target_compile_options(itss_reader PUBLIC -std=gnu11 -g -O1 -fshort-wchar -fno-builtin-wcslen -fno-omit-frame-pointer -fno-strict-aliasing
                       -fsanitize=address)
target_compile_options(itss_reader PRIVATE -w)
target_link_options(itss_reader PUBLIC -fsanitize=address)

add_executable(itss_help_file t_help_file.c)
target_compile_options(itss_help_file PRIVATE -Wall -Wextra -Werror)
target_link_libraries(itss_help_file PRIVATE itss_reader)
add_test(NAME itss.help_file COMMAND itss_help_file)
set_tests_properties(itss.help_file PROPERTIES TIMEOUT 60)
