
if(ARCH STREQUAL "amd64")
    set(_lxwayland_target x86_64-linux-gnu)
    set(_lxwayland_flags "")
elseif(ARCH STREQUAL "arm64")
    set(_lxwayland_target aarch64-linux-gnu)
    set(_lxwayland_flags "")
elseif(ARCH STREQUAL "loongarch64")
    set(_lxwayland_target loongarch64-linux-gnu)
    set(_lxwayland_flags -march=loongarch64 -mabi=lp64d)
elseif(ARCH STREQUAL "riscv64")
    set(_lxwayland_target riscv64-linux-gnu)
    set(_lxwayland_flags -mcmodel=medany)
endif()

if(CMAKE_C_COMPILER_ID STREQUAL "Clang" AND CMAKE_C_COMPILER_FRONTEND_VARIANT STREQUAL "GNU")
    set(_lxwayland_cc ${CMAKE_C_COMPILER})
else()
    find_program(LXWAYLAND_CLANG NAMES clang HINTS "${REACTOS_CLANG_LLVM_MINGW_ROOT}/bin" REQUIRED)
    set(_lxwayland_cc ${LXWAYLAND_CLANG})
endif()

set(_lxwayland_sources
    ${CMAKE_CURRENT_SOURCE_DIR}/lxwayland.c
    ${CMAKE_CURRENT_SOURCE_DIR}/wlproto.c
    ${CMAKE_CURRENT_SOURCE_DIR}/lxrt.c
    ${CMAKE_CURRENT_SOURCE_DIR}/${ARCH}/lxrtarch.c)

add_custom_command(
    OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/lxwayland
    COMMAND ${_lxwayland_cc} --target=${_lxwayland_target} -std=c11 -O2 -Wall -ffreestanding -fno-stack-protector
            -fno-pic -fno-asynchronous-unwind-tables -fno-unwind-tables ${_lxwayland_flags} -nostdlib -static
            -fuse-ld=lld -Wl,--gc-sections -Wl,-e,_start -Wl,--build-id=none -o ${CMAKE_CURRENT_BINARY_DIR}/lxwayland
            ${_lxwayland_sources}
    DEPENDS ${_lxwayland_sources} ${CMAKE_CURRENT_SOURCE_DIR}/lxrt.h ${CMAKE_CURRENT_SOURCE_DIR}/wlproto.h
            ${CMAKE_CURRENT_SOURCE_DIR}/../include/lxwin.h
    VERBATIM)
add_custom_target(lxwayland_agent ALL DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/lxwayland)
add_cd_file(TARGET lxwayland_agent FILE ${CMAKE_CURRENT_BINARY_DIR}/lxwayland DESTINATION reactos/system32/lxwayland NO_CAB FOR all)

set(LX_GNU_TRIPLET ${_lxwayland_target})
configure_file(lx-gui-setup.service.in ${CMAKE_CURRENT_BINARY_DIR}/lx-gui-setup.service @ONLY NEWLINE_STYLE UNIX)
add_cd_file(FILE ${CMAKE_CURRENT_BINARY_DIR}/lx-gui-setup.service DESTINATION reactos/system32/lxwayland NO_CAB FOR all)
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/lxwayland.service DESTINATION reactos/system32/lxwayland NO_CAB FOR all)
add_cd_file(FILE ${CMAKE_CURRENT_SOURCE_DIR}/lxsession.service DESTINATION reactos/system32/lxwayland NO_CAB FOR all)
