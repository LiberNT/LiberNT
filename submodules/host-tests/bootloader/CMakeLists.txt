# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Boot loader host-test build configuration
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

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
add_executable(install_template_debug t_install_template_debug.c)
foreach(Case arm64-ON amd64-ON i386-ON arm64-OFF amd64-OFF)
    string(REPLACE "-" ";" Parts ${Case})
    list(GET Parts 0 Arch)
    list(GET Parts 1 Debug)
    set(Dir ${CMAKE_CURRENT_BINARY_DIR}/install-template-${Case})
    add_test(NAME bootloader.install_template_${Arch}_${Debug}_configure
        COMMAND ${CMAKE_COMMAND} -S ${CMAKE_CURRENT_SOURCE_DIR}/install-template -B ${Dir}
                -DREACTOS_SOURCE_DIR=${REACTOS_HOST_SOURCE_ROOT} -DARCH=${Arch} -DDBG=${Debug})
    set_tests_properties(bootloader.install_template_${Arch}_${Debug}_configure PROPERTIES FIXTURES_SETUP InstallTemplate${Case})
    add_test(NAME bootloader.install_template_${Arch}_${Debug}
        COMMAND install_template_debug ${Dir}/bcd/bcd.inf ${Dir}/bcd/template/bcd.inf ${Debug})
    set_tests_properties(bootloader.install_template_${Arch}_${Debug} PROPERTIES FIXTURES_REQUIRED InstallTemplate${Case})
endforeach()
host_c_test(NAME bootloader.network_update_no_safe_mode SOURCE t_network_update_no_safe_mode.c COMPONENT bootmgfw)
host_c_test(NAME bootloader.station_address SOURCE t_station_address.c COMPONENT bootmgfw)
host_c_test(NAME bootloader.start_programs_nic SOURCE t_start_programs_nic.c COMPONENT winload DEFINES OSL_HAS_LIBERNT_DEBUGGER OSL_HAS_WINDBG)

set(RAMDISK_MEDIUM_TEST ${CMAKE_CURRENT_BINARY_DIR}/ramdisk-medium.c)
set(RAMDISK_MEDIUM_SOURCE ${REACTOS_HOST_SOURCE_ROOT}/bootloader/winload/ramdisk.c)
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
