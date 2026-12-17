set(XSTATE_TEST_SOURCE ${CMAKE_CURRENT_BINARY_DIR}/xstate-generated.c)
add_custom_command(OUTPUT ${XSTATE_TEST_SOURCE}
    COMMAND ${CMAKE_COMMAND} -DXSTATE_SOURCE=${REACTOS_HOST_SOURCE_ROOT}/ntos/ke/amd64/xstate.c
            -DFIXTURE=${CMAKE_CURRENT_SOURCE_DIR}/xstate-fixture.c.in
            -DOUTPUT=${XSTATE_TEST_SOURCE}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/make-xstate.cmake
    DEPENDS ${REACTOS_HOST_SOURCE_ROOT}/ntos/ke/amd64/xstate.c
            ${CMAKE_CURRENT_SOURCE_DIR}/xstate-fixture.c.in ${CMAKE_CURRENT_SOURCE_DIR}/make-xstate.cmake
    VERBATIM)
add_executable(ke_xstate_layout ${XSTATE_TEST_SOURCE})
add_test(NAME ke.xstate_layout COMMAND ke_xstate_layout)

host_c_test(NAME ke.dpc_barrier SOURCE t_dpc_barrier.c COMPONENT ntoskrnl LIBS pthread TIMEOUT 30)
host_c_test(NAME ke.nx_policy SOURCE t_nx_policy.c COMPONENT ntoskrnl)
host_c_test(NAME ke.group_affinity_index SOURCE t_group_affinity_index.c COMPONENT ntoskrnl)
host_c_test(NAME ke.process_flags SOURCE t_process_flags.c COMPONENT ntoskrnl)
host_c_test(NAME ke.pnp_stack_drivers SOURCE t_pnp_stack_drivers.c COMPONENT ntoskrnl)
host_c_test(NAME kd.break_in_keyboard SOURCE t_kd_break_in.c COMPONENT ntoskrnl)
host_c_test(NAME kd.break_in_network SOURCE t_kd_net_break_in.c COMPONENT ntoskrnl)
host_c_test(NAME ps.working_set_watch_query SOURCE t_working_set_watch_query.c COMPONENT ntoskrnl)
host_c_test(NAME kd.terminal_size_answer SOURCE t_kd_terminal_size_answer.c COMPONENT ntoskrnl)
host_c_test(NAME ke.fstub_partition_style SOURCE t_fstub_partition_style.c COMPONENT ntoskrnl)
host_c_test(NAME ps.tls_cell SOURCE t_ps_tls_cell.c COMPONENT ntoskrnl)
host_c_test(NAME ke.amd64_hal_ipi_abi SOURCE t_amd64_hal_ipi_abi.c COMPONENT lib_hal_smp)
host_c_test(NAME ke.kd_bus_data SOURCE t_kd_bus_data.c COMPONENT ntoskrnl)
host_c_test(NAME ke.kd_usb_keyboard_drop SOURCE t_kd_usb_keyboard_drop.c COMPONENT ntoskrnl)
host_c_test(NAME ke.kd_boot_log_crash_drop SOURCE t_kd_boot_log_crash_drop.c COMPONENT ntoskrnl)
host_c_test(NAME ke.user_name_capture.object_by_name SOURCE t_user_name_capture_object.c COMPONENT ntoskrnl)
host_c_test(NAME ke.user_name_capture.paging_file_name SOURCE t_user_name_capture_paging.c COMPONENT ntoskrnl)
host_c_test(NAME kd.live_dump_copy SOURCE t_live_dump_copy.c COMPONENT ntoskrnl)
host_c_test(NAME ke.amd64_cache_range_flush SOURCE t_amd64_cache_range_flush.c COMPONENT ntoskrnl)
host_c_test(NAME kd.file_io_silent SOURCE t_kd_file_io_silent.c COMPONENT ntoskrnl)
host_c_test(NAME ex.workqueue_dynamic_exit SOURCE t_workqueue_dynamic_exit.c COMPONENT ntoskrnl)
host_c_test(NAME ex.time_zone_clock SOURCE t_ex_time_zone_clock.c COMPONENT ntoskrnl)
host_c_test(NAME ex.worker_handback SOURCE t_ex_worker_handback.c COMPONENT ntoskrnl)
host_c_test(NAME io.boot_driver_up_only SOURCE t_io_boot_driver_up.c COMPONENT ntoskrnl)
host_c_test(NAME ke.amd64_freeze_targets SOURCE t_amd64_freeze_targets.c COMPONENT ntoskrnl)
host_c_test(NAME ke.amd64_freeze_timeout SOURCE t_amd64_freeze_timeout.c COMPONENT ntoskrnl)
host_c_test(NAME ke.amd64_freeze_publication SOURCE t_amd64_freeze_publication.c COMPONENT ntoskrnl LIBS pthread TIMEOUT 30)
host_c_test(NAME ke.freeze_owner SOURCE t_freeze_owner.c COMPONENT ntoskrnl)
host_c_test(NAME ke.bugcheck_freeze_failure SOURCE t_bugcheck_freeze_failure.c COMPONENT ntoskrnl)

if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
    find_program(KE_ARM64_CLANG NAMES clang)
    find_program(KE_ARM64_LD NAMES ld.lld)
    find_program(KE_ARM64_QEMU NAMES qemu-aarch64)
    find_program(KE_ARM64_NM NAMES llvm-nm)
    find_program(KE_ARM64_OBJDUMP NAMES llvm-objdump)
endif()
host_c_test(NAME ke.crash_control_type SOURCE t_registry_value_type.c COMPONENT ntoskrnl DEFINES CASE_IODUMP)
host_c_test(NAME kd.dump_registry_type SOURCE t_registry_value_type.c COMPONENT ntoskrnl DEFINES CASE_KDDUMP)
host_c_test(NAME ex.sysinfo_registry_type SOURCE t_registry_value_type.c COMPONENT ntoskrnl DEFINES CASE_SYSINFO)
host_c_test(NAME io.interface_name SOURCE t_io_interface_name.c COMPONENT ntoskrnl)
host_c_test(NAME ob.rollback_handle_count SOURCE t_ob_rollback_handle_count.c COMPONENT ntoskrnl)
host_c_test(NAME dbgk.queue_message SOURCE t_dbgk_queue_message.c COMPONENT ntoskrnl)
host_c_test(NAME fsrtl.notify_name SOURCE t_fsrtl_notify_name.c COMPONENT ntoskrnl)
host_c_test(NAME inbv.display_release SOURCE t_inbv_display_release.c COMPONENT ntoskrnl)
host_c_test(NAME inbv.boot_screen_query SOURCE t_inbv_boot_screen_query.c COMPONENT ntoskrnl)
host_c_test(NAME ke.alpc_reply_in_progress SOURCE t_alpc_reply_in_progress.c COMPONENT ntoskrnl)
host_c_test(NAME hal.pci_route_cache SOURCE t_pci_route_cache.c COMPONENT ntoskrnl)

find_program(KE_AP_START_PYTHON3 NAMES python3 python)

if(KE_AP_START_PYTHON3)
    set(AP_START_OWNERSHIP_TEST_SOURCE ${CMAKE_CURRENT_BINARY_DIR}/ap-start-ownership-generated.c)
    add_custom_command(
        OUTPUT ${AP_START_OWNERSHIP_TEST_SOURCE}
        COMMAND ${KE_AP_START_PYTHON3} ${CMAKE_CURRENT_SOURCE_DIR}/make_ap_start_ownership_harness.py
                ${REACTOS_HOST_SOURCE_ROOT}/ntos/ke/arm64/stubs.c
                ${REACTOS_HOST_SOURCE_ROOT}/ntos/hal/arm64/start.c
                ${CMAKE_CURRENT_SOURCE_DIR}/ap_start_prelude.c
                ${CMAKE_CURRENT_SOURCE_DIR}/ap_start_postlude.c
                ${AP_START_OWNERSHIP_TEST_SOURCE}
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/make_ap_start_ownership_harness.py
                ${CMAKE_CURRENT_SOURCE_DIR}/ap_start_prelude.c
                ${CMAKE_CURRENT_SOURCE_DIR}/ap_start_postlude.c
                ${REACTOS_HOST_SOURCE_ROOT}/ntos/ke/arm64/stubs.c
                ${REACTOS_HOST_SOURCE_ROOT}/ntos/hal/arm64/start.c
        COMMENT "Extracting the ARM64 AP-start ownership code verbatim")

    add_executable(ke_arm64_ap_start_ownership ${AP_START_OWNERSHIP_TEST_SOURCE})
    target_compile_features(ke_arm64_ap_start_ownership PRIVATE c_std_99)
    target_compile_options(ke_arm64_ap_start_ownership PRIVATE -fshort-wchar -Wall -Wno-unused-function -Wno-multichar -g
        -O1 -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(ke_arm64_ap_start_ownership PRIVATE -fsanitize=address,undefined)
    add_test(NAME ke.arm64_ap_start_ownership COMMAND ke_arm64_ap_start_ownership)
    set_tests_properties(ke.arm64_ap_start_ownership PROPERTIES TIMEOUT 20)
endif()
