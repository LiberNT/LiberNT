
PROJECT(setuplib_unittest)

include_directories(
    ${REACTOS_SOURCE_DIR}/modules/rostests/apitests/include
    ${REACTOS_SOURCE_DIR}/base/setup/lib)

list(APPEND SOURCE
    BcdPartitionPresent.c
    EfiLoaderFiles.c
    ForeignBootManager.c
    HiveRootSecurity.c
    IsValidInstallDirectory.c
    KeyboardLayoutRegistry.c
    PartitionCommitFailure.c
    PartitionListRegions.c
    PrepareUpgradeFileCopy.c
    SystemPartitionChoice.c
    KeyboardPreviewLog.c
    testlist.c
    precomp.h)

add_executable(setuplib_unittest ${SOURCE})
target_link_libraries(setuplib_unittest setuplib_static ${PSEH_LIB})
set_module_type(setuplib_unittest win32cui)
add_importlibs(setuplib_unittest advapi32 setupapi user32 msvcrt kernel32 ntdll)
#add_pch(setuplib_unittest precomp.h SOURCE)
add_rostests_file(TARGET setuplib_unittest)

# The catalog is generated here, because the test runs take only the files under modules/rostests of the build
file(GENERATE
     OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/setup-catalog.$<CONFIG>.sif
     INPUT ${REACTOS_SOURCE_DIR}/image/data/txtsetup.sif)
add_rostests_file(FILE ${CMAKE_CURRENT_BINARY_DIR}/setup-catalog.$<CONFIG>.sif SUBDIR testdata RENAME setup-catalog.sif)
