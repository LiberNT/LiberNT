# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Host regression tests of msctf
# COPYRIGHT:   Copyright 2026 LiberNT

enable_language(CXX)
find_package(Threads REQUIRED)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/cookies_code.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/base/ctf/msctf/msctf.cpp
    BLOCKS "typedef struct" "} CookieInternal" "static CookieInternal *cookies" "static UINT array_size"
    FUNCTIONS add_Cookie? generate_Cookie find_Cookie? get_Cookie_magic get_Cookie_data remove_Cookie enumerate_Cookie)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/guidatoms_code.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/base/ctf/msctf/categorymgr.cpp
    FUNCTIONS RegisterGuidAtom? CCategoryMgr::RegisterGUID)
add_executable(msctf_cookies t_cookies.cpp ${CMAKE_CURRENT_BINARY_DIR}/cookies_code.h
    ${CMAKE_CURRENT_BINARY_DIR}/guidatoms_code.h)
target_compile_options(msctf_cookies PRIVATE -std=gnu++17 -g -Wall -Werror -Wno-unused-function)
target_include_directories(msctf_cookies PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(msctf_cookies PRIVATE Threads::Threads)
add_test(NAME msctf.cookies COMMAND msctf_cookies)
set_tests_properties(msctf.cookies PROPERTIES TIMEOUT 60)
