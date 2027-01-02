# PROJECT:     PreCall
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the PreCall capture service and its capability probe
# COPYRIGHT:   Copyright 2026 Erkin Alp Güney <erkinalp9035@gmail.com>
#
# PreCall is a Rust workspace, so this file drives cargo instead of listing
# translation units. The component is optional (ENABLE_PRECALL, default off):
# a machine that does not stream its desktop to a capture server builds none
# of it, the same way Windows Recall is an optional component.

# The Win32 ABI this architecture's user mode exports, as a Rust target.
#
# amd64 and i386 use the MinGW-w64 CRT Rust ships for those targets; arm64
# uses the gnullvm target, which needs clang and lld on the build host.
if(ARCH STREQUAL "amd64")
    set(PRECALL_RUST_TARGET "x86_64-pc-windows-gnu")
elseif(ARCH STREQUAL "i386")
    set(PRECALL_RUST_TARGET "i686-pc-windows-gnu")
elseif(ARCH STREQUAL "arm64")
    set(PRECALL_RUST_TARGET "aarch64-pc-windows-gnullvm")
else()
    message(FATAL_ERROR "PreCall has no Rust target for ARCH='${ARCH}'")
endif()

find_program(PRECALL_CARGO NAMES cargo)
if(NOT PRECALL_CARGO)
    message(FATAL_ERROR
        "PreCall needs cargo (with the ${PRECALL_RUST_TARGET} target) to build; "
        "set ENABLE_PRECALL=n or put one in PATH")
endif()

set(PRECALL_CARGO_TARGET_DIR "${CMAKE_CURRENT_BINARY_DIR}/cargo")

add_custom_target(precall ALL
    COMMAND ${CMAKE_COMMAND} -E env
        "CARGO_TARGET_DIR=${PRECALL_CARGO_TARGET_DIR}"
        "CARGO_BUILD_TARGET=${PRECALL_RUST_TARGET}"
        ${PRECALL_CARGO} build --release --locked
            -p precall-client -p precall-probe -p precall-broker -p precall-api
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    COMMENT "Building PreCall (cargo, ${PRECALL_RUST_TARGET})"
    VERBATIM)

set(PRECALL_RELEASE_DIR "${PRECALL_CARGO_TARGET_DIR}/${PRECALL_RUST_TARGET}/release")

# The whole pair: the capture agent and the broker + API that receive and serve
# what it captures, plus the probe that answers which Win32/WinRT surfaces the
# image implements. The agent's default endpoint is 127.0.0.1:3390.
foreach(_precall_bin precall-client.exe precall-probe.exe precall-broker.exe precall-api.exe)
    add_cd_file(FILE "${PRECALL_RELEASE_DIR}/${_precall_bin}"
        DESTINATION reactos/system32 FOR all)
endforeach()

# The built web UI, served by precall-api from --web-root.
add_cd_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/web/index.html"
    DESTINATION reactos/system32/precall/web FOR all)
file(GLOB _precall_web_assets "${CMAKE_CURRENT_SOURCE_DIR}/web/assets/*")
add_cd_file(FILE ${_precall_web_assets}
    DESTINATION reactos/system32/precall/web/assets FOR all)

# Broker, API and agent as automatic services, all on loopback (see the INF).
add_registry_inf(precall_reg.inf)

# add_cd_file(FILE) records the path but adds no build dependency, so the
# image targets that package these two files must wait for cargo.
foreach(_precall_image_target liberntiso livecd_files preinstall_files)
    if(TARGET ${_precall_image_target})
        add_dependencies(${_precall_image_target} precall)
    endif()
endforeach()
