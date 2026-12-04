
PROJECT(setuplib_unittest)

include_directories(
    ${REACTOS_SOURCE_DIR}/modules/rostests/apitests/include
    ${REACTOS_SOURCE_DIR}/base/setup/lib)

list(APPEND SOURCE
    BcdPartitionPresent.c
    ForeignBootManager.c
    IsValidInstallDirectory.c
    PartitionListRegions.c
    PrepareUpgradeFileCopy.c
    SystemPartitionChoice.c
    testlist.c
    precomp.h)

add_executable(setuplib_unittest ${SOURCE})
target_link_libraries(setuplib_unittest setuplib_static ${PSEH_LIB})
set_module_type(setuplib_unittest win32cui)
add_importlibs(setuplib_unittest setupapi msvcrt kernel32 ntdll)
#add_pch(setuplib_unittest precomp.h SOURCE)
add_rostests_file(TARGET setuplib_unittest)

add_rostests_file(FILE ${REACTOS_BINARY_DIR}/boot/bootdata/txtsetup.$<CONFIG>.sif SUBDIR testdata RENAME setup-catalog.sif)
