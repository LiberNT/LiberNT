# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Boot loader host-test build configuration
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

if(NOT CMAKE_HOST_WIN32)
    set(BOOTLOADER_TEST_ROOT ${LIBERNT_HOST_SOURCE_ROOT})

    host_extract(${CMAKE_CURRENT_BINARY_DIR}/nls.inc SOURCE ${BOOTLOADER_TEST_ROOT}/bootloader/winload/registry.c
        BLOCKS "#define OSL_NLS_ANSI " "#define OSL_NLS_FILES " FUNCTIONS OslLoadNlsData)
    add_executable(bootloader_nls t_nls.c ${CMAKE_CURRENT_BINARY_DIR}/nls.inc)
    target_compile_features(bootloader_nls PRIVATE c_std_11)
    target_compile_options(bootloader_nls PRIVATE
        -O1 -g -fshort-wchar -Wall -Werror -fsanitize=address,undefined -fno-sanitize-recover=all)
    target_link_options(bootloader_nls PRIVATE -fsanitize=address,undefined)
    target_include_directories(bootloader_nls PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
    add_test(NAME bootloader.nls_pages COMMAND bootloader_nls pages)
    add_test(NAME bootloader.nls_sizes COMMAND bootloader_nls sizes)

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

    host_extract(${CMAKE_CURRENT_BINARY_DIR}/install_verify.h SOURCE ${BOOTLOADER_TEST_ROOT}/bootloader/winload/install.c
        FUNCTIONS OslHashImage OslVerifyImage)
    add_executable(bootloader_install_verify t_install_verify.c
        ${CMAKE_CURRENT_BINARY_DIR}/install_verify.h ${BOOTLOADER_TEST_ROOT}/bootloader/lib/sha256.c)
    target_compile_features(bootloader_install_verify PRIVATE c_std_11)
    target_compile_options(bootloader_install_verify PRIVATE -g -O1 -fshort-wchar -fsanitize=address,undefined)
    target_link_options(bootloader_install_verify PRIVATE -fsanitize=address,undefined)
    target_include_directories(bootloader_install_verify PRIVATE ${CMAKE_CURRENT_BINARY_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/ntfsenv ${BOOTLOADER_TEST_ROOT}/bootloader/include)
    add_test(NAME bootloader.install_verify COMMAND bootloader_install_verify)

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
    target_compile_definitions(bootloader_disk_short_size PRIVATE LIBERNT_STANDARD_SIGNATURE=0x21658107)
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

    host_extract(${CMAKE_CURRENT_BINARY_DIR}/boot_menu_logo_key.h SOURCE ${BOOTLOADER_TEST_ROOT}/bootloader/uefi/console.c
        FUNCTIONS FwGetTextInputEx? FwReadKeyStroke? FwKeyAvailable FwTranslateScanCode FwReadKey
        BLOCKS "static EFI_GUID FwGopGuid " "static int FwPendingExtended")
    add_executable(bootloader_boot_menu_logo_key t_boot_menu_logo_key.c ${CMAKE_CURRENT_BINARY_DIR}/boot_menu_logo_key.h)
    target_compile_features(bootloader_boot_menu_logo_key PRIVATE c_std_11)
    target_compile_options(bootloader_boot_menu_logo_key PRIVATE
        -g -O1 -Wno-unused-function -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(bootloader_boot_menu_logo_key PRIVATE -fsanitize=address,undefined)
    target_include_directories(bootloader_boot_menu_logo_key PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
    add_test(NAME bootloader.boot_menu_logo_key COMMAND bootloader_boot_menu_logo_key)
    set_tests_properties(bootloader.boot_menu_logo_key PROPERTIES TIMEOUT 30)

    host_extract(${CMAKE_CURRENT_BINARY_DIR}/boot_flags_promote.h SOURCE ${BOOTLOADER_TEST_ROOT}/ntos/config/cmboot.c
        FUNCTIONS CmpIsDriverServiceType CmpFindDrivers)
    add_executable(bootloader_boot_flags_promote t_boot_flags_promote.c ${CMAKE_CURRENT_BINARY_DIR}/boot_flags_promote.h)
    target_compile_options(bootloader_boot_flags_promote PRIVATE -std=c11 -g -Wall -Wno-unused-function)
    target_include_directories(bootloader_boot_flags_promote PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
    add_test(NAME bootloader.boot_flags_promote COMMAND bootloader_boot_flags_promote)

    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        host_extract(${CMAKE_CURRENT_BINARY_DIR}/arm_kseg0.h SOURCE ${BOOTLOADER_TEST_ROOT}/sdk/include/libernt/arc/arc.h
            BLOCKS "#define ARM_LOADER_KSEG0_BASE " "#define ARM_LOADER_KSEG0_SIZE ")
        host_extract(${CMAKE_CURRENT_BINARY_DIR}/arm_page_tables.h SOURCE ${BOOTLOADER_TEST_ROOT}/bootloader/arch/arm/archosl.c
            BLOCKS "#define ARM_PTE_XN " "} ARM_LOADER_STATE")
        host_extract(${CMAKE_CURRENT_BINARY_DIR}/arm_page_tables_code.h SOURCE ${BOOTLOADER_TEST_ROOT}/bootloader/arch/arm/archosl.c
            FUNCTIONS VaToPa PaToVa ArmIsRamType ArmAllocateTable ArmGetLeaf ArmMapPages ArmAllocateTables ArmMapKseg0
                      ArmMapSwitchPage? ArmMapHandoff ArmMapIdentity OslArchStartKernel)
        add_executable(bootloader_arm_page_tables t_arm_page_tables.c ${CMAKE_CURRENT_BINARY_DIR}/arm_kseg0.h
            ${CMAKE_CURRENT_BINARY_DIR}/arm_page_tables.h ${CMAKE_CURRENT_BINARY_DIR}/arm_page_tables_code.h)
        target_compile_features(bootloader_arm_page_tables PRIVATE c_std_11)
        target_compile_options(bootloader_arm_page_tables PRIVATE -g -O1 -Wall -Wno-unused-function)
        target_include_directories(bootloader_arm_page_tables PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
        add_test(NAME bootloader.arm_page_tables COMMAND bootloader_arm_page_tables)
        set_tests_properties(bootloader.arm_page_tables PROPERTIES TIMEOUT 30)

        host_extract(${CMAKE_CURRENT_BINARY_DIR}/arm_acpi_place.h SOURCE ${BOOTLOADER_TEST_ROOT}/bootloader/arch/arm/archosl.c
            FUNCTIONS ArmAcpiPointer? ArmAcpiAddress? ArmIsInKseg0? ArmAcpiChecksum? ArmAcpiEntry? ArmAcpiDsdt?
                      OslArchPlaceAcpiTables?)
        host_extract(${CMAKE_CURRENT_BINARY_DIR}/arm_acpi_hw.h SOURCE ${BOOTLOADER_TEST_ROOT}/bootloader/winload/hw.c
            FUNCTIONS OslAddAcpi)
        add_executable(bootloader_arm_acpi_place t_arm_acpi_place.c ${CMAKE_CURRENT_BINARY_DIR}/arm_kseg0.h
            ${CMAKE_CURRENT_BINARY_DIR}/arm_acpi_place.h ${CMAKE_CURRENT_BINARY_DIR}/arm_acpi_hw.h)
        target_compile_options(bootloader_arm_acpi_place PRIVATE
            -std=gnu11 -g -O1 -Wall -Wno-unused-function -Wno-multichar -Wno-pragma-pack -Wno-unused-variable
            "SHELL:-iquote ${BOOTLOADER_TEST_ROOT}")
        target_include_directories(bootloader_arm_acpi_place PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
        add_test(NAME bootloader.arm_acpi_place COMMAND bootloader_arm_acpi_place)
        set_tests_properties(bootloader.arm_acpi_place PROPERTIES TIMEOUT 30)
    endif()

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
    add_executable(bootloader_disk_signature t_disk_signature.c
        ${BOOTLOADER_TEST_ROOT}/sdk/lib/3rdparty/fatfs/ff.c ${BOOTLOADER_TEST_ROOT}/sdk/lib/3rdparty/fatfs/ffunicode.c)
    target_compile_definitions(bootloader_disk_signature PRIVATE LIBERNT_STANDARD_SIGNATURE=0x21658107)
    target_include_directories(bootloader_disk_signature BEFORE PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/storeenv ${BOOTLOADER_TEST_ROOT}/bootloader/lib
        ${BOOTLOADER_TEST_ROOT}/sdk/lib/3rdparty/fatfs)
    target_include_directories(bootloader_disk_signature PRIVATE ${BOOTLOADER_TEST_ROOT}/bootloader/include)
    target_link_libraries(bootloader_disk_signature PRIVATE bootloader_test_cmlib)
    add_test(NAME bootloader.disk_signature COMMAND bootloader_disk_signature)
    set_tests_properties(bootloader.disk_signature PROPERTIES TIMEOUT 120 ENVIRONMENT ASAN_OPTIONS=detect_leaks=0)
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
host_c_test(NAME bootloader.station_address SOURCE t_station_address.c COMPONENT bootmgfw)
host_c_test(NAME bootloader.startup_options SOURCE t_startup_options.c COMPONENT winload)
host_c_test(NAME bootloader.entry_options SOURCE t_entry_options.c COMPONENT winload)
host_c_test(NAME bootloader.start_programs_nic SOURCE t_start_programs_nic.c COMPONENT winload DEFINES OSL_HAS_LIBERNT_DEBUGGER OSL_HAS_WINDBG)
host_c_test(NAME bootloader.boot_video_uefi SOURCE t_boot_video_uefi.c COMPONENT winload DEFINES OSL_HAS_LIBERNT_DEBUGGER OSL_HAS_WINDBG)

find_program(BOOTLOADER_ARM_CLANG NAMES clang)
find_program(BOOTLOADER_OBJDUMP NAMES llvm-objdump)
if(BOOTLOADER_ARM_CLANG AND BOOTLOADER_OBJDUMP)
    host_extract(${CMAKE_CURRENT_BINARY_DIR}/arm_par_probe.h
        SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/bootloader/arch/arm/stubs.c FUNCTIONS FwArmWritable)
    add_custom_command(OUTPUT arm_par_probe.o
        COMMAND ${BOOTLOADER_ARM_CLANG} --target=armv7-windows-msvc -mcpu=cortex-a9 -fms-extensions -O2
                -I${CMAKE_CURRENT_BINARY_DIR} -c ${CMAKE_CURRENT_SOURCE_DIR}/arm_par_probe.c -o arm_par_probe.o
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/arm_par_probe.c ${CMAKE_CURRENT_BINARY_DIR}/arm_par_probe.h
        VERBATIM)
    add_custom_target(bootloader_arm_par_probe ALL DEPENDS arm_par_probe.o)
    add_executable(bootloader_arm_par_access t_arm_par_access.c)
    target_include_directories(bootloader_arm_par_access PRIVATE ${HOSTWDK_DIR}/include)
    add_test(NAME bootloader.arm_par_access COMMAND bootloader_arm_par_access ${BOOTLOADER_OBJDUMP} ${CMAKE_CURRENT_BINARY_DIR}/arm_par_probe.o)
endif()

set(RAMDISK_MEDIUM_TEST ${CMAKE_CURRENT_BINARY_DIR}/ramdisk-medium.c)
set(RAMDISK_MEDIUM_SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/bootloader/winload/ramdisk.c)
set(RAMDISK_MEDIUM_FIXTURE ${CMAKE_CURRENT_SOURCE_DIR}/ramdisk-medium.c.in)
set(RAMDISK_MEDIUM_GENERATOR ${CMAKE_CURRENT_SOURCE_DIR}/make-ramdisk-medium.cmake)
add_custom_command(OUTPUT ${RAMDISK_MEDIUM_TEST}
    COMMAND ${CMAKE_COMMAND} -DSOURCE=${RAMDISK_MEDIUM_SOURCE} -DFIXTURE=${RAMDISK_MEDIUM_FIXTURE}
            -DOUTPUT=${RAMDISK_MEDIUM_TEST} -P ${RAMDISK_MEDIUM_GENERATOR}
    DEPENDS ${RAMDISK_MEDIUM_SOURCE} ${RAMDISK_MEDIUM_FIXTURE} ${RAMDISK_MEDIUM_GENERATOR}
    VERBATIM)
add_executable(bootloader_ramdisk_medium ${RAMDISK_MEDIUM_TEST})
target_compile_features(bootloader_ramdisk_medium PRIVATE c_std_11)
add_test(NAME bootloader.ramdisk_medium COMMAND bootloader_ramdisk_medium)
