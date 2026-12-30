# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     NTFS cache coherence and paging write interleavings
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>

enable_language(CXX)

host_c_test(NAME ntfs.volume_flush SOURCE t_volume_flush.cpp COMPONENT ntfslib_new_km)
host_c_test(NAME ntfs.lazy_flush SOURCE t_lazy_flush.cpp COMPONENT ntfslib_new_km)
host_c_test(NAME ntfs.eviction SOURCE t_eviction.cpp COMPONENT ntfslib_new_km)

set(journal "${LIBERNT_HOST_SOURCE_ROOT}/drivers/filesystems/ntfs_new/usn.c")
host_c_test(NAME ntfs.write_stamp SOURCE t_write_stamp.c COMPONENT ntfs SOURCES "${journal}")
host_c_test(NAME ntfs.transfer SOURCE t_transfer.c COMPONENT ntfs SOURCES "${journal}")
host_c_test(NAME ntfs.txf_transfer SOURCE t_txf_transfer.c COMPONENT ntfs)
set(txf_source "${LIBERNT_HOST_SOURCE_ROOT}/drivers/filesystems/ntfs_new/txf.c")
set(txf_types "${CMAKE_CURRENT_BINARY_DIR}/txf_types.h")
set(txf_recovery "${CMAKE_CURRENT_BINARY_DIR}/txf_recovery.h")
host_extract("${txf_types}" SOURCE "${txf_source}"
    BLOCKS "#define NTFS_TXF_STAGING_ROOT" "static const UNICODE_STRING NtfsTxfStagingRoot"
    FUNCTIONS NtfsTxfFreeString NtfsTxfJoin NtfsTxfChild NtfsTxfEqual NtfsTxfUnder NtfsTxfIsStaging
              NtfsTxfIsLogName NtfsTxfLogRecordSize NtfsTxfReadLogRecord NtfsTxfSameFile)
host_extract("${txf_recovery}" SOURCE "${txf_source}"
    FUNCTIONS NtfsTxfNotFound NtfsTxfApplyStep NtfsTxfReplayLog NtfsTxfRecoverOneLog NtfsTxfRecoverStaging
              NtfsTxfRecoverIfPending)
host_c_test(NAME ntfs.txf_recovery SOURCE t_txf_recovery.c COMPONENT ntfs
    SOURCES "${txf_types}" "${txf_recovery}" INCLUDES "${CMAKE_CURRENT_BINARY_DIR}")
host_c_test(NAME ntfs.pnp_remove SOURCE t_pnp_remove.c COMPONENT ntfs)
host_c_test(NAME ntfs.usn_lifetime SOURCE t_usn_lifetime.c COMPONENT ntfs
    SOURCES "${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/drivers/csq/csq.c")
host_c_test(NAME ntfs.cleanup SOURCE t_cleanup.c COMPONENT ntfs SOURCES "${journal}"
    "${LIBERNT_HOST_SOURCE_ROOT}/drivers/filesystems/ntfs_new/pnp.c")
host_c_test(NAME ntfs.dismount_vpb SOURCE t_dismount_vpb.c COMPONENT ntfs SOURCES
    "${LIBERNT_HOST_SOURCE_ROOT}/drivers/filesystems/ntfs_new/ntfsinit.c"
    "${LIBERNT_HOST_SOURCE_ROOT}/drivers/filesystems/ntfs_new/dismount.c"
    "${LIBERNT_HOST_SOURCE_ROOT}/drivers/filesystems/ntfs_new/pnp.c")

host_c_test(NAME ntfs.dismount SOURCE t_dismount.c COMPONENT ntfs)

host_c_test(NAME ntfs.volume_information SOURCE t_volume_information.c COMPONENT ntfs)
host_c_test(NAME ntfs.dismount_information SOURCE t_dismount_information.c COMPONENT ntfs)
host_c_test(NAME ntfs.write_flush SOURCE t_write_flush.c COMPONENT ntfs SOURCES "${journal}")
host_c_test(NAME ntfs.write_pieces SOURCE t_write_pieces.c COMPONENT ntfs)
host_c_test(NAME ntfs.write_through SOURCE t_write_through.c COMPONENT ntfs SOURCES "${journal}")
host_c_test(NAME ntfs.pending_size SOURCE t_pending_size.c COMPONENT ntfs SOURCES "${journal}")
host_c_test(NAME ntfs.system_volume_lock SOURCE t_system_volume_lock.c COMPONENT ntfs)
host_c_test(NAME ntfs.volume_write_cache SOURCE t_volume_write_cache.c COMPONENT ntfs)
host_c_test(NAME ntfs.system_volume_check SOURCE t_system_volume_check.c COMPONENT ntfslib)
host_c_test(NAME ntfs.device_control SOURCE t_device_control.c COMPONENT ntfs)
host_c_test(NAME ntfs.basic_archive SOURCE t_basic_archive.c COMPONENT ntfs SOURCES "${journal}")
host_c_test(NAME ntfs.replace_target SOURCE t_replace_target.c COMPONENT ntfs)
host_c_test(NAME ntfs.pending_size_transitions SOURCE t_pending_size_transitions.c COMPONENT ntfs)

host_c_test(NAME ntfs.snapshot SOURCE t_snapshot.c COMPONENT ntfs)

set(fixture "${CMAKE_CURRENT_BINARY_DIR}/settable.h")
host_extract("${fixture}" SOURCE "${LIBERNT_HOST_SOURCE_ROOT}/modules/rostests/apitests/ntfs/SettableAttributes.c"
    BLOCKS "START_TEST(SettableAttributes)" "}")
add_executable(ntfs_settable_fixture t_settable_fixture.c "${fixture}")
target_include_directories(ntfs_settable_fixture PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME ntfs.settable_fixture COMMAND ntfs_settable_fixture)

host_c_test(NAME ntfs.purge SOURCE t_purge.c COMPONENT ntfs)

host_c_test(NAME ntfs.set_disposition SOURCE t_set_disposition.c COMPONENT ntfs)
host_c_test(NAME ntfs.posix_close_finalize SOURCE t_posix_close_finalize.c COMPONENT ntfs)
host_c_test(NAME ntfs.posix_delete_lifetime SOURCE t_posix_delete_lifetime.c COMPONENT ntfs)

set(backing "${CMAKE_CURRENT_BINARY_DIR}/backing.h")
host_extract("${backing}" SOURCE "${LIBERNT_HOST_SOURCE_ROOT}/drivers/filesystems/ntfs_new/create.c"
    BLOCKS "    if (!(NtfsFileRecordGetHeader(CurrentFile)->Flags & FR_IS_DIRECTORY) &&" "    }")
set(overwrite "${CMAKE_CURRENT_BINARY_DIR}/overwrite.h")
host_extract("${overwrite}" SOURCE "${LIBERNT_HOST_SOURCE_ROOT}/drivers/filesystems/ntfs_new/create.c"
    BLOCKS "        ExAcquireResourceExclusiveLite(NtfsGetPagingIoResource(FileCB)"
           "        ExReleaseResourceLite(NtfsGetPagingIoResource(FileCB)")
host_c_test(NAME ntfs.overwrite_attributes SOURCE t_overwrite_attributes.c COMPONENT ntfs
    SOURCES "${backing}" "${overwrite}" INCLUDES "${CMAKE_CURRENT_BINARY_DIR}")

host_c_test(NAME ntfs.shutdown SOURCE t_shutdown.c COMPONENT ntfs)

set(overwrite_streams "${CMAKE_CURRENT_BINARY_DIR}/overwrite_streams.h")
host_extract("${overwrite_streams}" SOURCE "${LIBERNT_HOST_SOURCE_ROOT}/drivers/filesystems/ntfs_new/create.c"
    BLOCKS "        ExAcquireResourceExclusiveLite(NtfsGetPagingIoResource(FileCB)"
           "        ExReleaseResourceLite(NtfsGetPagingIoResource(FileCB)")
host_c_test(NAME ntfs.overwrite_streams_failure SOURCE t_overwrite_streams_failure.c COMPONENT ntfs
    SOURCES "${overwrite_streams}" INCLUDES "${CMAKE_CURRENT_BINARY_DIR}")

set(oplock "${CMAKE_CURRENT_BINARY_DIR}/oplock.h")
host_extract("${oplock}" SOURCE "${LIBERNT_HOST_SOURCE_ROOT}/modules/rostests/apitests/ntfs/OverwriteAttributes.c"
    BLOCKS "typedef struct _OVERWRITE_RACE" "} OVERWRITE_RACE"
           "typedef struct _OVERWRITE_BREAK_TEST" "} OVERWRITE_BREAK_TEST"
    FUNCTIONS TestAttributeDuringBreak)
host_c_test(NAME ntfs.overwrite_break_fixture SOURCE t_overwrite_break.c DEFINES _POSIX_C_SOURCE=200809L
    SOURCES "${oplock}" INCLUDES "${CMAKE_CURRENT_BINARY_DIR}")

host_c_test(NAME ntfs.read_position SOURCE t_read_position.c COMPONENT ntoskrnl)

host_c_test(NAME ntfs.rename_opens SOURCE t_rename_opens.c COMPONENT ntfs LIBS pthread)
