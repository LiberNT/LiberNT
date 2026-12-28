
include_directories(${REACTOS_SOURCE_DIR}/modules/rostests/apitests/include)

list(APPEND SOURCE
    PkgqCache.c
    PkgqCore.c
    PkgqRun.c
    PkgqView.c
    testlist.c)

add_executable(pkgqueue_unittest ${SOURCE})
target_link_libraries(pkgqueue_unittest pkgqueue)
set_module_type(pkgqueue_unittest win32cui)
add_importlibs(pkgqueue_unittest advapi32 bcrypt comctl32 gdi32 user32 msvcrt kernel32)
add_rostests_file(TARGET pkgqueue_unittest)
