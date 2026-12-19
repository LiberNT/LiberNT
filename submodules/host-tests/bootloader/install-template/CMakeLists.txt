# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Configure the boot configuration data alone, for the install template check
# COPYRIGHT:   Copyright 2026 LiberNT

cmake_minimum_required(VERSION 3.16)
project(install_template NONE)
set(REACTOS_BINARY_DIR "${CMAKE_BINARY_DIR}")
function(add_cd_file)
endfunction()
foreach(Target bootmgfw winload native-wimage)
    add_executable(${Target} IMPORTED GLOBAL)
    set_property(TARGET ${Target} PROPERTY IMPORTED_LOCATION "${CMAKE_COMMAND}")
endforeach()
add_custom_target(livecd_files)
add_custom_target(livecd_hives)
add_subdirectory("${REACTOS_SOURCE_DIR}/image/bcd" bcd)
