set(XSTATE_TEST_SOURCE ${CMAKE_CURRENT_BINARY_DIR}/xstate-generated.c)
add_custom_command(OUTPUT ${XSTATE_TEST_SOURCE}
    COMMAND ${CMAKE_COMMAND} -DXSTATE_SOURCE=${LIBERNT_HOST_SOURCE_ROOT}/ntos/ke/amd64/xstate.c
            -DFIXTURE=${CMAKE_CURRENT_SOURCE_DIR}/xstate-fixture.c.in
            -DOUTPUT=${XSTATE_TEST_SOURCE}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/make-xstate.cmake
    DEPENDS ${LIBERNT_HOST_SOURCE_ROOT}/ntos/ke/amd64/xstate.c
            ${CMAKE_CURRENT_SOURCE_DIR}/xstate-fixture.c.in ${CMAKE_CURRENT_SOURCE_DIR}/make-xstate.cmake
    VERBATIM)
add_executable(ke_xstate_layout ${XSTATE_TEST_SOURCE})
add_test(NAME ke.xstate_layout COMMAND ke_xstate_layout)

host_c_test(NAME io.error_log_wakeup SOURCE t_error_log_wakeup.c COMPONENT ntoskrnl TIMEOUT 30)
host_c_test(NAME ke.smp_check SOURCE t_smp_check.c COMPONENT ntoskrnl LIBS pthread)
host_c_test(NAME ke.dispatcher_schedules SOURCE t_dispatcher_schedules.c COMPONENT ntoskrnl)
host_c_test(NAME ke.sleep_tick_count SOURCE t_sleep_tick_count.c COMPONENT ntoskrnl)
host_c_test(NAME ke.po_sleep_refused SOURCE t_po_sleep_refused.c COMPONENT ntoskrnl)
host_c_test(NAME ke.po_noted_callback SOURCE t_po_noted_callback.c COMPONENT ntoskrnl)
host_c_test(NAME ke.po_display_activity SOURCE t_po_display_activity.c COMPONENT ntoskrnl)
host_c_test(NAME wmi.firmware_block SOURCE t_wmi_firmware_block.c COMPONENT ntoskrnl)
host_c_test(NAME ex.rundown_reuse SOURCE t_rundown_reuse.c COMPONENT ntoskrnl)
host_c_test(NAME ke.dpc_barrier SOURCE t_dpc_barrier.c COMPONENT ntoskrnl LIBS pthread TIMEOUT 30)
host_c_test(NAME ke.dpc_retire_window SOURCE t_dpc_retire_window.c COMPONENT ntoskrnl)
host_c_test(NAME ke.nx_policy SOURCE t_nx_policy.c COMPONENT ntoskrnl)
host_c_test(NAME ke.po_shutdown SOURCE t_po_shutdown.c COMPONENT ntoskrnl)
host_c_test(NAME ke.group_affinity_index SOURCE t_group_affinity_index.c COMPONENT ntoskrnl)
host_c_test(NAME ke.po_display_callbacks_first SOURCE t_po_display_callbacks_first.c COMPONENT ntoskrnl)
host_c_test(NAME ke.po_setting_callbacks SOURCE t_po_setting_callbacks.c COMPONENT ntoskrnl LIBS pthread TIMEOUT 30)
host_c_test(NAME ke.fault_report SOURCE t_fault_report.c COMPONENT ntoskrnl)
host_c_test(NAME ke.process_flags SOURCE t_process_flags.c COMPONENT ntoskrnl)
host_c_test(NAME ke.thread_flags_alert SOURCE t_thread_flags_alert.c COMPONENT ntoskrnl)
host_c_test(NAME ke.thread_flags_preempt SOURCE t_thread_flags_preempt.c COMPONENT ntoskrnl)
host_c_test(NAME io.error_log_references SOURCE t_error_log_references.c COMPONENT ntoskrnl)
host_c_test(NAME io.hard_error_requester SOURCE t_hard_error_requester.c COMPONENT ntoskrnl)
host_c_test(NAME ke.pnp_stack_drivers SOURCE t_pnp_stack_drivers.c COMPONENT ntoskrnl)
host_c_test(NAME kd.boot_dump_volume_lock SOURCE t_boot_dump_volume_lock.c COMPONENT ntoskrnl)
host_c_test(NAME ke.system_start_devices SOURCE t_system_start_devices.c COMPONENT ntoskrnl LIBS pthread)
host_c_test(NAME ke.thread_misc_flags SOURCE t_thread_misc_flags.c COMPONENT ntoskrnl)
host_c_test(NAME ke.pnp_software_device_database SOURCE t_pnp_software_device_database.c COMPONENT ntoskrnl)
host_c_test(NAME ke.pnp_changed_ids SOURCE t_pnp_changed_ids.c COMPONENT ntoskrnl)
host_c_test(NAME ke.pnp_update_ids SOURCE t_pnp_update_ids.c COMPONENT ntoskrnl)
host_c_test(NAME ke.pool_kdbg_region SOURCE t_pool_kdbg_region.c COMPONENT ntoskrnl)

if(TARGET ke_smp_check)
    add_test(NAME ke.smp_check_release_low COMMAND ke_smp_check release-low)
endif()

host_extract(${CMAKE_CURRENT_BINARY_DIR}/acpi_ecam_offset.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/hal/armcommon/acpi/halacpi.c
    FUNCTIONS HalpAcpiEcamOffsetInAllocation HalpAcpiFindMcfgAllocation HalpAcpiAccessConfigEcam)
add_executable(hal_acpi_ecam_offset t_acpi_ecam_offset.c ${CMAKE_CURRENT_BINARY_DIR}/acpi_ecam_offset.h)
target_compile_options(hal_acpi_ecam_offset PRIVATE -std=gnu11 -O1 -Wall -Wextra -Wno-unused-function)
target_include_directories(hal_acpi_ecam_offset PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME hal.acpi_ecam_offset COMMAND hal_acpi_ecam_offset)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/pnp_boot_allocation.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/io/pnpmgr/pnpresource.c
    FUNCTIONS IopRangeFits IopLastAlignedStart IopPreviousAlignedStart IopRequirementHasSinglePlacement
              IopDescribeFromRequirement IopAdvanceCandidate IopPickBootSetting IopWindowBeyondReach
              IopChoicesBeyondReach IopSearchDownward IopSelectAlternativeList IopPickOneDescriptor
              IopFixupResourceListWithRequirements)
add_executable(io_pnp_boot_setting_allocation t_pnp_boot_setting_allocation.c
    ${CMAKE_CURRENT_BINARY_DIR}/pnp_boot_allocation.h)
target_compile_options(io_pnp_boot_setting_allocation PRIVATE -std=gnu11 -O1 -Wall -Wextra -Wno-unused-function)
target_include_directories(io_pnp_boot_setting_allocation PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME io.pnp_boot_setting_allocation COMMAND io_pnp_boot_setting_allocation)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/pnp_boot_placement.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/io/pnpmgr/pnpresource.c
    FUNCTIONS IopRangeFits IopLastAlignedStart IopPreviousAlignedStart IopRequirementHasSinglePlacement)
add_executable(io_pnp_boot_setting_placement t_pnp_boot_setting_placement.c
    ${CMAKE_CURRENT_BINARY_DIR}/pnp_boot_placement.h)
target_compile_options(io_pnp_boot_setting_placement PRIVATE -std=gnu11 -O1 -Wall -Wextra -Wno-unused-function)
target_include_directories(io_pnp_boot_setting_placement PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME io.pnp_boot_setting_placement COMMAND io_pnp_boot_setting_placement)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/pnp_resdb.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/io/pnpmgr/pnpresdb.c
    FUNCTIONS IopResClassFromType IopResDbIsAncestorOrSelf IopResDbLast IopResDbWindowHolds
              IopResDbConflict IopResDbReserveList IopResDbReleaseOwnerClaim IopResDbRelease
              IopResDbReserve IopResDbReserveBoot IopResDbInitialize
              IopResDbCheck IopResDbCheckDescriptor IopResDbCheckBootDescriptor)
add_executable(io_pnp_resdb_boot_setting t_pnp_resdb_boot_setting.c
    ${CMAKE_CURRENT_BINARY_DIR}/pnp_resdb.h)
target_compile_options(io_pnp_resdb_boot_setting PRIVATE -std=gnu11 -O1 -Wall -Wextra -Wno-unused-function)
target_include_directories(io_pnp_resdb_boot_setting PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME io.pnp_resdb_boot_setting COMMAND io_pnp_resdb_boot_setting)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/arm64_cpacr_fp_simd.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/hal/arm64/start.c
    FUNCTIONS HalpArm64CpacrWithBaseFpSimd)
add_executable(ke_arm64_cpacr_fp_simd t_arm64_cpacr_fp_simd.c
    ${CMAKE_CURRENT_BINARY_DIR}/arm64_cpacr_fp_simd.h)
target_compile_options(ke_arm64_cpacr_fp_simd PRIVATE -std=gnu11 -O1 -Wall -Wextra -Wno-unused-function)
target_compile_definitions(ke_arm64_cpacr_fp_simd PRIVATE "LIBERNT_SOURCE_ROOT=\"${LIBERNT_HOST_SOURCE_ROOT}\"")
target_include_directories(ke_arm64_cpacr_fp_simd PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME ke.arm64_cpacr_fp_simd COMMAND ke_arm64_cpacr_fp_simd)
host_c_test(NAME kd.break_in_keyboard SOURCE t_kd_break_in.c COMPONENT ntoskrnl)
host_c_test(NAME kd.break_in_network SOURCE t_kd_net_break_in.c COMPONENT ntoskrnl)
host_c_test(NAME ps.working_set_watch_query SOURCE t_working_set_watch_query.c COMPONENT ntoskrnl)
host_c_test(NAME ps.process_fault_flags SOURCE t_process_fault_flags.c COMPONENT ntoskrnl)
host_c_test(NAME kd.terminal_size_answer SOURCE t_kd_terminal_size_answer.c COMPONENT ntoskrnl)
host_c_test(NAME ke.fstub_partition_style SOURCE t_fstub_partition_style.c COMPONENT ntoskrnl)
host_c_test(NAME ps.tls_cell SOURCE t_ps_tls_cell.c COMPONENT ntoskrnl)
host_c_test(NAME ps.suspend_ended_thread SOURCE t_suspend_ended_thread.c COMPONENT ntoskrnl)
host_c_test(NAME ke.amd64_hal_ipi_abi SOURCE t_amd64_hal_ipi_abi.c COMPONENT lib_hal_smp)
host_c_test(NAME ke.kd_bus_data SOURCE t_kd_bus_data.c COMPONENT ntoskrnl)
host_c_test(NAME ke.kd_usb_keyboard_drop SOURCE t_kd_usb_keyboard_drop.c COMPONENT ntoskrnl)
host_c_test(NAME ke.kd_boot_log_crash_drop SOURCE t_kd_boot_log_crash_drop.c COMPONENT ntoskrnl)
host_c_test(NAME ke.kd_boot_log_system_partition SOURCE t_kd_boot_log_system_partition.c COMPONENT ntoskrnl)
host_c_test(NAME ke.kd_boot_log_ring SOURCE t_kd_boot_log_ring.c COMPONENT ntoskrnl)
host_c_test(NAME ke.user_name_capture.object_by_name SOURCE t_user_name_capture_object.c COMPONENT ntoskrnl)
host_c_test(NAME ke.user_name_capture.paging_file_name SOURCE t_user_name_capture_paging.c COMPONENT ntoskrnl)
host_c_test(NAME mm.mdl_chunks_no_trim SOURCE t_mdl_chunks_no_trim.c COMPONENT ntoskrnl)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/mm_contiguous_code.h
    SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/mm/nt/ntio.c FUNCTIONS MmAllocateContiguousNodeMemory)
add_executable(mm_contiguous_irql t_mm_contiguous_irql.c ${CMAKE_CURRENT_BINARY_DIR}/mm_contiguous_code.h)
target_include_directories(mm_contiguous_irql PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_compile_options(mm_contiguous_irql PRIVATE -std=gnu11 -Wall -Wextra -Wno-unused-parameter)
add_test(NAME mm.contiguous_irql COMMAND mm_contiguous_irql)
host_c_test(NAME kd.live_dump_copy SOURCE t_live_dump_copy.c COMPONENT ntoskrnl)
host_c_test(NAME kd.crash_dump_transfers SOURCE t_crash_dump_transfers.c COMPONENT ntoskrnl)
host_c_test(NAME ke.amd64_cache_range_flush SOURCE t_amd64_cache_range_flush.c COMPONENT ntoskrnl)
host_c_test(NAME kd.file_io_silent SOURCE t_kd_file_io_silent.c COMPONENT ntoskrnl)
host_c_test(NAME ex.workqueue_dynamic_exit SOURCE t_workqueue_dynamic_exit.c COMPONENT ntoskrnl)
host_c_test(NAME ex.time_zone_clock SOURCE t_ex_time_zone_clock.c COMPONENT ntoskrnl)
host_c_test(NAME ex.worker_handback SOURCE t_ex_worker_handback.c COMPONENT ntoskrnl)
host_c_test(NAME io.boot_driver_up_only SOURCE t_io_boot_driver_up.c COMPONENT ntoskrnl)
host_c_test(NAME io.boot_device_usage SOURCE t_io_boot_device_usage.c COMPONENT ntoskrnl)
host_c_test(NAME io.object_flags SOURCE t_io_object_flags.c COMPONENT ntoskrnl)
host_c_test(NAME mm.system_image_keeps_section SOURCE t_mm_system_image_section.c COMPONENT ntoskrnl)
host_c_test(NAME ke.amd64_freeze_targets SOURCE t_amd64_freeze_targets.c COMPONENT ntoskrnl)
host_c_test(NAME ke.amd64_freeze_switch SOURCE t_amd64_freeze_switch.c COMPONENT ntoskrnl)
host_c_test(NAME kd.switch_processor SOURCE t_kd_switch_processor.c COMPONENT ntoskrnl)

function(kd_switch_unavailable_test arch source)
    set(out ${CMAKE_CURRENT_BINARY_DIR}/kd_switch_${arch})
    file(MAKE_DIRECTORY ${out})
    host_extract(${out}/kd_switch_unavailable.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/ke/${source}
        FUNCTIONS KxSwitchKdProcessor)
    host_c_test(NAME kd.switch_unavailable_${arch} SOURCE t_kd_switch_unavailable.c COMPONENT ntoskrnl
        INCLUDES ${out} SOURCES ${out}/kd_switch_unavailable.h)
endfunction()
kd_switch_unavailable_test(arm arm/mproc.c)
kd_switch_unavailable_test(i386 i386/freeze.c)
kd_switch_unavailable_test(ppc ppc/mp.c)

host_c_test(NAME ke.amd64_freeze_timeout SOURCE t_amd64_freeze_timeout.c COMPONENT ntoskrnl)
host_c_test(NAME ke.amd64_freeze_held_waiter SOURCE t_amd64_freeze_held_waiter.c COMPONENT ntoskrnl)
host_c_test(NAME ke.amd64_freeze_publication SOURCE t_amd64_freeze_publication.c COMPONENT ntoskrnl LIBS pthread TIMEOUT 30)
host_c_test(NAME ke.amd64_freeze_debug_registers SOURCE t_amd64_freeze_debug_registers.c COMPONENT ntoskrnl)
host_c_test(NAME ke.freeze_owner SOURCE t_freeze_owner.c COMPONENT ntoskrnl)
host_c_test(NAME ke.ready_queue_balance SOURCE t_ready_queue_balance.c COMPONENT ntoskrnl)
host_c_test(NAME ke.ready_queue_starvation SOURCE t_ready_queue_starvation.c COMPONENT ntoskrnl)
host_c_test(NAME ke.bugcheck_freeze_failure SOURCE t_bugcheck_freeze_failure.c COMPONENT ntoskrnl)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/apc_delivery_order_code.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/ke/apcobj.c
    FUNCTIONS KiApcTargetState KiIsApcDeliverableToThread KiInsertQueueApc KiDeliverApcList)
add_executable(ke_apc_delivery_order t_apc_delivery_order.c ${CMAKE_CURRENT_BINARY_DIR}/apc_delivery_order_code.h)
target_compile_options(ke_apc_delivery_order PRIVATE -std=gnu11 -Wall)
target_include_directories(ke_apc_delivery_order PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME ke.apc_delivery_order COMMAND ke_apc_delivery_order)
add_test(NAME ke.apc_delivery_order_control COMMAND ke_apc_delivery_order lose-interrupts)
set_tests_properties(ke.apc_delivery_order_control PROPERTIES WILL_FAIL TRUE)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/arm64_service_leave.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/include/internal/arm64/ke.h
    FUNCTIONS KiLeaveServiceException)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/arm64_service_exit.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/ke/arm64/usercall.c
    FUNCTIONS KiExceptionExit)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/arm64_service_frame_code.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/ke/arm64/trapc.c
    FUNCTIONS KiArm64LinkServiceFrame? KiArm64HandleSystemService KiArm64DeliverServiceUserApc KiArm64UserServiceInstruction
              KiArm64UserServiceDispatch KiArm64UserServiceComplete)
add_executable(ke_arm64_service_frame t_arm64_service_frame.c
    ${CMAKE_CURRENT_BINARY_DIR}/arm64_service_leave.h
    ${CMAKE_CURRENT_BINARY_DIR}/arm64_service_exit.h
    ${CMAKE_CURRENT_BINARY_DIR}/arm64_service_frame_code.h)
target_compile_options(ke_arm64_service_frame PRIVATE -std=gnu11 -Wall)
target_include_directories(ke_arm64_service_frame PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME ke.arm64_service_frame COMMAND ke_arm64_service_frame ${LIBERNT_HOST_SOURCE_ROOT}/ntos/ke/arm64/trapvec.S)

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
host_c_test(NAME ke.shared_flag_words SOURCE t_shared_flag_words.c COMPONENT ntoskrnl)
host_c_test(NAME dbgk.queue_message SOURCE t_dbgk_queue_message.c COMPONENT ntoskrnl)
host_c_test(NAME se.token_attributes SOURCE t_se_token_attributes.c COMPONENT ntoskrnl)
add_library(ke_rtl_tables OBJECT ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl/hashtable.c ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl/sid.c)
hostwdk_flags(ke_rtl_tables)
target_include_directories(ke_rtl_tables BEFORE PRIVATE ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl)
host_c_test(NAME se.lowbox_entries SOURCE t_se_lowbox_entries.c COMPONENT ntoskrnl LIBS $<TARGET_OBJECTS:ke_rtl_tables>)
host_c_test(NAME se.linked_sessions SOURCE t_se_linked_sessions.c COMPONENT ntoskrnl)
host_c_test(NAME se.token_lock_order SOURCE t_se_token_lock_order.c COMPONENT ntoskrnl)
host_c_test(NAME se.access_filter_lock SOURCE t_se_access_filter_lock.c COMPONENT ntoskrnl)
host_c_test(NAME se.token_adjust_write SOURCE t_se_token_adjust_write.c COMPONENT ntoskrnl)
host_c_test(NAME se.token_dynamic_part SOURCE t_se_token_dynamic_part.c COMPONENT ntoskrnl)
host_c_test(NAME se.token_set_lock SOURCE t_se_token_set_lock.c COMPONENT ntoskrnl)
host_c_test(NAME fsrtl.notify_name SOURCE t_fsrtl_notify_name.c COMPONENT ntoskrnl)
host_c_test(NAME inbv.display_release SOURCE t_inbv_display_release.c COMPONENT ntoskrnl)
host_c_test(NAME kd.stop_screen SOURCE t_kd_stop_screen.c COMPONENT ntoskrnl)
host_c_test(NAME kd.unanswered_prompt SOURCE t_kd_unanswered_prompt.c COMPONENT ntoskrnl)
host_c_test(NAME inbv.boot_screen_query SOURCE t_inbv_boot_screen_query.c COMPONENT ntoskrnl)
host_c_test(NAME inbv.memory_display SOURCE t_inbv_memory_display.c COMPONENT ntoskrnl)
host_c_test(NAME inbv.memory_display_once SOURCE t_inbv_memory_display_once.c COMPONENT ntoskrnl)
host_c_test(NAME inbv.screen_given_up SOURCE t_inbv_screen_given_up.c COMPONENT ntoskrnl)
host_c_test(NAME bootvid.memory_display SOURCE t_bootvid_memory_display.c
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/drivers/base/bootvid)
host_c_test(NAME ke.alpc_callback SOURCE t_alpc_callback.c COMPONENT ntoskrnl)
host_c_test(NAME ke.alpc_reply_in_progress SOURCE t_alpc_reply_in_progress.c COMPONENT ntoskrnl)
host_c_test(NAME hal.pci_route_cache SOURCE t_pci_route_cache.c COMPONENT ntoskrnl)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/arm64_counter_hal.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/hal/armcommon/timer.c
    FUNCTIONS HalpGenericTimerReadCounter)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/arm64_counter_kernel.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/ke/arm64/interrupt.c
    FUNCTIONS KiArm64ReadCounter KiArm64WriteTimerCompare)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/arm64_counter_user.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/dll/ntdll/rtl/arm64/perfctr.c
    BLOCKS "#define RTL_ARM64_" "#define RTL_ARM64_" FUNCTIONS RtlpArchQueryPerformanceCounter)
add_executable(ke_arm64_counter_read t_arm64_counter_read.c ${CMAKE_CURRENT_BINARY_DIR}/arm64_counter_hal.h
    ${CMAKE_CURRENT_BINARY_DIR}/arm64_counter_kernel.h ${CMAKE_CURRENT_BINARY_DIR}/arm64_counter_user.h)
target_compile_options(ke_arm64_counter_read PRIVATE -std=gnu11 -O1 -Wall -Wextra -Wno-unused-function)
target_include_directories(ke_arm64_counter_read PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME ke.arm64_counter_read COMMAND ke_arm64_counter_read)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/riscv_clock.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/hal/halriscv64/clock.c
    BLOCKS "typedef struct _HAL_RISCV_CLOCK" "static ULONG HalpProfileInterval"
    FUNCTIONS HalpRiscvIncrementToTicks HalpRiscvWriteClockDeadline HalpRiscvStartClock HalpRiscvSuspendClockTick
              HalpRiscvConsumeSuspendedTicks HalpRiscvResumeClockTick HalpRiscvQuerySuspendedClockTicks
              HalpRiscvClockInterrupt)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/riscv_idle.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/ke/riscv64/thrdini.c
    FUNCTIONS KiRiscvEnterFenceSleep KiRiscvLeaveFenceSleep KiRiscvIdleWait KiRiscvCreditIdleTicks
              KiRiscvRefreshProcessorRunTime KiIdleLoop)
add_executable(ke_riscv_idle_clock t_riscv_idle_clock.c ${CMAKE_CURRENT_BINARY_DIR}/riscv_clock.h
    ${CMAKE_CURRENT_BINARY_DIR}/riscv_idle.h)
target_compile_options(ke_riscv_idle_clock PRIVATE -std=gnu11 -g -O1 -Wall -Wextra -Wno-unused-function)
target_include_directories(ke_riscv_idle_clock PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME ke.riscv_idle_clock COMMAND ke_riscv_idle_clock)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/arm_boot_mark_enum.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/include/internal/ke.h
    BLOCKS "typedef enum _KI_BOOT_MARK" "} KI_BOOT_MARK")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/arm_boot_mark.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/ke/arm/kiinit.c
    BLOCKS "#define KI_BOOT_MARK_COLUMNS" "static ULONG KiBootMarkPitch" FUNCTIONS KiArmBootMarkStart KiArmBootMark)
add_executable(ke_arm_boot_mark t_arm_boot_mark.c ${CMAKE_CURRENT_BINARY_DIR}/arm_boot_mark_enum.h
    ${CMAKE_CURRENT_BINARY_DIR}/arm_boot_mark.h)
target_compile_options(ke_arm_boot_mark PRIVATE -std=gnu11 -g -Wall -Wextra -Wno-unused-parameter -Wno-unused-function
    -fsanitize=address,undefined -fno-sanitize-recover=all)
target_link_options(ke_arm_boot_mark PRIVATE -fsanitize=address,undefined)
target_include_directories(ke_arm_boot_mark PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME ke.arm_boot_mark COMMAND ke_arm_boot_mark)

set(KE_ARM_ABORT_HEADERS ${CMAKE_CURRENT_BINARY_DIR}/arm_abort_faults.h ${CMAKE_CURRENT_BINARY_DIR}/arm_abort_fsr.h
    ${CMAKE_CURRENT_BINARY_DIR}/arm_abort_handler.h)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/arm_abort_faults.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/include/internal/arm/mm.h
    BLOCKS "#define MI_ARM_FAULT_PRESENT " "#define MI_ARM_FAULT_EXECUTE ")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/arm_abort_fsr.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/ke/arm/trapc.c
    BLOCKS "#define FSR_STATUS(s)" "#define FSR_DEBUG ")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/arm_abort_handler.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/ke/arm/trapc.c
    FUNCTIONS KiArmHandleAbort)
add_executable(ke_arm_abort_status t_arm_abort_status.c ${KE_ARM_ABORT_HEADERS})
target_compile_options(ke_arm_abort_status PRIVATE -std=c11 -g -Wall -Wno-unused-function)
target_include_directories(ke_arm_abort_status PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME ke.arm_abort_status COMMAND ke_arm_abort_status)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/arm_firmware_ke.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/include/internal/arm/ke.h
    BLOCKS "#define CPSR_MODE_MASK " "#define CPSR_FLAGS_MASK "
           "#define KI_ARM_FIRMWARE_ARGUMENTS " "#define KI_ARM_FIRMWARE_ARGUMENTS "
           "typedef struct _KI_ARM_FIRMWARE_CALL" "} KI_ARM_FIRMWARE_CALL")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/arm_firmware_call.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/ke/arm/firmware.c
    BLOCKS "#define KI_ARM_FIRMWARE_CALL_SLOTS " "static PKI_ARM_FIRMWARE_CALL KiArmFirmwareCalls"
    FUNCTIONS KiArmRecoverFirmwareFault KiArmCallFirmware)
add_executable(ke_arm_firmware_call t_arm_firmware_call.c ${KE_ARM_ABORT_HEADERS} ${CMAKE_CURRENT_BINARY_DIR}/arm_firmware_ke.h
    ${CMAKE_CURRENT_BINARY_DIR}/arm_firmware_call.h)
target_compile_options(ke_arm_firmware_call PRIVATE -std=gnu11 -g -Wall -Wno-unused-function)
target_include_directories(ke_arm_firmware_call PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME ke.arm_firmware_call COMMAND ke_arm_firmware_call)

set(KE_ARM_INTERRUPT ${LIBERNT_HOST_SOURCE_ROOT}/ntos/ke/arm/interrupt.c)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/arm_secondary_vectors.h SOURCE ${KE_ARM_INTERRUPT}
    BLOCKS "#define KI_ARM_INTERRUPT_VECTORS" "#define KI_ARM_INTERRUPT_VECTORS")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/arm_secondary_hal.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/hal/armcommon/halarm64.c
    FUNCTIONS HalpSecondaryArchVectorBase)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/arm_secondary_dispatch.h SOURCE ${KE_ARM_INTERRUPT}
    FUNCTIONS KeDispatchSecondaryInterrupt)
add_executable(ke_arm_secondary_dispatch t_arm_secondary_dispatch.c ${CMAKE_CURRENT_BINARY_DIR}/arm_secondary_vectors.h
    ${CMAKE_CURRENT_BINARY_DIR}/arm_secondary_hal.h ${CMAKE_CURRENT_BINARY_DIR}/arm_secondary_dispatch.h)
target_compile_options(ke_arm_secondary_dispatch PRIVATE -std=gnu11 -O1 -Wall -Wextra -Wno-unused-function
    -Wno-unused-parameter)
target_include_directories(ke_arm_secondary_dispatch PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME ke.arm_secondary_dispatch COMMAND ke_arm_secondary_dispatch)

find_program(KE_ARM_CLANG NAMES clang)
find_program(KE_ARM_LD NAMES ld.lld ld.lld-mp-21 ld.lld-mp-19)
find_program(KE_ARM_QEMU NAMES qemu-system-arm)
if(KE_ARM_CLANG AND KE_ARM_LD AND KE_ARM_QEMU)
    set(KE_ARM_OVERFLOW_DIR ${CMAKE_CURRENT_BINARY_DIR}/arm-stack-overflow)
    set(KE_ARM_TARGET --target=armv7a-none-eabi -mfloat-abi=softfp -march=armv7-a -mfpu=vfpv3)
    add_custom_command(OUTPUT ${KE_ARM_OVERFLOW_DIR}/vectors.S
        COMMAND ${CMAKE_COMMAND} -DSOURCE=${LIBERNT_HOST_SOURCE_ROOT}/ntos/ke/arm/trap.S -DOUTPUT=${KE_ARM_OVERFLOW_DIR}/vectors.S
                -P ${CMAKE_CURRENT_SOURCE_DIR}/arm_trap_vectors.cmake
        DEPENDS ${LIBERNT_HOST_SOURCE_ROOT}/ntos/ke/arm/trap.S ${CMAKE_CURRENT_SOURCE_DIR}/arm_trap_vectors.cmake
        VERBATIM)
    add_custom_command(OUTPUT ${KE_ARM_OVERFLOW_DIR}/vectors.o
        COMMAND ${KE_ARM_CLANG} ${KE_ARM_TARGET} -I ${LIBERNT_HOST_SOURCE_ROOT}/ntos/ke/arm -MD -MF ${KE_ARM_OVERFLOW_DIR}/vectors.d
                -c ${KE_ARM_OVERFLOW_DIR}/vectors.S -o ${KE_ARM_OVERFLOW_DIR}/vectors.o
        DEPENDS ${KE_ARM_OVERFLOW_DIR}/vectors.S
        DEPFILE ${KE_ARM_OVERFLOW_DIR}/vectors.d
        VERBATIM)
    add_custom_command(OUTPUT ${KE_ARM_OVERFLOW_DIR}/harness_asm.o
        COMMAND ${KE_ARM_CLANG} ${KE_ARM_TARGET} -c ${CMAKE_CURRENT_SOURCE_DIR}/arm_stack_overflow_harness.S
                -o ${KE_ARM_OVERFLOW_DIR}/harness_asm.o
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/arm_stack_overflow_harness.S
        VERBATIM)
    set(KE_ARM_OVERFLOW_IMAGES)
    foreach(Scenario 1 2)
        add_custom_command(OUTPUT ${KE_ARM_OVERFLOW_DIR}/image${Scenario}.elf
            COMMAND ${KE_ARM_CLANG} ${KE_ARM_TARGET} -O1 -mthumb -ffreestanding -fno-builtin -DSCENARIO=${Scenario}
                    -c ${CMAKE_CURRENT_SOURCE_DIR}/arm_stack_overflow_harness.c -o ${KE_ARM_OVERFLOW_DIR}/harness${Scenario}.o
            COMMAND ${KE_ARM_LD} -T ${CMAKE_CURRENT_SOURCE_DIR}/arm_harness.ld -o ${KE_ARM_OVERFLOW_DIR}/image${Scenario}.elf
                    ${KE_ARM_OVERFLOW_DIR}/vectors.o ${KE_ARM_OVERFLOW_DIR}/harness_asm.o ${KE_ARM_OVERFLOW_DIR}/harness${Scenario}.o
            DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/arm_stack_overflow_harness.c ${CMAKE_CURRENT_SOURCE_DIR}/arm_harness.ld
                    ${KE_ARM_OVERFLOW_DIR}/vectors.o ${KE_ARM_OVERFLOW_DIR}/harness_asm.o
            VERBATIM)
        list(APPEND KE_ARM_OVERFLOW_IMAGES ${KE_ARM_OVERFLOW_DIR}/image${Scenario}.elf)
    endforeach()
    add_custom_target(ke_arm_stack_overflow_images ALL DEPENDS ${KE_ARM_OVERFLOW_IMAGES})
    add_test(NAME ke.arm_stack_overflow
        COMMAND ${CMAKE_COMMAND} -DQEMU=${KE_ARM_QEMU}
                -DIMAGE_1=${KE_ARM_OVERFLOW_DIR}/image1.elf
                "-DWHAT_1=a kernel stack overflow into the guard bugchecks UNEXPECTED_KERNEL_MODE_TRAP/EXCEPTION_DOUBLE_FAULT on the panic stack"
                -DIMAGE_2=${KE_ARM_OVERFLOW_DIR}/image2.elf
                "-DWHAT_2=an ordinary kernel data abort still reaches KiArmTrapDispatch"
                -P ${CMAKE_CURRENT_SOURCE_DIR}/arm_qemu_semihost.cmake)
    set_tests_properties(ke.arm_stack_overflow PROPERTIES TIMEOUT 60)

    set(KE_ARM_DPC_DIR ${CMAKE_CURRENT_BINARY_DIR}/arm-dpc-stack)
    host_extract(${KE_ARM_DPC_DIR}/arm_dpc_call_on_stack.S SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/ke/arm/trap.S
        BLOCKS "    .global KiArmCallOnStack" "    pop {r4, pc}")
    host_extract(${KE_ARM_DPC_DIR}/arm_dpc_retire.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/ke/arm/irql.c
        FUNCTIONS KiRetireDpcListInDpcStack)
    add_custom_command(OUTPUT ${KE_ARM_DPC_DIR}/image.elf
        COMMAND ${KE_ARM_CLANG} ${KE_ARM_TARGET} -I ${KE_ARM_DPC_DIR} -c ${CMAKE_CURRENT_SOURCE_DIR}/arm_dpc_stack_harness.S
                -o ${KE_ARM_DPC_DIR}/harness_asm.o
        COMMAND ${KE_ARM_CLANG} ${KE_ARM_TARGET} -O1 -mthumb -ffreestanding -fno-builtin -I ${KE_ARM_DPC_DIR}
                -c ${CMAKE_CURRENT_SOURCE_DIR}/arm_dpc_stack_harness.c -o ${KE_ARM_DPC_DIR}/harness.o
        COMMAND ${KE_ARM_LD} -T ${CMAKE_CURRENT_SOURCE_DIR}/arm_harness.ld -o ${KE_ARM_DPC_DIR}/image.elf
                ${KE_ARM_DPC_DIR}/harness_asm.o ${KE_ARM_DPC_DIR}/harness.o
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/arm_dpc_stack_harness.S ${CMAKE_CURRENT_SOURCE_DIR}/arm_dpc_stack_harness.c
                ${CMAKE_CURRENT_SOURCE_DIR}/arm_harness.ld ${KE_ARM_DPC_DIR}/arm_dpc_call_on_stack.S ${KE_ARM_DPC_DIR}/arm_dpc_retire.h
        VERBATIM)
    add_custom_target(ke_arm_dpc_stack_image ALL DEPENDS ${KE_ARM_DPC_DIR}/image.elf)
    add_test(NAME ke.arm_dpc_stack
        COMMAND ${CMAKE_COMMAND} -DQEMU=${KE_ARM_QEMU} -DIMAGE_1=${KE_ARM_DPC_DIR}/image.elf
                "-DWHAT_1=KiRetireDpcListInDpcStack runs KiRetireDpcList on the DPC stack and returns to the caller's stack"
                -P ${CMAKE_CURRENT_SOURCE_DIR}/arm_qemu_semihost.cmake)
    set_tests_properties(ke.arm_dpc_stack PROPERTIES TIMEOUT 60)
endif()

set(KE_IOARCNAME ${LIBERNT_HOST_SOURCE_ROOT}/ntos/io/iomgr/ioarcname.c)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/arc_system_partition_defines.h SOURCE ${KE_IOARCNAME}
    BLOCKS "#define IOP_BOOT_DEVICE_WAIT_ATTEMPTS" "#define IOP_BOOT_DEVICE_WAIT_MS")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/arc_system_partition_wait.h SOURCE ${KE_IOARCNAME}
    FUNCTIONS IopArcBootDeviceMayArriveLate IopArcSystemDeviceMayArriveLate? IopCreateArcNames)
add_executable(ke_arc_system_partition_wait t_arc_system_partition_wait.c
    ${CMAKE_CURRENT_BINARY_DIR}/arc_system_partition_defines.h ${CMAKE_CURRENT_BINARY_DIR}/arc_system_partition_wait.h)
target_compile_options(ke_arc_system_partition_wait PRIVATE -std=gnu11 -g -Wall -Wno-unused-function -Wno-unused-variable)
target_include_directories(ke_arc_system_partition_wait PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME ke.arc_system_partition_wait COMMAND ke_arc_system_partition_wait)

set(KE_ACPI_SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/drivers/bus/acpi)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/acpi_pdo_power_state_states.h SOURCE ${KE_ACPI_SOURCE}/acpica/include/actypes.h
    BLOCKS "#define ACPI_STATE_UNKNOWN" "#define ACPI_STATE_C0")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/acpi_pdo_power_state_bus.h SOURCE ${KE_ACPI_SOURCE}/busmgr/bus.c
    FUNCTIONS acpi_bus_get_device acpi_bus_get_power_locked acpi_bus_get_power)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/acpi_pdo_power_state_pnp.h SOURCE ${KE_ACPI_SOURCE}/pnp.c
    FUNCTIONS Bus_InitializePdo)
add_executable(ke_acpi_pdo_power_state t_acpi_pdo_power_state.c ${CMAKE_CURRENT_BINARY_DIR}/acpi_pdo_power_state_states.h
    ${CMAKE_CURRENT_BINARY_DIR}/acpi_pdo_power_state_bus.h ${CMAKE_CURRENT_BINARY_DIR}/acpi_pdo_power_state_pnp.h)
target_compile_options(ke_acpi_pdo_power_state PRIVATE -std=gnu11 -w -Werror=implicit-function-declaration
    -ftrivial-auto-var-init=pattern)
target_include_directories(ke_acpi_pdo_power_state PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME ke.acpi_pdo_power_state COMMAND ke_acpi_pdo_power_state)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/acpi_power_resource_gpio_power.h SOURCE ${KE_ACPI_SOURCE}/busmgr/power.c
    BLOCKS "struct acpi_power_reference" "}" "struct acpi_power_resource" "}"
    FUNCTIONS acpi_power_get_context acpi_power_get_state acpi_power_get_list_state acpi_power_on acpi_power_off_device
              acpi_power_get_inferred_state acpi_power_list_has acpi_power_transition acpi_power_add)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/acpi_power_resource_gpio_bus.h SOURCE ${KE_ACPI_SOURCE}/busmgr/bus.c
    FUNCTIONS acpi_bus_get_device acpi_bus_get_power_locked acpi_bus_get_power acpi_bus_set_power)
add_executable(ke_acpi_power_resource_gpio t_acpi_power_resource_gpio.c ${CMAKE_CURRENT_BINARY_DIR}/acpi_power_resource_gpio_power.h
    ${CMAKE_CURRENT_BINARY_DIR}/acpi_power_resource_gpio_bus.h)
target_compile_options(ke_acpi_power_resource_gpio PRIVATE -std=gnu11 -w -Werror=implicit-function-declaration
    -ftrivial-auto-var-init=pattern)
target_include_directories(ke_acpi_power_resource_gpio PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME ke.acpi_power_resource_gpio COMMAND ke_acpi_power_resource_gpio)

add_executable(ke_cmbatt_stack t_cmbatt_stack.c)
target_compile_options(ke_cmbatt_stack PRIVATE -std=gnu11 -g -Wall)
add_test(NAME ke.cmbatt_stack COMMAND ke_cmbatt_stack ${LIBERNT_HOST_SOURCE_ROOT}/drivers/acpi/cmbatt)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/cmbatt_time_constants.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/drivers/acpi/cmbatt/cmbatt.h
    BLOCKS "#define CMBATT_GENERIC_STATUS" "#define CMBATT_CAPACITY_BOGUS"
           "#define ACPI_BATT_STAT_DISCHARG" "#define ACPI_BATT_STAT_CRITICAL")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/cmbatt_time_limits.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/psdk/batclass.h
    BLOCKS "#define BATTERY_UNKNOWN_CAPACITY" "#define BATTERY_UNKNOWN_RATE")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/cmbatt_time_query.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/drivers/acpi/cmbatt/cmbatt.c
    BLOCKS "        case BatteryEstimatedTime:" "            break;")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/cmbatt_time_return.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/drivers/acpi/cmbatt/cmbatt.c
    BLOCKS "    /* Return the required length" "    return Status;")
add_executable(ke_cmbatt_time t_cmbatt_time.c ${CMAKE_CURRENT_BINARY_DIR}/cmbatt_time_constants.h
    ${CMAKE_CURRENT_BINARY_DIR}/cmbatt_time_limits.h ${CMAKE_CURRENT_BINARY_DIR}/cmbatt_time_query.h ${CMAKE_CURRENT_BINARY_DIR}/cmbatt_time_return.h)
target_compile_options(ke_cmbatt_time PRIVATE -Wall -Wextra -Werror)
target_include_directories(ke_cmbatt_time PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME ke.cmbatt_time COMMAND ke_cmbatt_time)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/cmbatt_trip_point_header.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/drivers/acpi/cmbatt/cmbatt.h
    BLOCKS "#define CMBATT_GENERIC_STATUS" "#define CMBATT_ACPI_ASSERT"
           "#define ACPI_BATT_NOTIFY_STATUS" "#define ACPI_BATT_POWER_UNIT_AMPS")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/cmbatt_trip_point_code.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/drivers/acpi/cmbatt/cmbatt.c
    FUNCTIONS CmBattSetStatusNotify)
add_executable(ke_cmbatt_trip_point t_cmbatt_trip_point.c ${CMAKE_CURRENT_BINARY_DIR}/cmbatt_trip_point_header.h
    ${CMAKE_CURRENT_BINARY_DIR}/cmbatt_trip_point_code.h)
target_compile_options(ke_cmbatt_trip_point PRIVATE -std=gnu11 -w -Werror=implicit-function-declaration)
target_include_directories(ke_cmbatt_trip_point PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME ke.cmbatt_trip_point COMMAND ke_cmbatt_trip_point)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/stack_expansion_wait_mm.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/mm/nt/ntprocess.c
    BLOCKS "#define MI_STACK_CACHE_DEPTH" "static KSPIN_LOCK MiStackCacheLock"
    FUNCTIONS MiAllocateKernelStack? MmCreateKernelStack MmCreateKernelStackNoWait? MmDeleteKernelStack)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/stack_expansion_wait_ke.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/ke/kernmain.c
    BLOCKS "typedef struct _KI_STACK_CALLOUT" "} KI_STACK_CALLOUT"
           "#define KI_CALLOUT_STACK_SIGNATURE" "} KI_CALLOUT_STACK"
    FUNCTIONS KiRunStackCallout KiCalloutOnNewStack KeExpandKernelStackAndCalloutEx)
add_executable(ke_stack_expansion_wait t_stack_expansion_wait.c ${CMAKE_CURRENT_BINARY_DIR}/stack_expansion_wait_mm.h
    ${CMAKE_CURRENT_BINARY_DIR}/stack_expansion_wait_ke.h)
target_compile_options(ke_stack_expansion_wait PRIVATE -std=gnu11 -O1 -Wall -Wno-unused-function)
target_include_directories(ke_stack_expansion_wait PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME ke.stack_expansion_wait COMMAND ke_stack_expansion_wait)
set_tests_properties(ke.stack_expansion_wait PROPERTIES TIMEOUT 60)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(KE_ARM_SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/ke/arm)
    host_extract(${CMAKE_CURRENT_BINARY_DIR}/arm_startup_loader.h SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/libernt/arc/arc.h
        BLOCKS "#define ARM_LOADER_KSEG0_BASE " "#define ARM_LOADER_DACR ")
    host_extract(${CMAKE_CURRENT_BINARY_DIR}/arm_startup_block.h SOURCE ${KE_ARM_SOURCE}/mproc.c
        BLOCKS "#define KI_ARM_SECTION " "} KI_ARM_STARTUP_BLOCK")
    host_extract(${CMAKE_CURRENT_BINARY_DIR}/arm_startup_code.h SOURCE ${KE_ARM_SOURCE}/mproc.c
        FUNCTIONS KiArmMapSystemRoot? KiArmPrepareStartupBlock)
    add_executable(ke_arm_startup_root t_arm_startup_root.c ${CMAKE_CURRENT_BINARY_DIR}/arm_startup_loader.h
        ${CMAKE_CURRENT_BINARY_DIR}/arm_startup_block.h ${CMAKE_CURRENT_BINARY_DIR}/arm_startup_code.h)
    target_compile_options(ke_arm_startup_root PRIVATE -std=gnu11 -g -O1 -Wall -Wno-unused-function -Wno-unused-variable)
    target_include_directories(ke_arm_startup_root PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
    add_test(NAME ke.arm_startup_root COMMAND ke_arm_startup_root)
endif()

host_extract(${CMAKE_CURRENT_BINARY_DIR}/ex_user_locale_code.h
    SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/ntos/ex/exlocale.c
    BLOCKS "#define EXP_LOCALE_USER_KEY" "#define EXP_LOCALE_DIGITS"
    FUNCTIONS ExpOpenLocaleKey ExpReadLocaleValue ExpWriteLocaleValue NtQueryDefaultLocale NtSetDefaultLocale)
add_executable(ex_user_locale t_ex_user_locale.c ${CMAKE_CURRENT_BINARY_DIR}/ex_user_locale_code.h)
target_include_directories(ex_user_locale PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME ex.user_locale COMMAND ex_user_locale)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/exit_force_resume.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/ntos/ke/thrdctrl.c FUNCTIONS KeForceResumeThread)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/exit_committed.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/ntos/include/internal/ps_x.h FUNCTIONS PspThreadTerminationCommitted?)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/exit_suspend.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/ntos/ps/psstate.c FUNCTIONS PsSuspendThread)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/exit_terminate.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/ntos/ps/psexit.c FUNCTIONS PspTerminateThreadByPointer)
add_executable(ps_suspend_failed_termination t_suspend_failed_termination.c
    ${CMAKE_CURRENT_BINARY_DIR}/exit_force_resume.h
    ${CMAKE_CURRENT_BINARY_DIR}/exit_committed.h
    ${CMAKE_CURRENT_BINARY_DIR}/exit_suspend.h
    ${CMAKE_CURRENT_BINARY_DIR}/exit_terminate.h)
target_include_directories(ps_suspend_failed_termination PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_compile_features(ps_suspend_failed_termination PRIVATE c_std_11)
find_package(Threads REQUIRED)
target_link_libraries(ps_suspend_failed_termination PRIVATE Threads::Threads)
add_test(NAME ps.suspend_failed_termination COMMAND ps_suspend_failed_termination)
