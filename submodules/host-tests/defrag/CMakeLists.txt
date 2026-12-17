# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Drive optimization engine host-test build configuration
# COPYRIGHT:   Copyright 2026 LiberNT

enable_language(CXX)

set(NTFSLIB_ROOT ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/fslib/ntfslib_new)

file(GLOB_RECURSE DEFRAG_NTFSLIB ${NTFSLIB_ROOT}/src/*.cpp)
list(REMOVE_ITEM DEFRAG_NTFSLIB ${NTFSLIB_ROOT}/src/btree/directory/dbg.cpp)

add_executable(defrag_test defrag-test.c volume.cpp ${DEFRAG_NTFSLIB} ${NTFSLIB_ROOT}/env/linux/linux.cpp)
target_compile_features(defrag_test PRIVATE c_std_11 cxx_std_17)
target_compile_definitions(defrag_test PRIVATE NTFSLIB_PORTABLE=1 _FILE_OFFSET_BITS=64 _DEFAULT_SOURCE _DARWIN_C_SOURCE)
target_compile_options(defrag_test PRIVATE
    -fshort-wchar -fno-builtin-wcslen -Wno-multichar -g -O1 -fsanitize=address -fno-omit-frame-pointer)
target_link_options(defrag_test PRIVATE -fsanitize=address)
target_include_directories(defrag_test PRIVATE
    host
    ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/defrag
    ${NTFSLIB_ROOT}/include/public
    ${NTFSLIB_ROOT}/include/internal
    ${NTFSLIB_ROOT}/env/linux
    ${NTFSLIB_ROOT}/src/format)

add_test(NAME defrag.engine COMMAND defrag_test)
set_tests_properties(defrag.engine PROPERTIES TIMEOUT 600)
