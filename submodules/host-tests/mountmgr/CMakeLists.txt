host_c_test(NAME mountmgr.query_volume_name SOURCE t_query_volume_name.c COMPONENT mountmgr)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/find_first_volume.inc
             SOURCE ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/kernel32/client/file/volume.c
             FUNCTIONS FindFirstVolumeW)
add_executable(kernel32_find_first_volume t_find_first_volume.c
    ${CMAKE_CURRENT_BINARY_DIR}/find_first_volume.inc)
target_include_directories(kernel32_find_first_volume PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME kernel32.find_first_volume COMMAND kernel32_find_first_volume)

host_c_test(NAME mountmgr.registry_type SOURCE t_registry_type.c COMPONENT mountmgr)
host_c_test(NAME mountmgr.symlink_query_failure SOURCE t_symlink_query_failure.c COMPONENT mountmgr)
host_c_test(NAME mountmgr.mount_point_created SOURCE t_mount_point_created.c COMPONENT mountmgr)
host_c_test(NAME mountmgr.name_length SOURCE t_name_length.c COMPONENT mountmgr)
host_c_test(NAME mountmgr.remote_database_wait SOURCE t_remote_database_wait.c COMPONENT mountmgr)
