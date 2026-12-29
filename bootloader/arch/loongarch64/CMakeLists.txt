# PROJECT:     LiberNT boot loader
# LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
# PURPOSE:     Build a LoongArch64 UEFI boot disk
# COPYRIGHT:   Copyright 2026 LiberNT

cmake_minimum_required(VERSION 3.20)
if(NOT CMAKE_C_COMPILER_ID STREQUAL "Clang" OR NOT CMAKE_SYSTEM_PROCESSOR STREQUAL "loongarch64")
    message(FATAL_ERROR "Use the LiberNT Clang toolchain for LoongArch64 UEFI")
endif()

include(CheckCSourceCompiles)
check_c_source_compiles("
    #if !defined(_M_LOONGARCH64) || !defined(_WIN64)
    #error Missing LoongArch64 COFF support
    #endif
    _Static_assert(sizeof(long) == 4 && sizeof(void *) == 8, \"LLP64 required\");
    int main(void) { return 0; }" HAVE_LOONGARCH64_COFF)
if(NOT HAVE_LOONGARCH64_COFF)
    message(FATAL_ERROR "Set REACTOS_CLANG_LLVM_MINGW_ROOT to a LiberNT LLVM build with LoongArch64 COFF support")
endif()

require_llvm_program(READOBJ llvm-readobj)
require_llvm_program(LLVM_LINK llvm-link)
require_llvm_program(LLVM_OPT opt)
require_llvm_program(LLVM_DLLTOOL llvm-dlltool)
require_llvm_program(LLVM_RC llvm-rc)
require_llvm_program(LLD_LINK lld-link)
find_program(HOST_CLANG clang REQUIRED)
find_program(MFORMAT mformat REQUIRED)
find_program(MMD mmd REQUIRED)
find_program(MCOPY mcopy REQUIRED)
find_program(MTYPE mtype REQUIRED)
find_program(Python3_EXECUTABLE python3 REQUIRED NO_CMAKE_FIND_ROOT_PATH)
set(SDK "${REACTOS_SOURCE_DIR}/sdk/include")
set(IMAGE "${REACTOS_BINARY_DIR}/LiberNT.img")
set(CMAKE_C_LINK_EXECUTABLE "<CMAKE_C_COMPILER> <FLAGS> <LINK_FLAGS> <OBJECTS> -o <TARGET> <LINK_LIBRARIES>")

add_subdirectory(executive EXCLUDE_FROM_ALL)

add_executable(bootmgfw bootmgr.c)
set_target_properties(bootmgfw PROPERTIES OUTPUT_NAME bootmgr)
set(FATFS "${REACTOS_SOURCE_DIR}/sdk/lib/3rdparty/fatfs")
set(CMLIB "${REACTOS_SOURCE_DIR}/sdk/lib/cmlib")
set(CRT "${REACTOS_SOURCE_DIR}/sdk/lib/crt")
set(RTL "${REACTOS_SOURCE_DIR}/sdk/lib/rtl")
add_library(libcntpr OBJECT
    "${CRT}/mem/memcpy.c" "${CRT}/mem/memmove.c" "${CRT}/mem/memset.c" "${CRT}/mem/memcmp.c"
    "${CRT}/printf/_vsnprintf.c" "${CRT}/printf/_vsnwprintf.c"
    "${CRT}/printf/sprintf.c" "${CRT}/printf/_swprintf.c"
    "${CRT}/printf/streamout.c" "${CRT}/printf/wstreamout.c"
    "${CRT}/string/wcsnlen.c" "${CRT}/string/strnlen.c" "${CRT}/string/wcscpy.c"
    "${CRT}/string/mbstowcs_nt.c" "${CRT}/string/wcstombs_nt.c" "${CRT}/math/sqrt.c"
    "${CRT}/math/log10.c" "${CRT}/math/pow.c" "${CRT}/math/floor.c" "${CRT}/math/fabs.c"
    "${CRT}/math/abs.c" "${CRT}/math/_finite.c" "${CRT}/math/_isnan.c" "${CRT}/math/scalbn.c" "${CRT}/math/_invoke_matherr.c"
    "${CRT}/mem/memchr.c" "${CRT}/string/strstr.c" "${CRT}/string/strcmp.c"
    "${CRT}/string/ctype.c" "${CRT}/string/tolower_nt.c" "${CRT}/string/_stricmp_nt.c" "${CRT}/string/_strnicmp_nt.c"
    "${CRT}/string/strlen.c" "${CRT}/string/wcslen.c" "${CRT}/string/wcschr.c" "${CRT}/string/strchr.c"
    "${CRT}/string/wcsrchr.c" "${CRT}/string/strrchr.c" "${CRT}/string/iswctype_nt.c"
    "${CRT}/string/strcpy.c" "${CRT}/string/strncmp.c"
    "${CRT}/wstring/_wcsicmp_nt.c" "${CRT}/wstring/_wcsnicmp_nt.c"
    "${CRT}/wstring/_wcsupr_nt.c" "${CRT}/wstring/wcsstr.c" "${CRT}/string/towupper_nt.c")
target_compile_definitions(libcntpr PRIVATE NO_RTL_INLINES _NTDLLBUILD_ _LIBCNT_ __CRT__NO_INLINE CRTDLL)
target_include_directories(libcntpr PRIVATE "${CRT}/include" "${CRT}")
add_library(fatfs OBJECT "${FATFS}/ff.c" "${FATFS}/ffunicode.c")
add_library(blcmlib OBJECT "${REACTOS_SOURCE_DIR}/ntos/config/cmboot.c"
    "${CMLIB}/cmindex.c" "${CMLIB}/cmname.c" "${CMLIB}/cmvalue.c"
    "${CMLIB}/cmcheck.c" "${CMLIB}/cminit.c" "${CMLIB}/cmheal.c" "${CMLIB}/cmkeydel.c" "${CMLIB}/cmse.c"
    "${CMLIB}/hivecell.c" "${CMLIB}/hivebin.c" "${CMLIB}/hiveinit.c" "${CMLIB}/hivelog.c"
    "${CMLIB}/hivesum.c" "${CMLIB}/hivewrt.c")
add_library(blrtl OBJECT "${RTL}/bitmap.c" "${RTL}/image.c" "${RTL}/crc32.c" "${RTL}/time.c" "${RTL}/mem.c" "${RTL}/unicode.c")
add_library(blnls OBJECT "${RTL}/boot/nlsboot.c")
add_library(kernel_nls OBJECT "${RTL}/nls.c")
target_compile_definitions(kernel_nls PRIVATE NO_RTL_INLINES _BLDR_)
target_compile_definitions(blnls PRIVATE NO_RTL_INLINES)
target_include_directories(blnls PRIVATE "${RTL}")
target_include_directories(kernel_nls PRIVATE "${RTL}")
target_compile_definitions(blrtl PRIVATE NO_RTL_INLINES)
target_include_directories(blrtl PRIVATE "${RTL}")
add_library(bootlib OBJECT
    ../../lib/bcd.c ../../lib/disk.c ../../lib/gpt.c ../../lib/fs.c
    ../../lib/ntfs.c ../../lib/cdfs.c ../../lib/exfat.c
    ../../winload/main.c ../../winload/ramdisk.c ../../winload/lpb.c ../../winload/hw.c
    ../../winload/memory.c ../../winload/smbios.c ../../winload/registry.c
    ../../lib/mm.c ../../lib/pe.c ../../lib/libsupp.c
    ../../uefi/uefi.c ../../uefi/memory.c ../../uefi/serial.c
    ../../uefi/bootlog.c ../../uefi/platform.c ../../net/udplog.c)
foreach(module fatfs bootlib)
    target_compile_definitions(${module} PRIVATE FF_USE_REACTOS_TYPES)
    target_include_directories(${module} PRIVATE "${FATFS}")
endforeach()
add_library(winload_core OBJECT winload.c startup.c acpi.c handoff.c)
set(LOADER_MODULES winload_core bootlib blrtl blnls libcntpr blcmlib fatfs)
add_library(kernel_mm OBJECT
    "${REACTOS_SOURCE_DIR}/ntos/mm/nt/ntprotect.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/vad/vadtree.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/core/pfndb.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/core/pagetable.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/core/mmsystem.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/core/adopt.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/fault/fault.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/section/section.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/proc/clone.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/pagefile/pagefile.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/sys/syspte.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/sys/sysregion.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/sys/kstack.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/proc/process.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/section/fixup.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/sys/mdl.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/sys/iospace.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/vm/awe.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/vm/cfg.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/vm/execwrite.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/vm/large.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/vm/reset.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/vm/rotate.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/vm/vmops.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/vm/writewatch.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/ws/trim.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/pool/backing/resident.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/pool/va/varegion.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/pool/heap/heapcore.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/pool/heap/heapseg.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/pool/heap/heaplfh.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/pool/heap/heapvs.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/pool/heap/heaplarge.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/pool/heap/heapdebug.c")
add_library(kernel_entry OBJECT
    "${REACTOS_SOURCE_DIR}/ntos/mm/arch/loongarch64/descriptor.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/arch/loongarch64/pte.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/arch/loongarch64/slot.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/arch/loongarch64/root.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/arch/loongarch64/tlb.c"
    "${REACTOS_SOURCE_DIR}/ntos/mm/arch/loongarch64/boot/boot.c"
    "${REACTOS_SOURCE_DIR}/ntos/ke/loongarch64/processor.c"
    "${REACTOS_SOURCE_DIR}/ntos/ke/loongarch64/kiinit.c"
    "${REACTOS_SOURCE_DIR}/ntos/ke/loongarch64/interrupt.c")
foreach(module IN ITEMS kernel_mm kernel_entry)
    target_compile_definitions(${module} PRIVATE _NTOSKRNL_ MM_EARLY_BOOT)
    target_include_directories(${module} PRIVATE
        "${REACTOS_SOURCE_DIR}/ntos/ke/loongarch64/boot"
        "${REACTOS_SOURCE_DIR}/ntos/mm/arch/loongarch64")
endforeach()
add_library(ntdll_rtl OBJECT
    tests/teb.c
    "${REACTOS_SOURCE_DIR}/dll/ntdll/rtl/libsupp.c"
    "${REACTOS_SOURCE_DIR}/dll/ntdll/rtl/version.c")
target_include_directories(ntdll_rtl PRIVATE
    "${REACTOS_SOURCE_DIR}/dll/ntdll/include" "${REACTOS_SOURCE_DIR}/sdk/lib/apisets")
add_library(native_rtl OBJECT tests/userfault.c tests/heapinit.c "${RTL}/loongarch64/dispatch.c"
    "${RTL}/nls.c" "${RTL}/loongarch64/unwind.c"
    "${RTL}/heap.c" "${RTL}/heapdbg.c" "${RTL}/heaplfh.c" "${RTL}/heappage.c" "${RTL}/heapuser.c"
    "${RTL}/avltable.c" "${RTL}/critical.c" "${RTL}/splaytree.c" "${RTL}/error.c" "${RTL}/appverifier.c"
    "${RTL}/env.c" "${RTL}/path.c" "${RTL}/registry.c" "${RTL}/regquery.c"
    "${RTL}/debug.c" "${RTL}/assert.c" "${RTL}/exception.c"
    "${RTL}/sid.c" "${RTL}/sd.c" "${RTL}/acl.c")
target_compile_definitions(native_rtl PRIVATE NO_RTL_INLINES _NTDLLBUILD_)
target_include_directories(native_rtl PRIVATE "${RTL}")
target_compile_options(native_rtl PRIVATE -fms-extensions -fasync-exceptions -Wno-microsoft-anon-tag
    -include "${CMAKE_CURRENT_SOURCE_DIR}/tests/native_assert.h")
target_compile_definitions(ntdll_rtl PRIVATE NO_RTL_INLINES)
add_library(params_rtl OBJECT "${RTL}/ppb.c")
add_dependencies(params_rtl psdk)
target_include_directories(params_rtl PRIVATE "${RTL}")
target_compile_definitions(params_rtl PRIVATE NO_RTL_INLINES)
add_library(native_user OBJECT tests/heap.c tests/parameters.c tests/runtime.c tests/unwind.c tests/memory.c tests/registry.c tests/file.c)
set_source_files_properties(tests/unwind.c PROPERTIES COMPILE_OPTIONS "-fms-extensions;-fasync-exceptions")
target_include_directories(native_user PRIVATE "${RTL}/loongarch64")
target_include_directories(kernel_entry PRIVATE "${RTL}/loongarch64")
target_compile_definitions(native_user PRIVATE NO_RTL_INLINES)
foreach(module IN ITEMS ${LOADER_MODULES} kernel_entry kernel_mm kernel_nls ntdll_rtl native_rtl params_rtl)
    target_compile_options(${module} PRIVATE -emit-llvm)
endforeach()

function(add_native_object name exports)
    set(objects)
    foreach(module IN LISTS ARGN)
        list(APPEND objects $<TARGET_OBJECTS:${module}>)
    endforeach()
    set(passes "internalize,globaldce")
    if(name STREQUAL "ntdll_routines")
        string(APPEND passes ",default<O1>")
    endif()
    add_custom_command(
        OUTPUT ${name}.obj
        BYPRODUCTS ${name}.bc ${name}-live.bc
        COMMAND "${LLVM_LINK}" ${objects} -o ${name}.bc
        COMMAND "${LLVM_OPT}" "-passes=${passes}"
                -internalize-public-api-list=${exports} ${name}.bc -o ${name}-live.bc
        COMMAND "${CMAKE_C_COMPILER}" --target=loongarch64-pc-windows-msvc -mno-lsx
                -ffreestanding -funwind-tables -fno-stack-protector -fno-builtin
                "$<IF:$<CONFIG:Debug>,-Og,-O2>" -c ${name}-live.bc -o ${name}.obj
        DEPENDS ${ARGN} ${objects} "${LLVM_LINK}" "${LLVM_OPT}" "${CMAKE_C_COMPILER}"
        COMMAND_EXPAND_LISTS
        VERBATIM)
endfunction()

function(add_native_image name entry)
    set(exports "${entry},memcpy,memset,memmove,memcmp")
    if(name STREQUAL "ntoskrnl")
        string(APPEND exports ",KiDispatchBootService,KiDispatchBootFault,DbgPrint,RtlTimeFieldsToTime,RtlTimeToTimeFields")
    endif()
    add_native_object(${name} "${exports}" ${ARGN})
    add_executable(${name} ${name}.obj)
    set_target_properties(${name} PROPERTIES LINKER_LANGUAGE C)
endfunction()

file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/ntoskrnl.def"
    CONTENT "LIBRARY ntoskrnl.exe\nEXPORTS\n    DbgPrint\n    RtlTimeFieldsToTime\n    RtlTimeToTimeFields\n")
add_custom_command(
    OUTPUT ntoskrnl.lib
    COMMAND "${LLVM_DLLTOOL}" -m loongarch64 -d ntoskrnl.def -l ntoskrnl.lib
    DEPENDS ntoskrnl.def "${LLVM_DLLTOOL}"
    VERBATIM)
add_library(hal_core OBJECT "${REACTOS_SOURCE_DIR}/ntos/hal/loongarch64/timer.c")
target_compile_definitions(hal_core PRIVATE _NTHALDLL_ _NTHAL_)
set(HAL_IMAGE "${REACTOS_BINARY_DIR}/hal.dll")
add_custom_command(
    OUTPUT "${HAL_IMAGE}" hal.lib
    COMMAND "${LLD_LINK}" /dll /noentry /subsystem:native /nodefaultlib /machine:loongarch64
            "/out:${HAL_IMAGE}" /implib:hal.lib /export:HalInitSystem /export:KeQueryPerformanceCounter
            /export:HalQueryRealTimeClock /export:KeStallExecutionProcessor $<TARGET_OBJECTS:hal_core> ntoskrnl.lib
    DEPENDS hal_core $<TARGET_OBJECTS:hal_core> ntoskrnl.lib "${LLD_LINK}"
    COMMAND_EXPAND_LISTS
    VERBATIM)
add_custom_target(hal DEPENDS "${HAL_IMAGE}" hal.lib)
add_native_image(winload EfiMain ${LOADER_MODULES})
add_native_image(ntoskrnl KiSystemStartup kernel_entry kernel_mm libcntpr blrtl kernel_nls params_rtl blcmlib fatfs)
add_dependencies(ntoskrnl hal)
add_custom_command(
    OUTPUT privilege.obj
    COMMAND "${CMAKE_C_COMPILER}" --target=loongarch64-pc-windows-msvc -mno-lsx
            "-I${RTL}/loongarch64" "-I${SDK}/ndk" -c "${CMAKE_CURRENT_SOURCE_DIR}/tests/privilege.S" -o privilege.obj
    DEPENDS tests/privilege.S "${RTL}/loongarch64/float.inc" "${SDK}/ndk/loongarch64/ketypes.h" "${CMAKE_C_COMPILER}"
    VERBATIM)
target_sources(ntoskrnl PRIVATE privilege.obj)
set(VIOBLK "${REACTOS_SOURCE_DIR}/drivers/storage/port/vioblk")
target_include_directories(kernel_entry PRIVATE "${VIOBLK}" "${FATFS}")
set_source_files_properties(tests/volume.c tests/fileio.c PROPERTIES COMPILE_DEFINITIONS FF_USE_REACTOS_TYPES)
target_sources(kernel_entry PRIVATE tests/privilege.c tests/session.c tests/syscall.c tests/hive.c
    tests/storage.c tests/volume.c tests/fileio.c "${VIOBLK}/virtio.c" "${VIOBLK}/scsi.c")
target_link_libraries(ntoskrnl PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/hal.lib")
target_link_options(ntoskrnl PRIVATE
    "${CMAKE_CURRENT_BINARY_DIR}/ntoskrnl.def"
    -Wl,--exclude-all-symbols,--entry,KiSystemStartup,--subsystem,native
    -Wl,--gc-sections,--image-base,0x140000000)
add_executable(sdk_tests EXCLUDE_FROM_ALL tests/intrinsics.c)
set(SMSS_DIR "${REACTOS_SOURCE_DIR}/base/system/smss")
include("${SMSS_DIR}/sources.cmake")
list(TRANSFORM SMSS_SOURCES PREPEND "${SMSS_DIR}/")
add_library(smss_objects OBJECT ${SMSS_SOURCES})
add_library(smss_probe OBJECT "${SMSS_DIR}/sminit.c" "${SMSS_DIR}/crashdmp.c" "${SMSS_DIR}/smsubsys.c"
    "${SMSS_DIR}/smutil.c" "${SMSS_DIR}/smss.c" tests/smsecurity.c tests/smconfig.c)
target_compile_options(smss_probe PRIVATE -emit-llvm)
target_include_directories(smss_probe PRIVATE "${SMSS_DIR}")
add_native_object(session_probe "CheckSessionSecurity,CheckSessionConfiguration" smss_probe)
add_library(native_startup OBJECT "${REACTOS_SOURCE_DIR}/sdk/lib/nt/entry_point.c" tests/teb.c)
add_library(smlib OBJECT "${REACTOS_SOURCE_DIR}/sdk/lib/smlib/smclient.c")
set(NTDLL_DIR "${REACTOS_SOURCE_DIR}/dll/ntdll")
include("${NTDLL_DIR}/sources.cmake")
list(APPEND NTDLL_COMMON_SOURCES wow64.c ldr/noscp.c ldr/noemulation.c ldr/nohybrid.c
    rtl/noperfctr.c rtl/uilist.c etw/provider.c etw/trace.c)
list(TRANSFORM NTDLL_COMMON_SOURCES PREPEND "${NTDLL_DIR}/")
add_library(boot_ldr OBJECT "${NTDLL_DIR}/ldr/ldrinit.c" "${NTDLL_DIR}/ldr/verifier.c")
target_compile_options(boot_ldr PRIVATE -emit-llvm)
add_library(ntdll_core OBJECT EXCLUDE_FROM_ALL ${NTDLL_COMMON_SOURCES})
foreach(module ntdll_core boot_ldr)
    target_compile_definitions(${module} PRIVATE __NTDLL__ _NTOSKRNL_ CRTDLL)
    target_include_directories(${module} PRIVATE "${NTDLL_DIR}/include" "${REACTOS_SOURCE_DIR}/sdk/lib/apisets"
        "${REACTOS_SOURCE_DIR}/sdk/lib/3rdparty/symcrypt/inc" "${REACTOS_BINARY_DIR}/sdk/include")
endforeach()
set_source_files_properties("${NTDLL_DIR}/rtl/capability.c" PROPERTIES
    COMPILE_DEFINITIONS "__WINE_PE_BUILD;SYMCRYPT_PLATFORM_WINE=1;SYMCRYPT_IGNORE_PLATFORM")
add_library(rtl_runtime OBJECT EXCLUDE_FROM_ALL
    "${RTL}/dynfntbl.c" "${RTL}/loongarch64/lookup.c" "${RTL}/loongarch64/unwind.c"
    "${RTL}/loongarch64/dispatch.c"
    "${RTL}/heap.c" "${RTL}/heapdbg.c" "${RTL}/heaplfh.c" "${RTL}/heappage.c" "${RTL}/heapuser.c")
target_include_directories(rtl_runtime PRIVATE "${RTL}")
target_compile_definitions(rtl_runtime PRIVATE _NTOSKRNL_ _NTDLLBUILD_ NO_RTL_INLINES)
foreach(module smss_objects smss_probe native_startup smlib ntdll_core boot_ldr rtl_runtime)
    add_dependencies(${module} psdk)
    target_include_directories(${module} PRIVATE "${SDK}/libernt/subsys")
    target_compile_options(${module} PRIVATE -fms-extensions -fasync-exceptions -Wno-microsoft-anon-tag)
endforeach()
set(USER_MODULES ntdll_rtl smss_objects smss_probe native_startup native_user ntdll_core boot_ldr)
set(ASSERTION_MODULES native_rtl blcmlib ntdll_rtl smss_objects smss_probe native_startup rtl_runtime)
set(release_options "")
foreach(module bootmgfw winload sdk_tests ntoskrnl kernel_entry kernel_mm kernel_nls hal_core native_rtl params_rtl rtl_runtime smlib ${USER_MODULES} ${LOADER_MODULES})
    set_target_properties(${module} PROPERTIES
        C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF
        EXPORT_COMPILE_COMMANDS ON
        RUNTIME_OUTPUT_DIRECTORY "${REACTOS_BINARY_DIR}"
        LINK_DEPENDS "${CMAKE_LINKER}")
    add_dependencies(${module} xdk)
    target_compile_definitions(${module} PRIVATE NTDDI_VERSION=${REACTOS_TARGET_NTDDI})
    if(NOT module IN_LIST USER_MODULES)
        target_compile_definitions(${module} PRIVATE _NTSYSTEM_)
    endif()
    if(module IN_LIST LOADER_MODULES OR module STREQUAL "bootmgfw" OR module STREQUAL "sdk_tests")
        target_compile_definitions(${module} PRIVATE _BLDR_ _NTHAL_)
    endif()
    target_include_directories(${module} PRIVATE
        "${REACTOS_SOURCE_DIR}/bootloader/include" "${REACTOS_SOURCE_DIR}/ntos/include" "${REACTOS_SOURCE_DIR}/ntos"
        "${REACTOS_SOURCE_DIR}/sdk/lib/cmlib")
    target_include_directories(${module} SYSTEM PRIVATE
        "${REACTOS_BINARY_DIR}/sdk/include/ddk" "${REACTOS_BINARY_DIR}/sdk/include/libernt/mc"
        "${SDK}/libernt/edk2" "${SDK}/ndk" "${SDK}/libernt" "${SDK}/libernt/libs"
        "${REACTOS_BINARY_DIR}/sdk/include/psdk" "${SDK}" "${SDK}/ddk" "${REACTOS_SOURCE_DIR}/sdk/lib/pseh/include"
        "${SDK}/psdk" "${SDK}/crt" "${SDK}/vcruntime")
    set(release_flags -O2 -UNDEBUG -DNDEBUG=)
    if(module IN_LIST ASSERTION_MODULES)
        list(APPEND release_flags -Wno-unused-variable -Wno-unused-but-set-variable)
    endif()
    string(JOIN " " flags ${release_flags})
    string(APPEND release_options "${module}.dir ${flags}\n")
    target_compile_options(${module} PRIVATE
        --target=loongarch64-pc-windows-msvc -ffreestanding -funwind-tables -ffunction-sections -fdata-sections
        -fshort-wchar -fno-stack-protector -fno-builtin -mno-lsx -Wall -Werror
        "$<$<CONFIG:Debug>:-Og;-g>" "$<$<CONFIG:Release>:${release_flags}>")
endforeach()
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/release-flags.txt" CONTENT "${release_options}")
target_compile_options(libcntpr PRIVATE -Wno-ignored-pragma-intrinsic)
target_compile_options(bootlib PRIVATE -Wextra)
target_compile_options(kernel_entry PRIVATE -Wextra)
target_compile_options(winload_core PRIVATE -Wextra)
foreach(module bootmgfw winload sdk_tests)
    target_compile_options(${module} PRIVATE -Wextra)
    set_target_properties(${module} PROPERTIES SUFFIX ".efi")
    target_link_options(${module} PRIVATE
        -Wl,--exclude-all-symbols,--entry,EfiMain,--subsystem,efi_application
        -Wl,--gc-sections,--image-base,0x140000000)
endforeach()

set(NATIVE_TEST "${REACTOS_BINARY_DIR}/native.exe")
set(NTDLL_IMAGE "${REACTOS_BINARY_DIR}/ntdll.dll")
set(SMSS_IMAGE "${REACTOS_BINARY_DIR}/smss.exe")
set(NTDLL_SPEC "${REACTOS_SOURCE_DIR}/dll/ntdll/def/ntdll.spec")
add_custom_command(
    OUTPUT ntdll_imports.lib
    BYPRODUCTS ntdll_imports.def
    COMMAND native-spec2def -n=ntdll.dll -a=loongarch64 --implib "--version=${DLL_EXPORT_VERSION}"
            -d=ntdll_imports.def "${NTDLL_SPEC}"
    COMMAND "${LLVM_DLLTOOL}" -m loongarch64 -d ntdll_imports.def -l ntdll_imports.lib
    DEPENDS native-spec2def "${NTDLL_SPEC}" "${LLVM_DLLTOOL}"
    VERBATIM)
add_custom_command(
    OUTPUT smss.res
    BYPRODUCTS smss.i
    COMMAND "${CMAKE_C_COMPILER}" --target=loongarch64-pc-windows-msvc -E -x c -DRC_INVOKED -D__LIBERNT__
            "-I${SDK}" "-I${SDK}/psdk" "-I${REACTOS_BINARY_DIR}/sdk/include/psdk"
            "-I${REACTOS_BINARY_DIR}/sdk/include/libernt" "-I${SDK}/crt" "-I${SDK}/vcruntime"
            -MD -MF smss.d -MT smss.res "${SMSS_DIR}/smss.rc" -o smss.i
    COMMAND "${LLVM_RC}" /no-preprocess /fo smss.res smss.i
    DEPENDS xdk "${SMSS_DIR}/smss.rc" "${CMAKE_C_COMPILER}" "${LLVM_RC}"
    DEPFILE smss.d
    VERBATIM)
add_custom_command(
    OUTPUT "${SMSS_IMAGE}"
    COMMAND "${LLD_LINK}" /subsystem:native /entry:NtProcessStartup /nodefaultlib /machine:loongarch64
            "/out:${SMSS_IMAGE}" $<TARGET_OBJECTS:smss_objects> $<TARGET_OBJECTS:native_startup> $<TARGET_OBJECTS:smlib> smss.res ntdll_imports.lib
    DEPENDS smss_objects native_startup smlib $<TARGET_OBJECTS:smss_objects> $<TARGET_OBJECTS:native_startup> $<TARGET_OBJECTS:smlib> smss.res ntdll_imports.lib "${LLD_LINK}"
    COMMAND_EXPAND_LISTS
    VERBATIM)
add_custom_target(smss DEPENDS "${SMSS_IMAGE}")
set(NATIVE_RTL RtlGetCurrentPeb RtlGetNtVersionNumbers RtlNormalizeProcessParams
    RtlVirtualUnwind RtlVirtualUnwind2 KiUserExceptionDispatcher __C_specific_handler RtlValidSid
    RtlCreateEnvironment RtlDestroyEnvironment RtlSetEnvironmentVariable RtlQueryEnvironmentVariable_U
    RtlExpandEnvironmentStrings_U RtlCreateProcessParameters RtlDestroyProcessParameters
    RtlDosPathNameToNtPathName_U RtlDosSearchPath_U RtlQueryRegistryValues
    RtlCreateHeap RtlDestroyHeap RtlAllocateHeap RtlFreeHeap RtlReAllocateHeap RtlSizeHeap RtlGetProcessHeaps RtlWalkHeap
    RtlQueryHeapInformation
    RtlInitializeCriticalSection RtlEnterCriticalSection RtlLeaveCriticalSection RtlDeleteCriticalSection RtlTryEnterCriticalSection
    RtlUnicodeStringToAnsiString RtlAnsiStringToUnicodeString RtlFreeAnsiString RtlFreeUnicodeString RtlCreateUnicodeString
    RtlAllocateAndInitializeSid RtlFreeSid RtlAddAccessAllowedAce RtlAddMandatoryAce RtlValidAcl
    DbgPrint DbgPrintEx RtlAssert RtlWalkFrameChain
    RtlCreateSecurityDescriptor RtlSetDaclSecurityDescriptor RtlSetSaclSecurityDescriptor
    RtlInitializeSid RtlLengthSid RtlCreateAcl RtlGetAce
    sprintf _swprintf _vsnprintf _vsnwprintf
    RtlInitUnicodeString RtlAppendUnicodeToString RtlAppendUnicodeStringToString RtlInitAnsiString RtlUnicodeStringToInteger
    RtlInitNlsTables RtlResetRtlTranslations RtlUpcaseUnicodeChar RtlEqualUnicodeString
    RtlCompareUnicodeString RtlPrefixUnicodeString memcmp strcmp _stricmp _wcsicmp _wcsupr memcpy memmove memset wcscpy wcslen wcsstr)
list(JOIN NATIVE_RTL "," NATIVE_RTL_SYMBOLS)
list(TRANSFORM NATIVE_RTL PREPEND "/export:" OUTPUT_VARIABLE NATIVE_RTL_EXPORTS)
add_native_object(ntdll_routines "DllMain,${NATIVE_RTL_SYMBOLS}" boot_ldr ntdll_rtl native_rtl params_rtl blrtl libcntpr)
add_custom_command(
    OUTPUT context.obj
    COMMAND "${CMAKE_C_COMPILER}" --target=loongarch64-pc-windows-msvc -mno-lsx
            -c "${RTL}/loongarch64/context.S" -o context.obj
    DEPENDS "${RTL}/loongarch64/context.S" "${RTL}/loongarch64/float.inc" "${CMAKE_C_COMPILER}"
    VERBATIM)
add_custom_command(
    OUTPUT "${NTDLL_IMAGE}" ntdll.lib
    BYPRODUCTS ntdll.obj
    COMMAND "${CMAKE_C_COMPILER}" --target=loongarch64-pc-windows-msvc -mno-lsx
            "-I${CMAKE_CURRENT_SOURCE_DIR}/tests" "-I${REACTOS_SOURCE_DIR}/ntos/include" "-I${SDK}/psdk"
            -include sdkddkver.h "-DNTDDI_VERSION=${REACTOS_TARGET_NTDDI}"
            -c "${REACTOS_SOURCE_DIR}/ntos/ntdll.S" -o ntdll.obj
    COMMAND "${LLD_LINK}" /dll /entry:DllMain /subsystem:native /nodefaultlib /machine:loongarch64
            "/out:${NTDLL_IMAGE}" /implib:ntdll.lib /export:NtGetCurrentProcessorNumber
            /export:NtQuerySystemInformation /export:ZwQuerySystemInformation
            /export:NtContinue /export:ZwContinue /export:DbgBreakPoint
            /export:NtTerminateProcess /export:ZwTerminateProcess
            /export:NtOpenFile /export:ZwOpenFile /export:NtReadFile /export:ZwReadFile
            /export:NtQueryInformationFile /export:ZwQueryInformationFile
            /export:NtQueryAttributesFile /export:ZwQueryAttributesFile
            /export:NtOpenKey /export:ZwOpenKey /export:NtClose /export:ZwClose
            /export:NtQueryValueKey /export:ZwQueryValueKey /export:NtEnumerateValueKey /export:ZwEnumerateValueKey
            /export:NtAllocateVirtualMemory /export:ZwAllocateVirtualMemory
            /export:NtProtectVirtualMemory /export:ZwProtectVirtualMemory
            /export:NtQueryVirtualMemory /export:ZwQueryVirtualMemory
            /export:NtFreeVirtualMemory /export:ZwFreeVirtualMemory
            /export:NtQuerySystemTime /export:ZwQuerySystemTime /export:NtQueryPerformanceCounter /export:ZwQueryPerformanceCounter
            /export:ZwGetCurrentProcessorNumber /export:RtlCaptureContext ${NATIVE_RTL_EXPORTS}
            ntdll.obj ntdll_routines.obj context.obj
    DEPENDS ntdll_routines.obj context.obj "${REACTOS_SOURCE_DIR}/ntos/ntdll.S" "${REACTOS_SOURCE_DIR}/ntos/include/sysfuncs.h"
            tests/syscalls.inc "${SDK}/psdk/sdkddkver.h" "${CMAKE_C_COMPILER}" "${LLD_LINK}"
    VERBATIM)
add_custom_target(ntdll DEPENDS "${NTDLL_IMAGE}" ntdll.lib)
add_custom_command(
    OUTPUT "${NATIVE_TEST}"
    BYPRODUCTS native.obj
    COMMAND "${CMAKE_C_COMPILER}" --target=loongarch64-pc-windows-msvc -mno-lsx
            -c "${CMAKE_CURRENT_SOURCE_DIR}/tests/native.S" -o native.obj
    COMMAND "${LLD_LINK}" /subsystem:native /entry:KiNativeProbeStart /nodefaultlib /machine:loongarch64
            "/out:${NATIVE_TEST}" native.obj session_probe.obj $<TARGET_OBJECTS:native_user> $<TARGET_OBJECTS:native_startup> ntdll.lib
    DEPENDS tests/native.S session_probe.obj native_user native_startup $<TARGET_OBJECTS:native_user> $<TARGET_OBJECTS:native_startup> ntdll.lib "${CMAKE_C_COMPILER}" "${LLD_LINK}"
    COMMAND_EXPAND_LISTS
    VERBATIM)
add_custom_target(bootmgr DEPENDS bootmgfw)
add_custom_target(bootloader DEPENDS bootmgfw winload)
set(OS_VOLUME "${IMAGE}@@1048576")
set(ESP "${IMAGE}@@34603008")
set(HIVE_INF "${REACTOS_SOURCE_DIR}/image/data/hivesys.inf" "${REACTOS_SOURCE_DIR}/image/data/hivent10.inf")
add_custom_command(
    OUTPUT system
    COMMAND native-mkhive -h:SYSTEM "-d:${CMAKE_CURRENT_BINARY_DIR}" ${HIVE_INF}
    DEPENDS native-mkhive ${HIVE_INF}
    VERBATIM)
set(NLS_DIR "${REACTOS_SOURCE_DIR}/media/nls")
set(NLS_FILES "${NLS_DIR}/l_intl.nls")
foreach(cp 1252 437)
    add_custom_command(
        OUTPUT c_${cp}.nls
        COMMAND native-txt2nls "${NLS_DIR}/src/c_${cp}.txt" c_${cp}.nls
        DEPENDS native-txt2nls "${NLS_DIR}/src/c_${cp}.txt"
        VERBATIM)
    list(APPEND NLS_FILES "${CMAKE_CURRENT_BINARY_DIR}/c_${cp}.nls")
endforeach()
add_custom_command(
    OUTPUT "${IMAGE}"
    COMMAND native-mkdiskimg -o "${IMAGE}" -gpt
            -blank 65536 -start 2048 -name LIBERNT -guid ebd0a0a2-b9e5-4433-87c0-68b6b72699c7
            -blank 32768 -start 67584 -name SYSTEM -guid c12a7328-f81f-11d2-ba4b-00a0c93ec93b
    COMMAND "${MFORMAT}" -i "${OS_VOLUME}" -T 65536 -H 2048 -v LIBERNT ::
    COMMAND "${MFORMAT}" -i "${ESP}" -T 32768 -H 67584 -v SYSTEM ::
    COMMAND "${MMD}" -i "${ESP}" ::/EFI ::/EFI/BOOT ::/EFI/LiberNT ::/EFI/LiberNT/Boot
    COMMAND "${MMD}" -i "${OS_VOLUME}" ::/LiberNT ::/LiberNT/System32 ::/LiberNT/System32/config
    COMMAND "${MCOPY}" -i "${OS_VOLUME}" system ::/LiberNT/System32/config/SYSTEM
    COMMAND "${MCOPY}" -i "${OS_VOLUME}" ${NLS_FILES} ::/LiberNT/System32/
    COMMAND "${MCOPY}" -i "${ESP}" "$<TARGET_FILE:bootmgfw>" ::/EFI/BOOT/BOOTLOONGARCH64.EFI
    COMMAND "${MCOPY}" -i "${ESP}" "$<TARGET_FILE:winload>" ::/EFI/LiberNT/Boot/winload.efi
    COMMAND "${MCOPY}" -i "${OS_VOLUME}" "$<TARGET_FILE:ntoskrnl>" ::/LiberNT/System32/ntoskrnl.exe
    COMMAND "${MCOPY}" -i "${OS_VOLUME}" "${HAL_IMAGE}" ::/LiberNT/System32/hal.dll
    COMMAND "${MCOPY}" -i "${OS_VOLUME}" "${NTDLL_IMAGE}" ::/LiberNT/System32/ntdll.dll
    COMMAND "${MCOPY}" -i "${OS_VOLUME}" "${NATIVE_TEST}" ::/LiberNT/System32/native.exe
    COMMAND "${MCOPY}" -i "${OS_VOLUME}" "${SMSS_IMAGE}" ::/LiberNT/System32/smss.exe
    DEPENDS native-mkdiskimg "${NATIVE_TEST}" "${NTDLL_IMAGE}" "${SMSS_IMAGE}" system ${NLS_FILES} bootmgfw winload ntoskrnl "${HAL_IMAGE}"
    VERBATIM)
add_custom_target(liberntimg ALL DEPENDS "${IMAGE}")

set(HOST_TEST_BUILD_DIR "${REACTOS_BINARY_DIR}/host-tests")
add_custom_target(check_native_objects
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test.py" --objects "${READOBJ}"
            $<TARGET_OBJECTS:ntdll_core> $<TARGET_OBJECTS:rtl_runtime> $<TARGET_OBJECTS:smss_objects> $<TARGET_OBJECTS:native_startup> $<TARGET_OBJECTS:smlib>
    DEPENDS test.py ntdll_core rtl_runtime smss_objects native_startup smlib "${READOBJ}"
    COMMAND_EXPAND_LISTS
    VERBATIM)
add_custom_target(host_tests
    COMMAND "${CMAKE_COMMAND}" -S "${REACTOS_SOURCE_DIR}/submodules/host-tests"
            -B "${HOST_TEST_BUILD_DIR}" -G Ninja --log-level=WARNING
            "-DCMAKE_C_COMPILER:FILEPATH=${HOST_CLANG}" "-DREACTOS_BINARY_DIR:PATH=${REACTOS_BINARY_DIR}"
            -DBUILD_TESTING=ON -DHOST_TEST_BOOTLOADER=ON
    COMMAND "${CMAKE_COMMAND}" --build "${HOST_TEST_BUILD_DIR}" --parallel 4
            --target bootloader_loongarch64_uefi bootloader_hive_value_data bootloader_nls mm_loongarch64_bootmap mm_bootalloc rtl_loongarch64_unwind
                     mm_loongarch64 mm_arm64 mm_amd64 mm_i386
    COMMAND "${CMAKE_CTEST_COMMAND}" --test-dir "${HOST_TEST_BUILD_DIR}"
            -R "^(bootloader[.](loongarch64_uefi|hive_value_data|nls_pages|nls_sizes)|mm_loongarch64[.].*|mm_(amd64|arm64|i386)[.](vm|fault|sys|pagetable)|mm_loongarch64_bootmap|mm_bootalloc[.].*|rtl_loongarch64_unwind)$" --no-tests=error --output-on-failure
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test.py" "${READOBJ}" "${IMAGE}" "${MTYPE}" "${CMAKE_C_COMPILER}" "$<TARGET_FILE:native-widl>"
    DEPENDS test.py
    USES_TERMINAL
    VERBATIM)
add_dependencies(host_tests liberntimg sdk_tests check_native_objects)

set(TEST_IMAGE "${REACTOS_BINARY_DIR}/images/apps.img")
add_custom_command(
    OUTPUT "${TEST_IMAGE}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${REACTOS_BINARY_DIR}/images"
    COMMAND "${MFORMAT}" -i "${TEST_IMAGE}" -C -T 8192 -v TESTS ::
    COMMAND "${MMD}" -i "${TEST_IMAGE}" ::/EFI ::/EFI/BOOT
    COMMAND "${MCOPY}" -i "${TEST_IMAGE}" "$<TARGET_FILE:sdk_tests>" ::/EFI/BOOT/BOOTLOONGARCH64.EFI
    DEPENDS sdk_tests
    VERBATIM)

function(add_uefi_check target disk marker)
    add_custom_target(${target}
        COMMAND "${CMAKE_COMMAND}" -E env ROS_VM_NO_REBUILD=1 ROS_VM_GDB_DUMP=0
                ROS_QEMU_DISPLAY=none "ROS_VM_LOG_FILE=${REACTOS_BINARY_DIR}/serial.log"
                "ROS_VM_IMG=${disk}" "ROS_VM_SUCCESS_MARKER=${marker}"
                "${Python3_EXECUTABLE}" "${REACTOS_SOURCE_DIR}/scripts/vm_monitor.py"
                --img --smp 1 --timeout 30 --stall 6
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test.py" ${ARGN} serial.log
        WORKING_DIRECTORY "${REACTOS_BINARY_DIR}"
        DEPENDS "${disk}"
        USES_TERMINAL
        VERBATIM)
endfunction()

add_uefi_check(check_sdk "${TEST_IMAGE}" "LA64 memory access passed" --sdk)
add_uefi_check(check_boot "${IMAGE}" "LA64 user mappings released")
add_dependencies(check_boot host_tests check_sdk)
