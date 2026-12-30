# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     NTFS cache coherence and paging write interleavings
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>

enable_language(CXX)

set(NTFSLIB_ROOT ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/fslib/ntfslib_new)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/volume_flush.h
    SOURCE ${NTFSLIB_ROOT}/env/km/km.cpp FUNCTIONS NtfsFlushVolumeContext)
add_executable(ntfs_volume_flush t_volume_flush.cpp ${CMAKE_CURRENT_BINARY_DIR}/volume_flush.h)
target_include_directories(ntfs_volume_flush PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${NTFSLIB_ROOT}/include/public)
target_compile_features(ntfs_volume_flush PRIVATE cxx_std_11)
target_compile_options(ntfs_volume_flush PRIVATE -fshort-wchar)
add_test(NAME ntfs.volume_flush COMMAND ntfs_volume_flush)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/lazy_flush.h
    SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/fslib/ntfslib_new/env/km/km.cpp
    BLOCKS "#define NTFS_CACHE_BLOCK_SHIFT" "static ULONG NtfsCacheDirtyCount"
           "#define NTFS_CACHE_DIRTY_SLICE" "#define NTFS_CACHE_DIRTY_SLICE"
           "#define NTFS_CACHE_LAZY_DIVISOR" "#define NTFS_CACHE_LAZY_DIVISOR"
           "#define NTFS_CACHE_WRITEBACK_RUN" "#define NTFS_CACHE_WRITEBACK_RUN"
    FUNCTIONS NtfsCacheProbe NtfsCacheWriteBackRun NtfsCacheFlushSome NtfsCacheLazyWorker)
add_executable(ntfs_lazy_flush t_lazy_flush.c ${CMAKE_CURRENT_BINARY_DIR}/lazy_flush.h)
target_include_directories(ntfs_lazy_flush PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME ntfs.lazy_flush COMMAND ntfs_lazy_flush)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/eviction.h
    SOURCE ${NTFSLIB_ROOT}/env/km/km.cpp
    BLOCKS "#define NTFS_CACHE_BLOCK_SHIFT" "static ULONG NtfsCacheDirtyCount" "static ULONGLONG NtfsCacheWriteVersion" "static ULONGLONG NtfsCacheWriteVersion"
    FUNCTIONS NtfsCacheProbe NtfsCacheVictim NtfsCacheWriteBackOne NtfsCacheInstall)
add_executable(ntfs_eviction t_eviction.cpp ${CMAKE_CURRENT_BINARY_DIR}/eviction.h)
target_include_directories(ntfs_eviction PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME ntfs.eviction COMMAND ntfs_eviction)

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

host_extract(${CMAKE_CURRENT_BINARY_DIR}/dismount.h
    SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/drivers/filesystems/ntfs_new/fsctrl.c FUNCTIONS NtfsDismountVolume)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/dismount_media.h
    SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/fslib/ntfslib_new/env/km/km.cpp BLOCKS "NtfsDiskFlushMediaKm(" "}")
add_executable(ntfs_dismount t_dismount.c ${CMAKE_CURRENT_BINARY_DIR}/dismount.h ${CMAKE_CURRENT_BINARY_DIR}/dismount_media.h)
target_include_directories(ntfs_dismount PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME ntfs.dismount COMMAND ntfs_dismount)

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

host_extract(${CMAKE_CURRENT_BINARY_DIR}/snapshot.h
    SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/drivers/filesystems/ntfs_new/ntfsinit.c FUNCTIONS NtfsFsdDeviceControl)
add_executable(ntfs_snapshot t_snapshot.c ${CMAKE_CURRENT_BINARY_DIR}/snapshot.h)
target_include_directories(ntfs_snapshot PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME ntfs.snapshot COMMAND ntfs_snapshot)

set(fixture "${CMAKE_CURRENT_BINARY_DIR}/settable.h")
host_extract("${fixture}" SOURCE "${LIBERNT_HOST_SOURCE_ROOT}/modules/rostests/apitests/ntfs/SettableAttributes.c"
    BLOCKS "START_TEST(SettableAttributes)" "}")
add_executable(ntfs_settable_fixture t_settable_fixture.c "${fixture}")
target_include_directories(ntfs_settable_fixture PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME ntfs.settable_fixture COMMAND ntfs_settable_fixture)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/purge.h
    SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/drivers/filesystems/ntfs_new/fileinfo.c FUNCTIONS NtfsPurgeStreamCache)
add_executable(ntfs_purge t_purge.c ${CMAKE_CURRENT_BINARY_DIR}/purge.h)
target_include_directories(ntfs_purge PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME ntfs.purge COMMAND ntfs_purge)

# ntfs.set_disposition compiles NtfsSetDisposition extracted verbatim from the
# production fileinfo.c, so the test always exercises the current source.
set(disposition "${CMAKE_CURRENT_BINARY_DIR}/setdisposition_extracted.inc")
host_extract("${disposition}" SOURCE "${LIBERNT_HOST_SOURCE_ROOT}/drivers/filesystems/ntfs_new/fileinfo.c"
    FUNCTIONS NtfsSetDisposition)
add_executable(ntfs_set_disposition t_set_disposition.c "${disposition}")
target_include_directories(ntfs_set_disposition PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_compile_features(ntfs_set_disposition PRIVATE c_std_11)
target_compile_options(ntfs_set_disposition PRIVATE -fshort-wchar -Wall -Wno-unused-function -g
    -O1 -fsanitize=address,undefined -fno-omit-frame-pointer)
target_link_options(ntfs_set_disposition PRIVATE -fsanitize=address,undefined)
add_test(NAME ntfs.set_disposition COMMAND ntfs_set_disposition)
set_tests_properties(ntfs.set_disposition PROPERTIES TIMEOUT 20)

set(close_extract "${CMAKE_CURRENT_BINARY_DIR}/close_extracted.inc")
host_extract("${close_extract}" SOURCE "${LIBERNT_HOST_SOURCE_ROOT}/drivers/filesystems/ntfs_new/close.c"
    FUNCTIONS NtfsCloseFileContext)
add_executable(ntfs_posix_close_finalize t_posix_close_finalize.c "${close_extract}")
target_include_directories(ntfs_posix_close_finalize PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_compile_features(ntfs_posix_close_finalize PRIVATE c_std_11)
target_compile_options(ntfs_posix_close_finalize PRIVATE -fshort-wchar -Wall -Wno-unused-function -g
    -O1 -fsanitize=address,undefined -fno-omit-frame-pointer)
target_link_options(ntfs_posix_close_finalize PRIVATE -fsanitize=address,undefined)
add_test(NAME ntfs.posix_close_finalize COMMAND ntfs_posix_close_finalize)
set_tests_properties(ntfs.posix_close_finalize PROPERTIES TIMEOUT 20)

set(finalizer_extract "${CMAKE_CURRENT_BINARY_DIR}/finalizer_extracted.inc")
host_extract("${finalizer_extract}" SOURCE "${LIBERNT_HOST_SOURCE_ROOT}/drivers/filesystems/ntfs_new/ntfsinit.c"
    FUNCTIONS NtfsFinalizePendingDelete)
add_executable(ntfs_posix_delete_lifetime t_posix_delete_lifetime.c "${finalizer_extract}")
target_include_directories(ntfs_posix_delete_lifetime PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_compile_features(ntfs_posix_delete_lifetime PRIVATE c_std_11)
target_compile_options(ntfs_posix_delete_lifetime PRIVATE -fshort-wchar -Wall -Wno-unused-function -g
    -O1 -fsanitize=address,undefined -fno-omit-frame-pointer)
target_link_options(ntfs_posix_delete_lifetime PRIVATE -fsanitize=address,undefined)
add_test(NAME ntfs.posix_delete_lifetime COMMAND ntfs_posix_delete_lifetime)
set_tests_properties(ntfs.posix_delete_lifetime PROPERTIES TIMEOUT 20)

set(backing "${CMAKE_CURRENT_BINARY_DIR}/backing.h")
host_extract("${backing}" SOURCE "${LIBERNT_HOST_SOURCE_ROOT}/drivers/filesystems/ntfs_new/create.c"
    BLOCKS "    if (!(NtfsFileRecordGetHeader(CurrentFile)->Flags & FR_IS_DIRECTORY) &&" "    }")
set(overwrite "${CMAKE_CURRENT_BINARY_DIR}/overwrite.h")
host_extract("${overwrite}" SOURCE "${LIBERNT_HOST_SOURCE_ROOT}/drivers/filesystems/ntfs_new/create.c"
    BLOCKS "        ExAcquireResourceExclusiveLite(NtfsGetPagingIoResource(FileCB)"
           "        ExReleaseResourceLite(NtfsGetPagingIoResource(FileCB)")
host_c_test(NAME ntfs.overwrite_attributes SOURCE t_overwrite_attributes.c COMPONENT ntfs
    SOURCES "${backing}" "${overwrite}" INCLUDES "${CMAKE_CURRENT_BINARY_DIR}")

host_extract(${CMAKE_CURRENT_BINARY_DIR}/shutdown.h
    SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/drivers/filesystems/ntfs_new/ntfsinit.c FUNCTIONS NtfsShutdownVolume? NtfsShutdownVolumes? NtfsFsdShutdown)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/shutdown_pnp.h
    SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/drivers/filesystems/ntfs_new/pnp.c FUNCTIONS NtfsMarkVolumeRemoved)
add_executable(ntfs_shutdown t_shutdown.c ${CMAKE_CURRENT_BINARY_DIR}/shutdown.h ${CMAKE_CURRENT_BINARY_DIR}/shutdown_pnp.h)
target_include_directories(ntfs_shutdown PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME ntfs.shutdown COMMAND ntfs_shutdown)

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
