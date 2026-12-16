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
host_c_test(NAME ps.working_set_watch_query SOURCE t_working_set_watch_query.c COMPONENT ntoskrnl)
host_c_test(NAME kd.terminal_size_answer SOURCE t_kd_terminal_size_answer.c COMPONENT ntoskrnl)
host_c_test(NAME ke.fstub_partition_style SOURCE t_fstub_partition_style.c COMPONENT ntoskrnl)
host_c_test(NAME ps.tls_cell SOURCE t_ps_tls_cell.c COMPONENT ntoskrnl)
host_c_test(NAME ke.amd64_hal_ipi_abi SOURCE t_amd64_hal_ipi_abi.c COMPONENT lib_hal_smp)
host_c_test(NAME ke.kd_bus_data SOURCE t_kd_bus_data.c COMPONENT ntoskrnl)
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
