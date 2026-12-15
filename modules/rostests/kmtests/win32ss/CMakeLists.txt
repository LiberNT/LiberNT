
include_directories(
    ../include
    ${REACTOS_SOURCE_DIR}/subsystems/win/win32k
    ${REACTOS_SOURCE_DIR}/subsystems/win/win32k/include
    ${REACTOS_SOURCE_DIR}/ntos/include
    ${REACTOS_SOURCE_DIR}/sdk/lib/3rdparty/freetype/include
    ${REACTOS_SOURCE_DIR}/sdk/include/libernt/subsys)

add_library(kmtest_gdiobj GdiDcAttrEntry.c)
target_compile_definitions(kmtest_gdiobj PRIVATE
    KMT_KERNEL_MODE
    LANGPACK
    _WIN32K_
    EX_LEGACY_PUSH_LOCKS)
add_dependencies(kmtest_gdiobj bugcodes xdk)
