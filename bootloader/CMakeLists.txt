##
## PROJECT:     LiberNT Boot Loader
## LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
## PURPOSE:     Build definitions
## COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
##

if(KDBG AND NOT _WINKD_)
    set_property(SOURCE winload/main.c APPEND PROPERTY COMPILE_DEFINITIONS OSL_HAS_LIBERNT_DEBUGGER)
endif()
if((ARCH STREQUAL "amd64" OR ARCH STREQUAL "i386" OR ARCH STREQUAL "arm64") AND
   NOT KD_DEBUGGER STREQUAL "NONE")
    set_property(SOURCE winload/main.c APPEND PROPERTY COMPILE_DEFINITIONS OSL_HAS_WINDBG)
endif()

include_directories(BEFORE include)
include_directories(
    ${REACTOS_SOURCE_DIR}/ntos/include
    ${REACTOS_SOURCE_DIR}/sdk/lib/cmlib
    ${REACTOS_SOURCE_DIR}/sdk/include/libernt/libs
    ${REACTOS_SOURCE_DIR}/sdk/include/libernt/edk2)

add_definitions(-D_NTHAL_ -D_BLDR_ -D_NTSYSTEM_ -DNTDDI_VERSION=${REACTOS_TARGET_NTDDI})

function(bootloader_ofw_application _target _base)
    set_target_properties(${_target} PROPERTIES SUFFIX ".exe")
    set_image_base(${_target} ${_base})
    target_link_options(${_target} PRIVATE -Wl,--exclude-all-symbols,--file-alignment,0x200,--section-alignment,0x1000)
    set_subsystem(${_target} native)
    set_entrypoint(${_target} OfwEntry)
    target_link_libraries(${_target} bootlib blcmlib blrtl libcntpr setjmp)
    add_dependencies(${_target} xdk)
endfunction()

function(bootloader_efi_application _target _entry)
    set_target_properties(${_target} PROPERTIES SUFFIX ".efi")

    if(NOT MSVC)
        target_link_options(${_target} PRIVATE -Wl,--exclude-all-symbols,--file-alignment,0x200,--section-alignment,0x1000)
    endif()

    if(MSVC)
        set_subsystem(${_target} EFI_APPLICATION)
    elseif(CMAKE_C_COMPILER_ID STREQUAL "Clang")
        target_link_options(${_target} PRIVATE -Wl,/driver)
        if(ARCH STREQUAL "arm64")
            target_link_options(${_target} PRIVATE
                -Wl,--subsystem,efi_application:6.00
                -Wl,--major-os-version,6
                -Wl,--minor-os-version,0
                -Wl,--major-subsystem-version,6
                -Wl,--minor-subsystem-version,0)
        else()
            set_subsystem(${_target} efi_application)
        endif()
    else()
        set_subsystem(${_target} 10)
    endif()

    if(ARCH STREQUAL "arm")
        add_asm_files(${_target}_entry_asm ${REACTOS_SOURCE_DIR}/bootloader/arch/arm/efientry.S)
        target_sources(${_target} PRIVATE ${${_target}_entry_asm} ${REACTOS_SOURCE_DIR}/bootloader/arch/arm/efireloc.c)
        target_compile_definitions(${_target} PRIVATE ARM_EFI_ENTRY=${_entry})
        set_entrypoint(${_target} ArmEfiEntry)
    else()
        set_entrypoint(${_target} ${_entry})
    endif()
    if(ARCH STREQUAL "arm")
        add_custom_command(TARGET ${_target} POST_BUILD
            COMMAND native-armefi $<TARGET_FILE:${_target}>)
        set_property(TARGET ${_target} APPEND PROPERTY LINK_DEPENDS $<TARGET_PROPERTY:native-armefi,IMPORTED_LOCATION>)
    endif()
    target_link_libraries(${_target} bootlib blcmlib blrtl libcntpr)
    add_pool_alignment_options(${_target})
    set_property(GLOBAL APPEND PROPERTY POOL_ALIGNMENT_MODULES ${_target})
    if(RUNTIME_CHECKS)
        target_link_libraries(${_target} runtmchk)
    endif()
    if(ARCH STREQUAL "i386")
        target_link_libraries(${_target} mini_hal)
    endif()
    if(ARCH STREQUAL "arm64")
        set_target_properties(${_target} PROPERTIES REACTOS_LSE_ATOMICS lse_atomics_boot)
        if(MSVC)
            add_asm_files(${_target}_chkstk_asm ${REACTOS_SOURCE_DIR}/bootloader/arch/arm64/chkstk.S)
            target_sources(${_target} PRIVATE ${${_target}_chkstk_asm})
        endif()
    endif()
    add_dependencies(${_target} xdk)
endfunction()

list(APPEND BOOTLIB_COMMON_SOURCE
    lib/bcd.c
    lib/cdfs.c
    lib/disk.c
    lib/entries.c
    lib/exfat.c
    lib/fs.c
    lib/gpt.c
    lib/libsupp.c
    lib/ntfs.c
    lib/sha256.c
    winload/options.c)
list(APPEND BOOTLIB_SOURCE ${BOOTLIB_COMMON_SOURCE})

if(ARCH STREQUAL "ppc")
    add_asm_files(bootlib_asm ofw/ofwgate.S)
    list(APPEND BOOTLIB_SOURCE
        ${bootlib_asm}
        ofw/ofw.c
        ofw/platform.c)
    list(APPEND BOOTGUI_FIRMWARE_SOURCE
        ofw/console.c)
else()
    option(UEFI_MIRROR_FIRMWARE_SERIAL
        "Enable UEFI serial output including fallback without COM1 (slow on phantom UARTs)" OFF)
    if(ARCH STREQUAL "amd64" OR ARCH STREQUAL "i386")
        set_property(SOURCE uefi/serial.c APPEND PROPERTY COMPILE_DEFINITIONS UEFI_DIRECT_COM1)
    endif()
    if(UEFI_MIRROR_FIRMWARE_SERIAL)
        set_property(SOURCE uefi/serial.c APPEND PROPERTY COMPILE_DEFINITIONS UEFI_MIRROR_FIRMWARE_SERIAL)
    endif()
    list(APPEND BOOTLIB_SOURCE
        net/udplog.c
        net/uefinet_hw.c
        uefi/bootlog.c
        uefi/platform.c
        uefi/serial.c
        uefi/uefi.c)
    list(APPEND BOOTGUI_FIRMWARE_SOURCE
        uefi/console.c
        uefi/uefiinput.c
        uefi/uefireboot.c)
endif()

if(ARCH STREQUAL "riscv64")
    list(APPEND BOOTLIB_SOURCE arch/riscv64/runtime.c)
elseif(ARCH STREQUAL "arm64")
    list(APPEND BOOTLIB_SOURCE arch/arm64/stubs.c)
elseif(ARCH STREQUAL "ppc")
    list(APPEND BOOTLIB_SOURCE arch/ppc/stubs.c)
elseif(ARCH STREQUAL "arm")
    list(APPEND BOOTLIB_SOURCE arch/arm/stubs.c)
elseif(ARCH STREQUAL "amd64" OR ARCH STREQUAL "i386")
    list(APPEND BOOTLIB_SOURCE arch/x86/comport.c)
endif()

add_library(bootlib ${BOOTLIB_SOURCE})
target_link_libraries(bootlib fatfs)
if(ARCH STREQUAL "amd64" OR ARCH STREQUAL "i386")
    target_link_libraries(bootlib cportlib)
endif()
add_dependencies(bootlib bugcodes asm xdk)

add_library(bootntfs lib/ntfsenv.cpp $<TARGET_PROPERTY:ntfslib_new,SOURCES>
    ${REACTOS_SOURCE_DIR}/sdk/lib/fslib/ntfslib_new/src/format/bootsect.cpp
    ${REACTOS_SOURCE_DIR}/sdk/lib/fslib/ntfslib_new/src/format/format.cpp
    ${REACTOS_SOURCE_DIR}/sdk/lib/fslib/ntfslib_new/src/format/record.cpp
    ${REACTOS_SOURCE_DIR}/sdk/lib/fslib/ntfslib_new/src/format/sysfiles.cpp
    ${REACTOS_SOURCE_DIR}/sdk/lib/fslib/ntfslib_new/src/format/tables.cpp)
target_include_directories(bootntfs PRIVATE
    ${REACTOS_SOURCE_DIR}/sdk/lib/fslib/ntfslib_new/include/public
    ${REACTOS_SOURCE_DIR}/sdk/lib/fslib/ntfslib_new/include/internal
    ${REACTOS_SOURCE_DIR}/sdk/lib/fslib/ntfslib_new/src/format)
add_dependencies(bootntfs bugcodes xdk psdk)

foreach(_asset font mono icons logo)
    if(_asset STREQUAL "font")
        set(_asset_source ${REACTOS_SOURCE_DIR}/media/fonts/selawk.ttf)
    elseif(_asset STREQUAL "mono")
        set(_asset_source ${REACTOS_SOURCE_DIR}/media/fonts/lucon.ttf)
    elseif(_asset STREQUAL "icons")
        set(_asset_source ${CMAKE_CURRENT_SOURCE_DIR}/gui/assets/icons.alpha)
    else()
        set(_asset_source ${CMAKE_CURRENT_SOURCE_DIR}/gui/assets/logo.rgba)
    endif()
    add_custom_command(
        OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/bootui_${_asset}.c ${CMAKE_CURRENT_BINARY_DIR}/bootui_${_asset}.h
        COMMAND native-bin2c ${_asset_source}
                ${CMAKE_CURRENT_BINARY_DIR}/bootui_${_asset}.c
                ${CMAKE_CURRENT_BINARY_DIR}/bootui_${_asset}.h BIN bootui_${_asset}
        DEPENDS native-bin2c ${_asset_source})
    list(APPEND BOOTGUI_SOURCE ${CMAKE_CURRENT_BINARY_DIR}/bootui_${_asset}.c)
endforeach()

if(ARCH STREQUAL "arm64")
    list(APPEND BOOTGUI_SOURCE arch/arm64/unwind.c)
endif()

add_library(bootgui
    ${BOOTGUI_SOURCE}
    ${BOOTGUI_FIRMWARE_SOURCE}
    gui/bmui.c
    gui/bootui.c
    gui/ftglue.c
    gui/guisupp.c)
target_include_directories(bootgui PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(bootgui setjmp freetype)
add_dependencies(bootgui bugcodes asm xdk)

add_library(bootwim
    ${REACTOS_SOURCE_DIR}/sdk/lib/libwim/lzx.c
    ${REACTOS_SOURCE_DIR}/sdk/lib/libwim/sha1.c
    ${REACTOS_SOURCE_DIR}/sdk/lib/libwim/wimboot.c
    ${REACTOS_SOURCE_DIR}/sdk/lib/libwim/wimcore.c
    ${REACTOS_SOURCE_DIR}/sdk/lib/libwim/xpress_huff.c)
set_property(TARGET bootwim PROPERTY C_STANDARD 11)
target_include_directories(bootwim PRIVATE ${REACTOS_SOURCE_DIR}/sdk/include/libernt/libs/libwim)
target_compile_definitions(bootwim PRIVATE XPRESS_HUFF_DECOMPRESS_ONLY=1)
add_dependencies(bootwim xdk)

add_executable(bootmgfw
    bootmgr/app.c
    bootmgr/logo.c
    bootmgr/main.c
    bootmgr/startup.c)
if(ARCH STREQUAL "ppc")
    set_target_properties(bootmgfw PROPERTIES OUTPUT_NAME bootmgr)
    bootloader_ofw_application(bootmgfw 0x00100000)
else()
    bootloader_efi_application(bootmgfw EfiEntry)
    add_cd_file(TARGET bootmgfw DESTINATION reactos/Boot/EFI NO_CAB FOR all)
    if(DBG)
        # winload/httpsync.c needs them where the firmware has no network; Setup puts them on the system partition
        file(GLOB _uefi_network_drivers CONFIGURE_DEPENDS "${REACTOS_SOURCE_DIR}/media/boot/uefi_drivers/${ARCH}/*.efi")
        foreach(_uefi_network_driver ${_uefi_network_drivers})
            add_cd_file(FILE ${_uefi_network_driver} DESTINATION reactos/Boot/EFI/drivers NO_CAB FOR all)
        endforeach()
    endif()
endif()
target_link_libraries(bootmgfw bootgui bootwim)
if(MSVC)
    set_property(TARGET bootmgfw PROPERTY C_STANDARD 11)
endif()

if(NOT ARCH STREQUAL "ppc")
    add_executable(testrun testrun/testrun.c)
    bootloader_efi_application(testrun TestRunEntry)
endif()

if(ARCH STREQUAL "arm")
    add_executable(tegrafb board/tegra/tegrafb.c board/tegra/tegrafbcore.c)
    bootloader_efi_application(tegrafb TegraFbEntry)
endif()

add_custom_target(bootloader DEPENDS bootmgfw)

if(ARCH STREQUAL "ppc")
    add_custom_command(TARGET bootmgfw
        POST_BUILD
        COMMAND ${CMAKE_STRIP} --remove-section=.symz $<TARGET_FILE:bootmgfw>
        COMMAND ${CMAKE_STRIP} --strip-all $<TARGET_FILE:bootmgfw>)

    get_filename_component(_ppc_llvm_bin ${CMAKE_C_COMPILER} DIRECTORY)
    set(_stage0_dir ${CMAKE_CURRENT_SOURCE_DIR}/arch/ppc/stage0)
    set(_stage0_flags --target=powerpc-unknown-elf -mcpu=604 -O2 -ffreestanding -fno-builtin -fno-pic -msoft-float -fno-stack-protector)
    add_custom_command(
        OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/bootmgr.bin
        COMMAND ${CMAKE_C_COMPILER} ${_stage0_flags} -c ${_stage0_dir}/stage0.c -o ${CMAKE_CURRENT_BINARY_DIR}/stage0_c.o
        COMMAND ${CMAKE_C_COMPILER} ${_stage0_flags} -DSTAGE0_PAYLOAD=\"$<TARGET_FILE:bootmgfw>\" -c ${_stage0_dir}/stage0.S -o ${CMAKE_CURRENT_BINARY_DIR}/stage0_s.o
        COMMAND ${_ppc_llvm_bin}/ld.lld -m elf32ppc -N -T ${_stage0_dir}/stage0.ld ${CMAKE_CURRENT_BINARY_DIR}/stage0_s.o ${CMAKE_CURRENT_BINARY_DIR}/stage0_c.o -o ${CMAKE_CURRENT_BINARY_DIR}/bootmgr.elf
        COMMAND ${_ppc_llvm_bin}/llvm-objcopy -O binary ${CMAKE_CURRENT_BINARY_DIR}/bootmgr.elf ${CMAKE_CURRENT_BINARY_DIR}/bootmgr.bin
        DEPENDS bootmgfw ${_stage0_dir}/stage0.c ${_stage0_dir}/stage0.S ${_stage0_dir}/stage0.ld
        VERBATIM)
    add_custom_target(bootmgrppc DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/bootmgr.bin)
    add_dependencies(bootloader bootmgrppc)
endif()

if(ARCH STREQUAL "arm64")
    list(APPEND WINLOAD_ASM_SOURCE
        arch/arm64/cache_v2.S
        arch/arm64/entry.S
        arch/arm64/except.S
        arch/arm64/kernel_jump.S
        arch/arm64/misc.S
        arch/arm64/uefiasm.S
        arch/arm64/uefitrap.S)

    list(APPEND WINLOAD_SOURCE
        arch/arm64/applesmbios.c
        arch/arm64/archmm.c
        arch/arm64/early_uart.c
        uefi/fdtacpi.c
        arch/arm64/gic.c
        arch/arm64/macharm64.c
        arch/arm64/mmu_v2.c
        arch/arm64/timer.c
        arch/arm64/trap.c
        arch/arm64/uefitrap.c
        arch/arm64/watchdog.c
        arch/arm64/winldr.c)
elseif(ARCH STREQUAL "arm")
    list(APPEND WINLOAD_ASM_SOURCE
        arch/arm/uefiasm.S)

    list(APPEND WINLOAD_SOURCE
        arch/arm/archosl.c
        uefi/fdtacpi.c)
elseif(ARCH STREQUAL "riscv64")
    list(APPEND WINLOAD_ASM_SOURCE
        arch/riscv64/uefiasm.S)

    list(APPEND WINLOAD_SOURCE
        arch/riscv64/archosl.c
        arch/riscv64/jh7110.c
        arch/riscv64/watchdog.c
        arch/riscv64/winldr.c)
elseif(ARCH STREQUAL "amd64")
    list(APPEND WINLOAD_ASM_SOURCE
        arch/amd64/resume.S
        arch/amd64/uefiasm.S)

    list(APPEND WINLOAD_ARCH_SOURCE
        arch/amd64/archosl.c)
    list(APPEND WINLOAD_SOURCE
        ${WINLOAD_ARCH_SOURCE}
        uefi/exit.c)
elseif(ARCH STREQUAL "i386")
    list(APPEND WINLOAD_ASM_SOURCE
        arch/i386/resume.S
        arch/i386/uefiasm.S)

    list(APPEND WINLOAD_ARCH_SOURCE
        arch/i386/archosl.c)
    list(APPEND WINLOAD_SOURCE
        ${WINLOAD_ARCH_SOURCE}
        uefi/exit.c)
elseif(ARCH STREQUAL "ppc")
    list(APPEND WINLOAD_ASM_SOURCE
        arch/ppc/ppcjump.S)

    list(APPEND WINLOAD_SOURCE
        arch/ppc/archosl.c)
endif()

if(NOT ARCH STREQUAL "ppc")
    list(APPEND WINLOAD_SOURCE uefi/memory.c)
    if(DBG)
        list(APPEND WINLOAD_SOURCE
            net/nicsnp.c
            net/uefidhcp.c
            net/uefihttp.c
            net/uefinet.c
            net/snpnet.c)
    endif()
endif()

list(APPEND WINLOAD_COMMON_SOURCE
    ${REACTOS_SOURCE_DIR}/ntos/config/cmboot.c
    lib/mm.c
    lib/pe.c
    winload/hw.c
    winload/lpb.c
    winload/main.c
    winload/memory.c
    ramdisk/fatformat.c
    ramdisk/fatwrite.c
    winload/ramdisk.c
    winload/registry.c
    winload/resume.c
    winload/smbios.c
    winload/startup.c
    winload/install.c)

if(DBG)
    list(APPEND WINLOAD_COMMON_SOURCE winload/httpsync.c)
endif()

if(WINLOAD_ASM_SOURCE)
    add_asm_files(winload_asm ${WINLOAD_ASM_SOURCE})

    add_executable(winload
        ${winload_asm}
        ${WINLOAD_SOURCE}
        ${WINLOAD_COMMON_SOURCE})
    if(ARCH STREQUAL "ppc")
        bootloader_ofw_application(winload 0x00400000)
    else()
        bootloader_efi_application(winload EfiEntry)
    endif()
    target_link_libraries(winload bootwim bootntfs)
    if(DBG AND NOT ARCH STREQUAL "ppc")
        target_link_libraries(winload basicnic)
    endif()

    if(BOOTLOADER_HTTP_BOOT AND BOOTLOADER_HTTP_BOOT_URL AND NOT BOOTLOADER_HTTP_SYNC)
        target_compile_definitions(winload PRIVATE
            OSL_NETBOOT_URL="${BOOTLOADER_HTTP_BOOT_URL}"
            OSL_NETBOOT_RAMDISK_EXTRA="${BOOTLOADER_MEDIA_RAMDISK_EXTRA}")
        if(BOOTLOADER_HTTP_BOOT_IP)
            target_compile_definitions(winload PRIVATE OSL_NETBOOT_ADDRESS="${BOOTLOADER_HTTP_BOOT_IP}")
        endif()
    endif()
    if(MSVC)
        set_property(TARGET winload PROPERTY C_STANDARD 11)
    endif()
    add_dependencies(bootloader winload)
    if(ARCH STREQUAL "riscv64")
        target_include_directories(winload PRIVATE ${REACTOS_SOURCE_DIR}/sdk/lib/drivers/jh7110disp)
        target_link_libraries(winload jh7110disp)
    endif()
    add_cd_file(TARGET winload DESTINATION reactos/system32 FOR all)
endif()

if(ARCH STREQUAL "amd64" OR ARCH STREQUAL "i386")
    set(BOOTLOADER_PCAT TRUE)
    set_property(GLOBAL PROPERTY BOOTLOADER_PCAT TRUE)

    add_library(bootlibpcat
        ${BOOTLIB_COMMON_SOURCE}
        arch/x86/comport.c
        bios/bios.c
        bios/console.c
        bios/disk.c
        bios/memory.c)
    target_link_libraries(bootlibpcat fatfs cportlib)
    add_dependencies(bootlibpcat bugcodes asm xdk)

    add_library(bootguipcat
        ${BOOTGUI_SOURCE}
        gui/bmui.c
        gui/bootui.c
        gui/ftglue.c
        gui/guisupp.c)
    target_include_directories(bootguipcat PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
    target_link_libraries(bootguipcat setjmp freetype bootlibpcat)
    add_dependencies(bootguipcat bugcodes asm xdk)

    function(bootloader_pcat_application _target _base)
        set_target_properties(${_target} PROPERTIES SUFFIX ".exe")
        set_image_base(${_target} ${_base})
        if(NOT MSVC)
            target_link_options(${_target} PRIVATE -Wl,--exclude-all-symbols,--file-alignment,0x200)
        endif()
        if(MSVC OR CMAKE_C_COMPILER_ID STREQUAL "Clang")
            set_subsystem(${_target} boot_application)
        else()
            set_subsystem(${_target} 16)
        endif()
        set_entrypoint(${_target} BiosEntry)
        target_link_libraries(${_target} bootlibpcat blcmlib blrtl libcntpr)
        if(RUNTIME_CHECKS)
            target_link_libraries(${_target} runtmchk)
        endif()
        if(ARCH STREQUAL "i386")
            target_link_libraries(${_target} mini_hal)
        endif()
        add_dependencies(${_target} xdk)
    endfunction()

    add_executable(bootmgrpcat
        bootmgr/app.c
        bootmgr/logo.c
        bootmgr/main.c
        bootmgr/startup.c)
    set_target_properties(bootmgrpcat PROPERTIES OUTPUT_NAME bootmgr)
    bootloader_pcat_application(bootmgrpcat 0x00800000)
    target_link_libraries(bootmgrpcat bootguipcat bootwim)
    if(MSVC)
        set_property(TARGET bootmgrpcat PROPERTY C_STANDARD 11)
    endif()

    add_executable(winloadpcat
        ${winload_asm}
        ${WINLOAD_ARCH_SOURCE}
        ${WINLOAD_COMMON_SOURCE}
        bios/osl.c)
    set_target_properties(winloadpcat PROPERTIES OUTPUT_NAME winload PDB_NAME winloadpcat)
    bootloader_pcat_application(winloadpcat 0x01000000)
    target_link_libraries(winloadpcat bootwim bootntfs)
    if(MSVC)
        set_property(TARGET winloadpcat PROPERTY C_STANDARD 11)
    endif()
    add_cd_file(TARGET winloadpcat DESTINATION reactos/system32 FOR all)

    if(MSVC)
        # TODO: assemble the BOOTMGR startup stub with ML; the MSVC build ships no BIOS \bootmgr
        add_custom_target(bootmgrbios DEPENDS bootmgrpcat)
    else()
        CreateBootSectorTarget(bootmgrstub
            ${CMAKE_CURRENT_SOURCE_DIR}/bios/startup.S
            ${CMAKE_CURRENT_BINARY_DIR}/bootmgr_stub.bin
            0)
        concatenate_files(${CMAKE_CURRENT_BINARY_DIR}/bootmgr
            ${CMAKE_CURRENT_BINARY_DIR}/bootmgr_stub.bin
            $<TARGET_FILE:bootmgrpcat>)
        add_custom_target(bootmgrbios DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/bootmgr)
        add_dependencies(bootmgrbios bootmgrstub bootmgrpcat)

        CreateBootSectorTarget(biosmbr
            ${CMAKE_CURRENT_SOURCE_DIR}/bios/mbr.S
            ${CMAKE_CURRENT_BINARY_DIR}/mbr.bin
            0)
        CreateBootSectorTarget(biosfat32
            ${CMAKE_CURRENT_SOURCE_DIR}/bios/fat32.S
            ${CMAKE_CURRENT_BINARY_DIR}/fat32.bin
            0)
        CreateBootSectorTarget(biosntfs
            ${CMAKE_CURRENT_SOURCE_DIR}/bios/ntfs.S
            ${CMAKE_CURRENT_BINARY_DIR}/ntfs.bin
            0)
        CreateBootSectorTarget(biosetfs
            ${CMAKE_CURRENT_SOURCE_DIR}/bios/etfs.S
            ${CMAKE_CURRENT_BINARY_DIR}/etfsboot.com
            0)
        CreateBootSectorTarget(biosisombr
            ${CMAKE_CURRENT_SOURCE_DIR}/bios/isombr.S
            ${CMAKE_CURRENT_BINARY_DIR}/isombr.bin
            0)
        CreateBootSectorTarget(biosfat32pcat
            ${CMAKE_CURRENT_SOURCE_DIR}/bios/fat32pcat.S
            ${CMAKE_CURRENT_BINARY_DIR}/fat32pcat.bin
            0)
        CreateBootSectorTarget(biosntfspcat
            ${CMAKE_CURRENT_SOURCE_DIR}/bios/ntfspcat.S
            ${CMAKE_CURRENT_BINARY_DIR}/ntfspcat.bin
            0)
        concatenate_files(${CMAKE_CURRENT_BINARY_DIR}/bootmgr_media
            ${CMAKE_CURRENT_BINARY_DIR}/bootmgr_stub.bin
            ${CMAKE_CURRENT_BINARY_DIR}/fat32pcat.bin
            ${CMAKE_CURRENT_BINARY_DIR}/ntfspcat.bin)
        add_custom_target(bootmgrmedia DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/bootmgr_media)
        add_custom_command(TARGET bootmgrmedia POST_BUILD
            COMMAND ${CMAKE_COMMAND} -DFILE=${CMAKE_CURRENT_BINARY_DIR}/bootmgr_media
                -DHEADER=${CMAKE_CURRENT_SOURCE_DIR}/include/bios.h -P ${CMAKE_CURRENT_SOURCE_DIR}/bios/startsize.cmake)
        add_dependencies(bootmgrmedia bootmgrstub biosfat32pcat biosntfspcat)
        add_dependencies(bootmgrbios biosmbr biosfat32 biosntfs biosetfs biosisombr bootmgrmedia)

        add_cd_file(TARGET bootmgrbios FILE ${CMAKE_CURRENT_BINARY_DIR}/bootmgr DESTINATION reactos/Boot/PCAT NO_CAB FOR all)
        add_cd_file(TARGET biosmbr FILE ${CMAKE_CURRENT_BINARY_DIR}/mbr.bin DESTINATION reactos/Boot/PCAT NO_CAB FOR all)
        add_cd_file(TARGET biosfat32 FILE ${CMAKE_CURRENT_BINARY_DIR}/fat32.bin DESTINATION reactos/Boot/PCAT NO_CAB FOR all)
        add_cd_file(TARGET biosntfs FILE ${CMAKE_CURRENT_BINARY_DIR}/ntfs.bin DESTINATION reactos/Boot/PCAT NO_CAB FOR all)
    endif()
    add_dependencies(bootloader bootmgrbios winloadpcat)
endif()

