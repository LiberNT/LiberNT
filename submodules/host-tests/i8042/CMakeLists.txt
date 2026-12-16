# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     PS/2 controller host regression test
# COPYRIGHT:   Copyright 2026 LiberNT contributors

add_executable(i8042_port port.c ${REACTOS_HOST_SOURCE_ROOT}/drivers/input/i8042prt/readwrite.c
    ${REACTOS_HOST_SOURCE_ROOT}/drivers/input/i8042prt/packet.c
    ${REACTOS_HOST_SOURCE_ROOT}/drivers/input/i8042prt/sync_core.c)
target_include_directories(i8042_port PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(i8042_port PRIVATE -include ${CMAKE_CURRENT_SOURCE_DIR}/shim.h -Wall -Wextra)
add_test(NAME i8042.port COMMAND i8042_port)
host_c_test(NAME i8042.keyboard_overflow SOURCE t_keyboard_overflow.c)
host_c_test(NAME i8042.button_event SOURCE t_button_event.c)
host_c_test(NAME i8042.keyboard_transfer SOURCE t_keyboard_transfer.c TIMEOUT 20)
host_c_test(NAME i8042.device_source SOURCE t_device_source.c)
host_c_test(NAME i8042.dual_isr SOURCE t_dual_isr.c)
host_c_test(NAME i8042.keyboard_dpc_concurrent SOURCE t_keyboard_dpc_concurrent.c LIBS pthread TIMEOUT 20)
host_c_test(NAME i8042.mouse_timeout SOURCE t_mouse_timeout.c)
host_c_test(NAME i8042.mouse_isr_source SOURCE t_mouse_isr_source.c)
host_c_test(NAME i8042.unknown_request SOURCE t_unknown_request.c)
host_c_test(NAME i8042.packet_isr SOURCE t_packet_isr.c)
host_c_test(NAME i8042.packet_start SOURCE t_packet_start.c)
host_c_test(NAME i8042.connect_publication SOURCE t_connect_publication.c)
host_c_test(NAME i8042.mouse_partial SOURCE t_mouse_partial.c)
host_c_test(NAME i8042.mouse_reset_race SOURCE t_mouse_reset_race.c)
host_c_test(NAME i8042.mouse_dpc_concurrent SOURCE t_mouse_dpc_concurrent.c LIBS pthread TIMEOUT 20)
find_package(Python3 QUIET COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    add_test(NAME input.class_cancelled_read
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/class-cancelled-read-test.py
            --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
    add_test(NAME input.kbdclass_failed_add
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/kbdclass-failed-add-test.py
            --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
    add_test(NAME input.kbdclass_wake
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/kbdclass-wake-test.py
            --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
    add_test(NAME input.kbdhid_consumed
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/kbdhid-consumed-test.py
            --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
    add_test(NAME input.kbdhid_repeat_stop
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/kbdhid-repeat-stop-test.py
            --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
    add_test(NAME input.mouclass_failed_add
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/mouclass-failed-add-test.py
            --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
    add_test(NAME input.mouclass_wake
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/mouclass-wake-test.py
            --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
    add_test(NAME input.hid_failed_report
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/hid-failed-report-test.py
            --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
    add_test(NAME input.hid_read_stop
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/hid-read-stop-test.py
            --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
    add_test(NAME input.hid_create_status
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/hid-create-status-test.py
            --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
    add_test(NAME input.hid_wake
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/hidclass-wake-test.py
            --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
endif()
