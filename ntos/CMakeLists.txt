
PROJECT(NTOS)

if(KDBG AND (ARCH STREQUAL "i386" OR ARCH STREQUAL "amd64") AND NOT TARGET kdb_zydis)
    # KDB must decode the instruction set emitted by current compilers. Build
    # the pinned Zydis copy carried by the vendored ARM64EC runtime source in
    # its allocation-free kernel configuration. Define native ReactOS targets here
    # because the upstream CMake aliases conflict with our clean-target wrapper.
    set(KDB_ZYDIS_ROOT ${REACTOS_SOURCE_DIR}/submodules/fex-arm64ec/External/zydis)
    set(KDB_ZYCORE_ROOT ${KDB_ZYDIS_ROOT}/dependencies/zycore)

    if(NOT EXISTS ${KDB_ZYDIS_ROOT}/src/MetaInfo.c OR NOT EXISTS ${KDB_ZYCORE_ROOT}/src/API/Memory.c)
        message(FATAL_ERROR "KDBG requires Zydis and Zycore from the fex-arm64ec feed. "
            "Run scripts/feeds update fex-arm64ec, or configure with -DKD_DEBUGGER=NONE.")
    endif()

    add_library(kdb_zycore STATIC ${KDB_ZYCORE_ROOT}/src/API/Memory.c ${KDB_ZYCORE_ROOT}/src/API/Process.c ${KDB_ZYCORE_ROOT}/src/API/Synchronization.c ${KDB_ZYCORE_ROOT}/src/API/Terminal.c ${KDB_ZYCORE_ROOT}/src/API/Thread.c ${KDB_ZYCORE_ROOT}/src/Allocator.c ${KDB_ZYCORE_ROOT}/src/ArgParse.c ${KDB_ZYCORE_ROOT}/src/Bitset.c ${KDB_ZYCORE_ROOT}/src/Format.c ${KDB_ZYCORE_ROOT}/src/List.c ${KDB_ZYCORE_ROOT}/src/String.c ${KDB_ZYCORE_ROOT}/src/Vector.c ${KDB_ZYCORE_ROOT}/src/Zycore.c)
    target_compile_definitions(kdb_zycore PUBLIC ZYAN_NO_LIBC ZYCORE_STATIC_BUILD)
    target_include_directories(kdb_zycore PUBLIC ${KDB_ZYCORE_ROOT}/include)

    add_library(kdb_zydis STATIC ${KDB_ZYDIS_ROOT}/src/MetaInfo.c ${KDB_ZYDIS_ROOT}/src/Mnemonic.c ${KDB_ZYDIS_ROOT}/src/Register.c ${KDB_ZYDIS_ROOT}/src/SharedData.c ${KDB_ZYDIS_ROOT}/src/String.c ${KDB_ZYDIS_ROOT}/src/Utils.c ${KDB_ZYDIS_ROOT}/src/Zydis.c ${KDB_ZYDIS_ROOT}/src/Decoder.c ${KDB_ZYDIS_ROOT}/src/DecoderData.c ${KDB_ZYDIS_ROOT}/src/Disassembler.c ${KDB_ZYDIS_ROOT}/src/Formatter.c ${KDB_ZYDIS_ROOT}/src/FormatterBuffer.c ${KDB_ZYDIS_ROOT}/src/FormatterATT.c ${KDB_ZYDIS_ROOT}/src/FormatterBase.c ${KDB_ZYDIS_ROOT}/src/FormatterIntel.c)
    target_compile_definitions(kdb_zydis PUBLIC ZYAN_NO_LIBC ZYCORE_STATIC_BUILD ZYDIS_STATIC_BUILD ZYDIS_DISABLE_ENCODER ZYDIS_DISABLE_SEGMENT)
    target_include_directories(kdb_zydis PUBLIC ${KDB_ZYDIS_ROOT}/include ${KDB_ZYCORE_ROOT}/include PRIVATE ${KDB_ZYDIS_ROOT}/src)
    target_link_libraries(kdb_zydis kdb_zycore)
endif()

if (CMAKE_C_COMPILER_ID STREQUAL "GNU" OR CMAKE_C_COMPILER_ID STREQUAL "Clang")
    # Enable this again. CORE-17637
    add_compile_options(-Wunused-result)
endif()

include(ntos.cmake)

option(NVS "Build the kernel with the NT Virtual Memory Subsystem and cache manager" ON)

if(NOT NVS)
    message(FATAL_ERROR "The legacy memory and cache managers are retired. Configure with NVS=ON.")
endif()

if(NVS)
    file(GLOB NVS_SOURCE
        ${REACTOS_SOURCE_DIR}/ntos/mm/core/*.c
        ${REACTOS_SOURCE_DIR}/ntos/mm/vad/*.c
        ${REACTOS_SOURCE_DIR}/ntos/mm/fault/*.c
        ${REACTOS_SOURCE_DIR}/ntos/mm/section/*.c
        ${REACTOS_SOURCE_DIR}/ntos/mm/ws/*.c
        ${REACTOS_SOURCE_DIR}/ntos/mm/pagefile/*.c
        ${REACTOS_SOURCE_DIR}/ntos/mm/vm/*.c
        ${REACTOS_SOURCE_DIR}/ntos/mm/sys/*.c
        ${REACTOS_SOURCE_DIR}/ntos/mm/proc/*.c
        ${REACTOS_SOURCE_DIR}/ntos/mm/nt/*.c
        ${REACTOS_SOURCE_DIR}/ntos/mm/pool/backing/mmbacking.c
        ${REACTOS_SOURCE_DIR}/ntos/mm/arch/${ARCH}/*.c
        ${REACTOS_SOURCE_DIR}/ntos/cc/engine/*.c
        ${REACTOS_SOURCE_DIR}/ntos/cc/api/*.c
        ${REACTOS_SOURCE_DIR}/ntos/cc/backing/*.c)

    list(APPEND SOURCE ${NVS_SOURCE})
    include(mm/check-standalone.cmake)
    nvs_assert_standalone(${SOURCE} ${ASM_SOURCE})
    add_compile_definitions(NVS)
    include_directories(${REACTOS_SOURCE_DIR}/ntos/mm/arch/${ARCH})
endif()

set(NTOSKRNL_SOURCE ${SOURCE})
set(NTOSKRNL_ASM_SOURCE ${ASM_SOURCE})


spec2def(ntoskrnl.exe ntoskrnl.spec ADD_IMPORTLIB)
if(ENABLE_KERNEL_ASAN OR ENABLE_KERNEL_KCSAN)
    generate_import_lib(libksan ntoskrnl.exe ksan/ksan.spec "" "")
    set(ksan_runtime ${CMAKE_CURRENT_SOURCE_DIR}/ksan/callbacks.c
        ${CMAKE_CURRENT_SOURCE_DIR}/ksan/amd64/runtime.c ${CMAKE_CURRENT_SOURCE_DIR}/ksan/shadow.c)
    set_property(SOURCE ${ksan_runtime} APPEND PROPERTY COMPILE_OPTIONS -O2)
    list(APPEND NTOSKRNL_SOURCE ${ksan_runtime})
endif()

# Link GCC stack protector lib
if (STACK_PROTECTOR)
    target_link_libraries(libntoskrnl INTERFACE gcc_ssp_nt)
endif()

if(MSVC_IDE)
    set_source_files_properties(${NTOSKRNL_ASM_SOURCE} PROPERTIES COMPILE_DEFINITIONS "CONFIG_SMP")
endif()

add_asm_files(ntoskrnl_asm ${NTOSKRNL_ASM_SOURCE})

if(ARCH STREQUAL "i386" OR ARCH STREQUAL "amd64" OR ARCH STREQUAL "riscv64")
    list(APPEND NTOSKRNL_SOURCE ${REACTOS_SOURCE_DIR}/ntos/ke/${ARCH}/mproc.c)
endif()

if(CMAKE_C_COMPILER_ID STREQUAL "Clang")
    # Clang optimises strcmp calls to memcmp.
    target_link_libraries(libntoskrnl INTERFACE memcmp)
endif()

if((CMAKE_C_COMPILER_ID STREQUAL "Clang") OR (CMAKE_C_COMPILER_ID STREQUAL "GNU"))
    if(ARCH STREQUAL "i386" OR ARCH STREQUAL "amd64")
        add_compile_options(-mxsave -mxsaves -mxsaveopt)
    endif()

    # The kernel owns its variables and reads them directly, not through a pointer the linker could redirect to another image
    if(ARCH STREQUAL "amd64")
        add_compile_options($<IF:$<C_COMPILER_ID:Clang>,-fno-auto-import,-mcmodel=small>)
    endif()
endif()

list(APPEND PCH_SKIP_SOURCE
    guid.c)

# Win11 ABI export parity: spec2def-generated stubs for the unimplemented
# Win11 exports, plus hand-written placeholder data exports. Both are kept out of
# the PCH (ntoskrnl_stubs.c already gets SKIP_PRECOMPILE_HEADERS from spec2def();
# ke/exports.c is header-independent on purpose).
list(APPEND PCH_SKIP_SOURCE
    ke/exports.c
    ${CMAKE_CURRENT_BINARY_DIR}/ntoskrnl_stubs.c)

add_executable(ntoskrnl
    ${ntoskrnl_asm}
    ${NTOSKRNL_SOURCE}
    ${PCH_SKIP_SOURCE}
    ntoskrnl.rc
    ${CMAKE_CURRENT_BINARY_DIR}/ntoskrnl.def)
set_module_type(ntoskrnl kernel)
if(ARCH STREQUAL "loongarch64")
    # ntoskrnl.spec exports the whole Windows kernel catalog; the LoongArch64
    # image does not define all of it yet. sdk/cmake/loongarch64_link.py hands
    # this list to elf2pe when it builds the export directory, and every
    # unresolved export the list does not name fails the link.
    target_link_options(ntoskrnl PRIVATE
        "-Wl,--export-allowlist,${REACTOS_SOURCE_DIR}/ntos/ntoskrnl.loongarch64-export-allowlist")
    # The list is a link input, not a source, so name it a dependency or an
    # edit to it would not relink the image.
    set_property(TARGET ntoskrnl APPEND PROPERTY LINK_DEPENDS
        "${REACTOS_SOURCE_DIR}/ntos/ntoskrnl.loongarch64-export-allowlist")
endif()
target_compile_definitions(ntoskrnl PRIVATE CONFIG_SMP
    $<$<BOOL:${ENABLE_KERNEL_ASAN}>:KERNEL_ASAN>
    $<$<BOOL:${ENABLE_KERNEL_KCSAN}>:KERNEL_KCSAN>)

# The kernel debugger prints the reports, so it stays uninstrumented.
if(ENABLE_KERNEL_UBSAN)
    set(_ntoskrnl_debugger_source ${NTOSKRNL_SOURCE})
    list(FILTER _ntoskrnl_debugger_source INCLUDE REGEX "/ntos/kd")
    set_source_files_properties(${_ntoskrnl_debugger_source} PROPERTIES COMPILE_OPTIONS "-fno-sanitize=undefined")
endif()

if(ARCH STREQUAL "arm64")
    target_link_libraries(ntoskrnl rtl_kernel_context)
endif()

if(ARCH STREQUAL "arm" OR ARCH STREQUAL "arm64")
    target_link_libraries(ntoskrnl halcommon)
endif()

set(_ntoskrnl_tree_source ${NTOSKRNL_SOURCE})
list(FILTER _ntoskrnl_tree_source INCLUDE REGEX "^${REACTOS_SOURCE_DIR}/ntos/")
source_group(TREE ${REACTOS_SOURCE_DIR}/ntos PREFIX "Source Files" FILES ${_ntoskrnl_tree_source})

target_link_libraries(ntoskrnl cportlib csq ${PSEH_LIB} apisets arblib cmlib ntlsalib rtl cryptlib symz libcntpr setjmp wdmguid poguid ioevent)

if(KDBG AND (ARCH STREQUAL "i386" OR ARCH STREQUAL "amd64"))
    target_link_libraries(ntoskrnl kdb_zydis)
endif()

target_link_libraries(ntoskrnl ci)

if(STACK_PROTECTOR)
    target_link_libraries(ntoskrnl gcc_ssp_nt)
endif()

if(ARCH STREQUAL "arm" OR ARCH STREQUAL "arm64")
    # The ARM HALs are part of the kernel; hal.dll forwards to them.
    add_importlibs(ntoskrnl kdcom bootvid)
else()
    add_importlibs(ntoskrnl hal kdcom bootvid)
endif()
if(NOT (CMAKE_C_COMPILER_ID STREQUAL "GNU" AND ARCH STREQUAL "i386"))
    add_pch(ntoskrnl ${REACTOS_SOURCE_DIR}/ntos/include/ntoskrnl.h "${PCH_SKIP_SOURCE}")
endif()
add_dependencies(ntoskrnl psdk asm)
add_cd_file(TARGET ntoskrnl DESTINATION reactos/system32 NO_CAB FOR all)

add_subdirectory(mm)
add_subdirectory(cc)

add_custom_target(nvs_check_standalone
    COMMAND ${CMAKE_COMMAND} -DNVS_KERNEL_ROOT=${CMAKE_CURRENT_SOURCE_DIR}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/mm/check-standalone.cmake)
add_dependencies(ntoskrnl nvs_check_standalone)

if(WOW64_I386_RUNTIME AND ARCH STREQUAL "i386")
    set_source_files_properties(ntdll.S PROPERTIES COMPILE_DEFINITIONS WOW64_I386_RUNTIME)
endif()

add_asm_files(ntdllsys_asm ntdll.S)
add_library(ntdllsys ${ntdllsys_asm})
set_target_properties(ntdllsys PROPERTIES LINKER_LANGUAGE "C")
add_dependencies(ntdllsys asm)
