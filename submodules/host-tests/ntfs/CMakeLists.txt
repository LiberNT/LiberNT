# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     NTFS cache coherence and paging write interleavings
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>

enable_language(CXX)

host_c_test(NAME ntfs.volume_flush SOURCE t_volume_flush.cpp COMPONENT ntfslib_new_km)
host_c_test(NAME ntfs.lazy_flush SOURCE t_lazy_flush.cpp COMPONENT ntfslib_new_km)
host_c_test(NAME ntfs.eviction SOURCE t_eviction.cpp COMPONENT ntfslib_new_km)

set(apitests "${LIBERNT_HOST_SOURCE_ROOT}/modules/rostests/apitests")
set(journal "${LIBERNT_HOST_SOURCE_ROOT}/drivers/filesystems/ntfs_new/usn.c")
host_c_test(NAME ntfs.write_stamp SOURCE t_write_stamp.c COMPONENT ntfs SOURCES "${journal}")
host_c_test(NAME ntfs.transfer SOURCE t_transfer.c COMPONENT ntfs SOURCES "${journal}")
host_c_test(NAME ntfs.txf_transfer SOURCE t_txf_transfer.c COMPONENT ntfs)
host_c_test(NAME ntfs.txf_owner SOURCE t_txf_owner.c COMPONENT ntfs LIBS $<TARGET_OBJECTS:ke_rtl_tables>
    SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl/sd.c ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl/acl.c
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl)
host_c_test(NAME ntfs.txf_recovery SOURCE t_txf_recovery.c COMPONENT ntfs)
host_c_test(NAME ntfs.pnp_remove SOURCE t_pnp_remove.c COMPONENT ntfs)
if(TARGET ntfs_pnp_remove)
    add_test(NAME ntfs.removal COMMAND ntfs_pnp_remove removal)
endif()
host_c_test(NAME ntfs.usn_lifetime SOURCE t_usn_lifetime.c COMPONENT ntfs
    SOURCES "${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/drivers/csq/csq.c")
host_c_test(NAME ntfs.cleanup SOURCE t_cleanup.c COMPONENT ntfs SOURCES "${journal}"
    "${LIBERNT_HOST_SOURCE_ROOT}/drivers/filesystems/ntfs_new/pnp.c")
set(ntfs_driver "${LIBERNT_HOST_SOURCE_ROOT}/drivers/filesystems/ntfs_new")
set(ntfs_control_sources)
foreach(source allocation objectid reparse resize volumedata)
    list(APPEND ntfs_control_sources ${ntfs_driver}/${source}.c)
endforeach()
host_c_test(NAME ntfs.dismount_vpb SOURCE t_dismount_vpb.c COMPONENT ntfs SOURCES ${ntfs_control_sources}
    ${ntfs_driver}/dismount.c ${ntfs_driver}/flushvolume.c ${ntfs_driver}/ntfsinit.c ${ntfs_driver}/pnp.c)

host_c_test(NAME ntfs.dismount SOURCE t_dismount.c COMPONENT ntfs)

host_c_test(NAME ntfs.volume_information SOURCE t_volume_information.c COMPONENT ntfs)
host_c_test(NAME ntfs.dismount_information SOURCE t_dismount_information.c COMPONENT ntfs SOURCES ${ntfs_control_sources})
host_c_test(NAME ntfs.write_flush SOURCE t_write_flush.c COMPONENT ntfs SOURCES "${journal}")
host_c_test(NAME ntfs.write_pieces SOURCE t_write_pieces.c COMPONENT ntfs)
host_c_test(NAME ntfs.write_request SOURCE t_write_request.c COMPONENT ntfs)
host_c_test(NAME ntfs.write_through SOURCE t_write_through.c COMPONENT ntfs SOURCES "${journal}")
host_c_test(NAME ntfs.cache_sizes SOURCE t_cache_sizes.c COMPONENT ntfs SOURCES "${journal}" ${ntfs_control_sources})
host_c_test(NAME ntfs.pending_size SOURCE t_pending_size.c COMPONENT ntfs SOURCES "${journal}")
host_c_test(NAME ntfs.system_volume_lock SOURCE t_system_volume_lock.c COMPONENT ntfs)
host_c_test(NAME ntfs.volume_write_cache SOURCE t_volume_write_cache.c COMPONENT ntfs)
host_c_test(NAME ntfs.system_volume_check SOURCE t_system_volume_check.c COMPONENT ntfslib)
host_c_test(NAME ntfs.device_control SOURCE t_device_control.c COMPONENT ntfs)
host_c_test(NAME ntfs.basic_archive SOURCE t_basic_archive.c COMPONENT ntfs SOURCES "${journal}")
host_c_test(NAME ntfs.replace_target SOURCE t_replace_target.c COMPONENT ntfs)
host_c_test(NAME ntfs.pending_size_transitions SOURCE t_pending_size_transitions.c COMPONENT ntfs)

host_c_test(NAME ntfs.snapshot SOURCE t_snapshot.c COMPONENT ntfs)

host_c_test(NAME ntfs.settable_fixture SOURCE t_settable_fixture.c INCLUDES "${apitests}/include")

host_c_test(NAME ntfs.purge SOURCE t_purge.c COMPONENT ntfs)

host_c_test(NAME ntfs.set_disposition SOURCE t_set_disposition.c COMPONENT ntfs)
host_c_test(NAME ntfs.posix_close_finalize SOURCE t_posix_close_finalize.c COMPONENT ntfs)
host_c_test(NAME ntfs.posix_delete_lifetime SOURCE t_posix_delete_lifetime.c COMPONENT ntfs)

host_c_test(NAME ntfs.overwrite_attributes SOURCE t_overwrite_attributes.c COMPONENT ntfs)

host_c_test(NAME ntfs.shutdown SOURCE t_shutdown.c COMPONENT ntfs)

host_c_test(NAME ntfs.overwrite_streams_failure SOURCE t_overwrite_streams_failure.c COMPONENT ntfs)

host_c_test(NAME ntfs.overwrite_break_fixture SOURCE t_overwrite_break.c INCLUDES "${apitests}/include")

host_c_test(NAME ntfs.read_position SOURCE t_read_position.c COMPONENT ntoskrnl)

host_c_test(NAME ntfs.rename_opens SOURCE t_rename_opens.c COMPONENT ntfs LIBS pthread)

set(ntfslib ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/fslib/ntfslib_new)
file(GLOB_RECURSE volume_library ${ntfslib}/src/*.cpp)
list(REMOVE_ITEM volume_library ${ntfslib}/src/btree/directory/dbg.cpp)
add_library(ntfs_ram_volume OBJECT ram_volume.cpp ${volume_library})
target_compile_features(ntfs_ram_volume PRIVATE cxx_std_17)
target_compile_definitions(ntfs_ram_volume PRIVATE NTFSLIB_PORTABLE=1)
target_compile_options(ntfs_ram_volume PRIVATE -fshort-wchar -fno-builtin-wcslen -Wno-multichar -g -O1)
target_include_directories(ntfs_ram_volume PRIVATE
    ${ntfslib}/include/public ${ntfslib}/include/internal ${ntfslib}/src/format)
set(ntfs_volume_sources)
foreach(source close create createaccess createhandle createlookup createname createnew directory disposition
               fileinfo filesizes ntfsinit openindex
               openlink overwrite pathname queryinfo queryopen read security setinfo streamcontext streamopen tunnel vol volumelock volumeopen)
    list(APPEND ntfs_volume_sources ${LIBERNT_HOST_SOURCE_ROOT}/drivers/filesystems/ntfs_new/${source}.c)
endforeach()
host_c_test(NAME ntfs.create_volume SOURCE t_create_volume.c COMPONENT ntfs
    SOURCES ${ntfs_volume_sources} $<TARGET_OBJECTS:ntfs_ram_volume>)
set(expand_core ${LIBERNT_HOST_SOURCE_ROOT}/base/applications/cmdutils/lntexpandstorage)
host_c_test(NAME ntfs.file_controls SOURCE t_file_controls.c COMPONENT ntfs INCLUDES ${expand_core} DEFINES EXPAND_VOLUME_ONLY
    SOURCES ${ntfs_volume_sources} ${ntfs_control_sources} ${ntfs_driver}/dismount.c ${ntfs_driver}/flushvolume.c
            ${ntfs_driver}/fsctrl.c ${expand_core}/expandcore.c $<TARGET_OBJECTS:ntfs_ram_volume>)
string(REPLACE "|" ";" matcher_includes "${HOSTWDK_ntoskrnl_INCLUDES}")
string(REPLACE "|" ";" matcher_defines "${HOSTWDK_ntoskrnl_DEFINES}")
list(FILTER matcher_includes EXCLUDE REGEX "${HOSTWDK_SHARED_INCLUDES}")
list(FILTER matcher_defines EXCLUDE REGEX "${HOSTWDK_UNSUPPORTED_DEFINES}")
add_library(ntfs_name_matcher OBJECT ${LIBERNT_HOST_SOURCE_ROOT}/ntos/fsrtl/unicodename.c)
hostwdk_flags(ntfs_name_matcher)
target_include_directories(ntfs_name_matcher BEFORE PRIVATE ${matcher_includes})
target_compile_definitions(ntfs_name_matcher PRIVATE ${matcher_defines})
host_c_test(NAME ntfs.file_information SOURCE t_file_information.c COMPONENT ntfs
    SOURCES ${ntfs_volume_sources} ${ntfs_control_sources} ${ntfs_driver}/dismount.c ${ntfs_driver}/ea.c ${ntfs_driver}/flushvolume.c
            ${ntfs_driver}/fsctrl.c $<TARGET_OBJECTS:ntfs_ram_volume> $<TARGET_OBJECTS:ntfs_name_matcher>)
