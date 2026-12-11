# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Boot loader host-test build configuration
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

find_package(Python3 QUIET COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    add_test(NAME bootloader.gop_scan_line COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/gop-scanline-test.py
        --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
    set_tests_properties(bootloader.gop_scan_line PROPERTIES TIMEOUT 60)
    add_test(NAME bootloader.gop_pci_location COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/gop-pci-location-test.py
        --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
    set_tests_properties(bootloader.gop_pci_location PROPERTIES TIMEOUT 60)
    add_test(NAME bootloader.exit_boot_services COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/exit-boot-services-test.py
        --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
    set_tests_properties(bootloader.exit_boot_services PROPERTIES TIMEOUT 60)
    add_test(NAME bootloader.uas_boot_driver COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/uas-boot-driver-test.py
        --root ${REACTOS_HOST_SOURCE_ROOT})
    set_tests_properties(bootloader.uas_boot_driver PROPERTIES TIMEOUT 60)
    if(NOT CMAKE_HOST_WIN32)
        add_test(NAME bootloader.wim_media_list COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/wim-media-list-test.py
            --root ${REACTOS_HOST_SOURCE_ROOT} --cmake ${CMAKE_COMMAND})
        set_tests_properties(bootloader.wim_media_list PROPERTIES TIMEOUT 60)

        set(LIBERNT_BOOT_TEST_BUILD "" CACHE PATH "Debug AMD64 LiberNT build for QEMU bootloader tests")
        if(LIBERNT_BOOT_TEST_BUILD)
            add_test(NAME bootloader.ramdisk_medium COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/ramdisk-medium-test.py ${LIBERNT_BOOT_TEST_BUILD})
            set_tests_properties(bootloader.ramdisk_medium PROPERTIES TIMEOUT 40)
        endif()
    endif()
endif()
