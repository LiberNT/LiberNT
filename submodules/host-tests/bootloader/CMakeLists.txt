# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Boot loader host-test build configuration
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

if(NOT CMAKE_HOST_WIN32)
    set(BOOTLOADER_TEST_ROOT ${LIBERNT_HOST_SOURCE_ROOT})

    add_executable(bootloader_boot_hive t_boot_hive.c)
    target_compile_options(bootloader_boot_hive PRIVATE
        -std=gnu11 -fshort-wchar -g -O1 -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare
        -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer)
    target_link_options(bootloader_boot_hive PRIVATE -fsanitize=address,undefined)
    target_include_directories(bootloader_boot_hive BEFORE PRIVATE hiveenv)
    add_test(NAME bootloader.boot_hive COMMAND bootloader_boot_hive)
    set_tests_properties(bootloader.boot_hive PROPERTIES TIMEOUT 120)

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
set(sanitize OPTIONS -O1 -fsanitize=address,undefined -fno-omit-frame-pointer LIBS -fsanitize=address,undefined)
host_c_test(NAME bootloader.ntfs_reader SOURCE t_ntfs_reader.c COMPONENT winload ${sanitize} TIMEOUT 30)
host_c_test(NAME bootloader.ntfs_writer SOURCE t_ntfs_writer.c COMPONENT winload ${sanitize} TIMEOUT 300
    DEFINES XPRESS_HUFF_DECOMPRESS_ONLY=1 INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/libernt/libs/libwim
    SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/libwim/lzx.c ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/libwim/sha1.c
            ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/libwim/wimcore.c ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/libwim/xpress_huff.c)
host_c_test(NAME bootloader.bios_disk_chs SOURCE t_bios_disk_chs.c COMPONENT winload ARCH amd64 ${sanitize} TIMEOUT 30)
host_c_test(NAME bootloader.disk_short_size SOURCE t_disk_short_size.c COMPONENT winload ${sanitize} TIMEOUT 30
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl/checksum.c)
host_c_test(NAME bootloader.serial_writer SOURCE t_serial_writer.c COMPONENT winload ARCH amd64 ${sanitize} TIMEOUT 30
    DEFINES UEFI_DIRECT_COM1 CASES direct mixed silent dual-silent)
host_c_test(NAME bootloader.serial_mirror SOURCE t_serial_writer.c COMPONENT winload ARCH amd64 ${sanitize} TIMEOUT 30
    DEFINES UEFI_DIRECT_COM1 UEFI_MIRROR_FIRMWARE_SERIAL CASES mirror firmware dual-firmware)
host_c_test(NAME bootloader.tegrafb SOURCE t_tegrafb.c COMPONENT winload ${sanitize} TIMEOUT 30)
host_c_test(NAME bootloader.nls SOURCE t_nls.c COMPONENT winload CASES pages sizes)
host_c_test(NAME bootloader.install_verify SOURCE t_install_verify.c COMPONENT winload)
host_c_test(NAME bootloader.ramdisk_medium SOURCE t_ramdisk_medium.c COMPONENT winload)
host_c_test(NAME bootloader.virtual_disk SOURCE t_virtual_disk.c COMPONENT winload CASES usb vendor virtual nomemory badsector huge
    SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/bootloader/lib/disk.c ${LIBERNT_HOST_SOURCE_ROOT}/bootloader/lib/gpt.c
            ${LIBERNT_HOST_SOURCE_ROOT}/bootloader/uefi/uefi.c ${LIBERNT_HOST_SOURCE_ROOT}/bootloader/winload/lpb.c
            ${LIBERNT_HOST_SOURCE_ROOT}/bootloader/winload/ramdisk.c)
host_c_test(NAME bootloader.boot_menu_logo_key SOURCE t_boot_menu_logo_key.c COMPONENT winload)
host_c_test(NAME bootloader.image_signature SOURCE t_image_signature.c COMPONENT winload
    SOURCES ${LIBERNT_HOST_SOURCE_ROOT}/bootloader/lib/pe.c)
host_c_test(NAME bootloader.arm_page_tables SOURCE t_arm_page_tables.c COMPONENT winload ARCH arm)
host_c_test(NAME bootloader.arm_acpi_place SOURCE t_arm_acpi_place.c COMPONENT winload ARCH arm)
host_c_test(NAME bootloader.arm_par_access SOURCE t_arm_par_access.c COMPONENT winload ARCH arm)

file(GLOB BOOTLOADER_CMLIB_SOURCES CONFIGURE_DEPENDS ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/cmlib/*.c)
host_c_test(NAME bootloader.boot_flags_promote SOURCE t_boot_flags_promote.c COMPONENT ntoskrnl
    INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/cmlib SOURCES ${BOOTLOADER_CMLIB_SOURCES})
