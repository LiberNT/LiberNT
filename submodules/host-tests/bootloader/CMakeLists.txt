# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Boot loader host-test build configuration
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

find_package(Python3 QUIET COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    add_test(NAME bootloader.screen_log_entry COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/screen-log-entry-test.py --root ${REACTOS_HOST_SOURCE_ROOT} --cmake ${CMAKE_COMMAND})
    set_tests_properties(bootloader.screen_log_entry PROPERTIES TIMEOUT 60)
    add_test(NAME bootloader.rpi4_firmware_default COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/rpi4-firmware-default-test.py --root ${REACTOS_HOST_SOURCE_ROOT})
    add_test(NAME bootloader.gop_scan_line COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/gop-scanline-test.py
        --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
    set_tests_properties(bootloader.gop_scan_line PROPERTIES TIMEOUT 60)
    add_test(NAME bootloader.gop_pci_location COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/gop-pci-location-test.py
        --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
    set_tests_properties(bootloader.gop_pci_location PROPERTIES TIMEOUT 60)
    add_test(NAME bootloader.gop_preferred_mode COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/gop-preferred-mode-test.py
        --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
    set_tests_properties(bootloader.gop_preferred_mode PROPERTIES TIMEOUT 60)
    add_test(NAME bootloader.exit_boot_services COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/exit-boot-services-test.py
        --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
    set_tests_properties(bootloader.exit_boot_services PROPERTIES TIMEOUT 60)
    add_test(NAME bootloader.boot_file_readonly COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/boot-file-readonly-test.py
        --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
    set_tests_properties(bootloader.boot_file_readonly PROPERTIES TIMEOUT 60)
    add_test(NAME bootloader.uas_boot_driver COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/uas-boot-driver-test.py
        --root ${REACTOS_HOST_SOURCE_ROOT})
    set_tests_properties(bootloader.uas_boot_driver PROPERTIES TIMEOUT 60)
    add_test(NAME bootloader.arm_page_tables COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/arm-page-tables-test.py
        --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
    set_tests_properties(bootloader.arm_page_tables PROPERTIES TIMEOUT 60)
    if(NOT CMAKE_HOST_WIN32)
        add_test(NAME bootloader.wim_media_list COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/wim-media-list-test.py
            --root ${REACTOS_HOST_SOURCE_ROOT} --cmake ${CMAKE_COMMAND})
        set_tests_properties(bootloader.wim_media_list PROPERTIES TIMEOUT 60)
    endif()
endif()

if(NOT CMAKE_HOST_WIN32)
    set(BOOTLOADER_TEST_ROOT ${REACTOS_HOST_SOURCE_ROOT})

    add_executable(bootloader_ntfs_hostile t_ntfs_hostile.c ${BOOTLOADER_TEST_ROOT}/bootloader/lib/ntfs.c)
    target_compile_features(bootloader_ntfs_hostile PRIVATE c_std_11)
    target_compile_definitions(bootloader_ntfs_hostile PRIVATE _DEFAULT_SOURCE)
    target_compile_options(bootloader_ntfs_hostile PRIVATE -g -O1 -fshort-wchar -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(bootloader_ntfs_hostile PRIVATE -fsanitize=address,undefined)
    target_include_directories(bootloader_ntfs_hostile PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/ntfsenv ${BOOTLOADER_TEST_ROOT}/bootloader/lib)
    add_test(NAME bootloader.ntfs_hostile COMMAND bootloader_ntfs_hostile)
    set_tests_properties(bootloader.ntfs_hostile PROPERTIES TIMEOUT 30 ENVIRONMENT ASAN_OPTIONS=detect_leaks=0)

    add_executable(bootloader_bios_disk_chs t_bios_disk_chs.c)
    target_compile_features(bootloader_bios_disk_chs PRIVATE c_std_11)
    target_compile_options(bootloader_bios_disk_chs PRIVATE
        -g -O1 -fshort-wchar -Wno-unused-function -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(bootloader_bios_disk_chs PRIVATE -fsanitize=address,undefined)
    target_include_directories(bootloader_bios_disk_chs PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/biosenv)
    add_test(NAME bootloader.bios_disk_chs COMMAND bootloader_bios_disk_chs)
    set_tests_properties(bootloader.bios_disk_chs PROPERTIES TIMEOUT 30 ENVIRONMENT ASAN_OPTIONS=detect_leaks=0)

    foreach(writer bootloader_serial_writer bootloader_serial_writer_mirror)
        add_executable(${writer}
            t_serial_writer.c
            ${BOOTLOADER_TEST_ROOT}/bootloader/uefi/serial.c
            ${BOOTLOADER_TEST_ROOT}/bootloader/arch/x86/comport.c)
        target_compile_features(${writer} PRIVATE c_std_11)
        target_compile_options(${writer} PRIVATE
            -g -O1 -fshort-wchar -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(${writer} PRIVATE -fsanitize=address,undefined)
        target_include_directories(${writer} PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/serialenv
            ${BOOTLOADER_TEST_ROOT}/sdk/include/libernt/edk2)
    endforeach()
    target_compile_definitions(bootloader_serial_writer_mirror PRIVATE UEFI_MIRROR_FIRMWARE_SERIAL)
    add_test(NAME bootloader.serial_writer_mirror COMMAND bootloader_serial_writer_mirror mirror)
    add_test(NAME bootloader.serial_writer_direct COMMAND bootloader_serial_writer direct)
    add_test(NAME bootloader.serial_writer_firmware COMMAND bootloader_serial_writer firmware)
    add_test(NAME bootloader.serial_writer_mixed COMMAND bootloader_serial_writer mixed)
    add_test(NAME bootloader.serial_writer_dual_firmware COMMAND bootloader_serial_writer dual-firmware)
    set_tests_properties(bootloader.serial_writer_direct bootloader.serial_writer_firmware
        bootloader.serial_writer_mixed bootloader.serial_writer_dual_firmware
        bootloader.serial_writer_mirror PROPERTIES
        TIMEOUT 30 ENVIRONMENT ASAN_OPTIONS=detect_leaks=0)

    set(BOOTLOADER_CMLIB ${BOOTLOADER_TEST_ROOT}/sdk/lib/cmlib)
    add_executable(bootloader_hive_value_data
        t_hive_value_data.c
        ${BOOTLOADER_CMLIB}/cmcheck.c
        ${BOOTLOADER_CMLIB}/cminit.c
        ${BOOTLOADER_CMLIB}/cmheal.c
        ${BOOTLOADER_CMLIB}/cmindex.c
        ${BOOTLOADER_CMLIB}/cmkeydel.c
        ${BOOTLOADER_CMLIB}/cmname.c
        ${BOOTLOADER_CMLIB}/cmse.c
        ${BOOTLOADER_CMLIB}/cmvalue.c
        ${BOOTLOADER_CMLIB}/hivebin.c
        ${BOOTLOADER_CMLIB}/hivecell.c
        ${BOOTLOADER_CMLIB}/hiveinit.c
        ${BOOTLOADER_CMLIB}/hivelog.c
        ${BOOTLOADER_CMLIB}/hivesum.c
        ${BOOTLOADER_CMLIB}/hivewrt.c
        ${BOOTLOADER_TEST_ROOT}/sdk/tools/mkhive/rtl.c)
    target_compile_definitions(bootloader_hive_value_data PRIVATE
        CMLIB_HOST MKHIVE_HOST NASSERT _NTSYSTEM_ _BLDR_ __NO_CTYPE_INLINES __REACTOS__ TARGET_amd64 NTDDI_VERSION=0x0A000010)
    target_compile_options(bootloader_hive_value_data PRIVATE
        -g -O1 -std=gnu99 -fshort-wchar -Wno-multichar -Wno-implicit-function-declaration -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(bootloader_hive_value_data PRIVATE -fsanitize=address,undefined)
    target_include_directories(bootloader_hive_value_data PRIVATE
        ${BOOTLOADER_CMLIB}
        ${BOOTLOADER_TEST_ROOT}/sdk/include/host
        ${BOOTLOADER_TEST_ROOT}/sdk/tools/mkhive
        ${BOOTLOADER_TEST_ROOT}/sdk/lib/rtl
        ${BOOTLOADER_TEST_ROOT}/sdk/lib/inflib
        ${BOOTLOADER_TEST_ROOT}/sdk/include/reactos)
    add_test(NAME bootloader.hive_value_data COMMAND bootloader_hive_value_data)
    set_tests_properties(bootloader.hive_value_data PROPERTIES TIMEOUT 30 ENVIRONMENT ASAN_OPTIONS=detect_leaks=0)
endif()
