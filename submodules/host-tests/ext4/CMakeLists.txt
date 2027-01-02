# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     ext4 driver core on real mkfs.ext4 images, checked by e2fsck: file operations, growing and shrinking
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

set(LWEXT4_DIR ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/3rdparty/lwext4)
set(EXT4_CORE_DIR ${LIBERNT_HOST_SOURCE_ROOT}/drivers/filesystems/ext4/core)

file(GLOB LWEXT4_SOURCE ${LWEXT4_DIR}/src/*.c)
list(REMOVE_ITEM LWEXT4_SOURCE ${LWEXT4_DIR}/src/ext4.c ${LWEXT4_DIR}/src/ext4_mbr.c)

add_executable(ext4_core t_e4core.c ${EXT4_CORE_DIR}/e4core.c ${EXT4_CORE_DIR}/e4resize.c ${EXT4_CORE_DIR}/e4stage.c ${LWEXT4_SOURCE})
target_include_directories(ext4_core PRIVATE ${LWEXT4_DIR}/include ${EXT4_CORE_DIR})
target_compile_definitions(ext4_core PRIVATE
    CONFIG_USE_DEFAULT_CFG=1 CONFIG_HAVE_PORT_DEBUG=1 CONFIG_HAVE_OWN_ERRNO=1 CONFIG_UNALIGNED_ACCESS=1)
target_compile_options(ext4_core PRIVATE -w)

# One run per on-disk layout the driver mounts; each needs mkfs.ext4 and e2fsck on the host and is skipped without them
foreach(LAYOUT default nojournal nocsum ext3 ext2 bs1k groups staged)
    add_test(NAME ext4.core.${LAYOUT}
             COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/stress.sh $<TARGET_FILE:ext4_core> ${LAYOUT})
    set_tests_properties(ext4.core.${LAYOUT} PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 600)
endforeach()

# A power cut at many points of the same run: recovery must leave a volume e2fsck accepts
foreach(LAYOUT default bs1k smalljournal)
    add_test(NAME ext4.powercut.${LAYOUT}
             COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/powercut.sh $<TARGET_FILE:ext4_core> ${LAYOUT})
    set_tests_properties(ext4.powercut.${LAYOUT} PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 900)
endforeach()

add_test(NAME ext4.powercut.nocut
         COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/powercut-nocut.sh ${CMAKE_CURRENT_SOURCE_DIR}/powercut.sh)
set_tests_properties(ext4.powercut.nocut PROPERTIES SKIP_RETURN_CODE 77)
add_test(NAME ext4.powercut.stressfail
         COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/powercut-stressfail.sh ${CMAKE_CURRENT_SOURCE_DIR}/powercut.sh
                 ${CMAKE_CURRENT_SOURCE_DIR}/powercut-standin.sh)
set_tests_properties(ext4.powercut.stressfail PROPERTIES SKIP_RETURN_CODE 77)

host_c_test(NAME ext4.close_lock SOURCE t_close_lock.c COMPONENT ext4)
host_c_test(NAME ext4.readonly_delete SOURCE t_readonly_delete.c COMPONENT ext4)
host_c_test(NAME ext4.rename_delete SOURCE t_rename_delete.c COMPONENT ext4)

# The trusted.libernt.dosattrib round-trip on a real image: files and directories, remount persistence, the explicit all-clear
add_executable(ext4_dosattrib t_dosattrib.c ${EXT4_CORE_DIR}/e4core.c ${EXT4_CORE_DIR}/e4resize.c ${EXT4_CORE_DIR}/e4stage.c ${LWEXT4_SOURCE})
target_include_directories(ext4_dosattrib PRIVATE ${LWEXT4_DIR}/include ${EXT4_CORE_DIR})
target_compile_definitions(ext4_dosattrib PRIVATE
    CONFIG_USE_DEFAULT_CFG=1 CONFIG_HAVE_PORT_DEBUG=1 CONFIG_HAVE_OWN_ERRNO=1 CONFIG_UNALIGNED_ACCESS=1)
target_compile_options(ext4_dosattrib PRIVATE -w)
add_test(NAME ext4.dosattrib COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/dosattrib.sh $<TARGET_FILE:ext4_dosattrib>)
set_tests_properties(ext4.dosattrib PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)

host_c_test(NAME ext4.verify_flag SOURCE t_verify_flag.c COMPONENT ext4)

# The driver's own read and write path over the core, on volumes whose free blocks hold old data
host_c_test(NAME ext4.cut_grow SOURCE t_cut_grow.c COMPONENT ext4 TIMEOUT 300
    SOURCES ${EXT4_CORE_DIR}/e4core.c ${EXT4_CORE_DIR}/e4resize.c ${EXT4_CORE_DIR}/e4stage.c ${LWEXT4_SOURCE}
    OPTIONS -w)
if(TARGET ext4_cut_grow)
    set_tests_properties(ext4.cut_grow PROPERTIES SKIP_RETURN_CODE 77)
endif()

# The undo of a write on a full volume, while the cache manager writes the pages of the file
host_c_test(NAME ext4.full_volume SOURCE t_full_volume.c COMPONENT ext4 TIMEOUT 300
    SOURCES ${EXT4_CORE_DIR}/e4core.c ${EXT4_CORE_DIR}/e4resize.c ${EXT4_CORE_DIR}/e4stage.c ${LWEXT4_SOURCE}
    OPTIONS -w
    LIBS -Wl,--wrap=ExAcquireResourceExclusiveLite)
if(TARGET ext4_full_volume)
    set_tests_properties(ext4.full_volume PROPERTIES SKIP_RETURN_CODE 77)
endif()
