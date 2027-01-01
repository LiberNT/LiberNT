list(APPEND SOURCE
     allocation.c
     close.c
     create.c
     createaccess.c
     createhandle.c
     createlookup.c
     createname.c
     createnew.c
     directory.c
     dismount.c
     disposition.c
     ea.c
     fastio.c
     fileinfo.c
     filesizes.c
     flush.c
     flushvolume.c
     fsctrl.c
     ntblockio.c
     ntfsinit.c
     objectid.c
     openindex.c
     openlink.c
     overwrite.c
     pagingfile.c
     pathname.c
     pnp.c
     queryinfo.c
     queryopen.c
     read.c
     reparse.c
     resize.c
     setinfo.c
     settings.c
     security.c
     streamcontext.c
     streamopen.c
     tunnel.c
     txf.c
     usn.c
     vol.c
     volumedata.c
     volumelock.c
     volumeopen.c
     write.c
)

set(EXPAND_SOURCE_DIR ${LIBERNT_SOURCE_DIR}/base/applications/cmdutils/lntexpandstorage)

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
add_cd_file(TARGET ntfs DESTINATION libernt/system32/drivers NO_CAB FOR all)
