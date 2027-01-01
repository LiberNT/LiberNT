set(MOUNTMGR ${LIBERNT_HOST_SOURCE_ROOT}/drivers/storage/mountmgr)


host_c_test(NAME mountmgr.query_volume_name SOURCE t_query_volume_name.c COMPONENT mountmgr)

host_c_test(NAME kernel32.find_first_volume SOURCE t_find_first_volume.c COMPONENT kernel32)

host_c_test(NAME mountmgr.registry_type SOURCE t_registry_type.c COMPONENT mountmgr)
host_c_test(NAME mountmgr.symlink_query_failure SOURCE t_symlink_query_failure.c COMPONENT mountmgr)
host_c_test(NAME mountmgr.scrub_registry SOURCE t_scrub_registry.c COMPONENT mountmgr)
host_c_test(NAME mountmgr.mount_point_created SOURCE t_mount_point_created.c COMPONENT mountmgr)
host_c_test(NAME mountmgr.name_length SOURCE t_name_length.c COMPONENT mountmgr)
host_c_test(NAME mountmgr.mount_point_deleted SOURCE t_mount_point_deleted.c COMPONENT mountmgr)
if(TARGET mountmgr_mount_point_deleted)
    target_compile_options(mountmgr_mount_point_deleted PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(mountmgr_mount_point_deleted PRIVATE -fsanitize=address,undefined)
endif()
host_c_test(NAME mountmgr.remote_database_wait SOURCE t_remote_database_wait.c COMPONENT mountmgr)
host_c_test(NAME mountmgr.removal_unregister SOURCE t_removal_unregister.c COMPONENT mountmgr)
host_c_test(NAME mountmgr.unload_drain SOURCE t_unload_drain.c COMPONENT mountmgr)
host_c_test(NAME mountmgr.create_point_validation SOURCE t_create_point_validation.c COMPONENT mountmgr)
host_c_test(NAME mountmgr.unprocessed_volumes SOURCE t_unprocessed_volumes.c COMPONENT mountmgr)

host_c_test(NAME mountmgr.redirect_saved_link SOURCE t_redirect_saved_link.c COMPONENT mountmgr)
if(TARGET mountmgr_redirect_saved_link)
    target_compile_options(mountmgr_redirect_saved_link PRIVATE
        -include "${CMAKE_CURRENT_SOURCE_DIR}/list_offset.h"
        -fsanitize=address,undefined -fno-omit-frame-pointer
        -DIoCreateSymbolicLink2=TestIoCreateSymbolicLink2 -DIoDeleteSymbolicLink=TestIoDeleteSymbolicLink)
    target_link_options(mountmgr_redirect_saved_link PRIVATE -fsanitize=address,undefined)
endif()
host_c_test(NAME mountmgr.arrival_link_record SOURCE t_arrival_link_record.c COMPONENT mountmgr
    SOURCES ${MOUNTMGR}/symlink.c)
if(TARGET mountmgr_arrival_link_record)
    target_compile_options(mountmgr_arrival_link_record PRIVATE
        -include "${CMAKE_CURRENT_SOURCE_DIR}/list_offset.h"
        -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(mountmgr_arrival_link_record PRIVATE -fsanitize=address,undefined)
endif()
