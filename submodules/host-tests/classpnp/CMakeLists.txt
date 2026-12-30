# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Storage class driver library host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

set(CLASSPNP ${REACTOS_HOST_SOURCE_ROOT}/drivers/storage/class/classpnp)

host_c_test(NAME classpnp.firmware_download_send SOURCE t_firmware_download_send.c COMPONENT classpnp
    SOURCES ${CLASSPNP}/class.c ${CLASSPNP}/lock.c ${CLASSPNP}/obsolete.c)
host_c_test(NAME classpnp.autorun_registry_type SOURCE t_autorun_registry_type.c COMPONENT classpnp)
host_c_test(NAME classpnp.gesn_workitem_lock SOURCE t_gesn_workitem_lock.c COMPONENT classpnp)
if(TARGET classpnp_gesn_workitem_lock)
    target_compile_options(classpnp_gesn_workitem_lock PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(classpnp_gesn_workitem_lock PRIVATE -fsanitize=address,undefined)
endif()
host_c_test(NAME classpnp.dump_transfer_limit SOURCE t_dump_transfer_limit.c COMPONENT classpnp)
host_c_test(NAME classpnp.update_disk_properties_lock SOURCE t_update_disk_properties_lock.c COMPONENT classpnp
    SOURCES classpart.c autorunpart.c)
if(TARGET classpnp_update_disk_properties_lock)
    target_compile_options(classpnp_update_disk_properties_lock PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(classpnp_update_disk_properties_lock PRIVATE -fsanitize=address,undefined)
endif()

host_c_test(NAME classpnp.data_overrun_length SOURCE t_data_overrun_length.c COMPONENT classpnp)
if(TARGET classpnp_data_overrun_length)
    target_compile_options(classpnp_data_overrun_length PRIVATE -UDBG -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(classpnp_data_overrun_length PRIVATE -fsanitize=address,undefined)
endif()
host_extract(${CMAKE_CURRENT_BINARY_DIR}/classpnp_create_code.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/storage/class/classpnp/create.c
    FUNCTIONS ClasspCleanupDisableMcn)
host_c_test(NAME classpnp.shared_words SOURCE t_shared_words.c COMPONENT classpnp
    SOURCES ${CMAKE_CURRENT_BINARY_DIR}/classpnp_create_code.h
    INCLUDES ${CMAKE_CURRENT_BINARY_DIR})
