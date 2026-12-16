
include_directories(
    ${REACTOS_SOURCE_DIR}/modules/rostests/apitests/include
    ${REACTOS_SOURCE_DIR}/base/applications/cmdutils/lntget)

list(APPEND SOURCE
    OperationQueue.cpp
    ${REACTOS_SOURCE_DIR}/base/applications/cmdutils/lntget/opqueue.cpp
    ${REACTOS_SOURCE_DIR}/base/applications/cmdutils/lntget/scrollclip.cpp
    ScrollClip.cpp
    testlist.c)

add_executable(lntget_unittest ${SOURCE})
set_property(TARGET lntget_unittest PROPERTY CXX_STANDARD 17)
set_property(TARGET lntget_unittest PROPERTY CXX_STANDARD_REQUIRED ON)
target_link_libraries(lntget_unittest cppstl cpprt)
set_module_type(lntget_unittest win32cui)
add_importlibs(lntget_unittest user32 gdi32 msvcrt kernel32)
add_rostests_file(TARGET lntget_unittest)
