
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
    client/GetOverlappedResultEx.c
    client/GetFileInformationByHandleEx.c
    client/GetFinalPathNameByHandle.c
    client/GetLogicalProcessorInformationEx.c
    client/GetNamedPipeClientProcessId.c
    client/GetProcessGroupAffinity.c
    client/GetTickCount64.c
    client/InitOnce.c
    client/Packages.c
    client/ProcThreadAttributeList.c
    client/PrefetchVirtualMemory.c
    client/ProcessInformation.c
    client/ProcessMitigationPolicy.c
    client/SetDefaultDllDirectories.c
    client/SetFileInformationByHandle.c
    client/SetProcessValidCallTargets.c
    client/sync.c
    client/ThreadDescription.c
    client/ThreadGroupAffinity.c
    client/threadpool.c
    client/api.c)

set_source_files_properties(${KERNEL32_API_SOURCE} PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
set_source_files_properties(client/firmware.c PROPERTIES COMPILE_DEFINITIONS NTDDI_VERSION=${REACTOS_TARGET_NTDDI})

add_definitions(-D_KERNEL32_)
include_directories(${REACTOS_SOURCE_DIR}/sdk/include/libernt/subsys)
spec2def(kernel32.dll kernel32.spec ADD_IMPORTLIB)

add_library(kernel32_shared
    client/shared_utils.c
    client/file/fileutils.c
    client/werreg.c
)
target_link_libraries(kernel32_shared PRIVATE pseh)
add_dependencies(kernel32_shared psdk)

list(APPEND SOURCE
    client/actctx.c
    client/appcache.c
    client/atom.c
    client/atomansi.c
    client/compname.c
    client/cputime.c
    client/debugger.c
    client/dosdev.c
    client/dllmain.c
    client/environ.c
    client/except.c
    client/faultlog.c
    client/fiber.c
    client/handle.c
    client/heapmem.c
    client/job.c
    client/loader.c
    client/mui.c
    client/path.c
    client/pathansi.c
    client/perfcnt.c
    client/power.c
    client/privatens.c
    client/proc.c
    client/procansi.c
    client/loadstring.c
    client/resntfy.c
    client/session.c
    client/synch.c
    client/synchansi.c
    client/sysinfo.c
    client/sysinfoansi.c
    client/time.c
    client/timerperiod.c
    client/timerqueue.c
    client/toolhelp.c
    client/utils.c
    client/thread.c
    client/ums.c
    client/vdm.c
    client/version.c
    client/versionansi.c
    client/virtmem.c
    client/file/backup.c
    client/file/cnotify.c
    client/file/copy.c
    client/file/copyansi.c
    client/file/create.c
    client/file/delete.c
    client/file/deviceio.c
    client/file/dir.c
    client/file/diransi.c
    client/file/disk.c
    client/file/fileinfo.c
    client/file/fileinfoansi.c
    client/file/filemap.c
    client/file/filename.c
    client/file/find.c
    client/file/hardlink.c
    client/file/iocompl.c
    client/file/lfile.c
    client/file/lock.c
    client/file/mailslot.c
    client/file/move.c
    client/file/moveansi.c
    client/file/mntpoint.c
    client/file/mntpointansi.c
    client/file/npipe.c
    client/file/rw.c
    client/file/tape.c
    client/file/transact.c
    client/file/volume.c
    client/file/volumeansi.c
    wine/actctx.c
    wine/comm.c
    wine/lzexpand.c
    wine/muldiv.c
    wine/profile.c
    wine/res.c
    wine/timezone.c
    winnls/string/caldate.c
    winnls/string/casemap.c
    winnls/string/collation.c
    winnls/string/digitmap.c
    winnls/string/fold.c
    winnls/string/japanese.c
    winnls/string/locale.c
    winnls/string/localeansi.c
    winnls/string/lcformat.c
    winnls/string/lcformatansi.c
    winnls/string/lstring.c
    winnls/string/nls.c
    winnls/string/sortkey.c
    k32.h)

if(MSVC)
    # Disable warning C4146: unary minus operator applied to unsigned type, result still unsigned
    set_source_files_properties(wine/res.c PROPERTIES COMPILE_OPTIONS "/wd4146")

    # Disable warning C4267: 'initializing': conversion from 'size_t' to 'DWORD', possible loss of data
    set_source_files_properties(winnls/string/locale.c PROPERTIES COMPILE_OPTIONS "/wd4267")
elseif(CMAKE_C_COMPILER_ID STREQUAL "GNU")
    # Disable warning: 'variable' defined but not used
    set_source_files_properties(winnls/string/locale.c PROPERTIES COMPILE_OPTIONS "-Wno-unused-variable")
endif()

if(ARCH STREQUAL "amd64")
    list(APPEND ASM_SOURCE
        client/amd64/except.S)
else()
    list(APPEND SOURCE
        client/raise.c)
endif()

if(ARCH STREQUAL "i386")
    list(APPEND ASM_SOURCE
        client/i386/fiber.S
        client/i386/thread.S)
    list(APPEND SOURCE
        client/i386/emuwork.c
        client/i386/unwind.c)
elseif(ARCH STREQUAL "amd64")
    list(APPEND ASM_SOURCE
        client/amd64/fiber.S)
    list(APPEND SOURCE
        client/amd64/emuwork.c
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
elseif(ARCH STREQUAL "loongarch64")
    list(APPEND SOURCE
        client/ppc/emuwork.c
        client/loongarch64/fiber.c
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

if(NOT MSVC)
    set_source_files_properties(kernel32.rc PROPERTIES COMPILE_OPTIONS "--codepage=65001")
endif()

set_module_type(kernel32 win32dll ENTRYPOINT DllMain 12)
#############################################
## HACK FOR MSVC COMPILATION WITH win32dll ##
set_subsystem(kernel32 console)
################# END  HACK #################

target_link_libraries(kernel32 psapi_static kernel32_shared wine chkstk symz ${PSEH_LIB})
add_importlibs(kernel32 kernelbase ntdll)
add_pch(kernel32 k32.h SOURCE)
if(CLANG_NATIVE_SEH AND CMAKE_C_COMPILER_ID STREQUAL "Clang" AND NOT USE_DUMMY_PSEH)
    set_property(SOURCE client/except.c client/faultlog.c PROPERTY SKIP_PRECOMPILE_HEADERS ON)
    set_property(SOURCE client/except.c client/faultlog.c APPEND PROPERTY COMPILE_OPTIONS -Xclang -fasync-exceptions)
endif()
add_dependencies(kernel32 psdk errcodes asm)
add_cd_file(TARGET kernel32 DESTINATION reactos/system32 FOR all)

if(WOW64_I386_RUNTIME AND ARCH STREQUAL "i386")
    target_compile_definitions(kernel32 PRIVATE WOW64_I386_RUNTIME)
endif()
