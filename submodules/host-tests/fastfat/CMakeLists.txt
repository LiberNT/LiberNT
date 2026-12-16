# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build FastFAT regression tests against the driver sources
# COPYRIGHT:   Copyright 2026 LiberNT contributors

find_package(Python3 COMPONENTS Interpreter REQUIRED)
add_test(NAME fastfat.vfatfs_shutdown_dismount COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/vfatfs-shutdown-dismount-test.py
    --root ${REACTOS_HOST_SOURCE_ROOT} --cc ${CMAKE_C_COMPILER})
set(driver ${REACTOS_HOST_SOURCE_ROOT}/drivers/filesystems/fastfat)
set(geometry_sources ${driver}/fat.h ${driver}/allocsup.c ${driver}/read.c ${driver}/write.c)
set(relocate_sources ${driver}/dirsup.c)

foreach(suite IN ITEMS geometry relocate)
    set(include_dir ${CMAKE_CURRENT_BINARY_DIR}/${suite})
    set(header ${include_dir}/driver.inc)
    add_custom_command(
        OUTPUT ${header}
        COMMAND ${CMAKE_COMMAND} -E make_directory ${include_dir}
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/test_fastfat.py
                ${driver} ${suite} ${header}
        DEPENDS test_fastfat.py ${${suite}_sources}
        VERBATIM)
    add_executable(fastfat_${suite} ${suite}.c ${header})
    target_include_directories(fastfat_${suite} PRIVATE ${include_dir})
    target_compile_features(fastfat_${suite} PRIVATE c_std_11)
    add_test(NAME fastfat.${suite} COMMAND fastfat_${suite})
endforeach()
