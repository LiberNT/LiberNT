
cmake_minimum_required(VERSION 3.17.0)

include(CMakeDependentOption)

# CMAKE_CROSSCOMPILING and MSVC_IDE are not set until project() is called, so let's test this instead
if ((DEFINED CMAKE_TOOLCHAIN_FILE) AND (CMAKE_GENERATOR MATCHES "Visual Studio.*"))
# Do not use MSVC_RUNTIME_LIBRARY target property. We use our own flags instead
message(WARNING "Setting policy CMP0091 to OLD behaviour")
cmake_policy(SET CMP0091 OLD)
endif()

if(POLICY CMP0116)
    cmake_policy(SET CMP0116 OLD)
endif()

project(REACTOS)

set(CMAKE_INCLUDE_CURRENT_DIR ON)
set(CMAKE_INCLUDE_DIRECTORIES_PROJECT_BEFORE ON)
set(CMAKE_SHARED_LIBRARY_PREFIX "")
set(CMAKE_SHARED_MODULE_PREFIX "")
set(CMAKE_SKIP_PREPROCESSED_SOURCE_RULES TRUE)
set(CMAKE_SKIP_ASSEMBLY_SOURCE_RULES TRUE)
set(CMAKE_COLOR_MAKEFILE OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE OFF)
set(CMAKE_C_STANDARD 99)
set(CMAKE_CXX_STANDARD 11)
#set_property(GLOBAL PROPERTY RULE_MESSAGES OFF)

# check that the ARCH (target architecture) variable is defined
if(NOT ARCH)
    message(FATAL_ERROR "Target architecture (ARCH) is not defined. Please, choose one of: i386, amd64, arm, arm64, riscv64, loongarch64, ppc")
endif()
# Now the ARCH variable will be in lowercase.
# It is needed because STREQUAL comparison
# is case-sensitive.
# See http://cmake.3232098.n2.nabble.com/Case-insensitive-string-compare-td7580269.html
# for more information.
string(TOLOWER ${ARCH} ARCH)

# set possible values for cmake GUI
set_property(CACHE ARCH PROPERTY STRINGS "i386" "amd64" "arm" "arm64" "riscv64" "loongarch64" "ppc")

option(REACTOS_BOOTSTRAP_BOOTLOADER
    "Build only the boot chain, for bringing up an architecture whose kernel backends do not exist yet"
    OFF)

option(REACTOS_BOOTSTRAP_KERNEL
    "Build the kernel and the boot chain only, for bringing up an architecture whose user mode does not exist yet"
    OFF)

# Alternative WinNT-compatible architecture string
if(ARCH STREQUAL "i386")
    set(WINARCH "x86")
else()
    set(WINARCH ${ARCH})
endif()

if(ARCH STREQUAL "amd64")
    set(PRINTER_DRIVER_DIR x64)
elseif(ARCH STREQUAL "arm64")
    set(PRINTER_DRIVER_DIR arm64)
elseif(ARCH STREQUAL "arm")
    set(PRINTER_DRIVER_DIR ARM)
elseif(ARCH MATCHES "^(riscv64|loongarch64)$")
    set(PRINTER_DRIVER_DIR ${ARCH})
elseif(ARCH STREQUAL "ppc")
    set(PRINTER_DRIVER_DIR w32ppc)
else()
    set(PRINTER_DRIVER_DIR w32x86)
endif()

# set CMAKE_BUILD_TYPE if not set
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    message(STATUS "Setting build type to Debug as none was specified.")
    set(CMAKE_BUILD_TYPE "Debug" CACHE
        STRING "Choose the type of build." FORCE)
    # Set the possible values of build type for cmake-gui
    set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS
                 "Debug" "Release" "MinSizeRel" "RelWithDebInfo")
endif()

# Versioning
include(sdk/include/libernt/version.cmake)

# Build stamp: the branch, commit and time the build was made from. It is
# written once here so the first compile has it, and again at every build so a
# tree that moved is stamped with where it moved to.
set(LIBERNT_BUILDSTAMP_HEADER "${REACTOS_BINARY_DIR}/sdk/include/libernt/buildstamp.h")
execute_process(COMMAND ${CMAKE_COMMAND}
    -DSOURCE_DIR=${REACTOS_SOURCE_DIR}
    -DOUTPUT=${LIBERNT_BUILDSTAMP_HEADER}
    -DBUILD_ARCH=${WINARCH}
    -DCOMPILER_ID=${CMAKE_C_COMPILER_ID}
    -P ${REACTOS_SOURCE_DIR}/sdk/cmake/buildstamp.cmake)
add_custom_target(buildstamp ALL
    COMMAND ${CMAKE_COMMAND}
        -DSOURCE_DIR=${REACTOS_SOURCE_DIR}
        -DOUTPUT=${LIBERNT_BUILDSTAMP_HEADER}
        -DBUILD_ARCH=${WINARCH}
        -DCOMPILER_ID=${CMAKE_C_COMPILER_ID}
        -P ${REACTOS_SOURCE_DIR}/sdk/cmake/buildstamp.cmake
    BYPRODUCTS ${LIBERNT_BUILDSTAMP_HEADER}
    COMMENT "Stamping the build with its branch, commit and time"
    VERBATIM)

# Compile options
include(sdk/cmake/config.cmake)

if(REACTOS_TARGET_NT STREQUAL "0xA00")
    set(REACTOS_TARGET_NTDDI "0x0A000010")
else()
    math(EXPR REACTOS_TARGET_NTDDI "${REACTOS_TARGET_NT} * 65536" OUTPUT_FORMAT HEXADECIMAL)
endif()

# Compiler flags handling
include(sdk/cmake/compilerflags.cmake)

# set_wine_module function
include(sdk/cmake/set_wine_module.cmake)

add_definitions(
    -D__LIBERNT__
)

# There doesn't seem to be a standard for __FILE__ being relative or absolute, so detect it at runtime.
file(RELATIVE_PATH _PATH_PREFIX ${REACTOS_BINARY_DIR} ${REACTOS_SOURCE_DIR})
if (NOT MSVC AND ((CMAKE_C_COMPILER_ID STREQUAL "GNU") AND (CMAKE_C_COMPILER_VERSION VERSION_GREATER_EQUAL "8.0.0")
               OR (CMAKE_C_COMPILER_ID STREQUAL "Clang") AND (CMAKE_C_COMPILER_VERSION VERSION_GREATER_EQUAL "10.0.0")))
    # Thankfully, GCC has this
    add_compile_options(-ffile-prefix-map=${REACTOS_SOURCE_DIR}=)
    add_compile_options(-ffile-prefix-map=${_PATH_PREFIX}=)
else()
    string(LENGTH ${_PATH_PREFIX} _PATH_PREFIX_LENGTH)
    string(LENGTH ${REACTOS_SOURCE_DIR} REACTOS_SOURCE_DIR_LENGTH)
    math(EXPR REACTOS_SOURCE_DIR_LENGTH "${REACTOS_SOURCE_DIR_LENGTH} + 1")
    add_compile_definitions("$<$<COMPILE_LANGUAGE:C,CXX>:__RELFILE__=&__FILE__[__FILE__[0] == '.' ? ${_PATH_PREFIX_LENGTH} : ${REACTOS_SOURCE_DIR_LENGTH}]>")
endif()

if(MSVC_IDE)
    add_compile_options("/MP")
endif()

# Bison and Flex support
find_package(BISON REQUIRED)
find_package(FLEX REQUIRED)

if(MSVC_IDE)
    # Bison needs M4 and BISON_PKGDATADIR set at build time,
    # but visual studio is hardly ever opened from the configure-time environment.
    # Since cmake does not support setting env variables for a custom command,
    # we have to write a wrapper that sets the variables and then executes bison.
    # Idea taken from https://stackoverflow.com/a/35032051/4928207
    if(DEFINED ENV{M4})
        # Store this environment variable for configure re-runs from withing visual studio.
        SET(ROS_SAVED_M4 "$ENV{M4}" CACHE INTERNAL "")
    endif()
    if(DEFINED ENV{BISON_PKGDATADIR})
        SET(ROS_SAVED_BISON_PKGDATADIR "$ENV{BISON_PKGDATADIR}" CACHE INTERNAL "")
    endif()

    # Tell the user about a misconfigured environment
    if("x${ROS_SAVED_M4}x" STREQUAL "xx" OR "x${ROS_SAVED_BISON_PKGDATADIR}x" STREQUAL "xx")
        message(FATAL_ERROR "\nM4 or BISON_PKGDATADIR environment variables not set, cannot continue!\n"
            "See https://reactos.org/wiki/Visual_Studio for more information!")
    endif()

    file(WRITE "${CMAKE_BINARY_DIR}/bison_wrapper.cmd"
                "@ECHO OFF\n"
                "set M4=${ROS_SAVED_M4}\n"
                "set BISON_PKGDATADIR=${ROS_SAVED_BISON_PKGDATADIR}\n"
                "${BISON_EXECUTABLE} %*\n")
    set(BISON_EXECUTABLE "${CMAKE_BINARY_DIR}/bison_wrapper.cmd")
    # And the same hacks for FLEX
    file(WRITE "${CMAKE_BINARY_DIR}/flex_wrapper.cmd"
                "@ECHO OFF\n"
                "set M4=${ROS_SAVED_M4}\n"
                "set BISON_PKGDATADIR=${ROS_SAVED_BISON_PKGDATADIR}\n"
                "${FLEX_EXECUTABLE} %*\n")
    set(FLEX_EXECUTABLE "${CMAKE_BINARY_DIR}/flex_wrapper.cmd")
endif()

if(NOT CMAKE_CROSSCOMPILING)
    set(TOOLS_FOLDER ${CMAKE_CURRENT_BINARY_DIR})
    add_definitions(-DTARGET_${ARCH})

    if(MSVC)
        if(ARCH STREQUAL "i386")
            add_definitions(/D_X86_ /D__i386__ /DWIN32 /D_WINDOWS)
        elseif(ARCH STREQUAL "amd64")
            add_definitions(-D_AMD64_ -D__x86_64__ /DWIN32 -D_WINDOWS)
        elseif(ARCH STREQUAL "arm")
            add_definitions(-D__arm__)
        elseif(ARCH STREQUAL "arm64")
            add_definitions(-D__aarch64__)
        endif()
        if(MSVC_VERSION GREATER 1699)
            add_definitions(/D_ALLOW_KEYWORD_MACROS)
        endif()
    endif()
    add_subdirectory(sdk/include/host)

    add_subdirectory(dll/win32/dbghelp)
    add_subdirectory(sdk/tools)
    add_subdirectory(sdk/lib)

    set(NATIVE_TARGETS armefi asmpp bin2c gas2armasm widl gendib cabman fatten hpp mkhive mkisofs obj2bin spec2def geninc mkshelllink utf16le windmc xml2sdb)
    if(NOT CMAKE_HOST_WIN32)
        list(APPEND NATIVE_TARGETS ntfsimg)
    endif()
    if(NOT MSVC)
        list(APPEND NATIVE_TARGETS pefixup symz)
    endif()

    install(TARGETS ${NATIVE_TARGETS})
else()
    # Add host tools target
    include(sdk/cmake/host-tools.cmake)
    setup_host_tools()

    # We don't need CMake importlib handling.
    unset(CMAKE_IMPORT_LIBRARY_SUFFIX)

    # Print build type(s)
    if(CMAKE_CONFIGURATION_TYPES)
        # Multi-config generators, like Visual Studio (MSBuild).
        message("-- Configuration types: ${CMAKE_CONFIGURATION_TYPES}")
    else()
        # Single-configuration generators, like Ninja.
        message("-- Build type: ${CMAKE_BUILD_TYPE}")
    endif()

    # Always add /MT in VS CMAKE_GENERATOR and define _SBCS otherwise VS thinks it's a multi-byte or whatever project
    if (MSVC_IDE)
        add_compile_options("/MT")
        add_compile_definitions(_SBCS)
    endif()


    # adjust the default behaviour of the FIND_XXX() commands:
    # search headers and libraries in the target environment, search
    # programs in the host environment
    set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
    set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY NEVER)
    set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE NEVER)

    # Add our own target properties
    # General module definitions
    define_property(TARGET PROPERTY REACTOS_MODULE_TYPE
        BRIEF_DOCS "The type of this module"
        FULL_DOCS [[
The type of this module.
One of "nativecui", "nativedll", "kernelmodedriver", "wdmdriver", "kerneldll", "win32cui", "win32gui", "win32dll", "win32ocx", "cpl" or "module"]])

    # C++
    define_property(TARGET PROPERTY WITH_CXX_EXCEPTIONS
        BRIEF_DOCS "Enable C++ exceptions on this target"
        FULL_DOCS [[
Enables C++ exception handling.
Enable this if the module uses try/catch or throw. You might also need this if you use a standard operator new (the one without nothrow).]])
    define_property(TARGET PROPERTY WITH_CXX_RTTI
        BRIEF_DOCS "Enable C++ RTTI on this target"
        FULL_DOCS [[
Enables run-time type information.
Enable this if the module uses typeid or dynamic_cast. You will probably need to link yith cpprt as well, if you are not already using STL.]])


    if(DBG)
        add_definitions(-DDBG=1 -D_SEH_ENABLE_TRACE)
    else()
        add_definitions(-DDBG=0)
    endif()
    if(ENABLE_REMOTE_ASSISTANCE)
        add_definitions(-DREMOTE_ASSISTANCE)
    endif()

    option(PCH "Whether to use precompiled headers" OFF)
    if(ENABLE_CCACHE)
        set_property(GLOBAL PROPERTY RULE_LAUNCH_COMPILE ccache)
    endif()

    # Version Options (REACTOS_TARGET_NTDDI is computed unconditionally above
    # so host-tools see the same value).
    math(EXPR _NT_MAJOR "${REACTOS_TARGET_NT} / 256")
    math(EXPR _NT_MINOR "${REACTOS_TARGET_NT} % 256")
    math(EXPR _NT_VALUE "${REACTOS_TARGET_NT} + 0")

    add_definitions(-DWINVER=${REACTOS_TARGET_NT}
                    -D_WIN32_IE=0x0A00
                    -D_WIN32_WINNT=${REACTOS_TARGET_NT}
                    -D_WIN32_WINDOWS=${REACTOS_TARGET_NT}
                    -D_SETUPAPI_VER=${REACTOS_TARGET_NT}
                    -DMINGW_HAS_SECURE_API=1
                    -DDXGKDDI_INTERFACE_VERSION=0x11007
                    -DDLL_EXPORT_VERSION=${DLL_EXPORT_VERSION}
                    -DVER_PRODUCTMAJORVERSION=${_NT_MAJOR}
                    -DVER_PRODUCTMINORVERSION=${_NT_MINOR})

    add_definitions(
        -DD3D_UMD_INTERFACE_VERSION=${REACTOS_WDDM_EFFECTIVE_UMD_INTERFACE_VERSION})
    message(STATUS
        "Display driver model: WDDM ${REACTOS_WDDM_LEVEL} compatibility ceiling "
        "(UMD ABI ${REACTOS_WDDM_EFFECTIVE_UMD_INTERFACE_VERSION})")

    if(_NT_VALUE GREATER_EQUAL 2560)
        add_definitions(-DVER_PRODUCTBUILD=26100 -DVER_PRODUCTBUILD_QFE=1)
    endif()

    # Arch Options
    if(ARCH STREQUAL "i386")
        # clang-cl defines this one for itself
        if(NOT (MSVC AND CMAKE_C_COMPILER_ID STREQUAL "Clang"))
            add_definitions(-D_M_IX86)
        endif()
        add_definitions(-D_X86_ -D__i386__ -Di386)
    elseif(ARCH STREQUAL "amd64")
        # clang-cl defines this one for itself
        if (NOT (MSVC AND CMAKE_C_COMPILER_ID STREQUAL "Clang"))
            add_compile_definitions(_M_AMD64 _M_X64)
        endif()
        add_definitions(-D_AMD64_ -D__x86_64__ -D_WIN64)
        set(ARCH_64BIT TRUE)
    elseif(ARCH STREQUAL "arm")
        if(NOT (MSVC AND CMAKE_C_COMPILER_ID STREQUAL "Clang"))
            add_compile_definitions(_M_ARM=7 _M_ARMT=7 _M_THUMB=7)
        endif()
        add_definitions(-D_ARM_ -D__arm__ -DWIN32)
    elseif(ARCH STREQUAL "riscv64")
        # Clang defines _M_RISCV64 with the Microsoft-compatible value (100).
        add_compile_definitions(_RISCV64_ _WIN64)
        set(ARCH_64BIT TRUE)
    elseif(ARCH STREQUAL "loongarch64")
        add_compile_definitions(_LOONGARCH64_ __loongarch64__ _WIN32 _WIN64)
        if(CMAKE_C_COMPILER_TARGET STREQUAL "loongarch64-unknown-elf")
            add_compile_definitions(__ROS_LONG64__)
        endif()
        set(ARCH_64BIT TRUE)
    elseif(ARCH STREQUAL "ppc")
        # Clang defines _M_PPC with the Microsoft-compatible CPU value.
        add_compile_definitions(_PPC_ WIN32)
    elseif(ARCH STREQUAL "arm64")
        set(ARCH_64BIT TRUE)
        if(ARM64EC_RUNTIME)
            # ARM64EC has the x64 ABI/type model while emitting ARM64 code.
            # llvm-mingw defines __arm64ec__ and __x86_64__; define the MS
            # architecture macros expected by the ReactOS/SDK headers too.
            add_definitions(-D_AMD64_ -D_M_AMD64 -D_M_X64
                            -D_ARM64EC_ -D_M_ARM64EC
                            -D__arm64ec__ -D__x86_64__ -D_WIN64)
        else()
            # GNU tools refer to arm64 as aarch64
            add_definitions(-D_ARM64_ -D_M_ARM64 -D__arm64__ -D__aarch64__ -D_WIN64)
        endif()
    endif()

    # Other
    add_definitions(-D_NEW_DELETE_OPERATORS_)
    if(ARCH STREQUAL "i386")
        add_definitions(-DUSE_COMPILER_EXCEPTIONS -D_USE_32BIT_TIME_T)
    else()
        add_compile_definitions(USE_COMPILER_EXCEPTIONS)
    endif()

    # Activate support for assembly source files
    if (MSVC)
        enable_language(ASM_MASM)
    else()
        enable_language(ASM)
    endif()

    # Activate language support for resource files
    enable_language(RC)

    # Localization definitions
    include(sdk/cmake/localization.cmake)
    set(I18N_DEFS "")
    # This will set I18N_DEFS for later use
    set_i18n_language(${I18N_LANG})

    # Compiler specific definitions and macros
    if(MSVC)
        include(sdk/cmake/msvc.cmake)
    elseif(CMAKE_C_COMPILER_ID STREQUAL "Clang")
        set(_REACTOS_CLANG_BUILD_CONFIG TRUE)
        include(sdk/cmake/clang.cmake)
    else()
        include(sdk/cmake/gcc.cmake)
    endif()

    # Generic macros
    include(sdk/cmake/CMakeMacros.cmake)

    # IDL macros for widl/midl
    # We're using widl now for both MSVC and GCC builds
    include(sdk/cmake/widl-support.cmake)

    include(sdk/cmake/rv64x.cmake)

    include_directories(
        sdk/include
        sdk/include/crt
        sdk/include/ddk
        sdk/include/ndk
        sdk/include/psdk
        sdk/include/libernt
        sdk/include/libernt/libs
        sdk/include/vcruntime
        sdk/include/winrt
        ${REACTOS_BINARY_DIR}/sdk/include
        ${REACTOS_BINARY_DIR}/sdk/include/psdk
        ${REACTOS_BINARY_DIR}/sdk/include/ddk
        ${REACTOS_BINARY_DIR}/sdk/include/dxsdk
        ${REACTOS_BINARY_DIR}/sdk/include/libernt
        ${REACTOS_BINARY_DIR}/sdk/include/libernt/mc
        sdk/include/dxsdk
        sdk/lib/pseh/include
    )

    add_dependency_header()

    add_subdirectory(sdk/include)

    # For MSVC builds, this puts all debug symbols file in the same directory.
    if(MSVC)
        set(CMAKE_PDB_OUTPUT_DIRECTORY "${REACTOS_BINARY_DIR}/msvc_pdb")
    elseif(SEPARATE_DBG)
        set(CMAKE_PDB_OUTPUT_DIRECTORY "${REACTOS_BINARY_DIR}/symbols")
    endif()

    add_custom_target(submodules)

    #begin with image so the livecd_files target is defined before all other modules
    add_subdirectory(image ${CMAKE_BINARY_DIR}/boot)
    add_subdirectory(bootloader)
    add_subdirectory(image/bcd ${CMAKE_BINARY_DIR}/bootloader/image)
    if(ARCH MATCHES "^(amd64|i386|arm64|riscv64)$" AND NOT ARM64EC_RUNTIME AND
       (NOT WOW64_I386_RUNTIME OR _mesa_swcore_source))
        include(submodules/mesa-llvmpipe-payload.cmake)
    endif()
    if(MESA_LLVMPIPE_WOW64_PAYLOAD AND NOT MESA_SWCORE_WOW64)
        message(FATAL_ERROR "MESA_LLVMPIPE_WOW64_PAYLOAD requires WoW64 and a native swcore-v1 payload.")
    endif()
    if(NOT REACTOS_BOOTSTRAP_BOOTLOADER AND NOT REACTOS_BOOTSTRAP_KERNEL)
        add_subdirectory(base)
        add_subdirectory(dll)
    endif()
    set(FEX_ARM64EC_AVAILABLE OFF)
    add_subdirectory(submodules)
    if(NOT REACTOS_BOOTSTRAP_BOOTLOADER)
        if(NOT REACTOS_BOOTSTRAP_KERNEL)
            add_subdirectory(drivers)
        else()
            add_subdirectory(drivers/base/bootvid)
            if(_WINKD_)
                add_subdirectory(drivers/base/kdcom)
            else()
                add_subdirectory(drivers/base/kdrosdbg)
            endif()
        endif()
        add_subdirectory(hal)
    endif()
    add_subdirectory(sdk/lib)
    if(NOT REACTOS_BOOTSTRAP_BOOTLOADER)
        if(NOT REACTOS_BOOTSTRAP_KERNEL)
            add_subdirectory(media)
            add_subdirectory(modules)
        endif()
        add_subdirectory(ntos)
        if(NOT REACTOS_BOOTSTRAP_KERNEL)
            add_subdirectory(subsystems)
        endif()
    endif()
    add_subdirectory(sdk/tools/wpp)

    if(ARCH STREQUAL "arm64" AND ENABLE_FEX_ARM64EC AND FEX_ARM64EC_AVAILABLE AND NOT ARM64EC_RUNTIME)
        include(sdk/cmake/arm64ec.cmake)
        include(sdk/cmake/fex_amd64.cmake)
    endif()

    # PreLoad.cmake runs apply.cmake only as an initial-cache script, so the
    # profile package list and validation helper must be (re)loaded here.
    include(sdk/cmake/lntconfig/profiles/apply.cmake)
    lntconfig_validate_profile_packages()
    if(NOT LNTCONFIG_SKIP_OVERRIDES AND EXISTS "${CMAKE_BINARY_DIR}/.lntconfig/overrides.cmake")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_BINARY_DIR}/.lntconfig/overrides.cmake")
    endif()

    if(ENABLE_WOW64)
        include(sdk/cmake/wow64.cmake)
    endif()

    if(TARGET amd64emu)
        include(sdk/cmake/emu_amd64.cmake)
    endif()

    include(sdk/cmake/ci.cmake)

    # Create the registry hives
    create_registry_hives()

    # Create {bootcd, livecd, preinstall}.lst
    create_iso_lists()

    file(MAKE_DIRECTORY ${REACTOS_BINARY_DIR}/sdk/include/libernt)

    add_dependency_footer()
endif()
