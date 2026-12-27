# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     WMI host-test configuration
# COPYRIGHT:   Copyright 2026 LiberNT

find_program(WMI_CAPTURE_PYTHON3 NAMES python3 python)

if(WMI_CAPTURE_PYTHON3)
    set(WMI_CAPTURE_TEST_SOURCE ${CMAKE_CURRENT_BINARY_DIR}/capture-generated.c)
    add_custom_command(
        OUTPUT ${WMI_CAPTURE_TEST_SOURCE}
        COMMAND ${WMI_CAPTURE_PYTHON3} ${CMAKE_CURRENT_SOURCE_DIR}/make_capture_harness.py
                ${REACTOS_HOST_SOURCE_ROOT}/ntos/wmi/etwenable.c
                ${CMAKE_CURRENT_SOURCE_DIR}/capture_prelude.c
                ${CMAKE_CURRENT_SOURCE_DIR}/capture_main.c
                ${WMI_CAPTURE_TEST_SOURCE}
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/make_capture_harness.py
                ${CMAKE_CURRENT_SOURCE_DIR}/capture_prelude.c
                ${CMAKE_CURRENT_SOURCE_DIR}/capture_main.c
                ${REACTOS_HOST_SOURCE_ROOT}/ntos/wmi/etwenable.c
        COMMENT "Extracting the periodic-capture lifetime functions verbatim from etwenable.c")

    add_executable(wmi_periodic_capture_lifetime ${WMI_CAPTURE_TEST_SOURCE})
    target_compile_features(wmi_periodic_capture_lifetime PRIVATE c_std_99)
    target_compile_options(wmi_periodic_capture_lifetime PRIVATE -fshort-wchar -Wall -Wno-unused-function -Wno-multichar -g
        -O1 -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(wmi_periodic_capture_lifetime PRIVATE -fsanitize=address,undefined)
    find_package(Threads REQUIRED)
    target_link_libraries(wmi_periodic_capture_lifetime PRIVATE Threads::Threads)
    add_test(NAME wmi.periodic_capture_lifetime COMMAND wmi_periodic_capture_lifetime)
    set_tests_properties(wmi.periodic_capture_lifetime PROPERTIES TIMEOUT 30)
endif()
