# PROJECT:     LiberNT Win32 Base API
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build of kernel32.dll
# COPYRIGHT:   Copyright 2026 LiberNT

add_definitions(-D_KERNEL32_)
include_directories(${LIBERNT_SOURCE_DIR}/sdk/include/libernt/subsys)

include(${LIBERNT_SOURCE_DIR}/sdk/cmake/wow64guest.cmake)
wow64_guest_spec(KERNEL32_SPEC kernel32.spec)
spec2def(kernel32.dll ${KERNEL32_SPEC} ADD_IMPORTLIB)

# Code that kernelbase has too
add_library(kernel32_shared
    client/lasterror.c
    client/werreg.c
    winnls/string/calendar.c
    winnls/string/japanese.c)
target_link_libraries(kernel32_shared PRIVATE pseh)
add_dependencies(kernel32_shared psdk)

# These include client/k32_api.h, which has only a part of k32.h
set(KERNEL32_API_SOURCE
    client/ApplicationRecovery.c
    client/ApplicationRestart.c
    client/CheckElevationEnabled.c
    client/CompareObjectHandles.c
    client/DelayLoadFailureHook.c
    client/DepPolicy.c
    client/DiscardVirtualMemory.c
    client/DllDirectory.c
    client/DynamicTimeZone.c
    client/FirefoxCompat.c
    client/firmware.c
    client/GetActiveProcessorCount.c
    client/GetEnabledXStateFeatures.c
    client/GetLogicalProcessorInformationEx.c
    client/GetOverlappedResultEx.c
    client/GetProcessGroupAffinity.c
    client/onetime.c
    client/Packages.c
    client/PrefetchVirtualMemory.c
    client/ProcessInformation.c
    client/ProcessMitigationPolicy.c
    client/ProcThreadAttributeList.c
    client/SetDefaultDllDirectories.c
    client/SetFileInformationByHandle.c
    client/SetProcessValidCallTargets.c
    client/ThreadGroupAffinity.c)
set_source_files_properties(${KERNEL32_API_SOURCE} PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

list(APPEND SOURCE
    client/appcert.c
    client/appcompat.c
    client/atomnames.c
    client/binarytype.c
    client/clock.c
    client/compname.c
    client/cputime.c
    client/createansi.c
    client/createproc.c
    client/debugger.c
    client/dllmain.c
    client/dosdev.c
    client/envsize.c
    client/except.c
    client/faultlog.c
    client/fiber.c
    client/finalpath.c
    client/handle.c
    client/imagename.c
    client/loader.c
    client/loadstring.c
    client/memorynotify.c
    client/mui.c
    client/numa.c
    client/objects.c
    client/pathnames.c
    client/performance.c
    client/power.c
    client/privatens.c
    client/procattr.c
    client/procchild.c
    client/procexit.c
    client/procinfo.c
    client/procmem.c
    client/safer.c
    client/scale.c
    client/searchpath.c
    client/sessionpath.c
    client/startup.c
    client/systeminfo.c
    client/thread.c
    client/timerperiod.c
    client/timezone.c
    client/toolhelp.c
    client/uilanguage.c
    client/ums.c
    client/variables.c
    client/verifyversion.c
    client/virtualmemory.c
    wine/actctx.c
    wine/comm.c
    wine/heap.c
    wine/locale.c
    wine/lzexpand.c
    wine/profile.c
    wine/res.c
    wine/sync.c
    client/file/backup.c
    client/file/completion.c
    client/file/control.c
    client/file/copying.c
    client/file/copyrestart.c
    client/file/copymove.c
    client/file/create.c
    client/file/deletion.c
    client/file/directory.c
    client/file/drives.c
    client/file/enumeration.c
    client/file/fileid.c
    client/file/filenames.c
    client/file/hfile.c
    client/file/links.c
    client/file/messageslot.c
    client/file/metadata.c
    client/file/mntpoint.c
    client/file/moving.c
    client/file/replace.c
    client/file/nameconversion.c
    client/file/notification.c
    client/file/rangelock.c
    client/file/symlink.c
    client/file/tape.c
    client/file/transact.c
    client/file/transfer.c
    client/file/volume.c
    winnls/string/caldate.c
    winnls/string/codepage.c
    winnls/string/text.c
    k32.h)

if(MSVC)
    # C4146: the unary minus of an unsigned value is meant
    set_source_files_properties(wine/res.c PROPERTIES COMPILE_OPTIONS "/wd4146")
endif()

if(ARCH STREQUAL "i386")
    list(APPEND ASM_SOURCE
        client/i386/fiber.S)
    list(APPEND SOURCE
        client/i386/emuwork.c
        client/i386/fiberinit.c
        client/i386/unwind.c)
elseif(ARCH STREQUAL "amd64")
    list(APPEND ASM_SOURCE
        client/amd64/fiber.S)
    list(APPEND SOURCE
        client/amd64/emuwork.c
        client/amd64/fiberinit.c
        client/amd64/unwind.c)
elseif(ARCH STREQUAL "arm")
    list(APPEND SOURCE
        client/arm/emuwork.c
        client/arm/fiber.c
        client/nounwind.c)
elseif(ARCH STREQUAL "arm64")
    list(APPEND SOURCE
        client/arm64/emuwork.c
        client/arm64/fiber.c)
    if(ARM64EC_RUNTIME)
        list(APPEND SOURCE
            client/nounwind.c)
    else()
        list(APPEND SOURCE
            client/arm64/unwind.c)
    endif()
elseif(ARCH STREQUAL "riscv64")
    list(APPEND SOURCE
        client/riscv64/emuwork.c
        client/riscv64/fiber.c
        client/riscv64/unwind.c)
elseif(ARCH STREQUAL "ppc")
    list(APPEND SOURCE
        client/ppc/emuwork.c
        client/ppc/fiber.c
        client/nounwind.c)
elseif(ARCH STREQUAL "alpha")
    list(APPEND SOURCE
        client/ppc/emuwork.c
        client/alpha/fiber.c
        client/nounwind.c)
endif()

add_asm_files(kernel32_asm ${ASM_SOURCE})
add_library(kernel32 MODULE
    ${SOURCE}
    ${KERNEL32_API_SOURCE}
    ${kernel32_asm}
    kernel32.rc
    ${CMAKE_CURRENT_BINARY_DIR}/kernel32_stubs.c
    ${CMAKE_CURRENT_BINARY_DIR}/kernel32.def)

set_module_type(kernel32 win32dll ENTRYPOINT DllMain 12)
# The MSVC build does not link with the subsystem of win32dll
set_subsystem(kernel32 console)

target_link_libraries(kernel32 psapi_static kernel32_shared wine chkstk symz ${PSEH_LIB})
add_importlibs(kernel32 kernelbase ntdll)
add_pch(kernel32 k32.h SOURCE)
if(CLANG_NATIVE_SEH AND CMAKE_C_COMPILER_ID STREQUAL "Clang" AND NOT USE_DUMMY_PSEH)
    set_property(SOURCE client/except.c client/faultlog.c PROPERTY SKIP_PRECOMPILE_HEADERS ON)
    set_property(SOURCE client/except.c client/faultlog.c APPEND PROPERTY COMPILE_OPTIONS -Xclang -fasync-exceptions)
endif()
add_dependencies(kernel32 psdk asm errcodes
    errcodes_bg_message_resources
    errcodes_de_message_resources
    errcodes_ja_message_resources
    errcodes_pl_message_resources
    errcodes_ro_message_resources
    errcodes_ru_message_resources
    errcodes_zh_cn_message_resources
    errcodes_zh_tw_message_resources)
add_cd_file(TARGET kernel32 DESTINATION libernt/system32 FOR all)

wow64_guest_transition(kernel32)
if(WOW64_I386_RUNTIME AND ARCH STREQUAL "i386")
    target_compile_definitions(kernel32 PRIVATE WOW64_I386_RUNTIME)
endif()
