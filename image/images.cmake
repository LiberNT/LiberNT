
# Include ARM64 hardware boot media configuration.
include(${CMAKE_SOURCE_DIR}/media/boot/arm64_boot_media.cmake)
include(${CMAKE_SOURCE_DIR}/media/boot/riscv64_boot_media.cmake)

file(STRINGS ${REACTOS_SOURCE_DIR}/bootloader/include/bios.h _pcat_image REGEX "^#define BIOS_PCAT_IMAGE_NAME +\"[^\"]+\"")
string(REGEX REPLACE "^.*\"([^\"]+)\".*$" "\\1" _pcat_image "${_pcat_image}")
string(TOLOWER "${_pcat_image}" BOOTLOADER_PCAT_IMAGE)
set_property(GLOBAL PROPERTY BOOTLOADER_PCAT_IMAGE ${BOOTLOADER_PCAT_IMAGE})

set(BOOTLOADER_HTTP_BOOT_URL "" CACHE STRING
    "URL of the live image the boot manager's HTTP boot downloads")
set(BOOTLOADER_HTTP_BOOT_IP "" CACHE STRING
    "Static IPv4 address/prefix[,gateway] of the boot manager's HTTP boot; empty uses DHCP")
if(BOOTLOADER_HTTP_BOOT_URL)
    set(_bootloader_http_boot ON)
else()
    set(_bootloader_http_boot OFF)
endif()
option(BOOTLOADER_HTTP_BOOT "Add HTTP boot to the boot manager's startup options" ${_bootloader_http_boot})
option(BOOTLOADER_HTTP_BOOT_DEFAULT "Start the boot manager's HTTP boot directly" OFF)
set(BOOTLOADER_HTTP_IMAGE_URL "" CACHE STRING
    "URL of the installed disk image the boot manager's HTTP disk image entry downloads and starts from RAM; empty leaves the entry out")
option(BOOTLOADER_HTTP_IMAGE_DEFAULT "Start the boot manager's HTTP disk image entry by default" OFF)
option(BOOTLOADER_HTTP_SYNC "Use the HTTP boot URL and address for httpsync of the disk image instead of HTTP boot" OFF)
set(BOOTLOADER_HTTP_BOOT_EXTRA_DRIVERS "" CACHE STRING
    "Additional UEFI drivers (.efi paths) copied to EFI/BOOT/drivers, such as a vendor UNDI driver")

set(BOOTLOADER_PREINSTALL_OPTIONS "" CACHE STRING
    "Boot options appended to the boot entry of the preinstalled disk image")

# EFI platform ID - Used for naming the EFI boot image on supported platforms.
if(ARCH STREQUAL "i386")
    set(EFI_PLATFORM_ID "ia32")
elseif(ARCH STREQUAL "amd64")
    set(EFI_PLATFORM_ID "x64")
elseif(ARCH STREQUAL "ia64")
    set(EFI_PLATFORM_ID "ia64")
elseif(ARCH STREQUAL "arm")
    set(EFI_PLATFORM_ID "arm")
elseif(ARCH STREQUAL "arm64")
    set(EFI_PLATFORM_ID "aa64")
elseif(ARCH STREQUAL "riscv64")
    set(EFI_PLATFORM_ID "riscv64")
elseif(ARCH STREQUAL "ppc")
    # Windows NT PowerPC machines boot through ARC firmware; there is no UEFI
    # boot image for this architecture.
else()
    message(FATAL_ERROR "Unknown ARCH '" ${ARCH} "', cannot generate a valid UEFI boot image filename.")
endif()

if(DEFINED EFI_PLATFORM_ID AND EXISTS "${REACTOS_SOURCE_DIR}/bootloader/arch/${ARCH}")
    set(BOOTLOADER_UEFI TRUE)
    set(_uefi_loader bootmgfw)
    if(BOOTLOADER_WIM_RAMDISK)
        set(_uefi_media_store mediawim)
    else()
        set(_uefi_media_store media)
    endif()
    set(_uefi_loader_files
        -mkdir EFI/LiberNT
        -mkdir EFI/LiberNT/Boot
        -add $<TARGET_FILE:winload> EFI/LiberNT/Boot/winload.efi
        -add ${REACTOS_BINARY_DIR}/bootloader/image/${_uefi_media_store}/BCD EFI/LiberNT/Boot/BCD)
    set(_uefi_loader_deps bootmgfw winload bootloader${_uefi_media_store}bcd)
    set(_efisys_sectors 16384)
    set_property(GLOBAL PROPERTY BOOTLOADER_UEFI TRUE)
else()
    set(BOOTLOADER_UEFI FALSE)
    set(_uefi_loader)
    set(_uefi_loader_files)
    set(_uefi_loader_deps)
    set(_efisys_sectors 5760)
endif()

## efisys.bin
if(DEFINED EFI_PLATFORM_ID)
    set(_efisys_boot_options)
    set(_efisys_depends native-fatten ${_uefi_loader_deps})
    set(_uefi_driver_fatten_options)
    set(_uefi_driver_files)
    if(BOOTLOADER_HTTP_BOOT AND (ARCH STREQUAL "amd64" OR RPI_SUPPORT))
        set(_uefi_driver_dir "${REACTOS_SOURCE_DIR}/media/boot/uefi_drivers/${ARCH}")
        file(GLOB _uefi_driver_files CONFIGURE_DEPENDS "${_uefi_driver_dir}/*.efi")
        foreach(_driver ${BOOTLOADER_HTTP_BOOT_EXTRA_DRIVERS})
            if(NOT EXISTS "${_driver}")
                message(FATAL_ERROR "BOOTLOADER_HTTP_BOOT_EXTRA_DRIVERS: ${_driver} does not exist")
            endif()
            list(APPEND _uefi_driver_files "${_driver}")
        endforeach()
        if(NOT _uefi_driver_files)
            message(FATAL_ERROR "UEFI network boot drivers are missing from ${_uefi_driver_dir}")
        endif()

        list(APPEND _uefi_driver_fatten_options -mkdir EFI/BOOT/drivers)
        foreach(_driver ${_uefi_driver_files})
            get_filename_component(_driver_name "${_driver}" NAME)
            list(APPEND _uefi_driver_fatten_options -add "${_driver}" "EFI/BOOT/drivers/${_driver_name}")
        endforeach()
        list(APPEND _efisys_depends ${_uefi_driver_files})
        message(STATUS "UEFI network boot drivers: ${_uefi_driver_files}")
    endif()

    add_custom_target(efisys
        COMMAND ${CMAKE_COMMAND} -E rm -f ${CMAKE_CURRENT_BINARY_DIR}/efisys.bin
        COMMAND native-fatten ${CMAKE_CURRENT_BINARY_DIR}/efisys.bin -format ${_efisys_sectors} EFIBOOT
            ${_efisys_boot_options}
            -mkdir EFI -mkdir EFI/BOOT -add $<TARGET_FILE:${_uefi_loader}> EFI/BOOT/boot${EFI_PLATFORM_ID}.efi
            ${_uefi_loader_files}
            ${_uefi_driver_fatten_options}
        DEPENDS ${_efisys_depends}
        VERBATIM)
endif()


# Create an 'empty' directory (guaranteed to be empty) to be able to add
# arbitrary empty directories to the ISO image using mkisofs.
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/empty)

# Retrieve the full paths to the generated boot files.
if(DEFINED EFI_PLATFORM_ID)
    set(_efisys_file  ${CMAKE_CURRENT_BINARY_DIR}/efisys.bin) # get_target_property(_efisys_file  efisys  LOCATION)
endif()

# Create an mkisofs sort file that defines an explicit ordering to place the
# boot files at the beginning of the ISO image, making its analysis easier.
# See mkisofs/schilytools/mkisofs/README.sort for more details.
#
# As the default file sort weight is '0', give the boot files sort weights >= 1.
# Note that, sadly, '-sort' does not work using grafted points. As a result, we
# need in particular to use the boot catalog file "path" that mkisofs expects.
# Indeed, the boot catalog file name is appended to the first host-system path
# listed in the file list (whatever it is), and this does not work well if the
# first item is a graft point, especially if it's a file and not a directory.
#
# To fix that, the trick is to use, as the first file item, the empty directory
# created earlier. This ensures that:
# - the boot catalog file path is meaningful;
# - since its contents are included by mkisofs at the root of the ISO image,
#   using the empty directory ensures that no extra unwanted files are added.
#
set(ISO_SORT_FILE_DATA "\
${CMAKE_CURRENT_BINARY_DIR}/empty/boot.catalog 4
")
if(DEFINED EFI_PLATFORM_ID)
    string(APPEND ISO_SORT_FILE_DATA "${_efisys_file} 1\n")
endif()
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/bootfiles.sort ${ISO_SORT_FILE_DATA})

# ISO image identifier names
set(ISO_MANUFACTURER "LiberNT Project") # For both the publisher and the preparer
set(ISO_VOLNAME      "LiberNT")         # For both the Volume ID and the Volume set ID

# ISO image options
# Preserve Windows DLL names such as avformat-62.dll in the primary ISO directory.
set(ISO_COMMON_OPTIONS
    -iso-level 4 -relaxed-filenames -publisher ${ISO_MANUFACTURER} -preparer ${ISO_MANUFACTURER} -volid ${ISO_VOLNAME} -volset ${ISO_VOLNAME})
set(ISO_LAYOUT_OPTIONS
    -duplicates-once -no-cache-inodes -graft-points)
# Boot catalog and sorting files options
set(ISO_BOOT_FILES_OPTIONS
    -hide boot.catalog -sort ${CMAKE_CURRENT_BINARY_DIR}/bootfiles.sort)

## "El Torito" ISO boot options
# ISO_BOOT_OPTIONS

# BIOS-based PC boot entry (x86/x64 only)
if(BOOTLOADER_UEFI AND (ARCH STREQUAL "i386" OR ARCH STREQUAL "amd64") AND NOT MSVC)
    set(ISO_BOOT_OPTIONS
        -eltorito-platform x86 -eltorito-boot boot/etfsboot.com -no-emul-boot -boot-load-size 4)
endif()

# EFI boot entry
if(DEFINED EFI_PLATFORM_ID)
    set(ISO_BOOT_EFI_OPTIONS
        -eltorito-platform efi -eltorito-boot loader/efisys.bin -no-emul-boot)

    if(DEFINED ISO_BOOT_OPTIONS)
        list(APPEND ISO_BOOT_OPTIONS -eltorito-alt-boot)
    endif()
    list(APPEND ISO_BOOT_OPTIONS ${ISO_BOOT_EFI_OPTIONS})
endif()

set(BOOTCD_HYBRID_DEPENDS)
set(BOOTCD_HYBRID_COMMAND)
if(DEFINED EFI_PLATFORM_ID)
    string(UUID _bootcd_disk NAMESPACE 354fa6e5-5e45-49af-91bf-1fd2754e470a NAME "LiberNT boot CD" TYPE SHA1)
    string(SUBSTRING "${_bootcd_disk}" 0 8 _bootcd_signature)
    set(_bootcd_hybrid_mbr)
    set(BOOTCD_HYBRID_DEPENDS native-mkdiskimg)
    if(BOOTLOADER_UEFI AND (ARCH STREQUAL "i386" OR ARCH STREQUAL "amd64") AND NOT MSVC)
        set(_bootcd_hybrid_mbr -mbr ${REACTOS_BINARY_DIR}/bootloader/isombr.bin)
        list(APPEND BOOTCD_HYBRID_DEPENDS biosisombr)
    endif()
    set(BOOTCD_HYBRID_COMMAND
        COMMAND native-mkdiskimg -cd ${REACTOS_BINARY_DIR}/LiberNT.iso ${_bootcd_hybrid_mbr} -signature ${_bootcd_signature} -diskid ${_bootcd_disk})
endif()


# Create user profile directories in the LiveImage
function(add_allusers_profile_dirs _image_filelist _rootdir)
    file(APPEND ${_image_filelist} "${_rootdir}/Public/Desktop=${CMAKE_CURRENT_BINARY_DIR}/empty\n")
    file(APPEND ${_image_filelist} "${_rootdir}/Public/Documents=${CMAKE_CURRENT_BINARY_DIR}/empty\n")
    file(APPEND ${_image_filelist} "${_rootdir}/Public/Music=${CMAKE_CURRENT_BINARY_DIR}/empty\n")
    file(APPEND ${_image_filelist} "${_rootdir}/Public/Pictures=${CMAKE_CURRENT_BINARY_DIR}/empty\n")
    file(APPEND ${_image_filelist} "${_rootdir}/Public/Videos=${CMAKE_CURRENT_BINARY_DIR}/empty\n")
    file(APPEND ${_image_filelist} "${_rootdir}/Public/Downloads=${CMAKE_CURRENT_BINARY_DIR}/empty\n")
    file(APPEND ${_image_filelist} "${_rootdir}/Public/Favorites=${CMAKE_CURRENT_BINARY_DIR}/empty\n")
    file(APPEND ${_image_filelist} "${_rootdir}/Public/Libraries=${CMAKE_CURRENT_BINARY_DIR}/empty\n")
    file(APPEND ${_image_filelist} "ProgramData/Microsoft/Windows/Start Menu/Programs/Startup=${CMAKE_CURRENT_BINARY_DIR}/empty\n")
    file(APPEND ${_image_filelist} "ProgramData/Microsoft/Windows/Start Menu/Programs/Administrative Tools=${CMAKE_CURRENT_BINARY_DIR}/empty\n")
    file(APPEND ${_image_filelist} "ProgramData/Microsoft/Windows/Templates=${CMAKE_CURRENT_BINARY_DIR}/empty\n")
endfunction()
function(add_user_profile_dirs _image_filelist _rootdir _username)
    file(APPEND ${_image_filelist} "${_rootdir}/${_username}/AppData/Roaming/Microsoft/Internet Explorer/Quick Launch=${CMAKE_CURRENT_BINARY_DIR}/empty\n")
    file(APPEND ${_image_filelist} "${_rootdir}/${_username}/AppData/Local/Microsoft/Windows/INetCookies=${CMAKE_CURRENT_BINARY_DIR}/empty\n")
    file(APPEND ${_image_filelist} "${_rootdir}/${_username}/AppData/Local/Microsoft/Windows/History=${CMAKE_CURRENT_BINARY_DIR}/empty\n")
    file(APPEND ${_image_filelist} "${_rootdir}/${_username}/AppData/Local/Microsoft/Windows/INetCache=${CMAKE_CURRENT_BINARY_DIR}/empty\n")
    file(APPEND ${_image_filelist} "${_rootdir}/${_username}/AppData/Local/Temp=${CMAKE_CURRENT_BINARY_DIR}/empty\n")
    file(APPEND ${_image_filelist} "${_rootdir}/${_username}/Desktop=${CMAKE_CURRENT_BINARY_DIR}/empty\n")
    file(APPEND ${_image_filelist} "${_rootdir}/${_username}/Favorites=${CMAKE_CURRENT_BINARY_DIR}/empty\n")
    file(APPEND ${_image_filelist} "${_rootdir}/${_username}/Documents=${CMAKE_CURRENT_BINARY_DIR}/empty\n")
    file(APPEND ${_image_filelist} "${_rootdir}/${_username}/Music=${CMAKE_CURRENT_BINARY_DIR}/empty\n")
    file(APPEND ${_image_filelist} "${_rootdir}/${_username}/Pictures=${CMAKE_CURRENT_BINARY_DIR}/empty\n")
    file(APPEND ${_image_filelist} "${_rootdir}/${_username}/Videos=${CMAKE_CURRENT_BINARY_DIR}/empty\n")
    file(APPEND ${_image_filelist} "${_rootdir}/${_username}/AppData/Roaming/Microsoft/Windows/Network Shortcuts=${CMAKE_CURRENT_BINARY_DIR}/empty\n")
    file(APPEND ${_image_filelist} "${_rootdir}/${_username}/AppData/Roaming/Microsoft/Windows/Printer Shortcuts=${CMAKE_CURRENT_BINARY_DIR}/empty\n")
    file(APPEND ${_image_filelist} "${_rootdir}/${_username}/AppData/Roaming/Microsoft/Windows/Recent=${CMAKE_CURRENT_BINARY_DIR}/empty\n")
    file(APPEND ${_image_filelist} "${_rootdir}/${_username}/AppData/Roaming/Microsoft/Windows/SendTo=${CMAKE_CURRENT_BINARY_DIR}/empty\n")
    file(APPEND ${_image_filelist} "${_rootdir}/${_username}/AppData/Roaming/Microsoft/Windows/Start Menu/Programs/Administrative Tools=${CMAKE_CURRENT_BINARY_DIR}/empty\n")
    file(APPEND ${_image_filelist} "${_rootdir}/${_username}/AppData/Roaming/Microsoft/Windows/Start Menu/Programs/Startup=${CMAKE_CURRENT_BINARY_DIR}/empty\n")
    file(APPEND ${_image_filelist} "${_rootdir}/${_username}/AppData/Roaming/Microsoft/Windows/Templates=${CMAKE_CURRENT_BINARY_DIR}/empty\n")
endfunction()


function(add_system_dirs _image_filelist)
    foreach(_dir
            Help Config Cursors Prefetch repair System twain_32
            security/Database security/logs security/templates
            system32/CatRoot system32/CatRoot2 system32/ShellExt
            system32/spool/PRINTERS system32/spool/drivers/color
            system32/spool/drivers/w32x86/3 system32/spool/prtprocs/w32x86
            system32/wbem/AdStatus system32/wbem/AutoRecover system32/wbem/Logs
            system32/wbem/Performance system32/wbem/Repository/FS
            system32/wbem/mof/bad system32/wbem/mof/good
            system32/wbem/snmp system32/wbem/xml)
        file(APPEND ${_image_filelist} "reactos/${_dir}=${CMAKE_CURRENT_BINARY_DIR}/empty\n")
    endforeach()
endfunction()


function(add_program_files_dirs _image_filelist)
    file(APPEND ${_image_filelist} "Program Files/Common Files=${CMAKE_CURRENT_BINARY_DIR}/empty\n")
    if(ENABLE_WOW64)
        file(APPEND ${_image_filelist} "Program Files (x86)/Common Files=${CMAKE_CURRENT_BINARY_DIR}/empty\n")
    endif()
endfunction()


function(image_list_command _image _var)
    set(_command ${CMAKE_COMMAND} -DMODE=list
        -DBASE=${CMAKE_CURRENT_BINARY_DIR}/${_image}.$<CONFIG>.lst
        -DOPTIONAL=${CMAKE_CURRENT_BINARY_DIR}/${_image}.optional.$<CONFIG>.lst
        -DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/${_image}.effective.lst
        -DSYSTEM_DIR=Windows
        -DSYSTEM_CATALOG=${CMAKE_CURRENT_BINARY_DIR}/${_image}
        -DINVENTORY=${CMAKE_CURRENT_BINARY_DIR}/${_image}.files
        "-DINVENTORY_HEADER=LiberNT ${KERNEL_VERSION} ${KERNEL_VERSION_BUILD}-${REVISION}"
        -DINVENTORY_BUILD=${LIBERNT_BUILD_NUMBER}
        -DINVENTORY_IMAGE=${_image}
        -P ${REACTOS_SOURCE_DIR}/sdk/cmake/optional_files.cmake)
    if(LIBERNT_CODESIGN_CERT AND LIBERNT_CODESIGN_KEY)
        list(APPEND _command COMMAND ${CODESIGN_PYTHON_EXECUTABLE} ${REACTOS_SOURCE_DIR}/sdk/tools/codesign_image.py
            --osslsigncode ${OSSLSIGNCODE_PROGRAM} --cert ${LIBERNT_CODESIGN_CERT} --key ${LIBERNT_CODESIGN_KEY}
            --root ${REACTOS_BINARY_DIR} ${CMAKE_CURRENT_BINARY_DIR}/${_image}.effective.lst)
    endif()
    list(APPEND _command COMMAND native-syscatalog sign ${SYSCATALOG_DIR}/key.der ${SYSCATALOG_DIR}/certificate.der
        ${REACTOS_BINARY_DIR} ${CMAKE_CURRENT_BINARY_DIR}/${_image}.effective.lst
        ${CMAKE_CURRENT_BINARY_DIR}/${_image}.sha1.cat ${CMAKE_CURRENT_BINARY_DIR}/${_image}.sha256.cat)
    set(${_var} ${_command} PARENT_SCOPE)
endfunction()

## LiveImage -- Constitutes a small RAMDISK ISO, and is also merged with the BootCD
add_custom_target(livecd_files)
# Create the file list
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/livecd.cmake.lst "${CMAKE_CURRENT_BINARY_DIR}/empty\n")
# Create TEMP directory
file(APPEND ${CMAKE_CURRENT_BINARY_DIR}/livecd.cmake.lst "reactos/TEMP=${CMAKE_CURRENT_BINARY_DIR}/empty\n")
file(APPEND ${CMAKE_CURRENT_BINARY_DIR}/livecd.cmake.lst "reactos/SystemTemp=${CMAKE_CURRENT_BINARY_DIR}/empty\n")
add_system_dirs(${CMAKE_CURRENT_BINARY_DIR}/livecd.cmake.lst)
add_program_files_dirs(${CMAKE_CURRENT_BINARY_DIR}/livecd.cmake.lst)
file(APPEND ${CMAKE_CURRENT_BINARY_DIR}/livecd.cmake.lst "reactos/system32/Tasks=${CMAKE_CURRENT_BINARY_DIR}/empty\n")

# Create user profile directories
add_allusers_profile_dirs(${CMAKE_CURRENT_BINARY_DIR}/livecd.cmake.lst "Users")
add_user_profile_dirs(${CMAKE_CURRENT_BINARY_DIR}/livecd.cmake.lst "Users" "Default")
# Mini setup runs the shell as LocalSystem, whose profile is resolved by token.
add_user_profile_dirs(${CMAKE_CURRENT_BINARY_DIR}/livecd.cmake.lst "reactos/system32/config" "systemprofile")
if(ENABLE_WOW64)
    add_user_profile_dirs(${CMAKE_CURRENT_BINARY_DIR}/livecd.cmake.lst "reactos/SysWOW64/config" "systemprofile")
endif()

# Optional build-local payload for LiveCD images. Each non-comment line uses
# the same "image/path=host/path" format as livecd.cmake.lst. This keeps
# externally supplied diagnostic and hardware payloads outside the source tree
# while making their contents part of the generated image build graph.
set(LIVECD_EXTRA_FILE_LIST "" CACHE FILEPATH "Additional file manifest(s) for ReactOS LiveCD images (semicolon separated)")
set(LIVECD_EXTRA_REGISTRY_INF "" CACHE FILEPATH "Additional registry INF(s) for ReactOS LiveCD hives (semicolon separated)")
set(_livecd_overlay_deps)
foreach(_livecd_extra_file_list IN LISTS LIVECD_EXTRA_FILE_LIST)
    if(_livecd_extra_file_list STREQUAL "")
        continue()
    endif()
    get_filename_component(_livecd_extra_file_list "${_livecd_extra_file_list}" ABSOLUTE BASE_DIR "${REACTOS_BINARY_DIR}")
    if(NOT EXISTS "${_livecd_extra_file_list}")
        message(FATAL_ERROR "LIVECD_EXTRA_FILE_LIST does not exist: ${_livecd_extra_file_list}")
    endif()

    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_livecd_extra_file_list}")
    file(STRINGS "${_livecd_extra_file_list}" _livecd_extra_entries)
    get_filename_component(_livecd_extra_base "${_livecd_extra_file_list}" DIRECTORY)
    foreach(_livecd_extra_entry IN LISTS _livecd_extra_entries)
        if(_livecd_extra_entry STREQUAL "" OR _livecd_extra_entry MATCHES "^[ \t]*#")
            continue()
        endif()

        string(FIND "${_livecd_extra_entry}" "=" _livecd_extra_separator)
        if(_livecd_extra_separator LESS 1)
            message(FATAL_ERROR "Invalid LiveCD overlay entry: ${_livecd_extra_entry}")
        endif()

        string(SUBSTRING "${_livecd_extra_entry}" 0 ${_livecd_extra_separator} _livecd_extra_destination)
        math(EXPR _livecd_extra_source_offset "${_livecd_extra_separator} + 1")
        string(SUBSTRING "${_livecd_extra_entry}" ${_livecd_extra_source_offset} -1 _livecd_extra_source)
        get_filename_component(_livecd_extra_source "${_livecd_extra_source}" ABSOLUTE BASE_DIR "${_livecd_extra_base}")
        if(NOT EXISTS "${_livecd_extra_source}")
            message(FATAL_ERROR "LiveCD overlay source does not exist: ${_livecd_extra_source}")
        endif()

        set_property(GLOBAL APPEND PROPERTY LIVECD_OVERLAY_FILE_LIST "${_livecd_extra_destination}=${_livecd_extra_source}")
        list(APPEND _livecd_overlay_deps "${_livecd_extra_source}")
    endforeach()
    list(APPEND _livecd_overlay_deps "${_livecd_extra_file_list}")
endforeach()

foreach(_livecd_extra_registry_inf IN LISTS LIVECD_EXTRA_REGISTRY_INF)
    if(_livecd_extra_registry_inf STREQUAL "")
        continue()
    endif()
    get_filename_component(_livecd_extra_registry_inf "${_livecd_extra_registry_inf}" ABSOLUTE BASE_DIR "${REACTOS_BINARY_DIR}")
    if(NOT EXISTS "${_livecd_extra_registry_inf}")
        message(FATAL_ERROR "LIVECD_EXTRA_REGISTRY_INF does not exist: ${_livecd_extra_registry_inf}")
    endif()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_livecd_extra_registry_inf}")
endforeach()

## BootCD
# Create the file list
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/bootcd.cmake.lst "${CMAKE_CURRENT_BINARY_DIR}/empty\n")

image_list_command(bootcd _bootcd_list_command)
image_list_command(preinstall _preinstall_list_command)
add_custom_target(preinstall_files)
set(_bootcd_wim_command)
set(_bootcd_wim_depends)
if(BOOTLOADER_UEFI AND BOOTLOADER_WIM_RAMDISK)
    set(_bootcd_wim_command
        COMMAND ${_preinstall_list_command}
        COMMAND ${CMAKE_COMMAND}
            -DLIST=${CMAKE_CURRENT_BINARY_DIR}/bootcd.effective.lst
            "-DKEEP=^/?(loader/|efi/|boot/|bootmgr=|${BOOTLOADER_PCAT_IMAGE}=|setup[.]exe=)"
            -DWIM=${CMAKE_CURRENT_BINARY_DIR}/bootcd.wim
            -DSTAGE=${CMAKE_CURRENT_BINARY_DIR}/bootcd.stage
            -DINSTALL_LIST=${CMAKE_CURRENT_BINARY_DIR}/preinstall.effective.lst
            -DINSTALL_STAGE=${CMAKE_CURRENT_BINARY_DIR}/bootcd.install.stage
            -DWIMAGE=$<TARGET_FILE:native-wimage>
            -P ${REACTOS_SOURCE_DIR}/image/bcd/medialist.cmake)
    set(_bootcd_wim_depends native-wimage)
endif()
add_custom_target(liberntiso ALL
    COMMAND ${_bootcd_list_command}
    ${_bootcd_wim_command}
    COMMAND native-mkisofs -quiet -o ${REACTOS_BINARY_DIR}/LiberNT.iso
        ${ISO_COMMON_OPTIONS} ${ISO_BOOT_OPTIONS} ${ISO_BOOT_FILES_OPTIONS} ${ISO_LAYOUT_OPTIONS}
        -path-list ${CMAKE_CURRENT_BINARY_DIR}/bootcd.effective.lst
    ${BOOTCD_HYBRID_COMMAND}
    DEPENDS ${BOOTCD_HYBRID_DEPENDS} native-mkisofs ${_bootcd_wim_depends} ${_livecd_overlay_deps}
    VERBATIM)
string(ASCII 27 _escape)
add_custom_target(bootcd
    COMMAND ${CMAKE_COMMAND} -E echo "${_escape}[33mWarning bootcd is deprecated as ninja liberntiso now builds LiberNT.iso${_escape}[0m"
    VERBATIM)
add_dependencies(liberntiso native-syscatalog)
add_dependencies(bootcd liberntiso)
if(_bootcd_wim_command)
    add_dependencies(liberntiso preinstall_files)
endif()


## LiberNTImg
# Create the file list
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/preinstall.cmake.lst "")
# The NTFS image importer requires every entry to map an image path to a host path.

set(_preinstall_boot_partition_file ${CMAKE_CURRENT_BINARY_DIR}/partition.boot.fat)
set(_preinstall_system_partition_file ${CMAKE_CURRENT_BINARY_DIR}/partition.ntfs)
set(_preinstall_vhd_partition_file ${CMAKE_CURRENT_BINARY_DIR}/partition.vhd.ntfs)
set(_preinstall_image_file ${REACTOS_BINARY_DIR}/LiberNT.img)
set(_preinstall_vhd_file ${REACTOS_BINARY_DIR}/LiberNT.vhd)
set(_preinstall_vhdx_file ${REACTOS_BINARY_DIR}/LiberNT.vhdx)
# Keep ROSBOOT as an active MBR ESP. UEFI discovers it by type, while the BIOS
# MBR follows the active flag and loads its FAT32 boot sector. The Raspberry Pi
# 1-3 boot ROM only scans for FAT MBR ids and skips 0xEF, so the Raspberry Pi
# images mark the same volume as FAT32 LBA instead; UEFI mounts it by content.
if(RPI_SUPPORT OR ARCH STREQUAL "arm" OR BOOTLOADER_OFW)
    set(_preinstall_boot_partition_type 0c)
else()
    set(_preinstall_boot_partition_type ef)
endif()

# Create TEMP dir
file(APPEND ${CMAKE_CURRENT_BINARY_DIR}/preinstall.cmake.lst "reactos/TEMP=${CMAKE_CURRENT_BINARY_DIR}/empty\n")
file(APPEND ${CMAKE_CURRENT_BINARY_DIR}/preinstall.cmake.lst "reactos/SystemTemp=${CMAKE_CURRENT_BINARY_DIR}/empty\n")
add_system_dirs(${CMAKE_CURRENT_BINARY_DIR}/preinstall.cmake.lst)
file(APPEND ${CMAKE_CURRENT_BINARY_DIR}/preinstall.cmake.lst "reactos/system32/Tasks=${CMAKE_CURRENT_BINARY_DIR}/empty\n")

# Create installed-system directories that second-stage setup normally creates.
file(APPEND ${CMAKE_CURRENT_BINARY_DIR}/preinstall.cmake.lst "Program Files=${CMAKE_CURRENT_BINARY_DIR}/empty\n")
file(APPEND ${CMAKE_CURRENT_BINARY_DIR}/preinstall.cmake.lst "Program Files/Common Files=${CMAKE_CURRENT_BINARY_DIR}/empty\n")

# Create user profile directories
add_allusers_profile_dirs(${CMAKE_CURRENT_BINARY_DIR}/preinstall.cmake.lst "Users")
add_user_profile_dirs(${CMAKE_CURRENT_BINARY_DIR}/preinstall.cmake.lst "Users" "Default")
# Mini setup does not run CopySystemProfile from a full installation.
add_user_profile_dirs(${CMAKE_CURRENT_BINARY_DIR}/preinstall.cmake.lst "reactos/system32/config" "systemprofile")
if(ENABLE_WOW64)
    add_user_profile_dirs(${CMAKE_CURRENT_BINARY_DIR}/preinstall.cmake.lst "reactos/SysWOW64/config" "systemprofile")
endif()

# Optional build-local payload for preinstalled disk images. Each non-comment
# line uses the same "image/path=host/path" format as preinstall.cmake.lst.
# Keep external payloads outside the source tree while still making their
# contents and dependencies part of the generated image build graph.
set(PREINSTALL_EXTRA_FILE_LIST "" CACHE FILEPATH
    "Additional file manifest for preinstalled ReactOS disk images")
set(_preinstall_overlay_deps)
if(PREINSTALL_EXTRA_FILE_LIST)
    get_filename_component(_preinstall_extra_file_list
        "${PREINSTALL_EXTRA_FILE_LIST}" ABSOLUTE BASE_DIR "${REACTOS_BINARY_DIR}")
    if(NOT EXISTS "${_preinstall_extra_file_list}")
        message(FATAL_ERROR "PREINSTALL_EXTRA_FILE_LIST does not exist: ${_preinstall_extra_file_list}")
    endif()

    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        "${_preinstall_extra_file_list}")
    file(STRINGS "${_preinstall_extra_file_list}" _preinstall_extra_entries)
    get_filename_component(_preinstall_extra_base "${_preinstall_extra_file_list}" DIRECTORY)
    foreach(_preinstall_extra_entry IN LISTS _preinstall_extra_entries)
        if(_preinstall_extra_entry STREQUAL "" OR _preinstall_extra_entry MATCHES "^[ \t]*#")
            continue()
        endif()

        string(FIND "${_preinstall_extra_entry}" "=" _preinstall_extra_separator)
        if(_preinstall_extra_separator LESS 1)
            message(FATAL_ERROR "Invalid preinstall overlay entry: ${_preinstall_extra_entry}")
        endif()

        string(SUBSTRING "${_preinstall_extra_entry}" 0 ${_preinstall_extra_separator} _preinstall_extra_destination)
        math(EXPR _preinstall_extra_source_offset "${_preinstall_extra_separator} + 1")
        string(SUBSTRING "${_preinstall_extra_entry}" ${_preinstall_extra_source_offset} -1 _preinstall_extra_source)
        get_filename_component(_preinstall_extra_source "${_preinstall_extra_source}" ABSOLUTE BASE_DIR "${_preinstall_extra_base}")
        if(NOT EXISTS "${_preinstall_extra_source}")
            message(FATAL_ERROR "Preinstall overlay source does not exist: ${_preinstall_extra_source}")
        endif()

        set_property(GLOBAL APPEND PROPERTY PREINSTALL_OVERLAY_FILE_LIST
            "${_preinstall_extra_destination}=${_preinstall_extra_source}")
        list(APPEND _preinstall_overlay_deps "${_preinstall_extra_source}")
    endforeach()
    list(APPEND _preinstall_overlay_deps "${_preinstall_extra_file_list}")
endif()

# Disk image size configuration (in MiB). The 1.5-GiB default provides a
# 1471-MiB NTFS partition after the 1-MiB alignment gap and 64-MiB FAT boot
# partition.
# TODO: grow the NTFS system partition to the whole medium at first boot; a fixed image size only defers running out of space
set(PREINSTALL_IMAGE_SIZE_MB 1536 CACHE STRING "Disk image size in MB, including the alignment gap, boot partition, and system partition")
set(_rosprofiler_package_pdbs_default OFF)
if(MSVC AND (CMAKE_BUILD_TYPE MATCHES "^[Dd]ebug$" OR
             CMAKE_CONFIGURATION_TYPES))
    set(_rosprofiler_package_pdbs_default ON)
endif()
option(ROSPROFILER_PACKAGE_IMAGE_PDBS
       "Package budgeted PDBs in Debug preinstalled images"
       ${_rosprofiler_package_pdbs_default})
set(ROSPROFILER_IMAGE_PDB_BUDGET_MB 160 CACHE STRING
    "Maximum PDB payload in the preinstalled image")
set(ROSPROFILER_IMAGE_FREE_RESERVE_MB 32 CACHE STRING
    "Free-space reserve kept after adding profiler PDBs")
set(ROSPROFILER_IMAGE_FS_OVERHEAD_MB 4 CACHE STRING
    "Conservative filesystem and directory overhead reserved for profiler symbols")
set(_rosprofiler_image_symbol_dir
    ${CMAKE_CURRENT_BINARY_DIR}/rosprofiler-image-symbols)
if(MSVC)
    set(_rosprofiler_pdb_dir ${REACTOS_BINARY_DIR}/msvc_pdb)
else()
    set(_rosprofiler_pdb_dir ${REACTOS_BINARY_DIR}/symbols)
endif()
file(APPEND ${CMAKE_CURRENT_BINARY_DIR}/preinstall.cmake.lst
     "reactos/symbols=${_rosprofiler_image_symbol_dir}\n")
# Keep a small FAT volume for BIOS/UEFI boot files and use NTFS for ReactOS.
# Both partitions start on 1-MB boundaries.
set(_preinstall_boot_partition_size_mb 64)
set(_preinstall_boot_partition_start_mb 1)
if(SPACEMIT_K1_SUPPORT)
    set(_preinstall_boot_partition_start_mb ${SPACEMIT_K1_BOOT_PARTITION_START_MB})
endif()
math(EXPR _preinstall_boot_partition_start "${_preinstall_boot_partition_start_mb} * 2048")
math(EXPR _preinstall_boot_partition_sectors "${_preinstall_boot_partition_size_mb} * 2048")
math(EXPR _preinstall_system_partition_start "(${_preinstall_boot_partition_start_mb} + ${_preinstall_boot_partition_size_mb}) * 2048")
# Keep the boot-tested 4-KB NTFS allocation unit instead of the formatter's
# automatic 1-KB choice for a volume of this size.
set(_preinstall_ntfs_sectors_per_cluster 8)
math(EXPR _preinstall_system_partition_size_mb "${PREINSTALL_IMAGE_SIZE_MB} - ${_preinstall_boot_partition_start_mb} - ${_preinstall_boot_partition_size_mb}")
if(_preinstall_system_partition_size_mb LESS 1)
    message(FATAL_ERROR "PREINSTALL_IMAGE_SIZE_MB must leave room for the ${_preinstall_boot_partition_start_mb}-MB area before the boot partition, the ${_preinstall_boot_partition_size_mb}-MB boot partition, and the NTFS system partition")
endif()
math(EXPR _preinstall_system_partition_sectors "${_preinstall_system_partition_size_mb} * 2048")
set(_preinstall_vhd_size_mb 81920)
math(EXPR _preinstall_vhd_partition_sectors "(${_preinstall_vhd_size_mb} - ${_preinstall_boot_partition_start_mb} - ${_preinstall_boot_partition_size_mb}) * 2048")

# BIOS boot-sector binaries are available on x86/x64. UEFI platforms also put
# their removable-media loader in the FAT boot partition.
set(_preinstall_boot_partition_options)
set(_preinstall_boot_partition_fs fat)
set(_preinstall_boot_partition_files)
set(_preinstall_rpi_firmware)
set(_preinstall_rpi_overlays)
if(NOT SPACEMIT_K1_SUPPORT AND NOT STARFIVE_JH7110_SUPPORT AND NOT BOOTLOADER_OFW)
    file(GLOB _preinstall_rpi_firmware ${REACTOS_SOURCE_DIR}/media/boot/rpi/*)
    file(GLOB _preinstall_rpi_overlays ${REACTOS_SOURCE_DIR}/media/boot/rpi/overlays/*)
endif()
# The 32-bit Raspberry Pi 3 image boots through U-Boot instead of the 64-bit UEFI.
if(_preinstall_rpi_firmware AND ARCH STREQUAL "arm" AND RPI3_SUPPORT)
    set(_rpi_arm_dir ${REACTOS_SOURCE_DIR}/media/boot/rpi-arm)
    file(READ ${REACTOS_SOURCE_DIR}/media/boot/rpi/config.txt _rpi_config)
    file(READ ${_rpi_arm_dir}/config-arm.txt _rpi_config_arm)
    string(REGEX REPLACE "(\\[pi3\\]\n[^\\[]*)armstub=RPI3_EFI\\.fd\n" "\\1" _rpi_config_32 "${_rpi_config}")
    if(_rpi_config_32 STREQUAL _rpi_config)
        message(FATAL_ERROR "media/boot/rpi/config.txt: no armstub line in the [pi3] section to drop for the 32-bit image")
    endif()
    file(WRITE ${CMAKE_BINARY_DIR}/rpi-arm/config.txt "${_rpi_config_32}${_rpi_config_arm}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        ${REACTOS_SOURCE_DIR}/media/boot/rpi/config.txt ${_rpi_arm_dir}/config-arm.txt)
    list(REMOVE_ITEM _preinstall_rpi_firmware ${REACTOS_SOURCE_DIR}/media/boot/rpi/config.txt)
    list(APPEND _preinstall_rpi_firmware ${CMAKE_BINARY_DIR}/rpi-arm/config.txt ${_rpi_arm_dir}/uboot-rpi3-32.bin)
endif()
foreach(_rpi_firmware_file ${_preinstall_rpi_firmware})
    if(NOT IS_DIRECTORY ${_rpi_firmware_file})
        get_filename_component(_rpi_firmware_name ${_rpi_firmware_file} NAME)
        list(APPEND _preinstall_boot_partition_files
            -add ${_rpi_firmware_file} ${_rpi_firmware_name})
    endif()
endforeach()
# config.txt dtoverlay= lines resolve against overlays/ on the boot volume.
if(_preinstall_rpi_overlays)
    list(APPEND _preinstall_boot_partition_files -mkdir overlays)
    foreach(_rpi_overlay_file ${_preinstall_rpi_overlays})
        if(NOT IS_DIRECTORY ${_rpi_overlay_file})
            get_filename_component(_rpi_overlay_name ${_rpi_overlay_file} NAME)
            list(APPEND _preinstall_boot_partition_files
                -add ${_rpi_overlay_file} overlays/${_rpi_overlay_name})
        endif()
    endforeach()
endif()
set(_preinstall_partition_deps native-fatten native-ntfsimg
    ${REACTOS_SOURCE_DIR}/image/data/filesecurity.txt ${REACTOS_SOURCE_DIR}/image/data/componentfiles.txt
    ${_preinstall_overlay_deps} ${ARM64_BOOT_FILE_DEPS})
set(_liberntimg_mbr_args)
set(_liberntimg_deps native-mkdiskimg)
set(_liberntimg_leading_args)
set(_liberntimg_boot_partition_args)
set(_liberntimg_system_partition_args)
if(SPACEMIT_K1_SUPPORT)
    list(APPEND _liberntimg_mbr_args -gpt -mbr ${SPACEMIT_K1_BOOTINFO})
    list(APPEND _liberntimg_leading_args
        -data ${SPACEMIT_K1_OPENSBI}
        -start ${SPACEMIT_K1_OPENSBI_START}
        -type da
        -size ${SPACEMIT_K1_OPENSBI_SECTORS}
        -name opensbi
        -data ${SPACEMIT_K1_UBOOT}
        -start ${SPACEMIT_K1_UBOOT_START}
        -type da
        -size ${SPACEMIT_K1_UBOOT_SECTORS}
        -name uboot
        -raw ${SPACEMIT_K1_FSBL}
        -at ${SPACEMIT_K1_FSBL_SECTOR}
        -raw ${SPACEMIT_K1_FSBL}
        -at ${SPACEMIT_K1_FSBL_BACKUP_SECTOR})
    set(_preinstall_boot_partition_fs fat32)
    list(APPEND _liberntimg_boot_partition_args -name bootfs)
    list(APPEND _liberntimg_system_partition_args -name ReactOS)
    list(APPEND _preinstall_boot_partition_files
        -add ${SPACEMIT_K1_UBOOT_ENV} env_k1-x.txt
        -add ${SPACEMIT_K1_BOOT_SCRIPT} boot.scr
        -mkdir dtb
        -add ${SPACEMIT_K1_RV2_DTB} dtb/x1_orangepi-rv2.dtb)
    list(APPEND _preinstall_partition_deps
        ${SPACEMIT_K1_UBOOT_ENV} ${SPACEMIT_K1_BOOT_SCRIPT} ${SPACEMIT_K1_RV2_DTB})
    list(APPEND _liberntimg_deps
        ${SPACEMIT_K1_BOOTINFO} ${SPACEMIT_K1_FSBL} ${SPACEMIT_K1_OPENSBI} ${SPACEMIT_K1_UBOOT})
endif()
if(STARFIVE_JH7110_SUPPORT)
    set(_preinstall_boot_partition_fs fat32)
    list(APPEND _preinstall_boot_partition_files
        -mkdir dtb
        -mkdir dtb/starfive
        -add ${STARFIVE_JH7110_DTB} dtb/starfive/jh7110-orangepi-rv.dtb
        -add ${STARFIVE_JH7110_UENV} vf2_uEnv.txt)
    list(APPEND _preinstall_partition_deps ${STARFIVE_JH7110_DTB} ${STARFIVE_JH7110_UENV})
endif()
macro(libernt_standard_disk_ids)
    string(UUID _standard_disk NAMESPACE 354fa6e5-5e45-49af-91bf-1fd2754e470a NAME "LiberNT standard disk" TYPE SHA1)
    libernt_standard_disk_signature(_standard_signature)
    string(UUID _standard_system NAMESPACE 354fa6e5-5e45-49af-91bf-1fd2754e470a NAME "LiberNT standard system partition" TYPE SHA1)
    if(";${_liberntimg_mbr_args};" MATCHES ";-gpt;")
        list(APPEND _liberntimg_mbr_args -diskid ${_standard_disk})
        list(APPEND _liberntimg_system_partition_args -id ${_standard_system})
        set_property(GLOBAL PROPERTY LIBERNT_STANDARD_GPT_DISK ${_standard_disk})
        set_property(GLOBAL PROPERTY LIBERNT_STANDARD_GPT_SYSTEM ${_standard_system})
    else()
        list(APPEND _liberntimg_mbr_args -signature ${_standard_signature})
    endif()
    set_property(GLOBAL PROPERTY LIBERNT_STANDARD_SIGNATURE ${_standard_signature})
    set_property(GLOBAL PROPERTY LIBERNT_STANDARD_SYSTEM_START ${_preinstall_system_partition_start})
    set_property(GLOBAL PROPERTY LIBERNT_STANDARD_OPTIONS "${BOOTLOADER_PREINSTALL_OPTIONS}")
endmacro()

if(BOOTLOADER_OFW)
    # The firmware boot partition is advertised as FAT32 LBA (0x0c).
    set(_preinstall_boot_partition_fs fat32)
    list(APPEND _preinstall_boot_partition_files
        -mkdir Boot
        -add ${REACTOS_BINARY_DIR}/bootloader/bootmgr.bin bootmgr.bin
        -add ${REACTOS_BINARY_DIR}/bootloader/image/standard/BCD Boot/BCD)
    list(APPEND _preinstall_partition_deps bootmgrppc bootloaderstandardbcd)
    libernt_standard_disk_ids()
    # TODO: boot the PowerPC boot CD; bootmgr reads no ISO 9660 and LiberNT.iso carries no BCD
endif()
if((ARCH STREQUAL "i386" OR ARCH STREQUAL "amd64") AND NOT MSVC)
    set(_preinstall_boot_partition_fs fat32)
    list(APPEND _preinstall_boot_partition_options -boot ${REACTOS_BINARY_DIR}/bootloader/fat32.bin)
    list(APPEND _preinstall_boot_partition_files
        -add ${REACTOS_BINARY_DIR}/bootloader/bootmgr bootmgr
        -mkdir Boot
        -add ${REACTOS_BINARY_DIR}/bootloader/image/standardpcat/BCD Boot/BCD)
    list(APPEND _preinstall_partition_deps bootmgrbios bootloaderstandardpcatbcd)
    list(APPEND _liberntimg_mbr_args -mbr ${REACTOS_BINARY_DIR}/bootloader/mbr.bin)
    list(APPEND _liberntimg_deps bootmgrbios)
endif()
if(DEFINED EFI_PLATFORM_ID)
    list(APPEND _preinstall_boot_partition_files
        -mkdir EFI
        -mkdir EFI/BOOT
        -add $<TARGET_FILE:${_uefi_loader}> EFI/BOOT/boot${EFI_PLATFORM_ID}.efi)
    list(APPEND _preinstall_partition_deps ${_uefi_loader})
    if(BOOTLOADER_UEFI)
        list(APPEND _preinstall_boot_partition_files
            -mkdir EFI/LiberNT
            -mkdir EFI/LiberNT/Boot
            -add $<TARGET_FILE:bootmgfw> EFI/LiberNT/Boot/bootmgfw.efi
            -add ${REACTOS_BINARY_DIR}/bootloader/image/standard/BCD EFI/LiberNT/Boot/BCD)
        list(APPEND _preinstall_partition_deps bootloaderstandardbcd)
        if((BOOTLOADER_HTTP_BOOT AND BOOTLOADER_HTTP_BOOT_URL) OR BOOTLOADER_HTTP_IMAGE_URL)
            list(APPEND _preinstall_boot_partition_files
                -add $<TARGET_FILE:winload> EFI/LiberNT/Boot/winload.efi)
            list(APPEND _preinstall_partition_deps winload)
        endif()
        libernt_standard_disk_ids()
    endif()
    set(_preinstall_uefi_driver_files ${_uefi_driver_files})
    if(DBG AND NOT _preinstall_uefi_driver_files)
        file(GLOB _preinstall_uefi_driver_files CONFIGURE_DEPENDS
            "${REACTOS_SOURCE_DIR}/media/boot/uefi_drivers/${ARCH}/*.efi")
    endif()
    if(_preinstall_uefi_driver_files)
        list(APPEND _preinstall_boot_partition_files -mkdir EFI/BOOT/drivers)
        foreach(_driver ${_preinstall_uefi_driver_files})
            get_filename_component(_driver_name "${_driver}" NAME)
            list(APPEND _preinstall_boot_partition_files -add "${_driver}" "EFI/BOOT/drivers/${_driver_name}")
        endforeach()
        list(APPEND _preinstall_partition_deps ${_preinstall_uefi_driver_files})
    endif()
endif()

# TODO: budget the profiler symbols of liberntvhd for its own partition; the fixed system partition leaves none once the payload outgrows it
set(_preinstall_list_file ${CMAKE_CURRENT_BINARY_DIR}/preinstall.effective.lst)
set(_preinstall_list_always ${CMAKE_CURRENT_BINARY_DIR}/preinstall.effective.always)
add_custom_command(
    OUTPUT ${_preinstall_list_always}
    BYPRODUCTS ${_preinstall_list_file} ${CMAKE_CURRENT_BINARY_DIR}/preinstall.files
        ${CMAKE_CURRENT_BINARY_DIR}/preinstall.sha1.cat ${CMAKE_CURRENT_BINARY_DIR}/preinstall.sha256.cat
        ${_rosprofiler_image_symbol_dir}/rosprofiler-symbols.txt
    COMMAND ${_preinstall_list_command}
    COMMAND ${CMAKE_COMMAND}
        -DOUTPUT_DIR=${_rosprofiler_image_symbol_dir}
        -DPREINSTALL_LIST=${_preinstall_list_file}
        -DIMAGE_SIZE_MB=${_preinstall_system_partition_size_mb}
        -DRESERVE_MB=${ROSPROFILER_IMAGE_FREE_RESERVE_MB}
        -DFS_OVERHEAD_MB=${ROSPROFILER_IMAGE_FS_OVERHEAD_MB}
        -DMAX_SYMBOL_MB=${ROSPROFILER_IMAGE_PDB_BUDGET_MB}
        -DPDB_DIR=${_rosprofiler_pdb_dir}
        -DPACKAGE_PDBS=${ROSPROFILER_PACKAGE_IMAGE_PDBS}
        -P ${REACTOS_SOURCE_DIR}/sdk/cmake/pack_rosprofiler_symbols.cmake
    VERBATIM)
set_source_files_properties(${_preinstall_list_always} PROPERTIES SYMBOLIC TRUE)
add_custom_target(preinstall_list DEPENDS ${_preinstall_list_always})
add_dependencies(preinstall_list preinstall_files native-syscatalog)

# Commands that build a disk image from the payload list read the payload files
# it names; this depfile makes them depend on every one of those files.
function(preinstall_payload_depfile _output _depfile _var)
    file(RELATIVE_PATH _target ${REACTOS_BINARY_DIR} ${_output})
    set(${_var}
        COMMAND ${CMAKE_COMMAND} -DMODE=depfile
            -DOPTIONAL=${_preinstall_list_file}
            -DTARGET=${_target}
            -DBINARY_DIR=${REACTOS_BINARY_DIR}
            -DOUTPUT=${_depfile}
            -P ${REACTOS_SOURCE_DIR}/sdk/cmake/optional_files.cmake
        PARENT_SCOPE)
endfunction()

# A virtual machine that boots an image in place changes it; rebuild an image
# that no longer matches the state recorded when it was built.
function(preinstall_image_freshness _name _images _fresh_var _record_var)
    string(REPLACE ";" "|" _image_arg "${_images}")
    set(_record ${CMAKE_CURRENT_BINARY_DIR}/${_name}.built)
    set(_fresh ${CMAKE_CURRENT_BINARY_DIR}/${_name}.fresh)
    set(_always ${CMAKE_CURRENT_BINARY_DIR}/${_name}.fresh.always)
    add_custom_command(
        OUTPUT ${_always}
        BYPRODUCTS ${_fresh}
        COMMAND ${CMAKE_COMMAND} -DMODE=fresh
            -DIMAGES=${_image_arg}
            -DRECORD=${_record}
            -DOUTPUT=${_fresh}
            -P ${REACTOS_SOURCE_DIR}/sdk/cmake/optional_files.cmake
        VERBATIM)
    set_source_files_properties(${_always} PROPERTIES SYMBOLIC TRUE)
    set(${_fresh_var} ${_fresh} PARENT_SCOPE)
    set(${_fresh_var}_check ${_always} PARENT_SCOPE)
    set(${_record_var}
        COMMAND ${CMAKE_COMMAND} -DMODE=record
            -DIMAGES=${_image_arg}
            -DRECORD=${_record}
            -P ${REACTOS_SOURCE_DIR}/sdk/cmake/optional_files.cmake
        PARENT_SCOPE)
endfunction()

set(_preinstall_boot_partition_inputs)
set(_preinstall_boot_partition_source OFF)
foreach(_argument IN LISTS _preinstall_boot_partition_options _preinstall_boot_partition_files)
    if(_preinstall_boot_partition_source)
        list(APPEND _preinstall_boot_partition_inputs "${_argument}")
        set(_preinstall_boot_partition_source OFF)
    elseif(_argument STREQUAL "-add" OR _argument STREQUAL "-boot")
        set(_preinstall_boot_partition_source ON)
    endif()
endforeach()

set(_liberntimg_inputs)
set(_liberntimg_source OFF)
foreach(_argument IN LISTS _liberntimg_mbr_args _liberntimg_leading_args)
    if(_liberntimg_source)
        list(APPEND _liberntimg_inputs "${_argument}")
        set(_liberntimg_source OFF)
    elseif(_argument STREQUAL "-mbr" OR _argument STREQUAL "-data" OR _argument STREQUAL "-raw")
        set(_liberntimg_source ON)
    endif()
endforeach()

# TODO: budget the profiler symbols of liberntvhd for its own partition; the fixed system partition leaves none once the payload outgrows it
add_custom_command(
    OUTPUT ${_preinstall_boot_partition_file}
    COMMAND ${CMAKE_COMMAND} -E rm -f ${_preinstall_boot_partition_file}
    COMMAND native-fatten ${_preinstall_boot_partition_file}
        -format ${_preinstall_boot_partition_sectors} ${_preinstall_boot_partition_fs} LIBERNTBOOT
        ${_preinstall_boot_partition_options}
        ${_preinstall_boot_partition_files}
    DEPENDS ${_preinstall_partition_deps} ${_preinstall_boot_partition_inputs}
    VERBATIM)
add_custom_target(preinstall_boot_partition DEPENDS ${_preinstall_boot_partition_file})
add_dependencies(preinstall_boot_partition preinstall_files preinstall_list)

preinstall_payload_depfile(${_preinstall_system_partition_file}
    ${CMAKE_CURRENT_BINARY_DIR}/partition.ntfs.d _preinstall_partition_depfile_command)
add_custom_command(
    OUTPUT ${_preinstall_system_partition_file}
    COMMAND ${CMAKE_COMMAND} -E rm -f ${_preinstall_system_partition_file}
    ${_preinstall_partition_depfile_command}
    COMMAND native-ntfsimg
        --format
        ${_preinstall_system_partition_file}
        ${_preinstall_system_partition_sectors}
        ${_preinstall_system_partition_start}
        ${_preinstall_ntfs_sectors_per_cluster}
        LiberNT
    COMMAND native-ntfsimg
        --short-names
        --addfiles
        ${_preinstall_system_partition_file}
        ${_preinstall_list_file}
    COMMAND native-ntfsimg
        --apply-security
        ${_preinstall_system_partition_file}
        ${REACTOS_SOURCE_DIR}/image/data/filesecurity.txt
    DEPENDS native-ntfsimg ${_preinstall_list_file} ${REACTOS_SOURCE_DIR}/image/data/filesecurity.txt
    DEPFILE ${CMAKE_CURRENT_BINARY_DIR}/partition.ntfs.d
    VERBATIM)
add_custom_target(preinstall_partition DEPENDS ${_preinstall_system_partition_file})
add_dependencies(preinstall_partition preinstall_boot_partition)

preinstall_image_freshness(liberntimg "${_preinstall_image_file}" _liberntimg_fresh _liberntimg_record_command)
add_custom_command(
    OUTPUT ${_preinstall_image_file}
    COMMAND ${CMAKE_COMMAND} -E rm -f ${_preinstall_image_file}
    COMMAND native-mkdiskimg
        -o ${_preinstall_image_file}
        ${_liberntimg_mbr_args}
        ${_liberntimg_leading_args}
        -partition ${_preinstall_boot_partition_file}
        -start ${_preinstall_boot_partition_start}
        -type ${_preinstall_boot_partition_type}
        ${_liberntimg_boot_partition_args}
        -partition ${_preinstall_system_partition_file}
        -start ${_preinstall_system_partition_start}
        -type 07
        ${_liberntimg_system_partition_args}
    ${_liberntimg_record_command}
    DEPENDS ${_liberntimg_deps} ${_liberntimg_inputs} ${_liberntimg_fresh}
        ${_preinstall_boot_partition_file} ${_preinstall_system_partition_file}
    VERBATIM)
add_custom_target(liberntimg DEPENDS ${_preinstall_image_file} ${_liberntimg_fresh_check})
add_dependencies(liberntimg preinstall_partition)

set(LIBERNT_RAM_IMAGE_FREE_MB 512 CACHE STRING
    "Free space in MB added to the payload of the RAM disk image system partition (liberntramimg)")
set(_preinstall_ram_image_file ${REACTOS_BINARY_DIR}/LiberNT-ram.img)
set(_preinstall_ram_partition_file ${CMAKE_CURRENT_BINARY_DIR}/partition.ram.ntfs)
if(TARGET native-ntfsimg)
    set(_preinstall_ram_ntfsimg $<TARGET_FILE:native-ntfsimg>)
else()
    set(_preinstall_ram_ntfsimg native-ntfsimg)
endif()
string(UUID _ram_disk NAMESPACE 354fa6e5-5e45-49af-91bf-1fd2754e470a NAME "LiberNT RAM disk image" TYPE SHA1)
string(SUBSTRING "${_ram_disk}" 0 8 _ram_signature)
add_custom_target(liberntramimg
    COMMAND ${CMAKE_COMMAND} -E rm -f ${_preinstall_ram_image_file} ${_preinstall_ram_partition_file}
    COMMAND ${CMAKE_COMMAND}
        -DNTFSIMG=${_preinstall_ram_ntfsimg}
        -DLIST=${CMAKE_CURRENT_BINARY_DIR}/preinstall.effective.lst
        -DPARTITION=${_preinstall_ram_partition_file}
        -DHIDDEN_SECTORS=${_preinstall_system_partition_start}
        -DSECTORS_PER_CLUSTER=${_preinstall_ntfs_sectors_per_cluster}
        -DFREE_MB=${LIBERNT_RAM_IMAGE_FREE_MB}
        -DLABEL=LiberNT
        -P ${REACTOS_SOURCE_DIR}/sdk/cmake/format_ram_partition.cmake
    COMMAND native-ntfsimg
        --short-names
        --addfiles
        ${_preinstall_ram_partition_file}
        ${CMAKE_CURRENT_BINARY_DIR}/preinstall.effective.lst
    COMMAND native-ntfsimg
        --apply-security
        ${_preinstall_ram_partition_file}
        ${REACTOS_SOURCE_DIR}/image/data/filesecurity.txt
    COMMAND native-mkdiskimg
        -o ${_preinstall_ram_image_file}
        -signature ${_ram_signature}
        -partition ${_preinstall_ram_partition_file}
        -start ${_preinstall_system_partition_start}
        -type 07
    COMMAND ${CMAKE_COMMAND} -E rm -f ${_preinstall_ram_partition_file}
    DEPENDS ${_liberntimg_deps} native-ntfsimg native-mkdiskimg
    VERBATIM)
add_dependencies(liberntramimg preinstall_boot_partition)

set(_ntfstest_image_file ${REACTOS_BINARY_DIR}/ntfstest.img)
set(_ntfstest_partition_file ${CMAKE_CURRENT_BINARY_DIR}/ntfstest.ntfs)
add_custom_command(
    OUTPUT ${_ntfstest_image_file}
    COMMAND ${CMAKE_COMMAND} -E rm -f ${_ntfstest_image_file} ${_ntfstest_partition_file}
    COMMAND native-ntfsimg --format ${_ntfstest_partition_file} 131072 2048 8 NTFSTEST
    COMMAND native-mkdiskimg -o ${_ntfstest_image_file} -partition ${_ntfstest_partition_file} -start 2048 -type 07
    COMMAND ${CMAKE_COMMAND} -E rm -f ${_ntfstest_partition_file}
    DEPENDS native-ntfsimg native-mkdiskimg
    VERBATIM)
add_custom_target(ntfstestimg DEPENDS ${_ntfstest_image_file})
add_dependencies(liberntimg ntfstestimg)

if(STARFIVE_JH7110_SUPPORT)
    set(_jh7110_boot_partition_file ${CMAKE_CURRENT_BINARY_DIR}/jh7110-bootfs.img)
    set(_jh7110_sd_image_file ${REACTOS_BINARY_DIR}/JH7110-SD.img)
    add_custom_target(jh7110sdimg
        COMMAND ${CMAKE_COMMAND} -E rm -f ${_jh7110_boot_partition_file} ${_jh7110_sd_image_file}
        COMMAND native-fatten ${_jh7110_boot_partition_file}
            -format ${STARFIVE_JH7110_BOOT_SECTORS} fat32 LIBERNTSD
            -add ${STARFIVE_JH7110_BOOT_SCRIPT} boot.scr
            -add ${STARFIVE_JH7110_BOOT_SCRIPT_SOURCE} boot.cmd
        COMMAND native-mkdiskimg
            -o ${_jh7110_sd_image_file}
            -gpt
            -data ${STARFIVE_JH7110_SPL}
            -start ${STARFIVE_JH7110_SPL_START}
            -size ${STARFIVE_JH7110_SPL_SECTORS}
            -name spl
            -guid ${STARFIVE_JH7110_SPL_GUID}
            -data ${STARFIVE_JH7110_UBOOT}
            -start ${STARFIVE_JH7110_UBOOT_START}
            -size ${STARFIVE_JH7110_UBOOT_SECTORS}
            -name uboot
            -guid ${STARFIVE_JH7110_UBOOT_GUID}
            -partition ${_jh7110_boot_partition_file}
            -start ${STARFIVE_JH7110_BOOT_START}
            -type 0c
            -name bootfs
            -bootable
        DEPENDS native-fatten native-mkdiskimg
            ${STARFIVE_JH7110_SPL} ${STARFIVE_JH7110_UBOOT}
            ${STARFIVE_JH7110_BOOT_SCRIPT} ${STARFIVE_JH7110_BOOT_SCRIPT_SOURCE}
        VERBATIM)
    add_dependencies(liberntimg jh7110sdimg)
endif()

if(NINTENDO_SWITCH_SUPPORT)
    set(_switch_media_dir ${REACTOS_BINARY_DIR}/bootloader/image/mediawim)
    set(_switch_partition_file ${CMAKE_CURRENT_BINARY_DIR}/switch-sd.fat)
    set(_switch_sd_image_file ${REACTOS_BINARY_DIR}/LiberNT-switch-sd.img)
    file(GLOB_RECURSE _switch_hekate_files CONFIGURE_DEPENDS
        RELATIVE ${NINTENDO_SWITCH_HEKATE_DIR} ${NINTENDO_SWITCH_HEKATE_DIR}/bootloader/*)
    set(_switch_hekate_args)
    set(_switch_hekate_dirs)
    set(_switch_hekate_inputs)
    foreach(_file ${_switch_hekate_files})
        get_filename_component(_dir ${_file} DIRECTORY)
        set(_parents)
        while(_dir AND NOT _dir STREQUAL "bootloader")
            list(PREPEND _parents ${_dir})
            get_filename_component(_dir ${_dir} DIRECTORY)
        endwhile()
        foreach(_dir ${_parents})
            if(NOT _dir IN_LIST _switch_hekate_dirs AND NOT _dir STREQUAL "bootloader/ini")
                list(APPEND _switch_hekate_dirs ${_dir})
                list(APPEND _switch_hekate_args -mkdir ${_dir})
            endif()
        endforeach()
        list(APPEND _switch_hekate_args -add ${NINTENDO_SWITCH_HEKATE_DIR}/${_file} ${_file})
        list(APPEND _switch_hekate_inputs ${NINTENDO_SWITCH_HEKATE_DIR}/${_file})
    endforeach()
    add_custom_target(switchsdimg
        COMMAND ${CMAKE_COMMAND} -E rm -f ${_switch_partition_file} ${_switch_sd_image_file}
        COMMAND native-fatten ${_switch_partition_file}
            -format ${NINTENDO_SWITCH_SD_SECTORS} fat32 LIBERNT
            -mkdir bootloader
            -mkdir bootloader/ini
            -mkdir switchroot
            -mkdir switchroot/libernt
            -mkdir EFI
            -mkdir EFI/BOOT
            -mkdir EFI/LiberNT
            -mkdir EFI/LiberNT/Boot
            ${_switch_hekate_args}
            -add ${NINTENDO_SWITCH_HEKATE_PAYLOAD} payload.bin
            -add ${NINTENDO_SWITCH_HEKATE_CONFIG} bootloader/hekate_ipl.ini
            -add ${NINTENDO_SWITCH_HEKATE_INI} bootloader/ini/libernt.ini
            -add ${NINTENDO_SWITCH_BL31} switchroot/libernt/bl31.bin
            -add ${NINTENDO_SWITCH_BL33} switchroot/libernt/bl33.bin
            -add ${NINTENDO_SWITCH_BOOT_SCRIPT} switchroot/libernt/boot.scr
            -add ${NINTENDO_SWITCH_BOOT_SCRIPT_SOURCE} switchroot/libernt/boot.cmd
            -add ${NINTENDO_SWITCH_README} switchroot/libernt/README.txt
            -add $<TARGET_FILE:bootmgfw> EFI/BOOT/BOOTAA64.EFI
            -add $<TARGET_FILE:winload> EFI/LiberNT/Boot/winload.efi
            -add ${_switch_media_dir}/BCD EFI/LiberNT/Boot/BCD
            -add ${_switch_media_dir}/boot.wim boot.wim
        COMMAND native-mkdiskimg
            -o ${_switch_sd_image_file}
            -partition ${_switch_partition_file}
            -start ${NINTENDO_SWITCH_SD_START}
            -type 0c
        COMMAND ${CMAKE_COMMAND} -E rm -f ${_switch_partition_file}
        DEPENDS native-fatten native-mkdiskimg
            ${NINTENDO_SWITCH_BL33} ${NINTENDO_SWITCH_BOOT_SCRIPT} ${NINTENDO_SWITCH_BOOT_SCRIPT_SOURCE}
            ${NINTENDO_SWITCH_HEKATE_INI} ${NINTENDO_SWITCH_README}
            ${NINTENDO_SWITCH_BL31} ${NINTENDO_SWITCH_HEKATE_CONFIG} ${_switch_hekate_inputs}
        VERBATIM)
    add_dependencies(switchsdimg bootloaderwimcd)
    add_dependencies(liberntimg switchsdimg)
endif()

set(_liberntvhd_layout_args
    ${_liberntimg_mbr_args}
    ${_liberntimg_leading_args}
    -partition ${_preinstall_boot_partition_file}
    -start ${_preinstall_boot_partition_start}
    -type ${_preinstall_boot_partition_type}
    ${_liberntimg_boot_partition_args}
    -partition ${_preinstall_vhd_partition_file}
    -start ${_preinstall_system_partition_start}
    -type 07
    ${_liberntimg_system_partition_args})
preinstall_payload_depfile(${_preinstall_vhd_file}
    ${CMAKE_CURRENT_BINARY_DIR}/liberntvhd.d _liberntvhd_depfile_command)
preinstall_image_freshness(liberntvhd "${_preinstall_vhd_file};${_preinstall_vhdx_file}" _liberntvhd_fresh _liberntvhd_record_command)
add_custom_command(
    OUTPUT ${_preinstall_vhd_file} ${_preinstall_vhdx_file}
    COMMAND ${CMAKE_COMMAND} -E rm -f ${_preinstall_vhd_file} ${_preinstall_vhdx_file} ${_preinstall_vhd_partition_file}
    ${_liberntvhd_depfile_command}
    COMMAND native-ntfsimg
        --format
        ${_preinstall_vhd_partition_file}
        ${_preinstall_vhd_partition_sectors}
        ${_preinstall_system_partition_start}
        ${_preinstall_ntfs_sectors_per_cluster}
        LiberNT
    COMMAND native-ntfsimg
        --short-names
        --addfiles
        ${_preinstall_vhd_partition_file}
        ${_preinstall_list_file}
    COMMAND native-ntfsimg
        --apply-security
        ${_preinstall_vhd_partition_file}
        ${REACTOS_SOURCE_DIR}/image/data/filesecurity.txt
    COMMAND native-mkdiskimg -o ${_preinstall_vhd_file} ${_liberntvhd_layout_args} -vhd
    COMMAND native-mkdiskimg -o ${_preinstall_vhdx_file} ${_liberntvhd_layout_args} -vhdx
    COMMAND ${CMAKE_COMMAND} -E rm -f ${_preinstall_vhd_partition_file}
    ${_liberntvhd_record_command}
    DEPENDS ${_liberntimg_deps} ${_liberntimg_inputs} ${_liberntvhd_fresh} native-ntfsimg
        ${_preinstall_boot_partition_file} ${_preinstall_list_file}
        ${REACTOS_SOURCE_DIR}/image/data/filesecurity.txt
    DEPFILE ${CMAKE_CURRENT_BINARY_DIR}/liberntvhd.d
    VERBATIM)
add_custom_target(liberntvhd DEPENDS ${_preinstall_vhd_file} ${_preinstall_vhdx_file} ${_liberntvhd_fresh_check})
add_dependencies(liberntvhd preinstall_boot_partition)


if(DEFINED EFI_PLATFORM_ID)
    # For devices such as USB drives, add also the EFI boot image into efi/boot.
    add_cd_file(TARGET efisys FILE ${CMAKE_CURRENT_BINARY_DIR}/efisys.bin DESTINATION loader NO_CAB FOR bootcd livecd)
    add_cd_file(TARGET ${_uefi_loader} DESTINATION efi/boot NO_CAB NAME_ON_CD boot${EFI_PLATFORM_ID}.efi FOR bootcd livecd)
    if(BOOTLOADER_UEFI)
        # Setup started on Windows boots this medium from a copy on disk with the same boot entry.
        add_cd_file(TARGET bootloader${_uefi_media_store}bcd
                    FILE ${REACTOS_BINARY_DIR}/bootloader/image/${_uefi_media_store}/BCD
                    DESTINATION loader NO_CAB NAME_ON_CD media.bcd FOR bootcd)
        # A USB drive holding a file copy of this medium starts efi/boot with no access to efisys.bin.
        add_cd_file(TARGET bootloader${_uefi_media_store}bcd
                    FILE ${REACTOS_BINARY_DIR}/bootloader/image/${_uefi_media_store}/BCD
                    DESTINATION efi/LiberNT/Boot NO_CAB NAME_ON_CD BCD FOR bootcd)
        add_cd_file(TARGET winload DESTINATION efi/LiberNT/Boot NO_CAB NAME_ON_CD winload.efi FOR bootcd)
    endif()
    if(BOOTLOADER_UEFI AND (ARCH STREQUAL "i386" OR ARCH STREQUAL "amd64") AND NOT MSVC)
        add_cd_file(TARGET bootmgrbios FILE ${REACTOS_BINARY_DIR}/bootloader/bootmgr_media DESTINATION root NO_CAB NAME_ON_CD bootmgr FOR bootcd)
        add_cd_file(TARGET bootmgrbios FILE ${REACTOS_BINARY_DIR}/bootloader/bootmgr DESTINATION root NO_CAB NAME_ON_CD ${BOOTLOADER_PCAT_IMAGE} FOR bootcd)
        add_cd_file(TARGET bootmgrbios FILE ${REACTOS_BINARY_DIR}/bootloader/etfsboot.com DESTINATION boot NO_CAB FOR bootcd)
        add_cd_file(TARGET bootloader${_uefi_media_store}pcatbcd
                    FILE ${REACTOS_BINARY_DIR}/bootloader/image/${_uefi_media_store}/pcat/BCD
                    DESTINATION boot NO_CAB NAME_ON_CD bcd FOR bootcd)
        add_cd_file(TARGET winloadpcat DESTINATION boot NO_CAB FOR bootcd)
    endif()
    if(_uefi_driver_files)
        foreach(_driver ${_uefi_driver_files})
            get_filename_component(_driver_name "${_driver}" NAME)
            add_cd_file(FILE "${_driver}" DESTINATION efi/boot/drivers NO_CAB NAME_ON_CD "${_driver_name}" FOR bootcd livecd)
        endforeach()
    endif()
endif()
