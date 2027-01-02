# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Cabinet manager host-test build configuration
# COPYRIGHT:   Copyright 2027 LiberNT

enable_language(CXX)
find_package(ZLIB REQUIRED)

set(CABMAN_DIR ${LIBERNT_HOST_SOURCE_ROOT}/sdk/tools/cabman)
add_executable(cabman_under_test
    ${CABMAN_DIR}/CCFDATAStorage.cxx
    ${CABMAN_DIR}/cabinet.cxx
    ${CABMAN_DIR}/cabman.cxx
    ${CABMAN_DIR}/dfp.cxx
    ${CABMAN_DIR}/mszip.cxx
    ${CABMAN_DIR}/raw.cxx)
target_compile_features(cabman_under_test PRIVATE cxx_std_11)
target_include_directories(cabman_under_test PRIVATE ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/host)
target_compile_options(cabman_under_test PRIVATE -g -fsanitize=address)
target_link_options(cabman_under_test PRIVATE -fsanitize=address)
target_link_libraries(cabman_under_test PRIVATE ZLIB::ZLIB)

add_executable(cabman_extract_names t_extract_names.c)
add_test(NAME cabman.extract_names COMMAND cabman_extract_names $<TARGET_FILE:cabman_under_test>)
set_tests_properties(cabman.extract_names PROPERTIES TIMEOUT 120)
