
include(${LIBERNT_SOURCE_DIR}/sdk/cmake/wow64guest.cmake)
wow64_guest_spec(NTDLL_SPEC def/ntdll.spec)
spec2def(ntdll.dll ${NTDLL_SPEC} ADD_IMPORTLIB)
spec2def(ntdll_chpe.dll chpebridge.spec ADD_IMPORTLIB)

# Link GCC stack protector lib
if (STACK_PROTECTOR)
    target_link_libraries(libntdll INTERFACE gcc_ssp_nt)
endif()

add_definitions(
    -D__NTDLL__
    -D_NTOSKRNL_
    -DCRTDLL
    -DNTDDI_VERSION=${LIBERNT_TARGET_NTDDI})

include_directories(
    BEFORE include
    ${LIBERNT_SOURCE_DIR}/sdk/include/libernt/subsys
    ${LIBERNT_SOURCE_DIR}/sdk/lib/cryptlib
    ${LIBERNT_SOURCE_DIR}/sdk/lib/3rdparty/symcrypt/inc)

# The other architectures unwind the stack in the shared runtime library
if(ARCH MATCHES "^(i386|arm|arm64)$")
    set(FRAME_CHAIN_SOURCE rtl/framechain.c)
endif()

add_library(rtl_um OBJECT
    ${FRAME_CHAIN_SOURCE}
    rtl/bootstatus.c
    rtl/atomhandles.c
    rtl/dllredirect.c
    rtl/heapsupp.c
    rtl/importhash.c
    rtl/imageheader.c
    rtl/resourcesearch.c
    rtl/usersupp.c
    rtl/nlstables.c
    rtl/tokenmembership.c
    rtl/tracememory.c
    rtl/uilist.c
    rtl/version.c)
target_link_libraries(rtl_um apisets ${PSEH_LIB})
add_dependencies(rtl_um psdk)

# On NT6+ this is used by advapi32
add_library(etwtrace
    etw/provider.c
    etw/trace.c)
target_link_libraries(etwtrace ${PSEH_LIB})
add_dependencies(etwtrace psdk)

list(APPEND SOURCE
    alpc.c
    rtl/capability.c
    dbg/dbgui.c
    ldr/dllname.c
    ldr/ldrattach.c
    ldr/ldrcall.c
    ldr/ldrchecksum.c
    ldr/ldrcfg.c
    ldr/ldrcompat.c
    ldr/ldrcookie.c
    ldr/ldrcor.c
    ldr/ldrdelay.c
    ldr/ldrdll.c
    ldr/ldremul.c
    ldr/ldrentry.c
    ldr/ldrfind.c
    ldr/ldrguard.c
    ldr/ldrimgidx.c
    ldr/ldrload.c
    ldr/ldrlock.c
    ldr/ldrmap.c
    ldr/ldrname.c
    ldr/ldrnotify.c
    ldr/ldrmui.c
    ldr/ldroptions.c
    ldr/ldrparams.c
    ldr/ldrpath.c
    ldr/ldrpe.c
    ldr/ldrproc.c
    ldr/ldrprocess.c
    ldr/ldrquery.c
    ldr/ldrrelease.c
    ldr/ldrddag.c
    ldr/ldrunload.c
    ldr/ldrshim.c
    ldr/ldrshimdata.c
    ldr/ldrstart.c
    ldr/ldrthread.c
    ldr/ldrtls.c
    ldr/ldrwow64.c
    ldr/verifier.c
    rtl/barrier.c
    rtl/exit.c
    rtl/mui.c
    rtl/nls.c
    rtl/package.c
    rtl/placeholder.c
    rtl/reflect.c
    rtl/secmem.c
    rtl/sku.c
    rtl/telemetry.c
    rtl/transaction.c
    rtl/userpfn.c
    rtl/debugprint.c
    rtl/encodepointer.c
    rtl/processparams.c
    rtl/userstack.c
    rtl/userthread.c
    rtl/wnf.c
    rtl/time.c
    rtl/virtual.c
    rtl/xstate.c
    rtl/xstate_wow64.c)

set_source_files_properties(rtl/capability.c PROPERTIES
    COMPILE_DEFINITIONS "__WINE_PE_BUILD;SYMCRYPT_PLATFORM_WINE=1")

list(APPEND SOURCE wow64.c)

if(ARCH STREQUAL "i386")
    list(APPEND ASM_SOURCE dispatch/i386/dispatch.S)
elseif(ARCH STREQUAL "amd64")
    list(APPEND ASM_SOURCE
        dispatch/amd64/dispatch.S
        compat/amd64/msys2.S)
    list(APPEND SOURCE dispatch/amd64/callback.c)
elseif(ARCH STREQUAL "arm")
    list(APPEND ASM_SOURCE dispatch/arm/dispatch.S)
elseif(ARCH STREQUAL "arm64")
    list(APPEND ASM_SOURCE
        dispatch/arm64/dispatch.S
        ldr/arm64/guardcheck.S
        ${LIBERNT_SOURCE_DIR}/sdk/lib/crt/string/arm64/memcpy-advsimd.S
        ${LIBERNT_SOURCE_DIR}/sdk/lib/crt/string/arm64/memset.S
        ${LIBERNT_SOURCE_DIR}/sdk/lib/crt/string/arm64/strcpy.S
        ${LIBERNT_SOURCE_DIR}/sdk/lib/crt/string/arm64/wcscmp.S)
    list(APPEND SOURCE dispatch/dispatch.c)
elseif(ARCH STREQUAL "riscv64")
    list(APPEND ASM_SOURCE dispatch/riscv64/dispatch.S)
    list(APPEND SOURCE
        dispatch/dispatch.c
        rtl/riscv64/rtlexcpt.c)
elseif(ARCH STREQUAL "ppc")
    list(APPEND ASM_SOURCE dispatch/ppc/dispatch.S)
    list(APPEND SOURCE
        dispatch/dispatch.c
        rtl/ppc/rtlexcpt.c)
elseif(ARCH STREQUAL "alpha")
    list(APPEND SOURCE
        dispatch/dispatch.c
        rtl/alpha/rtlsup.c)
endif()

if(ARCH STREQUAL "amd64")
    list(APPEND SOURCE ldr/amd64/scp.c)
else()
    list(APPEND SOURCE ldr/noscp.c)
endif()

if(ARCH STREQUAL "riscv64")
    list(APPEND SOURCE ldr/riscv64/emulation.c)
else()
    list(APPEND SOURCE ldr/noemulation.c)
endif()

if(ARCH STREQUAL "arm64")
    list(APPEND SOURCE rtl/arm64/perfctr.c)
elseif(ARCH STREQUAL "riscv64")
    list(APPEND SOURCE rtl/riscv64/perfctr.c)
else()
    list(APPEND SOURCE rtl/noperfctr.c)
endif()

if(ARCH STREQUAL "arm64")
    list(APPEND SOURCE rtl/arm64/remotecall.c)
else()
    list(APPEND SOURCE rtl/noremotecall.c)
endif()

if(MSVC AND ARCH STREQUAL "arm64")
    list(APPEND ASM_SOURCE arm64/chpe_msvc.S)
endif()

add_asm_files(ntdll_asm ${ASM_SOURCE})

list(APPEND PCH_SKIP_SOURCE
    ${CMAKE_CURRENT_BINARY_DIR}/ntdll_stubs.c)

if(ARCH STREQUAL "arm64")
    list(APPEND SOURCE
        arm64/ehandler.c
        arm64/stubs.c
        chpe.c
        chpewrap.c)
else()
    list(APPEND SOURCE ldr/nohybrid.c)
endif()

add_library(ntdll MODULE
    ${SOURCE}
    ${ntdll_asm}
    ${PCH_SKIP_SOURCE}
    def/ntdll.rc
    ${CMAKE_CURRENT_BINARY_DIR}/ntdll.def)

set_module_type(ntdll win32dll ENTRYPOINT 0)
if(WOW64_I386_RUNTIME)
    target_compile_definitions(ntdll PRIVATE WOW64_I386_RUNTIME)
    target_compile_definitions(rtl_um PRIVATE WOW64_I386_RUNTIME)
endif()
#############################################
## HACK FOR MSVC COMPILATION WITH win32dll ##
set_subsystem(ntdll console)
################# END  HACK #################

target_link_libraries(ntdll ntdllsys smlib etwtrace csrlib rtl rtl_um libcntpr setjmp uuid symcrypt ${PSEH_LIB})
if(MSVC AND ARCH STREQUAL "arm64")
    target_link_libraries(ntdll chkstk)
endif()
target_link_libraries(ntdll cryptlib)

if (STACK_PROTECTOR)
    target_link_libraries(ntdll gcc_ssp_nt)
endif()

add_pch(ntdll include/ntdll.h "${PCH_SKIP_SOURCE}")
add_dependencies(ntdll ntstatus asm)
add_cd_file(TARGET ntdll DESTINATION libernt/system32 NO_CAB FOR all)

if(ARM64EC_RUNTIME)
    include_directories(${LIBERNT_SOURCE_DIR}/ntos/include)
    add_arm64ec_x64_source(NTDLL_CHPE_X64_SOURCE chpebridge_x64.c)
endif()

add_library(ntdll_chpe MODULE EXCLUDE_FROM_ALL
    chpebridge.c
    ${NTDLL_CHPE_X64_SOURCE}
    ${CMAKE_CURRENT_BINARY_DIR}/ntdll_chpe.def)
target_include_directories(ntdll_chpe PRIVATE ${LIBERNT_SOURCE_DIR}/sdk/lib/cryptlib)
if(ARM64EC_RUNTIME)
    target_sources(ntdll_chpe PRIVATE
        chpedynfntbl.c
        chpeunwind.c)
endif()
set_module_type(ntdll_chpe win32dll ENTRYPOINT 0)
add_importlibs(ntdll_chpe ntdll)
add_dependencies(ntdll_chpe psdk)

# Newer VS versions link to _ftol2 / _ftoul2_legacy
if(MSVC AND ARCH STREQUAL "i386")
    target_link_libraries(libntdll ftol2)
endif()
