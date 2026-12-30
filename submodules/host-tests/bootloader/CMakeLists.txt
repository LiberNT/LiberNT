# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Boot loader host-test build configuration
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

if(NOT CMAKE_HOST_WIN32)
    set(BOOTLOADER_TEST_ROOT ${LIBERNT_HOST_SOURCE_ROOT})

    add_executable(bootloader_ntfs_reader t_ntfs_reader.c ${BOOTLOADER_TEST_ROOT}/bootloader/lib/ntfsread.c)
    target_compile_features(bootloader_ntfs_reader PRIVATE c_std_11)
    target_compile_definitions(bootloader_ntfs_reader PRIVATE _DEFAULT_SOURCE)
    target_compile_options(bootloader_ntfs_reader PRIVATE -g -O1 -fshort-wchar -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(bootloader_ntfs_reader PRIVATE -fsanitize=address,undefined)
    target_include_directories(bootloader_ntfs_reader PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/ntfsenv ${BOOTLOADER_TEST_ROOT}/bootloader/lib)
    add_test(NAME bootloader.ntfs_reader COMMAND bootloader_ntfs_reader)
    set_tests_properties(bootloader.ntfs_reader PROPERTIES TIMEOUT 30 ENVIRONMENT ASAN_OPTIONS=detect_leaks=0)

    set(BOOTLOADER_LIBWIM ${BOOTLOADER_TEST_ROOT}/sdk/lib/libwim)
    add_executable(bootloader_ntfs_writer t_ntfs_writer.c
        ${BOOTLOADER_LIBWIM}/lzx.c
        ${BOOTLOADER_LIBWIM}/sha1.c
        ${BOOTLOADER_LIBWIM}/wimcore.c
        ${BOOTLOADER_LIBWIM}/xpress_huff.c)
    target_compile_features(bootloader_ntfs_writer PRIVATE c_std_11)
    target_compile_definitions(bootloader_ntfs_writer PRIVATE XPRESS_HUFF_DECOMPRESS_ONLY=1)
    target_compile_options(bootloader_ntfs_writer PRIVATE
        -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer)
    target_link_options(bootloader_ntfs_writer PRIVATE -fsanitize=address,undefined)
    target_include_directories(bootloader_ntfs_writer PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/ntfswriteenv
        ${BOOTLOADER_TEST_ROOT}/bootloader/include
        ${BOOTLOADER_TEST_ROOT}/bootloader/lib
        ${BOOTLOADER_TEST_ROOT}/sdk/include/libernt/libs/libwim)
    add_test(NAME bootloader.ntfs_writer COMMAND bootloader_ntfs_writer)
    set_tests_properties(bootloader.ntfs_writer PROPERTIES TIMEOUT 300 ENVIRONMENT ASAN_OPTIONS=detect_leaks=0)

    add_executable(bootloader_bios_disk_chs t_bios_disk_chs.c)
    target_compile_features(bootloader_bios_disk_chs PRIVATE c_std_11)
    target_compile_options(bootloader_bios_disk_chs PRIVATE
        -g -O1 -fshort-wchar -Wno-unused-function -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(bootloader_bios_disk_chs PRIVATE -fsanitize=address,undefined)
    target_include_directories(bootloader_bios_disk_chs PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/biosenv)
    add_test(NAME bootloader.bios_disk_chs COMMAND bootloader_bios_disk_chs)
    set_tests_properties(bootloader.bios_disk_chs PROPERTIES TIMEOUT 30 ENVIRONMENT ASAN_OPTIONS=detect_leaks=0)

    add_executable(bootloader_disk_short_size t_disk_short_size.c)
    target_compile_features(bootloader_disk_short_size PRIVATE c_std_11)
    target_compile_options(bootloader_disk_short_size PRIVATE
        -g -O1 -fshort-wchar -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(bootloader_disk_short_size PRIVATE -fsanitize=address,undefined)
    target_include_directories(bootloader_disk_short_size PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/diskenv)
    add_test(NAME bootloader.disk_short_size COMMAND bootloader_disk_short_size)
    set_tests_properties(bootloader.disk_short_size PROPERTIES TIMEOUT 30 ENVIRONMENT ASAN_OPTIONS=detect_leaks=0)

    foreach(writer bootloader_serial_writer bootloader_serial_writer_mirror)
        add_executable(${writer}
            t_serial_writer.c
            ${BOOTLOADER_TEST_ROOT}/bootloader/uefi/serial.c
            ${BOOTLOADER_TEST_ROOT}/bootloader/arch/x86/comport.c)
        target_compile_definitions(${writer} PRIVATE UEFI_DIRECT_COM1)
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
    add_test(NAME bootloader.serial_writer_firmware COMMAND bootloader_serial_writer_mirror firmware)
    add_test(NAME bootloader.serial_writer_mixed COMMAND bootloader_serial_writer mixed)
    add_test(NAME bootloader.serial_writer_dual_firmware COMMAND bootloader_serial_writer_mirror dual-firmware)
    add_test(NAME bootloader.serial_writer_silent COMMAND bootloader_serial_writer silent)
    add_test(NAME bootloader.serial_writer_dual_silent COMMAND bootloader_serial_writer dual-silent)
    set_tests_properties(bootloader.serial_writer_silent bootloader.serial_writer_dual_silent
        bootloader.serial_writer_direct bootloader.serial_writer_firmware
        bootloader.serial_writer_mixed bootloader.serial_writer_dual_firmware
        bootloader.serial_writer_mirror PROPERTIES
        TIMEOUT 30 ENVIRONMENT ASAN_OPTIONS=detect_leaks=0)

    add_executable(bootloader_tegrafb t_tegrafb.c ${BOOTLOADER_TEST_ROOT}/bootloader/board/tegra/tegrafbcore.c)
    target_compile_features(bootloader_tegrafb PRIVATE c_std_11)
    target_compile_options(bootloader_tegrafb PRIVATE -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(bootloader_tegrafb PRIVATE -fsanitize=address,undefined)
    target_include_directories(bootloader_tegrafb PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/tegrafbenv ${BOOTLOADER_TEST_ROOT}/bootloader/board/tegra
        ${BOOTLOADER_TEST_ROOT}/sdk/include/libernt)
    add_test(NAME bootloader.tegrafb COMMAND bootloader_tegrafb)
    set_tests_properties(bootloader.tegrafb PROPERTIES TIMEOUT 30)

    set(BOOTLOADER_CMLIB ${BOOTLOADER_TEST_ROOT}/sdk/lib/cmlib)
    add_library(bootloader_test_cmlib STATIC
        ${BOOTLOADER_CMLIB}/cmbigvalue.c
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
    target_compile_definitions(bootloader_test_cmlib PUBLIC
        CMLIB_HOST MKHIVE_HOST NASSERT _NTSYSTEM_ _BLDR_ __NO_CTYPE_INLINES __LIBERNT__ NTDDI_VERSION=0x0A000010)
    target_compile_options(bootloader_test_cmlib PUBLIC
        -g -O1 -std=gnu99 -fshort-wchar -fno-builtin-wcslen -Wno-multichar -Wno-implicit-function-declaration -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(bootloader_test_cmlib PUBLIC -fsanitize=address,undefined)
    target_include_directories(bootloader_test_cmlib PUBLIC
        ${BOOTLOADER_CMLIB}
        ${BOOTLOADER_TEST_ROOT}/sdk/include/host
        ${BOOTLOADER_TEST_ROOT}/sdk/tools/mkhive
        ${BOOTLOADER_TEST_ROOT}/sdk/lib/rtl
        ${BOOTLOADER_TEST_ROOT}/sdk/lib/inflib
        ${BOOTLOADER_TEST_ROOT}/sdk/include/reactos)
    add_executable(bootloader_hive_value_data t_hive_value_data.c)
    target_link_libraries(bootloader_hive_value_data PRIVATE bootloader_test_cmlib)
    add_executable(hive_primary_commit t_hive_primary_commit.c)
    target_link_libraries(hive_primary_commit PRIVATE bootloader_test_cmlib)
    add_test(NAME cmlib.primary_commit COMMAND hive_primary_commit)
    add_executable(hive_reconcile_retry t_hive_reconcile_retry.c)
    target_link_libraries(hive_reconcile_retry PRIVATE bootloader_test_cmlib)
    add_test(NAME cmlib.reconcile_retry COMMAND hive_reconcile_retry)
    add_test(NAME cmlib.reconcile_barriers COMMAND hive_reconcile_retry barriers)
    add_test(NAME bootloader.hive_value_data COMMAND bootloader_hive_value_data)
    set_tests_properties(bootloader.hive_value_data PROPERTIES TIMEOUT 30 ENVIRONMENT ASAN_OPTIONS=detect_leaks=0)
endif()
add_executable(install_template_debug t_install_template_debug.c)
foreach(Case arm64-ON amd64-ON i386-ON arm64-OFF amd64-OFF)
    string(REPLACE "-" ";" Parts ${Case})
    list(GET Parts 0 Arch)
    list(GET Parts 1 Debug)
    set(Dir ${CMAKE_CURRENT_BINARY_DIR}/install-template-${Case})
    add_test(NAME bootloader.install_template_${Arch}_${Debug}_configure
        COMMAND ${CMAKE_COMMAND} -S ${CMAKE_CURRENT_SOURCE_DIR}/install-template -B ${Dir}
                -DLIBERNT_SOURCE_DIR=${LIBERNT_HOST_SOURCE_ROOT} -DARCH=${Arch} -DDBG=${Debug})
    set_tests_properties(bootloader.install_template_${Arch}_${Debug}_configure PROPERTIES FIXTURES_SETUP InstallTemplate${Case})
    add_test(NAME bootloader.install_template_${Arch}_${Debug}
        COMMAND install_template_debug ${Dir}/bcd/bcd.inf ${Dir}/bcd/template/bcd.inf ${Debug})
    set_tests_properties(bootloader.install_template_${Arch}_${Debug} PROPERTIES FIXTURES_REQUIRED InstallTemplate${Case})
endforeach()
host_c_test(NAME bootloader.network_update_no_safe_mode SOURCE t_network_update_no_safe_mode.c COMPONENT bootmgfw)
host_c_test(NAME bootloader.station_address SOURCE t_station_address.c COMPONENT bootmgfw ARCH amd64)
host_c_test(NAME bootloader.startup_options SOURCE t_startup_options.c COMPONENT winload)
host_c_test(NAME bootloader.entry_options SOURCE t_entry_options.c COMPONENT winload)
host_c_test(NAME bootloader.start_programs_nic SOURCE t_start_programs_nic.c COMPONENT winload DEFINES OSL_HAS_LIBERNT_DEBUGGER OSL_HAS_WINDBG)
host_c_test(NAME bootloader.boot_video_uefi SOURCE t_boot_video_uefi.c COMPONENT winload DEFINES OSL_HAS_LIBERNT_DEBUGGER OSL_HAS_WINDBG)
host_c_test(NAME bootloader.nls SOURCE t_nls.c COMPONENT winload CASES pages sizes)
host_c_test(NAME bootloader.install_verify SOURCE t_install_verify.c COMPONENT winload)
host_c_test(NAME bootloader.ramdisk_medium SOURCE t_ramdisk_medium.c COMPONENT winload)
host_c_test(NAME bootloader.boot_menu_logo_key SOURCE t_boot_menu_logo_key.c COMPONENT winload)
host_c_test(NAME bootloader.arm_page_tables SOURCE t_arm_page_tables.c COMPONENT winload ARCH arm)
host_c_test(NAME bootloader.arm_acpi_place SOURCE t_arm_acpi_place.c COMPONENT winload ARCH arm)
host_c_test(NAME bootloader.arm_par_access SOURCE t_arm_par_access.c COMPONENT winload ARCH arm)

file(GLOB BOOTLOADER_CMLIB_SOURCES CONFIGURE_DEPENDS ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/cmlib/*.c)
host_c_test(NAME bootloader.boot_flags_promote SOURCE t_boot_flags_promote.c COMPONENT ntoskrnl
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/cmlib SOURCES ${BOOTLOADER_CMLIB_SOURCES})
