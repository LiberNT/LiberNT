enable_language(CXX)
find_package(Threads REQUIRED)

add_executable(msctf_cookie_table t_cookie_table.cpp)
target_include_directories(msctf_cookie_table PRIVATE ${REACTOS_HOST_SOURCE_ROOT})
target_compile_options(msctf_cookie_table PRIVATE -Wall -Wextra -Werror)
target_link_libraries(msctf_cookie_table PRIVATE Threads::Threads)
add_test(NAME msctf.cookie_table COMMAND msctf_cookie_table)
