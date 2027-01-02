cmake_minimum_required(VERSION 3.16)

project(ntfslib_linux LANGUAGES C CXX)

include(CTest)

option(NTFSLIB_DEBUG "Enable verbose ntfslib diagnostics" OFF)
option(NTFSLIB_BUILD_FUSE "Build the FUSE/image-inspection frontend" ON)
option(
    NTFSLIB_STATIC_CXX_RUNTIME
    "Link GNU C++ support into Linux test executables to avoid loader-dominated startup"
    ON
)

set(NTFSLIB_ROOT "${CMAKE_CURRENT_LIST_DIR}/..")

add_library(ntfslib_linux STATIC
    "${NTFSLIB_ROOT}/env/linux/linux.cpp"
    "${NTFSLIB_ROOT}/src/btree/directory/directory.cpp"
    "${NTFSLIB_ROOT}/src/btree/directory/editdir.cpp"
    "${NTFSLIB_ROOT}/src/btree/directory/find.cpp"
    "${NTFSLIB_ROOT}/src/btree/directory/get.cpp"
    "${NTFSLIB_ROOT}/src/btree/directory/store.cpp"
    "${NTFSLIB_ROOT}/src/btree/btree.cpp"
    "${NTFSLIB_ROOT}/src/check/check.cpp"
    "${NTFSLIB_ROOT}/src/capi/btree.cpp"
    "${NTFSLIB_ROOT}/src/capi/filerecord.cpp"
    "${NTFSLIB_ROOT}/src/capi/lfs.cpp"
    "${NTFSLIB_ROOT}/src/capi/mft.cpp"
    "${NTFSLIB_ROOT}/src/capi/volume.cpp"
    "${NTFSLIB_ROOT}/src/filerecord/attributes/addattr.cpp"
    "${NTFSLIB_ROOT}/src/filerecord/attributes/attributelist.cpp"
    "${NTFSLIB_ROOT}/src/filerecord/attributes/findattr.cpp"
    "${NTFSLIB_ROOT}/src/filerecord/read/allocation.cpp"
    "${NTFSLIB_ROOT}/src/filerecord/read/compression.cpp"
    "${NTFSLIB_ROOT}/src/filerecord/read/copy.cpp"
    "${NTFSLIB_ROOT}/src/filerecord/read/ea.cpp"
    "${NTFSLIB_ROOT}/src/filerecord/read/reparse.cpp"
    "${NTFSLIB_ROOT}/src/filerecord/read/security.cpp"
    "${NTFSLIB_ROOT}/src/filerecord/read/streams.cpp"
    "${NTFSLIB_ROOT}/src/filerecord/read/wof.cpp"
    "${NTFSLIB_ROOT}/src/filerecord/write/basic.cpp"
    "${NTFSLIB_ROOT}/src/filerecord/write/create.cpp"
    "${NTFSLIB_ROOT}/src/filerecord/write/ea.cpp"
    "${NTFSLIB_ROOT}/src/filerecord/write/filedata.cpp"
    "${NTFSLIB_ROOT}/src/filerecord/write/filename.cpp"
    "${NTFSLIB_ROOT}/src/filerecord/write/move.cpp"
    "${NTFSLIB_ROOT}/src/filerecord/write/objectid.cpp"
    "${NTFSLIB_ROOT}/src/filerecord/write/reparse.cpp"
    "${NTFSLIB_ROOT}/src/filerecord/write/streamdelete.cpp"
    "${NTFSLIB_ROOT}/src/filerecord/write/streamrename.cpp"
    "${NTFSLIB_ROOT}/src/filerecord/filerecord.cpp"
    "${NTFSLIB_ROOT}/src/filerecord/fixup.cpp"
    "${NTFSLIB_ROOT}/src/lfs/lfs.cpp"
    "${NTFSLIB_ROOT}/src/lfs/recovery.cpp"
    "${NTFSLIB_ROOT}/src/mft/get.cpp"
    "${NTFSLIB_ROOT}/src/mft/create.cpp"
    "${NTFSLIB_ROOT}/src/mft/mft.cpp"
    "${NTFSLIB_ROOT}/src/mft/namespace.cpp"
    "${NTFSLIB_ROOT}/src/NtfsIsNameInExpression.cpp"
    "${NTFSLIB_ROOT}/src/volume/metadata/attrdef.cpp"
    "${NTFSLIB_ROOT}/src/volume/metadata/bitmap.cpp"
    "${NTFSLIB_ROOT}/src/volume/metadata/upcase.cpp"
    "${NTFSLIB_ROOT}/src/volume/metadata/volume.cpp"
    "${NTFSLIB_ROOT}/src/volume/disk.cpp"
    "${NTFSLIB_ROOT}/src/volume/volume.cpp"
    "${NTFSLIB_ROOT}/src/util.cpp"
)

# The formatter is independent of the environment layer, so it builds here as
# its own target for host-side validation against ntfsprogs.
add_library(ntfslib_format_host STATIC
    "${NTFSLIB_ROOT}/src/format/bootsect.cpp"
    "${NTFSLIB_ROOT}/src/format/format.cpp"
    "${NTFSLIB_ROOT}/src/format/record.cpp"
    "${NTFSLIB_ROOT}/src/format/sysfiles.cpp"
    "${NTFSLIB_ROOT}/src/format/tables.cpp"
)
target_compile_features(ntfslib_format_host PUBLIC cxx_std_17)
target_compile_definitions(ntfslib_format_host PUBLIC
    NTFSLIB_PORTABLE=1
    _FILE_OFFSET_BITS=64
)
target_compile_options(ntfslib_format_host PUBLIC
    -fshort-wchar
    -fno-builtin-wcslen
    -Wall
    -Wextra
    -Wno-multichar
)
target_include_directories(ntfslib_format_host PUBLIC
    "${NTFSLIB_ROOT}/include/public"
    "${NTFSLIB_ROOT}/src/format"
)

target_compile_features(ntfslib_linux PUBLIC cxx_std_17)
target_compile_definitions(ntfslib_linux
    PUBLIC
        NTFSLIB_PORTABLE=1
        _FILE_OFFSET_BITS=64
)
if(NTFSLIB_DEBUG)
    target_compile_definitions(ntfslib_linux PRIVATE NTFSLIB_DEBUG=1)
endif()

target_compile_options(ntfslib_linux PUBLIC
    -fshort-wchar
    -fno-builtin-wcslen
    -Wall
    -Wextra
    -Wno-multichar
)

target_include_directories(ntfslib_linux
    PUBLIC
        "${NTFSLIB_ROOT}/include/public"
        "${NTFSLIB_ROOT}/env/linux"
    PRIVATE
        "${NTFSLIB_ROOT}/include/internal"
)

if(NTFSLIB_BUILD_FUSE)
    add_subdirectory(fuse)
endif()

if(BUILD_TESTING)
    set(NTFS_DRIVER_DIR "${NTFSLIB_ROOT}/../../../../drivers/filesystems/ntfs_new")
    if(EXISTS "${NTFS_DRIVER_DIR}/tests/flush.cpp")
        add_executable(ntfs_flush_test "${NTFS_DRIVER_DIR}/tests/flush.cpp")
        target_link_libraries(ntfs_flush_test PRIVATE ntfslib_linux)
        add_test(NAME ntfs_driver_flush COMMAND ntfs_flush_test)
    endif()

    if(EXISTS "${NTFS_DRIVER_DIR}/tests/fastio.cpp")
        add_executable(ntfs_fastio_test "${NTFS_DRIVER_DIR}/tests/fastio.cpp")
        target_compile_features(ntfs_fastio_test PRIVATE cxx_std_17)
        target_compile_definitions(ntfs_fastio_test PRIVATE NTFSLIB_PORTABLE=1 _FILE_OFFSET_BITS=64)
        target_compile_options(ntfs_fastio_test PRIVATE -fshort-wchar -fno-builtin-wcslen -Wall -Wextra -Wno-multichar)
        target_include_directories(ntfs_fastio_test PRIVATE
            "${NTFSLIB_ROOT}/include/public"
            "${NTFSLIB_ROOT}/env/linux")
        add_test(NAME ntfs_driver_fastio COMMAND ntfs_fastio_test)
    endif()

    if(EXISTS "${NTFS_DRIVER_DIR}/tests/read.cpp")
        add_executable(ntfs_read_test "${NTFS_DRIVER_DIR}/tests/read.cpp")
        target_compile_features(ntfs_read_test PRIVATE cxx_std_17)
        target_compile_definitions(ntfs_read_test PRIVATE NTFSLIB_PORTABLE=1 _FILE_OFFSET_BITS=64)
        target_compile_options(ntfs_read_test PRIVATE -fshort-wchar -fno-builtin-wcslen -Wall -Wextra -Wno-multichar)
        target_include_directories(ntfs_read_test PRIVATE
            "${NTFSLIB_ROOT}/include/public"
            "${NTFSLIB_ROOT}/env/linux")
        add_test(NAME ntfs_driver_read COMMAND ntfs_read_test)
    endif()

    if(EXISTS "${NTFS_DRIVER_DIR}/tests/fileinfo.cpp")
        add_executable(ntfs_fileinfo_test "${NTFS_DRIVER_DIR}/tests/fileinfo.cpp")
        add_library(ntfs_fileinfo_host INTERFACE)
        target_compile_features(ntfs_fileinfo_host INTERFACE cxx_std_17)
        target_compile_definitions(ntfs_fileinfo_host INTERFACE NTFSLIB_PORTABLE=1 _FILE_OFFSET_BITS=64)
        target_compile_options(ntfs_fileinfo_host INTERFACE
            -fshort-wchar -fno-builtin-wcslen -fpermissive -w -ffunction-sections -fdata-sections)
        target_link_options(ntfs_fileinfo_host INTERFACE -Wl,--gc-sections)
        target_include_directories(ntfs_fileinfo_host INTERFACE
            "${NTFS_DRIVER_DIR}/tests/hostinc"
            "${NTFSLIB_ROOT}/include/public"
            "${NTFSLIB_ROOT}/env/linux"
            "${NTFSLIB_ROOT}/env/km")
        target_link_libraries(ntfs_fileinfo_test PRIVATE ntfs_fileinfo_host)
        add_test(NAME ntfs_driver_fileinfo COMMAND ntfs_fileinfo_test)
    endif()

    if(EXISTS "${NTFS_DRIVER_DIR}/tests/txf.cpp")
        add_executable(ntfs_txf_test "${NTFS_DRIVER_DIR}/tests/txf.cpp")
        add_library(ntfs_txf_host INTERFACE)
        target_compile_features(ntfs_txf_host INTERFACE cxx_std_17)
        target_compile_definitions(ntfs_txf_host INTERFACE NTFSLIB_PORTABLE=1 _FILE_OFFSET_BITS=64)
        target_compile_options(ntfs_txf_host INTERFACE
            -fshort-wchar -fpermissive -w -ffunction-sections -fdata-sections)
        target_link_options(ntfs_txf_host INTERFACE -Wl,--gc-sections)
        target_include_directories(ntfs_txf_host INTERFACE
            "${NTFS_DRIVER_DIR}/tests/hostinc"
            "${NTFSLIB_ROOT}/include/public"
            "${NTFSLIB_ROOT}/env/linux"
            "${NTFSLIB_ROOT}/env/km")
        target_link_libraries(ntfs_txf_test PRIVATE ntfs_txf_host)
        add_test(NAME ntfs_driver_txf COMMAND ntfs_txf_test)
    endif()

    add_executable(ntfslib_disk_cache_test tests/disk_cache.cpp)
    target_include_directories(ntfslib_disk_cache_test PRIVATE "${NTFSLIB_ROOT}/include/internal")
    target_link_libraries(ntfslib_disk_cache_test PRIVATE ntfslib_linux)
    add_test(NAME ntfslib_linux_disk_cache COMMAND ntfslib_disk_cache_test)

    add_executable(ntfslib_record_refresh_test tests/record_refresh.cpp)
    target_include_directories(ntfslib_record_refresh_test PRIVATE
        "${NTFSLIB_ROOT}/include/internal")
    target_link_libraries(ntfslib_record_refresh_test PRIVATE ntfslib_linux)
    add_test(NAME ntfslib_linux_record_refresh COMMAND ntfslib_record_refresh_test)

    add_executable(ntfslib_pool_new_test tests/pool_new.cpp)
    target_include_directories(ntfslib_pool_new_test PRIVATE
        "${NTFSLIB_ROOT}/include/internal")
    target_link_libraries(ntfslib_pool_new_test PRIVATE ntfslib_linux)
    add_test(NAME ntfslib_linux_pool_new COMMAND ntfslib_pool_new_test)

    add_executable(ntfslib_corrupt_mft_test tests/corrupt_mft.cpp)
    target_include_directories(ntfslib_corrupt_mft_test PRIVATE
        "${NTFSLIB_ROOT}/include/internal")
    target_link_libraries(ntfslib_corrupt_mft_test PRIVATE ntfslib_linux ntfslib_format_host)
    add_test(NAME ntfslib_linux_corrupt_mft COMMAND ntfslib_corrupt_mft_test)

    add_executable(ntfslib_damaged_sizes_test tests/damaged_sizes.cpp)
    target_include_directories(ntfslib_damaged_sizes_test PRIVATE
        "${NTFSLIB_ROOT}/include/internal")
    target_link_libraries(ntfslib_damaged_sizes_test PRIVATE ntfslib_linux ntfslib_format_host)
    add_test(NAME ntfslib_linux_damaged_sizes COMMAND ntfslib_damaged_sizes_test)

    add_executable(ntfslib_format_image
        tests/format_image.cpp
    )
    target_link_libraries(ntfslib_format_image PRIVATE ntfslib_format_host)

    add_executable(ntfslib_posix_bench
        tests/posix_bench.cpp
    )
    target_compile_features(ntfslib_posix_bench PRIVATE cxx_std_17)
    target_compile_options(ntfslib_posix_bench PRIVATE
        -Wall
        -Wextra
    )

    add_executable(ntfslib_posix_edge
        tests/posix_edge.cpp
    )
    target_compile_features(ntfslib_posix_edge PRIVATE cxx_std_17)
    target_compile_options(ntfslib_posix_edge PRIVATE
        -Wall
        -Wextra
        -Wno-unused-result
    )
    find_package(Threads REQUIRED)
    target_link_libraries(ntfslib_posix_edge PRIVATE Threads::Threads)

    add_executable(ntfslib_data_stream tests/data_stream.cpp)
    target_compile_features(ntfslib_data_stream PRIVATE cxx_std_17)
    target_compile_options(ntfslib_data_stream PRIVATE -Wall -Wextra)
    target_link_libraries(ntfslib_data_stream PRIVATE Threads::Threads)

    add_executable(ntfslib_fragmented_power_cut_test tests/fragmented_power_cut.cpp)
    target_compile_features(ntfslib_fragmented_power_cut_test PRIVATE cxx_std_17)
    target_link_libraries(ntfslib_fragmented_power_cut_test PRIVATE ntfslib_linux)
    target_link_options(ntfslib_fragmented_power_cut_test PRIVATE -Wl,--wrap=NtfsWriteVolumeContext)
    foreach(_group "plain file" "plain stream" "compressed file" "sparse file" "sparse stream"
            "full plain file" "full plain stream" "full compressed file" "full sparse file" "folder" "new folder"
            "shrinking folder 72 left" "shrinking folder 36 left" "shrinking folder 12 left" "shrinking folder 1 left"
            "shrinking folder 72 left no space" "shrinking folder 36 left no space" "small folder no space" "full shrinking folder")
        string(REPLACE " " "_" _name "${_group}")
        add_test(NAME ntfslib_linux_fragmented_power_cut_${_name} COMMAND /bin/sh
            "${CMAKE_CURRENT_LIST_DIR}/tests/fragmented_power_cut.sh" "$<TARGET_FILE:ntfslib_format_image>"
            "$<TARGET_FILE:ntfslib_fragmented_power_cut_test>" "${_group}")
    endforeach()

    add_executable(ntfslib_resident_update_test
        tests/resident_update.cpp
    )
    target_compile_features(ntfslib_resident_update_test PRIVATE cxx_std_17)
    target_compile_options(ntfslib_resident_update_test PRIVATE
        -Wall
        -Wextra
    )
    target_include_directories(ntfslib_resident_update_test PRIVATE
        "${NTFSLIB_ROOT}/include/internal"
    )
    target_link_libraries(ntfslib_resident_update_test PRIVATE ntfslib_linux)
    add_test(
        NAME ntfslib_linux_resident_update
        COMMAND ntfslib_resident_update_test
    )

    add_executable(ntfslib_reserved_units_test tests/reserved_units.cpp)
    target_compile_features(ntfslib_reserved_units_test PRIVATE cxx_std_17)
    target_link_libraries(ntfslib_reserved_units_test PRIVATE ntfslib_linux)
    target_link_options(ntfslib_reserved_units_test PRIVATE -Wl,--wrap=NtfsWriteVolumeContext)
    add_test(NAME ntfslib_linux_reserved_units COMMAND /bin/sh
        "${CMAKE_CURRENT_LIST_DIR}/tests/reserved_units.sh" "$<TARGET_FILE:ntfslib_format_image>"
        "$<TARGET_FILE:ntfslib_reserved_units_test>")

    add_executable(ntfslib_object_id_index_test tests/object_id_index.cpp)
    target_compile_features(ntfslib_object_id_index_test PRIVATE cxx_std_17)
    target_link_libraries(ntfslib_object_id_index_test PRIVATE ntfslib_linux)
    add_test(NAME ntfslib_linux_object_id_index COMMAND /bin/sh
        "${CMAKE_CURRENT_LIST_DIR}/tests/reserved_units.sh" "$<TARGET_FILE:ntfslib_format_image>"
        "$<TARGET_FILE:ntfslib_object_id_index_test>")

    add_executable(ntfslib_lznt1_roundtrip_test
        tests/lznt1_roundtrip.cpp
    )
    target_compile_features(ntfslib_lznt1_roundtrip_test PRIVATE cxx_std_17)
    target_compile_options(ntfslib_lznt1_roundtrip_test PRIVATE
        -Wall
        -Wextra
    )
    target_include_directories(ntfslib_lznt1_roundtrip_test PRIVATE
        "${NTFSLIB_ROOT}/include/internal"
    )
    target_link_libraries(ntfslib_lznt1_roundtrip_test PRIVATE ntfslib_linux)
    add_test(
        NAME ntfslib_linux_lznt1_roundtrip
        COMMAND ntfslib_lznt1_roundtrip_test
    )
endif()

if(BUILD_TESTING AND NTFSLIB_BUILD_FUSE)
    find_program(MKNTFS_EXECUTABLE NAMES mkntfs mkfs.ntfs)
    if(MKNTFS_EXECUTABLE)
        add_executable(ntfslib_resident_promotion_test tests/resident_promotion.cpp)
        target_link_libraries(ntfslib_resident_promotion_test PRIVATE ntfslib_linux)
        target_link_options(ntfslib_resident_promotion_test PRIVATE -Wl,--wrap=NtfsWriteVolumeContext)
        add_test(NAME ntfslib_linux_resident_promotion COMMAND /bin/sh
            "${CMAKE_CURRENT_LIST_DIR}/tests/resident_promotion.sh" "$<TARGET_FILE:ntfslib_fuse>"
            "$<TARGET_FILE:ntfslib_resident_promotion_test>" "${MKNTFS_EXECUTABLE}")
    endif()
    find_program(NTFSCP_EXECUTABLE NAMES ntfscp)
    find_program(NTFSCAT_EXECUTABLE NAMES ntfscat)
    if(MKNTFS_EXECUTABLE AND NTFSCP_EXECUTABLE AND NTFSCAT_EXECUTABLE)
        add_executable(ntfslib_compression_rollback_test tests/compression_rollback.cpp)
        target_link_libraries(ntfslib_compression_rollback_test PRIVATE ntfslib_linux)
        if(TARGET ntfs_fileinfo_test)
            add_library(ntfs_rollback_driver OBJECT "${NTFS_DRIVER_DIR}/tests/fileinfo.cpp")
            target_link_libraries(ntfs_rollback_driver PRIVATE ntfs_fileinfo_host)
            target_compile_definitions(ntfs_rollback_driver PUBLIC NTFS_ROLLBACK_DRIVER)
            target_link_libraries(ntfslib_compression_rollback_test PRIVATE ntfs_rollback_driver)
            target_link_options(ntfslib_compression_rollback_test PRIVATE -Wl,--gc-sections)
        endif()
        target_link_options(ntfslib_compression_rollback_test PRIVATE
            -Wl,--wrap=NtfsWriteVolumeContext
            -Wl,--wrap=NtfsReadVolumeContext)
        add_test(NAME ntfslib_linux_compression_rollback COMMAND /bin/sh
            "${CMAKE_CURRENT_LIST_DIR}/tests/compression_rollback.sh"
            "$<TARGET_FILE:ntfslib_compression_rollback_test>" "${MKNTFS_EXECUTABLE}"
            "${NTFSCP_EXECUTABLE}" "${NTFSCAT_EXECUTABLE}" "$<TARGET_FILE:ntfslib_fuse>")
    endif()
    find_program(NTFSTRUNCATE_EXECUTABLE NAMES ntfstruncate)
    find_program(NTFSLS_EXECUTABLE NAMES ntfsls)
    find_program(NTFSLABEL_EXECUTABLE NAMES ntfslabel)
    find_program(NTFSFIX_EXECUTABLE NAMES ntfsfix)
    find_program(NTFSINFO_EXECUTABLE NAMES ntfsinfo)
    find_program(NTFSCLUSTER_EXECUTABLE NAMES ntfscluster)
    find_program(NTFS3G_EXECUTABLE NAMES ntfs-3g)
    find_program(FUSERMOUNT3_EXECUTABLE NAMES fusermount3)
    find_program(NTFSSECAUDIT_EXECUTABLE NAMES ntfssecaudit)
    find_program(FAKEROOT_EXECUTABLE NAMES fakeroot)
    if(MKNTFS_EXECUTABLE)
        add_executable(ntfslib_create_eas_test tests/create_eas.cpp)
        target_compile_features(ntfslib_create_eas_test PRIVATE cxx_std_17)
        target_link_libraries(ntfslib_create_eas_test PRIVATE ntfslib_linux)
        target_link_options(ntfslib_create_eas_test PRIVATE -Wl,--wrap=NtfsWriteVolumeContext)
        add_test(NAME ntfslib_linux_create_eas COMMAND /bin/sh
            "${CMAKE_CURRENT_LIST_DIR}/tests/fresh_volume_test.sh" "$<TARGET_FILE:ntfslib_fuse>"
            "$<TARGET_FILE:ntfslib_create_eas_test>" "${MKNTFS_EXECUTABLE}")
        add_executable(ntfslib_delete_child_test tests/delete_child.cpp)
        target_compile_features(ntfslib_delete_child_test PRIVATE cxx_std_17)
        target_link_libraries(ntfslib_delete_child_test PRIVATE ntfslib_linux)
        add_test(NAME ntfslib_linux_delete_child COMMAND /bin/sh
            "${CMAKE_CURRENT_LIST_DIR}/tests/fresh_volume_test.sh" "$<TARGET_FILE:ntfslib_fuse>"
            "$<TARGET_FILE:ntfslib_delete_child_test>" "${MKNTFS_EXECUTABLE}")
        add_executable(ntfslib_split_compensation_test tests/split_compensation.cpp)
        target_compile_features(ntfslib_split_compensation_test PRIVATE cxx_std_17)
        target_include_directories(ntfslib_split_compensation_test PRIVATE
            "${NTFSLIB_ROOT}/include/internal")
        target_link_libraries(ntfslib_split_compensation_test PRIVATE ntfslib_linux)
        target_link_options(ntfslib_split_compensation_test PRIVATE
            -Wl,--wrap=NtfsWriteVolumeContext
            -Wl,--wrap=NtfsAllocatePoolWithTag)
        add_test(NAME ntfslib_linux_split_compensation COMMAND /bin/sh
            "${CMAKE_CURRENT_LIST_DIR}/tests/split_compensation.sh" "$<TARGET_FILE:ntfslib_fuse>"
            "$<TARGET_FILE:ntfslib_split_compensation_test>" "${MKNTFS_EXECUTABLE}")
        add_executable(ntfslib_many_streams_test tests/many_streams.cpp)
        target_compile_features(ntfslib_many_streams_test PRIVATE cxx_std_17)
        target_link_libraries(ntfslib_many_streams_test PRIVATE ntfslib_linux)
        add_test(NAME ntfslib_linux_many_streams COMMAND /bin/sh
            "${CMAKE_CURRENT_LIST_DIR}/tests/fresh_volume_test.sh" "$<TARGET_FILE:ntfslib_fuse>"
            "$<TARGET_FILE:ntfslib_many_streams_test>" "${MKNTFS_EXECUTABLE}")
        add_executable(ntfslib_extent_teardown_test tests/extent_teardown.cpp)
        target_compile_features(ntfslib_extent_teardown_test PRIVATE cxx_std_17)
        target_include_directories(ntfslib_extent_teardown_test PRIVATE
            "${NTFSLIB_ROOT}/include/internal")
        target_link_libraries(ntfslib_extent_teardown_test PRIVATE ntfslib_linux)
        target_link_options(ntfslib_extent_teardown_test PRIVATE -Wl,--wrap=NtfsAllocatePoolWithTag)
        add_test(NAME ntfslib_linux_extent_teardown COMMAND /bin/sh
            "${CMAKE_CURRENT_LIST_DIR}/tests/fresh_volume_test.sh" "$<TARGET_FILE:ntfslib_fuse>"
            "$<TARGET_FILE:ntfslib_extent_teardown_test>" "${MKNTFS_EXECUTABLE}")
        add_executable(ntfslib_rename_rollback_test tests/rename_rollback.cpp)
        target_compile_features(ntfslib_rename_rollback_test PRIVATE cxx_std_17)
        target_include_directories(ntfslib_rename_rollback_test PRIVATE
            "${NTFSLIB_ROOT}/include/internal")
        target_link_libraries(ntfslib_rename_rollback_test PRIVATE ntfslib_linux)
        target_link_options(ntfslib_rename_rollback_test PRIVATE -Wl,--wrap=NtfsWriteVolumeContext -Wl,--wrap=NtfsAllocatePoolWithTag)
        add_test(NAME ntfslib_linux_rename_rollback COMMAND /bin/sh
            "${CMAKE_CURRENT_LIST_DIR}/tests/fresh_volume_test.sh" "$<TARGET_FILE:ntfslib_fuse>"
            "$<TARGET_FILE:ntfslib_rename_rollback_test>" "${MKNTFS_EXECUTABLE}")
        add_executable(ntfslib_stream_resize_test tests/stream_resize.cpp)
        target_compile_features(ntfslib_stream_resize_test PRIVATE cxx_std_17)
        target_link_libraries(ntfslib_stream_resize_test PRIVATE ntfslib_linux)
        add_test(NAME ntfslib_linux_stream_resize COMMAND /bin/sh
            "${CMAKE_CURRENT_LIST_DIR}/tests/fresh_volume_test.sh" "$<TARGET_FILE:ntfslib_fuse>"
            "$<TARGET_FILE:ntfslib_stream_resize_test>" "${MKNTFS_EXECUTABLE}")
    endif()
    find_program(XXD_EXECUTABLE NAMES xxd)
    find_library(WIM_LIBRARY NAMES wim libwim.so.15)
    set(_ntfslib_format_4k_reference "")
    if(NTFSFIX_EXECUTABLE)
        set(_ntfslib_format_4k_reference "${NTFSFIX_EXECUTABLE}")
    endif()
    add_test(
        NAME ntfslib_linux_format_4k
        COMMAND /bin/sh
            "${CMAKE_CURRENT_LIST_DIR}/tests/format_4k_smoke.sh"
            "$<TARGET_FILE:ntfslib_fuse>"
            ${_ntfslib_format_4k_reference}
    )
    add_test(
        NAME ntfslib_linux_index_record_full
        COMMAND /bin/sh
            "${CMAKE_CURRENT_LIST_DIR}/tests/index_record_full_smoke.sh"
            "$<TARGET_FILE:ntfslib_fuse>"
            "$<TARGET_FILE:ntfslib_format_image>"
    )
    set_tests_properties(
        ntfslib_linux_index_record_full
        PROPERTIES TIMEOUT 600
    )
    add_test(
        NAME ntfslib_linux_long_name_first_promotion
        COMMAND /bin/sh
            "${CMAKE_CURRENT_LIST_DIR}/tests/long_name_first_promotion_smoke.sh"
            "$<TARGET_FILE:ntfslib_fuse>"
    )
    set_tests_properties(
        ntfslib_linux_long_name_first_promotion
        PROPERTIES TIMEOUT 60
    )
    add_test(
        NAME ntfslib_linux_mft_zone
        COMMAND /bin/sh
            "${CMAKE_CURRENT_LIST_DIR}/tests/mft_zone_smoke.sh"
            "$<TARGET_FILE:ntfslib_fuse>"
    )
    if(MKNTFS_EXECUTABLE)
        add_test(
            NAME ntfslib_linux_fragmented_allocation
            COMMAND /bin/sh
                "${CMAKE_CURRENT_LIST_DIR}/tests/fragmented_allocation_smoke.sh"
                "$<TARGET_FILE:ntfslib_fuse>"
                "${MKNTFS_EXECUTABLE}"
                "$<TARGET_FILE:ntfslib_resident_promotion_test>"
        )
        set_tests_properties(
            ntfslib_linux_fragmented_allocation
            PROPERTIES TIMEOUT 120
        )
    endif()
    if(WIM_LIBRARY)
        add_executable(ntfslib_wof_fixture
            tests/wof_fixture.cpp
        )
        target_compile_features(ntfslib_wof_fixture PRIVATE cxx_std_17)
        target_compile_options(ntfslib_wof_fixture PRIVATE
            -Wall
            -Wextra
        )
        target_link_libraries(ntfslib_wof_fixture PRIVATE "${WIM_LIBRARY}")
    endif()
    if(MKNTFS_EXECUTABLE AND
       NTFSCP_EXECUTABLE AND
       NTFSTRUNCATE_EXECUTABLE AND
       NTFSLS_EXECUTABLE AND
       NTFSCAT_EXECUTABLE AND
       NTFSINFO_EXECUTABLE)
        add_test(
            NAME ntfslib_linux_image_smoke
            COMMAND /bin/sh
                "${CMAKE_CURRENT_LIST_DIR}/tests/image_smoke.sh"
                "$<TARGET_FILE:ntfslib_fuse>"
                "${MKNTFS_EXECUTABLE}"
                "${NTFSCP_EXECUTABLE}"
                "${NTFSLIB_ROOT}/../../../../README.md"
                "${NTFSLIB_ROOT}/env/fl/CMakeLists.txt"
                "${NTFSLIB_ROOT}/env/fl/ntfs_fl.h"
                "${NTFSTRUNCATE_EXECUTABLE}"
                "${NTFSLS_EXECUTABLE}"
                "${NTFSCAT_EXECUTABLE}"
                "${NTFSINFO_EXECUTABLE}"
        )
    endif()
    if(MKNTFS_EXECUTABLE AND
       NTFSLABEL_EXECUTABLE AND
       NTFSFIX_EXECUTABLE)
        add_test(
            NAME ntfslib_linux_label_write
            COMMAND /bin/sh
                "${CMAKE_CURRENT_LIST_DIR}/tests/label_write_smoke.sh"
                "$<TARGET_FILE:ntfslib_fuse>"
                "${MKNTFS_EXECUTABLE}"
                "${NTFSLABEL_EXECUTABLE}"
                "${NTFSFIX_EXECUTABLE}"
        )
    endif()
    if(MKNTFS_EXECUTABLE AND
       NTFSCP_EXECUTABLE AND
       NTFSCAT_EXECUTABLE AND
       NTFSFIX_EXECUTABLE)
        add_test(
            NAME ntfslib_linux_data_write
            COMMAND /bin/sh
                "${CMAKE_CURRENT_LIST_DIR}/tests/data_write_smoke.sh"
                "$<TARGET_FILE:ntfslib_fuse>"
                "${MKNTFS_EXECUTABLE}"
                "${NTFSCP_EXECUTABLE}"
                "${NTFSCAT_EXECUTABLE}"
                "${NTFSFIX_EXECUTABLE}"
        )
        if(NTFSINFO_EXECUTABLE AND
           NTFSCLUSTER_EXECUTABLE)
            add_test(
                NAME ntfslib_linux_ads
                COMMAND /bin/sh
                    "${CMAKE_CURRENT_LIST_DIR}/tests/ads_smoke.sh"
                    "$<TARGET_FILE:ntfslib_fuse>"
                    "${MKNTFS_EXECUTABLE}"
                    "${NTFSCP_EXECUTABLE}"
                    "${NTFSCAT_EXECUTABLE}"
                    "${NTFSFIX_EXECUTABLE}"
                    "${NTFSINFO_EXECUTABLE}"
                    "${NTFSCLUSTER_EXECUTABLE}"
            )
            add_test(
                NAME ntfslib_linux_ea_write
                COMMAND /bin/sh
                    "${CMAKE_CURRENT_LIST_DIR}/tests/ea_write_smoke.sh"
                    "$<TARGET_FILE:ntfslib_fuse>"
                    "${MKNTFS_EXECUTABLE}"
                    "${NTFSCP_EXECUTABLE}"
                    "${NTFSCAT_EXECUTABLE}"
                    "${NTFSINFO_EXECUTABLE}"
                    "${NTFSFIX_EXECUTABLE}"
            )
            if(XXD_EXECUTABLE)
                add_test(
                    NAME ntfslib_linux_reparse_write
                    COMMAND /bin/sh
                        "${CMAKE_CURRENT_LIST_DIR}/tests/reparse_write_smoke.sh"
                        "$<TARGET_FILE:ntfslib_fuse>"
                        "${MKNTFS_EXECUTABLE}"
                        "${NTFSCP_EXECUTABLE}"
                        "${NTFSCAT_EXECUTABLE}"
                        "${NTFSINFO_EXECUTABLE}"
                        "${NTFSFIX_EXECUTABLE}"
                        "${XXD_EXECUTABLE}"
                )
            endif()
        endif()
        add_test(
            NAME ntfslib_linux_growth_write
            COMMAND /bin/sh
                "${CMAKE_CURRENT_LIST_DIR}/tests/growth_write_smoke.sh"
                "$<TARGET_FILE:ntfslib_fuse>"
                "${MKNTFS_EXECUTABLE}"
                "${NTFSCP_EXECUTABLE}"
                "${NTFSCAT_EXECUTABLE}"
                "${NTFSFIX_EXECUTABLE}"
        )
        add_test(
            NAME ntfslib_linux_full_base_growth
            COMMAND /bin/sh
                "${CMAKE_CURRENT_LIST_DIR}/tests/full_base_growth_smoke.sh"
                "$<TARGET_FILE:ntfslib_fuse>"
                "${MKNTFS_EXECUTABLE}"
                "${NTFSCP_EXECUTABLE}"
                "${NTFSCAT_EXECUTABLE}"
                "${NTFSFIX_EXECUTABLE}"
        )
        add_test(
            NAME ntfslib_linux_truncate
            COMMAND /bin/sh
                "${CMAKE_CURRENT_LIST_DIR}/tests/truncate_smoke.sh"
                "$<TARGET_FILE:ntfslib_fuse>"
                "${MKNTFS_EXECUTABLE}"
                "${NTFSCP_EXECUTABLE}"
                "${NTFSCAT_EXECUTABLE}"
                "${NTFSFIX_EXECUTABLE}"
        )
    endif()
    if(MKNTFS_EXECUTABLE AND NTFSCAT_EXECUTABLE AND NTFSFIX_EXECUTABLE)
        add_test(
            NAME ntfslib_linux_large_cluster
            COMMAND /bin/sh
                "${CMAKE_CURRENT_LIST_DIR}/tests/large_cluster_smoke.sh"
                "$<TARGET_FILE:ntfslib_fuse>"
                "${MKNTFS_EXECUTABLE}"
                "${NTFSCAT_EXECUTABLE}"
                "${NTFSFIX_EXECUTABLE}"
        )
    endif()
    if(MKNTFS_EXECUTABLE AND
       NTFSLS_EXECUTABLE AND
       NTFSCAT_EXECUTABLE AND
       NTFSINFO_EXECUTABLE AND
       NTFSFIX_EXECUTABLE AND
       NTFS3G_EXECUTABLE AND
       FUSERMOUNT3_EXECUTABLE)
        add_test(
            NAME ntfslib_linux_create
            COMMAND /bin/sh
                "${CMAKE_CURRENT_LIST_DIR}/tests/create_smoke.sh"
                "$<TARGET_FILE:ntfslib_fuse>"
                "${MKNTFS_EXECUTABLE}"
                "${NTFSLS_EXECUTABLE}"
                "${NTFSCAT_EXECUTABLE}"
                "${NTFSINFO_EXECUTABLE}"
                "${NTFSFIX_EXECUTABLE}"
                "${NTFS3G_EXECUTABLE}"
                "${FUSERMOUNT3_EXECUTABLE}"
        )
    endif()
    if(MKNTFS_EXECUTABLE AND
       NTFSLS_EXECUTABLE AND
       NTFSCAT_EXECUTABLE AND
       NTFSINFO_EXECUTABLE AND
       NTFSFIX_EXECUTABLE)
        add_test(
            NAME ntfslib_linux_namespace
            COMMAND /bin/sh
                "${CMAKE_CURRENT_LIST_DIR}/tests/namespace_smoke.sh"
                "$<TARGET_FILE:ntfslib_fuse>"
                "${MKNTFS_EXECUTABLE}"
                "${NTFSLS_EXECUTABLE}"
                "${NTFSCAT_EXECUTABLE}"
                "${NTFSINFO_EXECUTABLE}"
                "${NTFSFIX_EXECUTABLE}"
        )
        set_tests_properties(
            ntfslib_linux_namespace
            PROPERTIES TIMEOUT 600
        )
        add_test(
            NAME ntfslib_linux_unlink
            COMMAND /bin/sh
                "${CMAKE_CURRENT_LIST_DIR}/tests/unlink_smoke.sh"
                "$<TARGET_FILE:ntfslib_fuse>"
                "${MKNTFS_EXECUTABLE}"
                "${NTFSLS_EXECUTABLE}"
                "${NTFSINFO_EXECUTABLE}"
                "${NTFSFIX_EXECUTABLE}"
        )
    endif()
    if(MKNTFS_EXECUTABLE AND
       NTFS3G_EXECUTABLE AND
       FUSERMOUNT3_EXECUTABLE AND
       NTFSCAT_EXECUTABLE AND
       NTFSCLUSTER_EXECUTABLE AND
       NTFSINFO_EXECUTABLE AND
       NTFSFIX_EXECUTABLE)
        add_test(
            NAME ntfslib_linux_sparse_write
            COMMAND /bin/sh
                "${CMAKE_CURRENT_LIST_DIR}/tests/sparse_write_smoke.sh"
                "$<TARGET_FILE:ntfslib_fuse>"
                "${MKNTFS_EXECUTABLE}"
                "${NTFS3G_EXECUTABLE}"
                "${FUSERMOUNT3_EXECUTABLE}"
                "${NTFSCAT_EXECUTABLE}"
                "${NTFSINFO_EXECUTABLE}"
                "${NTFSFIX_EXECUTABLE}"
                "${NTFSCLUSTER_EXECUTABLE}"
        )
        set_tests_properties(
            ntfslib_linux_sparse_write
            PROPERTIES SKIP_RETURN_CODE 77
        )
    endif()
    if(MKNTFS_EXECUTABLE AND
       NTFS3G_EXECUTABLE AND
       FUSERMOUNT3_EXECUTABLE AND
       NTFSLS_EXECUTABLE AND
       NTFSCAT_EXECUTABLE AND
       NTFSFIX_EXECUTABLE)
        add_test(
            NAME ntfslib_linux_mount_write
            COMMAND /bin/sh
                "${CMAKE_CURRENT_LIST_DIR}/tests/mount_write_smoke.sh"
                "$<TARGET_FILE:ntfslib_fuse>"
                "${MKNTFS_EXECUTABLE}"
                "${NTFS3G_EXECUTABLE}"
                "${FUSERMOUNT3_EXECUTABLE}"
                "${NTFSLS_EXECUTABLE}"
                "${NTFSCAT_EXECUTABLE}"
                "${NTFSFIX_EXECUTABLE}"
        )
        set_tests_properties(
            ntfslib_linux_mount_write
            PROPERTIES SKIP_RETURN_CODE 77
        )
        add_test(
            NAME ntfslib_linux_posix_edge
            COMMAND /bin/sh
                "${CMAKE_CURRENT_LIST_DIR}/tests/posix_edge_smoke.sh"
                "$<TARGET_FILE:ntfslib_fuse>"
                "$<TARGET_FILE:ntfslib_posix_edge>"
                "${MKNTFS_EXECUTABLE}"
                "${NTFS3G_EXECUTABLE}"
                "${FUSERMOUNT3_EXECUTABLE}"
                "${NTFSFIX_EXECUTABLE}"
        )
        set_tests_properties(
            ntfslib_linux_posix_edge
            PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 900
        )
        add_test(
            NAME ntfslib_linux_data_stream
            COMMAND /bin/sh
                "${CMAKE_CURRENT_LIST_DIR}/tests/data_stream_smoke.sh"
                "$<TARGET_FILE:ntfslib_fuse>"
                "$<TARGET_FILE:ntfslib_data_stream>"
                "${MKNTFS_EXECUTABLE}"
                "${NTFS3G_EXECUTABLE}"
                "${FUSERMOUNT3_EXECUTABLE}"
                "${NTFSFIX_EXECUTABLE}"
        )
        set_tests_properties(
            ntfslib_linux_data_stream
            PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 900
        )
        find_program(SFDISK_EXECUTABLE NAMES sfdisk)
        set(_ntfslib_sfdisk "")
        if(SFDISK_EXECUTABLE)
            set(_ntfslib_sfdisk "${SFDISK_EXECUTABLE}")
        endif()
        add_test(
            NAME ntfslib_linux_resize
            COMMAND /bin/sh
                "${CMAKE_CURRENT_LIST_DIR}/tests/resize_smoke.sh"
                "$<TARGET_FILE:ntfslib_fuse>"
                "${MKNTFS_EXECUTABLE}"
                "${NTFS3G_EXECUTABLE}"
                "${FUSERMOUNT3_EXECUTABLE}"
                "${NTFSFIX_EXECUTABLE}"
                ${_ntfslib_sfdisk}
        )
        set_tests_properties(
            ntfslib_linux_resize
            PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 900
        )
    endif()
    if(MKNTFS_EXECUTABLE AND
       FUSERMOUNT3_EXECUTABLE AND
       NTFSLS_EXECUTABLE AND
       NTFSFIX_EXECUTABLE)
        add_test(
            NAME ntfslib_linux_index_spill
            COMMAND /bin/sh
                "${CMAKE_CURRENT_LIST_DIR}/tests/index_spill_smoke.sh"
                "$<TARGET_FILE:ntfslib_fuse>"
                "${MKNTFS_EXECUTABLE}"
                "${FUSERMOUNT3_EXECUTABLE}"
                "${NTFSLS_EXECUTABLE}"
                "${NTFSFIX_EXECUTABLE}"
        )
        set_tests_properties(
            ntfslib_linux_index_spill
            PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 600
        )
    endif()
    if(MKNTFS_EXECUTABLE AND
       NTFSCP_EXECUTABLE AND
       NTFSLS_EXECUTABLE AND
       NTFSCAT_EXECUTABLE)
        add_test(
            NAME ntfslib_linux_fuzz
            COMMAND /bin/sh
                "${CMAKE_CURRENT_LIST_DIR}/tests/fuzz_smoke.sh"
                "$<TARGET_FILE:ntfslib_fuse>"
                "${MKNTFS_EXECUTABLE}"
                "${NTFSCP_EXECUTABLE}"
                "${NTFSLS_EXECUTABLE}"
                "${NTFSCAT_EXECUTABLE}"
        )
        set_tests_properties(
            ntfslib_linux_fuzz
            PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 900
        )
    endif()
    if(MKNTFS_EXECUTABLE AND
       NTFS3G_EXECUTABLE AND
       FUSERMOUNT3_EXECUTABLE AND
       NTFSCAT_EXECUTABLE AND
       NTFSFIX_EXECUTABLE)
        add_test(
            NAME ntfslib_linux_crash_consistency
            COMMAND /bin/sh
                "${CMAKE_CURRENT_LIST_DIR}/tests/crash_consistency_smoke.sh"
                "$<TARGET_FILE:ntfslib_fuse>"
                "${MKNTFS_EXECUTABLE}"
                "${NTFS3G_EXECUTABLE}"
                "${FUSERMOUNT3_EXECUTABLE}"
                "${NTFSCAT_EXECUTABLE}"
                "${NTFSFIX_EXECUTABLE}"
        )
        set_tests_properties(
            ntfslib_linux_crash_consistency
            PROPERTIES SKIP_RETURN_CODE 77
        )
    endif()
    if(MKNTFS_EXECUTABLE AND
       NTFS3G_EXECUTABLE AND
       FUSERMOUNT3_EXECUTABLE AND
       NTFSCAT_EXECUTABLE AND
       NTFSINFO_EXECUTABLE AND
       NTFSFIX_EXECUTABLE)
        add_test(
            NAME ntfslib_linux_compressed_write
            COMMAND /bin/sh
                "${CMAKE_CURRENT_LIST_DIR}/tests/compressed_write_smoke.sh"
                "$<TARGET_FILE:ntfslib_fuse>"
                "${MKNTFS_EXECUTABLE}"
                "${NTFS3G_EXECUTABLE}"
                "${FUSERMOUNT3_EXECUTABLE}"
                "${NTFSCAT_EXECUTABLE}"
                "${NTFSINFO_EXECUTABLE}"
                "${NTFSFIX_EXECUTABLE}"
        )
        set_tests_properties(
            ntfslib_linux_compressed_write
            PROPERTIES SKIP_RETURN_CODE 77
        )
    endif()
    if(MKNTFS_EXECUTABLE AND
       NTFSCP_EXECUTABLE AND
       NTFS3G_EXECUTABLE AND
       FUSERMOUNT3_EXECUTABLE AND
       NTFSFIX_EXECUTABLE)
        add_test(
            NAME ntfslib_linux_security_write
            COMMAND /bin/sh
                "${CMAKE_CURRENT_LIST_DIR}/tests/security_write_smoke.sh"
                "$<TARGET_FILE:ntfslib_fuse>"
                "${MKNTFS_EXECUTABLE}"
                "${NTFSCP_EXECUTABLE}"
                "${NTFS3G_EXECUTABLE}"
                "${FUSERMOUNT3_EXECUTABLE}"
                "${NTFSFIX_EXECUTABLE}"
        )
        set_tests_properties(
            ntfslib_linux_security_write
            PROPERTIES SKIP_RETURN_CODE 77
        )
    endif()
    if(MKNTFS_EXECUTABLE AND
       NTFSCP_EXECUTABLE AND
       NTFSCAT_EXECUTABLE AND
       NTFSFIX_EXECUTABLE AND
       NTFSINFO_EXECUTABLE AND
       XXD_EXECUTABLE AND
       WIM_LIBRARY)
        add_test(
            NAME ntfslib_linux_wof
            COMMAND /bin/sh
                "${CMAKE_CURRENT_LIST_DIR}/tests/wof_smoke.sh"
                "$<TARGET_FILE:ntfslib_fuse>"
                "$<TARGET_FILE:ntfslib_wof_fixture>"
                "${MKNTFS_EXECUTABLE}"
                "${NTFSCP_EXECUTABLE}"
                "${NTFSFIX_EXECUTABLE}"
                "${XXD_EXECUTABLE}"
                "${NTFSCAT_EXECUTABLE}"
                "${NTFSINFO_EXECUTABLE}"
        )
    endif()
    if(MKNTFS_EXECUTABLE AND
       NTFSCP_EXECUTABLE AND
       NTFSINFO_EXECUTABLE AND
       NTFSFIX_EXECUTABLE)
        add_test(
            NAME ntfslib_linux_basic_info
            COMMAND /bin/sh
                "${CMAKE_CURRENT_LIST_DIR}/tests/basic_info_smoke.sh"
                "$<TARGET_FILE:ntfslib_fuse>"
                "${MKNTFS_EXECUTABLE}"
                "${NTFSCP_EXECUTABLE}"
                "${NTFSINFO_EXECUTABLE}"
                "${NTFSFIX_EXECUTABLE}"
        )
        if(NTFSCAT_EXECUTABLE)
            add_test(
                NAME ntfslib_linux_dirty_log_readonly
                COMMAND /bin/sh
                    "${CMAKE_CURRENT_LIST_DIR}/tests/dirty_log_readonly_smoke.sh"
                    "$<TARGET_FILE:ntfslib_fuse>"
                    "${MKNTFS_EXECUTABLE}"
                    "${NTFSINFO_EXECUTABLE}"
                    "${NTFSCP_EXECUTABLE}"
                    "${NTFSCAT_EXECUTABLE}"
            )
        endif()
        add_test(
            NAME ntfslib_linux_legacy_record
            COMMAND /bin/sh
                "${CMAKE_CURRENT_LIST_DIR}/tests/legacy_record_smoke.sh"
                "$<TARGET_FILE:ntfslib_fuse>"
                "${MKNTFS_EXECUTABLE}"
                "${NTFSCP_EXECUTABLE}"
                "${NTFSINFO_EXECUTABLE}"
                "${NTFSFIX_EXECUTABLE}"
        )
    endif()
    if(MKNTFS_EXECUTABLE AND
       NTFSCP_EXECUTABLE AND
       NTFSCAT_EXECUTABLE)
        add_test(
            NAME ntfslib_linux_startup_repair
            COMMAND /bin/sh
                "${CMAKE_CURRENT_LIST_DIR}/tests/startup_repair_smoke.sh"
                "$<TARGET_FILE:ntfslib_fuse>"
                "${MKNTFS_EXECUTABLE}"
        )
        add_test(
            NAME ntfslib_linux_check_crosslink
            COMMAND /bin/sh
                "${CMAKE_CURRENT_LIST_DIR}/tests/check_crosslink_smoke.sh"
                "$<TARGET_FILE:ntfslib_fuse>"
                "${MKNTFS_EXECUTABLE}"
                "${NTFSCP_EXECUTABLE}"
                "${NTFSCAT_EXECUTABLE}"
        )
        add_test(
            NAME ntfslib_linux_attribute_list_restore
            COMMAND /bin/sh
                "${CMAKE_CURRENT_LIST_DIR}/tests/attribute_list_restore_smoke.sh"
                "$<TARGET_FILE:ntfslib_fuse>"
                "${MKNTFS_EXECUTABLE}"
                "${NTFSCP_EXECUTABLE}"
        )
    endif()
    if(MKNTFS_EXECUTABLE AND
       NTFSCP_EXECUTABLE AND
       NTFSCAT_EXECUTABLE AND
       NTFSSECAUDIT_EXECUTABLE AND
       FAKEROOT_EXECUTABLE AND
       XXD_EXECUTABLE)
        add_test(
            NAME ntfslib_linux_security
            COMMAND /bin/sh
                "${CMAKE_CURRENT_LIST_DIR}/tests/security_smoke.sh"
                "$<TARGET_FILE:ntfslib_fuse>"
                "${MKNTFS_EXECUTABLE}"
                "${NTFSCP_EXECUTABLE}"
                "${NTFSCAT_EXECUTABLE}"
                "${NTFSSECAUDIT_EXECUTABLE}"
                "${FAKEROOT_EXECUTABLE}"
                "${XXD_EXECUTABLE}"
        )
    endif()
    add_test(
        NAME ntfslib_linux_case_sensitive
        COMMAND /bin/sh
            "${CMAKE_CURRENT_LIST_DIR}/tests/case_sensitive_smoke.sh"
            "$<TARGET_FILE:ntfslib_fuse>"
    )
endif()
