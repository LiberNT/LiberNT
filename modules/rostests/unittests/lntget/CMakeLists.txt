
include_directories(
    ${LIBERNT_SOURCE_DIR}/modules/rostests/apitests/include
    ${LIBERNT_SOURCE_DIR}/base/applications/cmdutils/lntget
    ${LIBERNT_SOURCE_DIR}/sdk/include/libernt/libs/zlib
    ${LIBERNT_SOURCE_DIR}/sdk/lib/3rdparty/zlib/contrib)

foreach(FILE arp category dependencies details hash http installed installer manifest msix opqueue portable
             source scrollclip source_trust sqlite_index util yaml)
    list(APPEND LNTGET_SOURCE ${LIBERNT_SOURCE_DIR}/base/applications/cmdutils/lntget/${FILE}.cpp)
endforeach()

list(APPEND SOURCE
    OperationQueue.cpp
    PackageCorrelation.cpp
    RowButtons.cpp
    ScrollClip.cpp
    ${LNTGET_SOURCE}
    ${LIBERNT_SOURCE_DIR}/base/applications/cmdutils/lntget/packagemanager.c
    ${LIBERNT_SOURCE_DIR}/base/applications/cmdutils/lntget/lntget.rc
    testlist.c)

add_executable(lntget_unittest ${SOURCE})
target_compile_definitions(lntget_unittest PRIVATE UNICODE _UNICODE)
set_property(TARGET lntget_unittest PROPERTY CXX_STANDARD 17)
set_property(TARGET lntget_unittest PROPERTY CXX_STANDARD_REQUIRED ON)
set_module_type(lntget_unittest win32cui)
if(MSVC)
    set_target_cpp_properties(lntget_unittest WITH_EXCEPTIONS)
endif()
target_link_libraries(lntget_unittest cppstl cpprt minizip uuid zlib)
add_importlibs(lntget_unittest advapi32 bcrypt combase comctl32 crypt32 gdi32 shell32 user32 wininet msvcrt kernel32 ntdll)
add_rostests_file(TARGET lntget_unittest)
