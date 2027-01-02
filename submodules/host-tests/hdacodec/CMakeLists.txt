# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build of the HD Audio codec layer test
# COPYRIGHT:   Copyright 2026 LiberNT

cmake_minimum_required(VERSION 3.16)
project(hdacodec_host_tests C)
enable_testing()

if(NOT DEFINED LIBERNT_HOST_SOURCE_ROOT)
    get_filename_component(LIBERNT_HOST_SOURCE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
endif()
set(HDAUDIO_DIR "${LIBERNT_HOST_SOURCE_ROOT}/drivers/wdm/audio/drivers/hdaudio")

set_source_files_properties("${HDAUDIO_DIR}/hdacodec.c" PROPERTIES
    INCLUDE_DIRECTORIES "${HDAUDIO_DIR}/compat;${HDAUDIO_DIR}/freebsd;${HDAUDIO_DIR}/freebsd/dev/sound/pci/hda"
    COMPILE_OPTIONS "-Wno-unused-function;-Wno-unused-variable;-Wno-unused-but-set-variable;-Wno-sign-compare;-Wno-format")
foreach(Test hdacodec hdacodec_display)
    add_executable(${Test} t_${Test}.c "${HDAUDIO_DIR}/hdacodec.c")
    target_include_directories(${Test} PRIVATE "${HDAUDIO_DIR}")
    target_compile_options(${Test} PRIVATE -std=gnu11 -Wall -Werror -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer)
    target_link_options(${Test} PRIVATE -fsanitize=address,undefined)
    add_test(NAME ${Test} COMMAND ${Test})
    set_tests_properties(${Test} PROPERTIES TIMEOUT 20)
endforeach()

add_executable(hdafbsd_bits t_hdafbsd_bits.c)
target_include_directories(hdafbsd_bits PRIVATE "${HDAUDIO_DIR}")
target_compile_options(hdafbsd_bits PRIVATE -std=gnu11 -Wall -Werror -Wno-unused-function)
add_test(NAME hdafbsd_bits COMMAND hdafbsd_bits)
