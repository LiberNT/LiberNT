
if(ARCH STREQUAL "i386")
    set(OARCH "i686" CACHE STRING
    "Generate instructions for this CPU type. Specify one of:
     i686, pentium4")
elseif(ARCH STREQUAL "amd64")
    set(OARCH "athlon64" CACHE STRING
    "Generate instructions for this CPU type. Specify one of:
     k8 opteron athlon64 athlon-fx")
elseif(ARCH STREQUAL "arm")
    set(OARCH "armv7-a" CACHE STRING
    "Generate instructions for this CPU type. Specify one of:
     armv5te armv7-a")
elseif(ARCH STREQUAL "arm64")
    # This should not be bumped unless REALLY needed, because (as of 2021)
    # there are still new designs using the original A53 cores w/ armv8.0.
    set(OARCH "armv8-a" CACHE STRING
    "Generate instructions for this CPU type. Specify one of:
     armv8-a armv8.1-a armv8.2-a armv8.3-a armv8.4-a armv8.5-a armv8.6-a")
elseif(ARCH STREQUAL "ppc")
    set(OARCH "604" CACHE STRING
    "Generate instructions for this CPU type. Specify one of:
     601 603 604 750")
elseif(ARCH STREQUAL "riscv64")
    set(OARCH "rv64gc" CACHE STRING
    "Generate instructions for this ISA string or profile. Specify one of:
     rv64gc rva22u64 rva23u64")
endif()

if(ARCH STREQUAL "i386" OR ARCH STREQUAL "amd64")
    set(TUNE "generic" CACHE STRING
    "Which CPU ReactOS should be optimized for.")
elseif(ARCH STREQUAL "arm")
    set(TUNE "generic-armv7-a" CACHE STRING
    "Which CPU ReactOS should be optimized for.")
elseif(ARCH STREQUAL "arm64" OR ARCH STREQUAL "riscv64")
    set(TUNE "generic" CACHE STRING
    "Which CPU ReactOS should be optimized for.")
endif()

set(OPTIMIZE "0" CACHE STRING
"What level of optimization to use.
 0 = Off (-O0)
 1 = Optimize for size (-Os) with some additional options
 2 = Optimize for size (-Os)
 3 = Optimize debugging experience (-Og)
 4 = Optimize (-O1)
 5 = Optimize even more (-O2)
 6 = Optimize yet more (-O3)
 7 = Disregard strict standards compliance (-Ofast)")

set(LTCG FALSE CACHE BOOL
"Whether to build with link-time code generation")

set(KD_DEBUGGER "AUTO" CACHE STRING
"Kernel debugger mode. Specify one of:
 AUTO NONE KDBG EXTERNAL")
set_property(CACHE KD_DEBUGGER PROPERTY STRINGS AUTO NONE KDBG EXTERNAL)

set(KD_DEFAULT_TRANSPORT "KDCOM" CACHE STRING
"Default transport for the external KD protocol. Specify one of:
 KDCOM KDGDB")
set_property(CACHE KD_DEFAULT_TRANSPORT PROPERTY STRINGS KDCOM KDGDB)

set(ENABLE_KD_WATCHDOG FALSE CACHE BOOL
"Whether to enable the KD log-stall watchdog by default")

set(KD_WATCHDOG_TIMEOUT "6" CACHE STRING
"Default KD log-stall watchdog timeout in seconds when enabled")
if(NOT KD_WATCHDOG_TIMEOUT MATCHES "^[0-9]+$" OR
   KD_WATCHDOG_TIMEOUT LESS 5 OR KD_WATCHDOG_TIMEOUT GREATER 3600)
    message(FATAL_ERROR
        "KD_WATCHDOG_TIMEOUT must be an integer between 5 and 3600 seconds")
endif()
if(ENABLE_KD_WATCHDOG)
    set(_KD_LOG_WATCHDOG_DEFAULT_SECONDS ${KD_WATCHDOG_TIMEOUT})
else()
    set(_KD_LOG_WATCHDOG_DEFAULT_SECONDS 0)
endif()

set(GDB FALSE CACHE BOOL
"Whether to use by default KDGDB.DLL instead of KDCOM.DLL for debugging with GDB.
Mainly used for cloud-based ReactOS development using Gitpod and Docker.
If you don't use GDB, don't enable this.")

if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    set(_REACTOS_DEFAULT_DBG TRUE)
else()
    set(_REACTOS_DEFAULT_DBG FALSE)
endif()

set(DBG ${_REACTOS_DEFAULT_DBG} CACHE BOOL
"Whether to compile for debugging.")

set(SEPARATE_DBG TRUE CACHE BOOL
"Whether to generate separate debug symbol files.")

if(CMAKE_BUILD_TYPE STREQUAL "Debug" OR
   CMAKE_BUILD_TYPE STREQUAL "RelWithDebInfo" OR
   SEPARATE_DBG)
    set(_REACTOS_DEFAULT_DEBUG_SYMBOLS TRUE)
else()
    set(_REACTOS_DEFAULT_DEBUG_SYMBOLS FALSE)
endif()

set(WITH_DEBUG_SYMBOLS ${_REACTOS_DEFAULT_DEBUG_SYMBOLS} CACHE BOOL
"Whether to compile debug information.")

if(MSVC)
    set(KDBG FALSE CACHE BOOL
"Whether to compile in the integrated kernel debugger.")
    if(DBG)
        set(_WINKD_ TRUE CACHE BOOL "Whether to compile with the KD protocol.")
    else()
        set(_WINKD_ FALSE CACHE BOOL "Whether to compile with the KD protocol.")
    endif()
else()
    set(KDBG TRUE CACHE BOOL "Whether to compile in the integrated kernel debugger.")
    set(_WINKD_ FALSE CACHE BOOL "Whether to compile with the KD protocol.")
endif()

string(TOUPPER "${KD_DEBUGGER}" _REACTOS_KD_DEBUGGER)
if(NOT _REACTOS_KD_DEBUGGER MATCHES "^(AUTO|NONE|KDBG|EXTERNAL)$")
    message(FATAL_ERROR
        "Unknown KD_DEBUGGER '${KD_DEBUGGER}'; expected AUTO, NONE, KDBG or EXTERNAL")
endif()

string(TOUPPER "${KD_DEFAULT_TRANSPORT}" _REACTOS_KD_DEFAULT_TRANSPORT)
if(NOT _REACTOS_KD_DEFAULT_TRANSPORT MATCHES "^(KDCOM|KDGDB)$")
    message(FATAL_ERROR
        "Unknown KD_DEFAULT_TRANSPORT '${KD_DEFAULT_TRANSPORT}'; expected KDCOM or KDGDB")
endif()

if(_REACTOS_KD_DEBUGGER STREQUAL "NONE")
    set(KDBG FALSE)
    set(_WINKD_ FALSE)
    set(GDB FALSE)
elseif(_REACTOS_KD_DEBUGGER STREQUAL "KDBG")
    set(KDBG TRUE)
    set(_WINKD_ FALSE)
    set(GDB FALSE)
elseif(_REACTOS_KD_DEBUGGER STREQUAL "EXTERNAL")
    set(KDBG FALSE)
    set(_WINKD_ TRUE)
    if(_REACTOS_KD_DEFAULT_TRANSPORT STREQUAL "KDGDB")
        set(GDB TRUE)
    else()
        set(GDB FALSE)
    endif()
elseif(NOT MSVC)
    set(KDBG TRUE)
endif()

if(KDBG AND _REACTOS_KD_DEBUGGER STREQUAL "AUTO" AND (ARCH STREQUAL "i386" OR ARCH STREQUAL "amd64") AND
   NOT EXISTS "${REACTOS_SOURCE_DIR}/submodules/fex-arm64ec/External/zydis/dependencies/zycore/src/API/Memory.c")
    message(STATUS "KDBG: the fex-arm64ec feed is not checked out; building without the integrated debugger. "
        "Run scripts/feeds update fex-arm64ec to build it.")
    set(KDBG FALSE)
endif()

if(KDBG AND _REACTOS_KD_DEBUGGER STREQUAL "AUTO" AND ARCH STREQUAL "ppc")
    set(KDBG FALSE)
endif()

if(GDB)
    if(NOT (ARCH STREQUAL "i386" OR ARCH STREQUAL "amd64" OR ARCH STREQUAL "arm64"))
        message(FATAL_ERROR "KDGDB is only supported on i386, amd64 and arm64")
    endif()
    # KDGDB speaks the KD protocol and replaces the integrated debugger.
    # These deliberately shadow the cache entries set above, so that turning
    # GDB on takes effect even in an already configured build directory.
    set(KDBG FALSE)
    set(_WINKD_ TRUE)
endif()

if(ARCH STREQUAL "ppc" AND _WINKD_)
    message(FATAL_ERROR "The PowerPC external KD transport is unavailable; select KD_DEBUGGER=KDBG or NONE")
endif()
if(ARCH STREQUAL "riscv64" AND _WINKD_)
    message(FATAL_ERROR "The RISC-V external KD transport is unavailable; select KD_DEBUGGER=KDBG or NONE")
endif()

cmake_dependent_option(ENABLE_REMOTE_ASSISTANCE
"Whether to build remote assistance: the relay mode of the network debugger, its key on the
boot screen and the desktop, netassist.exe and the \"Remote assistance\" boot entry.
On in every debug build, CI included; a release build never has it." ON "DBG" OFF)

set(GENERATE_DEPENDENCY_GRAPH FALSE CACHE BOOL
"Whether to create a GraphML dependency graph of DLLs.")

option(ENABLE_CLANG_STATIC_ANALYZER "Add manually started Clang static analyzer targets; normal compilation is unchanged." OFF)
set(CLANG_STATIC_ANALYZER_INCLUDE_ROOTS "" CACHE STRING
    "Source directories included in Clang static analyzer runs; empty means the whole source tree.")
set(CLANG_STATIC_ANALYZER_EXCLUDE_ROOTS "" CACHE STRING
    "Source directories excluded from Clang static analyzer runs.")
set(CLANG_STATIC_ANALYZER_TARGETS "" CACHE STRING
    "Exact CMake targets included in Clang static analyzer runs; empty means no target filter.")
set(CLANG_STATIC_ANALYZER_REPORT_DIR "" CACHE PATH
    "Clang static analyzer report directory; the default is clang-csa in the build directory.")
set(CLANG_STATIC_ANALYZER_JOBS "4" CACHE STRING
    "Parallel Clang static analyzer jobs used by the manual clang-csa target.")
set(CLANG_STATIC_ANALYZER_TIMEOUT "120" CACHE STRING
    "Per-translation-unit Clang static analyzer timeout in seconds; zero disables the timeout.")

cmake_dependent_option(ENABLE_ROSTESTS "Whether to build the ReactOS test suite." OFF
                       "CMAKE_BUILD_TYPE STREQUAL Debug" OFF)

cmake_dependent_option(MESA_LLVMPIPE_FROM_SOURCE
                       "Build BasicRender from source instead of using prebuilt drivers." OFF
                       "ARCH STREQUAL amd64 OR ARCH STREQUAL arm64 OR ARCH STREQUAL i386 OR ARCH STREQUAL riscv64;CMAKE_C_COMPILER_ID STREQUAL Clang;NOT MSVC" OFF)
set(ENABLE_MESA_LLVMPIPE ${MESA_LLVMPIPE_FROM_SOURCE})

option(ENABLE_LNTWEB "Whether to build lntweb.dll, the HTML, CSS and JavaScript view of the web browser
(litehtml and QuickJS). Clang builds only; CI turns it on for its clang release builds." OFF)

# TODO: build the Linux GPU renderer for riscv64
cmake_dependent_option(ENABLE_LXGPU
                       "Whether to build the Linux subsystem GPU renderer (virglrenderer on WGL)." ON
                       "ARCH STREQUAL amd64 OR ARCH STREQUAL arm64" OFF)

cmake_dependent_option(ENABLE_FEX_ARM64EC
                       "Whether to build the optional FEX ARM64EC emulator for running AMD64 binaries on ARM64." ON
                       "ARCH STREQUAL arm64" OFF)

cmake_dependent_option(RISCV64_FAST_MISALIGNED_ACCESS
                       "The target harts perform misaligned scalar loads and stores to main memory in hardware" OFF
                       "ARCH STREQUAL riscv64" OFF)

cmake_dependent_option(RISCV64_VECTOR
                       "The target harts implement the V extension; msvcrt calls its vector routines without runtime dispatch" OFF
                       "ARCH STREQUAL riscv64" OFF)

cmake_dependent_option(ENABLE_FELIX86
                       "Whether to build the optional felix86 emulator for running AMD64 binaries on RISC-V64." ON
                       "ARCH STREQUAL riscv64" OFF)

cmake_dependent_option(ENABLE_NTVDM64
                       "Whether to build the clean-room 64-bit NTVDM64 + WoW16to64 DOS/Win16/DPMI subsystem." ON
                       "ARCH STREQUAL alpha OR ARCH STREQUAL alpha64 OR ARCH STREQUAL amd64 OR ARCH STREQUAL arm64 OR ARCH STREQUAL riscv64" OFF)

cmake_dependent_option(ENABLE_FEX_ARM64EC_TEST_PAYLOADS
                       "Whether to import optional AMD64 diagnostic executables into FEX ARM64EC images." OFF
                       "ARCH STREQUAL arm64 AND ENABLE_FEX_ARM64EC" OFF)

# Set only by the nested build configured from arm64ec.cmake. ARCH deliberately
# remains arm64 so source selection and the kernel architecture never become a
# new global ARM64EC target; the toolchain and user-mode ABI are switched here.
cmake_dependent_option(ARM64EC_RUNTIME
                       "Whether this ARM64 build provides the ARM64EC user runtime for FEX." OFF
                       "ARCH STREQUAL arm64" OFF)

if(DEFINED RPI3VC4_MESA_FROM_SOURCE AND NOT DEFINED MESA_GALLIUM_FROM_SOURCE)
    set(MESA_GALLIUM_FROM_SOURCE "${RPI3VC4_MESA_FROM_SOURCE}" CACHE BOOL
        "Build the Mesa Gallium OpenGL ICD from source")
endif()
set(_mesa_gallium_source_arch FALSE)
if(ARCH STREQUAL "i386" OR ARCH STREQUAL "amd64" OR ARCH STREQUAL "arm64" OR ARCH STREQUAL "riscv64" OR
   (ARCH STREQUAL "arm" AND RPI3_SUPPORT))
    set(_mesa_gallium_source_arch TRUE)
endif()
cmake_dependent_option(MESA_GALLIUM_FROM_SOURCE
                       "Build the Mesa Gallium OpenGL ICD from source" OFF
                       "_mesa_gallium_source_arch;CMAKE_C_COMPILER_ID STREQUAL Clang;NOT MSVC;NOT CMAKE_BUILD_TYPE STREQUAL Release" OFF)
unset(ENABLE_MESA_SOFTPIPE CACHE)
# The Basic Render adapter names these as its Direct3D drivers: without them a WARP device cannot be created.
cmake_dependent_option(MESA_SOFTGPU_D3D
                       "Build the complete BasicRender software stack from source" OFF
                       "ARCH STREQUAL amd64 OR ARCH STREQUAL arm64;CMAKE_C_COMPILER_ID STREQUAL Clang;NOT MSVC;NOT ARM64EC_RUNTIME" OFF)
set(MESA_LLVMPIPE_PAYLOAD "" CACHE FILEPATH "Local LLVMpipe ZIP instead of the release asset")
set(MESA_LLVMPIPE_WOW64_PAYLOAD "" CACHE FILEPATH "Local i386 shared-core ZIP for SysWOW64")
set(BASICRENDER_RELEASE "" CACHE STRING "Override the pinned BasicRender ZIP release")
if(BASICRENDER_RELEASE AND (MESA_LLVMPIPE_PAYLOAD OR MESA_LLVMPIPE_WOW64_PAYLOAD OR
                           MESA_SOFTGPU_D3D OR MESA_LLVMPIPE_FROM_SOURCE))
    message(FATAL_ERROR "Select a BasicRender release, local ZIPs or a source build, not a mixture.")
endif()
set(_mesa_swcore_source OFF)
if(MESA_SOFTGPU_D3D OR MESA_LLVMPIPE_FROM_SOURCE)
    if(MESA_LLVMPIPE_PAYLOAD)
        message(FATAL_ERROR "Select either a BasicRender source build or MESA_LLVMPIPE_PAYLOAD, not both.")
    endif()
    if(NOT EXISTS "${REACTOS_SOURCE_DIR}/submodules/mesa/cmake/softgpu-sdk.cmake")
        message(FATAL_ERROR "BasicRender requires a Mesa feed with softgpu_sdk support. Update the mesa feed.")
    endif()
    set(_mesa_swcore_source ON)
elseif(MESA_LLVMPIPE_WOW64_PAYLOAD AND NOT MESA_LLVMPIPE_PAYLOAD)
    message(FATAL_ERROR "MESA_LLVMPIPE_WOW64_PAYLOAD requires a native ZIP or a BasicRender source build.")
endif()

cmake_dependent_option(ENABLE_FFMPEG
                       "Build the H.264 and AAC Media Foundation decoders against the LGPL FFmpeg payload" ON
                       "ARCH STREQUAL i386 OR ARCH STREQUAL amd64 OR ARCH STREQUAL arm64;CMAKE_C_COMPILER_ID STREQUAL Clang;NOT MSVC" OFF)
cmake_dependent_option(FFMPEG_FROM_SOURCE
                       "Build the LGPL FFmpeg libraries from the ffmpeg feed instead of using the LiberNT release payload." OFF
                       "ENABLE_FFMPEG" OFF)

cmake_dependent_option(ENABLE_RDPSERVER
                       "Build the Remote Desktop server with OpenSSL and FreeRDP" OFF
                       "ARCH STREQUAL i386 OR ARCH STREQUAL amd64 OR ARCH STREQUAL arm64;NOT MSVC" OFF)
cmake_dependent_option(RDPSERVER_FROM_SOURCE
                       "Build OpenSSL and FreeRDP from the openssl and freerdp feeds instead of using the LiberNT release payload." OFF
                       "ENABLE_RDPSERVER" OFF)

# TODO: build WinUI 3; its compositor, input and messaging libraries have no LiberNT version
cmake_dependent_option(ENABLE_WINUI
                       "Whether to take the WinUI 3 source from the winui feed; nothing is built from it yet" OFF
                       "ARCH STREQUAL i386 OR ARCH STREQUAL amd64 OR ARCH STREQUAL arm64" OFF)

cmake_dependent_option(ENABLE_DXILCONV
                       "Build dxilconv.dll, the DXBC to DXIL converter of the Direct3D 12 runtime, from the dxc feed" ON
                       "ARCH STREQUAL i386 OR ARCH STREQUAL amd64 OR ARCH STREQUAL arm64;CMAKE_C_COMPILER_ID STREQUAL Clang;NOT MSVC" OFF)

set(_wow64_default OFF)
if((ARCH STREQUAL "amd64" OR ARCH STREQUAL "arm64" OR ARCH STREQUAL "riscv64") AND NOT ARM64EC_RUNTIME)
    set(_wow64_default ON)
endif()
cmake_dependent_option(ENABLE_WOW64 "Whether to build the 32-bit WoW64 subsystem." ${_wow64_default}
                       "ARCH STREQUAL amd64 OR ARCH STREQUAL arm64 OR ARCH STREQUAL riscv64" OFF)
unset(_wow64_default)

set(_validate_compat_default OFF)
if(CMAKE_BUILD_TYPE STREQUAL "Release")
    set(_validate_compat_default ON)
endif()
option(VALIDATE_COMPAT_BINARIES
       "Validate ARM64EC and WoW64 binaries after their nested builds." ${_validate_compat_default})
unset(_validate_compat_default)

option(ENABLE_RT2800USB "Whether to build the Ralink RT2870/RT2770 USB Wi-Fi driver." OFF)

option(ENABLE_RTW8852BS "Whether to build the Realtek RTL8852BS SDIO Wi-Fi driver." OFF)

set(RDPSERVER_CONFIG_DIR "" CACHE PATH
    "Directory with a private rdpserver.ini for the RDP console server")

cmake_dependent_option(ENABLE_ROSAUTOTEST_BOOT_RUN
                       "Whether to run the full RosAutoTest suite automatically at boot." OFF
                       "CMAKE_BUILD_TYPE STREQUAL Debug" OFF)

cmake_dependent_option(ENABLE_CPUBENCH_BOOT_RUN
                       "Whether to run CPUbench automatically at boot." OFF
                       "CMAKE_BUILD_TYPE STREQUAL Debug" OFF)

cmake_dependent_option(ENABLE_KMTEST_BOOT_RUN
                       "Whether to run unattended KMTests automatically at boot." OFF
                       "CMAKE_BUILD_TYPE STREQUAL Debug" OFF)

cmake_dependent_option(ENABLE_RP1GEM_BENCHMARK
                       "Whether to run the single-stream RP1 GEM benchmark from ARM64 HTTP boot." OFF
                       "ARCH STREQUAL arm64 AND CMAKE_BUILD_TYPE STREQUAL Debug AND RPI5_SUPPORT AND BOOTLOADER_HTTP_BOOT" OFF)

cmake_dependent_option(ENABLE_RPI5_WIFI_BOOT_RUN
                       "Whether to run the RPi5 Wi-Fi scan automatically at boot." OFF
                       "ARCH STREQUAL arm64 AND CMAKE_BUILD_TYPE STREQUAL Debug AND RPI5_SUPPORT" OFF)

set(PREINSTALL_BOOT_TEST_NETWORK_CONFIG "" CACHE FILEPATH
    "Optional private network configuration to include in the preinstall test image")
set(PREINSTALL_BOOT_TEST_WIFI_KEY_FILE "" CACHE FILEPATH
    "Optional private Wi-Fi key file to include in the preinstall test image")

if(ENABLE_ROSAUTOTEST_BOOT_RUN OR
   ENABLE_CPUBENCH_BOOT_RUN OR
   ENABLE_KMTEST_BOOT_RUN OR
   ENABLE_RP1GEM_BENCHMARK OR
   ENABLE_RPI5_WIFI_BOOT_RUN)
    set(ENABLE_BOOT_TEST_RUN TRUE)
else()
    set(ENABLE_BOOT_TEST_RUN FALSE)
endif()

# Set by the nested build that wow64.cmake configures: marks this i386 tree
# as the 32-bit guest half of an amd64 WoW64 build.
cmake_dependent_option(WOW64_I386_RUNTIME
                       "Whether this i386 build provides the 32-bit guest half of WoW64." OFF
                       "ARCH STREQUAL i386" OFF)

if(CMAKE_C_COMPILER_ID STREQUAL "MSVC")
    option(_PREFAST_ "Whether to enable PREFAST while compiling." OFF)
    option(_VS_ANALYZE_ "Whether to enable static analysis while compiling." OFF)
    # RTC are incompatible with compiler optimizations.
    cmake_dependent_option(RUNTIME_CHECKS "Whether to enable runtime checks on MSVC" ON
                           "CMAKE_BUILD_TYPE STREQUAL Debug" OFF)
endif()

if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
    option(STACK_PROTECTOR "Whether to enable the GCC stack checker while compiling" OFF)
endif()

if(CMAKE_C_COMPILER_ID STREQUAL "Clang")
    cmake_dependent_option(ENABLE_KERNEL_ASAN "Check kernel pool accesses with outlined KASan" OFF
                           "ARCH STREQUAL amd64" OFF)
    cmake_dependent_option(ENABLE_KERNEL_KCSAN "Sample concurrent kernel memory accesses" OFF
                           "ARCH STREQUAL amd64" OFF)
    cmake_dependent_option(ENABLE_KERNEL_UBSAN "Whether to report undefined behavior in kernel-mode modules at run time" ON
                           "CMAKE_BUILD_TYPE STREQUAL Debug" OFF)
    cmake_dependent_option(KERNEL_UBSAN_NULL "Whether kernel UBSan also instruments null-pointer accesses; noisy today, enable while cleaning up" OFF
                           "ENABLE_KERNEL_UBSAN" OFF)
    cmake_dependent_option(KERNEL_UBSAN_ALIGNMENT "Whether kernel UBSan also instruments misaligned accesses; very noisy today, enable while cleaning up" OFF
                           "ENABLE_KERNEL_UBSAN" OFF)
endif()

set(USE_DUMMY_PSEH FALSE CACHE BOOL
"Whether to disable PSEH support.")

set(REACTOS_TARGET_NT "0xA00" CACHE STRING
"Target NT version (0xA00 or later)")
if(REACTOS_TARGET_NT LESS 0xA00)
    message(FATAL_ERROR "LiberNT requires NT 10 or later")
endif()

set(REACTOS_WDDM_LEVEL "3.2" CACHE STRING
"Windows 11 24H2 WDDM host contract level. Pre-WDDM 2 miniports are not supported." FORCE)
set_property(CACHE REACTOS_WDDM_LEVEL PROPERTY STRINGS "3.2")

# The active WDDM tree has one ABI target: Windows 11 24H2 / WDDM 3.2.
# Individual features still advertise only completed behavior. A 3.2 build
# target must never be interpreted as claiming that every optional feature is
# present; feature support is negotiated through the 3.2 feature interface.
set(REACTOS_WDDM_TARGET_LEVEL 3200)
set(REACTOS_WDDM_TARGET_INTERFACE_VERSION 0x11007)
set(REACTOS_WDDM_TARGET_UMD_INTERFACE_VERSION 0x11000)

# Runtime callbacks currently complete the WDDM 2.1 tail. This is an
# implementation ceiling, not a second selectable OS contract.
set(REACTOS_WDDM_EFFECTIVE_UMD_INTERFACE_VERSION 0x6003)

set(DLL_EXPORT_VERSION "${REACTOS_TARGET_NT}" CACHE INTERNAL
"The NT version the user mode DLLs target." FORCE)
