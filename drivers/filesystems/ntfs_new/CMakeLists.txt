list(APPEND SOURCE
     close.c
     create.c
     dismount.c
     ea.c
     fastio.c
     fileinfo.c
     flush.c
     fsctrl.c
     ntblockio.c
     ntfsinit.c
     openindex.c
     pagingfile.c
     pathname.c
     pnp.c
     read.c
     settings.c
     security.c
     txf.c
     usn.c
     vol.c
     volumelock.c
     write.c
)

set(EXPAND_SOURCE_DIR ${REACTOS_SOURCE_DIR}/base/applications/cmdutils/lntexpandstorage)

add_library(ntfs MODULE ${SOURCE} ${EXPAND_SOURCE_DIR}/expandcore.c ntfs.rc)
set_module_type(ntfs kernelmodedriver)
target_include_directories(ntfs PRIVATE ${EXPAND_SOURCE_DIR})
set_source_files_properties(${EXPAND_SOURCE_DIR}/expandcore.c PROPERTIES
    COMPILE_DEFINITIONS EXPAND_VOLUME_ONLY
    SKIP_PRECOMPILE_HEADERS ON)
if(ENABLE_KERNEL_ASAN OR ENABLE_KERNEL_KCSAN)
    target_link_libraries(ntfs ntfslib_new_kernel)
else()
    target_link_libraries(ntfs ntfslib_new)
endif()
target_link_libraries(ntfs ${PSEH_LIB} memcmp ntfslib_new_km)
if(GDB AND NOT CMAKE_C_COMPILER_ID STREQUAL "Clang")
    target_compile_options(ntfs PRIVATE -O0)
endif()
add_importlibs(ntfs ntoskrnl hal)
add_pch(ntfs ntfspch.h SOURCE)
add_cd_file(TARGET ntfs DESTINATION reactos/system32/drivers NO_CAB FOR all)
