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
host_c_test(NAME ke.kd_boot_log_system_partition SOURCE t_kd_boot_log_system_partition.c COMPONENT ntoskrnl)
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

host_extract(${CMAKE_CURRENT_BINARY_DIR}/arm64_counter_hal.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/ntos/hal/armcommon/timer.c
    FUNCTIONS HalpGenericTimerReadCounter)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/arm64_counter_kernel.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/ntos/ke/arm64/interrupt.c
    FUNCTIONS KiArm64ReadCounter KiArm64WriteTimerCompare)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/arm64_counter_user.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/dll/ntdll/rtl/arm64/perfctr.c
    BLOCKS "#define RTL_ARM64_" "#define RTL_ARM64_" FUNCTIONS RtlpArchQueryPerformanceCounter)
add_executable(ke_arm64_counter_read t_arm64_counter_read.c ${CMAKE_CURRENT_BINARY_DIR}/arm64_counter_hal.h
    ${CMAKE_CURRENT_BINARY_DIR}/arm64_counter_kernel.h ${CMAKE_CURRENT_BINARY_DIR}/arm64_counter_user.h)
target_compile_options(ke_arm64_counter_read PRIVATE -std=gnu11 -O1 -Wall -Wextra -Wno-unused-function)
target_include_directories(ke_arm64_counter_read PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME ke.arm64_counter_read COMMAND ke_arm64_counter_read)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/arm_boot_mark_enum.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/ntos/include/internal/ke.h
    BLOCKS "typedef enum _KI_BOOT_MARK" "} KI_BOOT_MARK")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/arm_boot_mark.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/ntos/ke/arm/kiinit.c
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
host_extract(${CMAKE_CURRENT_BINARY_DIR}/arm_abort_faults.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/ntos/include/internal/arm/mm.h
    BLOCKS "#define MI_ARM_FAULT_PRESENT " "#define MI_ARM_FAULT_EXECUTE ")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/arm_abort_fsr.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/ntos/ke/arm/trapc.c
    BLOCKS "#define FSR_STATUS(s)" "#define FSR_DEBUG ")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/arm_abort_handler.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/ntos/ke/arm/trapc.c
    FUNCTIONS KiArmHandleAbort)
add_executable(ke_arm_abort_status t_arm_abort_status.c ${KE_ARM_ABORT_HEADERS})
target_compile_options(ke_arm_abort_status PRIVATE -std=c11 -g -Wall -Wno-unused-function)
target_include_directories(ke_arm_abort_status PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME ke.arm_abort_status COMMAND ke_arm_abort_status)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/arm_firmware_ke.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/ntos/include/internal/arm/ke.h
    BLOCKS "#define CPSR_MODE_MASK " "#define CPSR_FLAGS_MASK "
           "#define KI_ARM_FIRMWARE_ARGUMENTS " "#define KI_ARM_FIRMWARE_ARGUMENTS "
           "typedef struct _KI_ARM_FIRMWARE_CALL" "} KI_ARM_FIRMWARE_CALL")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/arm_firmware_call.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/ntos/ke/arm/firmware.c
    BLOCKS "#define KI_ARM_FIRMWARE_CALL_SLOTS " "static PKI_ARM_FIRMWARE_CALL KiArmFirmwareCalls"
    FUNCTIONS KiArmRecoverFirmwareFault KiArmCallFirmware)
add_executable(ke_arm_firmware_call t_arm_firmware_call.c ${KE_ARM_ABORT_HEADERS} ${CMAKE_CURRENT_BINARY_DIR}/arm_firmware_ke.h
    ${CMAKE_CURRENT_BINARY_DIR}/arm_firmware_call.h)
target_compile_options(ke_arm_firmware_call PRIVATE -std=gnu11 -g -Wall -Wno-unused-function)
target_include_directories(ke_arm_firmware_call PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME ke.arm_firmware_call COMMAND ke_arm_firmware_call)

set(KE_ARM_INTERRUPT ${REACTOS_HOST_SOURCE_ROOT}/ntos/ke/arm/interrupt.c)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/arm_secondary_vectors.h SOURCE ${KE_ARM_INTERRUPT}
    BLOCKS "#define KI_ARM_INTERRUPT_VECTORS" "#define KI_ARM_INTERRUPT_VECTORS")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/arm_secondary_hal.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/ntos/hal/armcommon/halarm64.c
    FUNCTIONS HalpSecondaryArchVectorBase)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/arm_secondary_dispatch.h SOURCE ${KE_ARM_INTERRUPT}
    FUNCTIONS KeDispatchSecondaryInterrupt)
add_executable(ke_arm_secondary_dispatch t_arm_secondary_dispatch.c ${CMAKE_CURRENT_BINARY_DIR}/arm_secondary_vectors.h
    ${CMAKE_CURRENT_BINARY_DIR}/arm_secondary_hal.h ${CMAKE_CURRENT_BINARY_DIR}/arm_secondary_dispatch.h)
target_compile_options(ke_arm_secondary_dispatch PRIVATE -std=gnu11 -O1 -Wall -Wextra -Wno-unused-function
    -Wno-unused-parameter)
target_include_directories(ke_arm_secondary_dispatch PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME ke.arm_secondary_dispatch COMMAND ke_arm_secondary_dispatch)

set(KE_IOARCNAME ${REACTOS_HOST_SOURCE_ROOT}/ntos/io/iomgr/ioarcname.c)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/arc_system_partition_defines.h SOURCE ${KE_IOARCNAME}
    BLOCKS "#define IOP_BOOT_DEVICE_WAIT_ATTEMPTS" "#define IOP_BOOT_DEVICE_WAIT_MS")
host_extract(${CMAKE_CURRENT_BINARY_DIR}/arc_system_partition_wait.h SOURCE ${KE_IOARCNAME}
    FUNCTIONS IopArcBootDeviceMayArriveLate IopArcSystemDeviceMayArriveLate? IopCreateArcNames)
add_executable(ke_arc_system_partition_wait t_arc_system_partition_wait.c
    ${CMAKE_CURRENT_BINARY_DIR}/arc_system_partition_defines.h ${CMAKE_CURRENT_BINARY_DIR}/arc_system_partition_wait.h)
target_compile_options(ke_arc_system_partition_wait PRIVATE -std=gnu11 -g -Wall -Wno-unused-function -Wno-unused-variable)
target_include_directories(ke_arc_system_partition_wait PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME ke.arc_system_partition_wait COMMAND ke_arc_system_partition_wait)

set(KE_ACPI_SOURCE ${REACTOS_HOST_SOURCE_ROOT}/drivers/bus/acpi)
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

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(KE_ARM_SOURCE ${REACTOS_HOST_SOURCE_ROOT}/ntos/ke/arm)
    host_extract(${CMAKE_CURRENT_BINARY_DIR}/arm_startup_loader.h SOURCE ${REACTOS_HOST_SOURCE_ROOT}/sdk/include/libernt/arc/arc.h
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
