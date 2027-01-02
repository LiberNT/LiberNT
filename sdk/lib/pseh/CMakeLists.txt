
if(ARCH STREQUAL "i386")
    list(APPEND ASM_SOURCE
        i386/seh.s
        i386/seh_prolog.s)
    if(MSVC)
        list(APPEND ASM_SOURCE
            i386/except_handler4.s
            i386/local_unwind4.s)
    endif()
endif()

if(MSVC OR ((CMAKE_C_COMPILER_ID STREQUAL "Clang") AND CLANG_NATIVE_SEH))
    list(APPEND SOURCE dummy.c)
    add_asm_files(pseh_asm ${ASM_SOURCE})
    add_library(pseh ${SOURCE} ${pseh_asm})
    add_dependencies(pseh asm)
elseif(ARCH STREQUAL "alpha")
    add_library(alpha_otsdiv STATIC ../crt/misc/alpha/otsdiv.c)
    add_library(pseh STATIC alpha/pseh_user.c ../crt/misc/alpha/otsdiv.c)
    option(ALPHA_KERNEL_NATIVE_PSEH "Build kernel targets with experimental native Alpha exceptions" OFF)
    if(ALPHA_KERNEL_NATIVE_PSEH)
        target_compile_definitions(pseh INTERFACE
            $<$<COMPILE_LANGUAGE:C>:ALPHA_NATIVE_PSEH_EXPERIMENT=1>)
    endif()
elseif((CMAKE_C_COMPILER_ID STREQUAL "GNU") AND (ARCH STREQUAL "amd64"))
    if(USE_DUMMY_PSEH)
        list(APPEND SOURCE dummy.c)
        add_library(pseh ${SOURCE})
    else()
        # for GCC amd64 this is just an interface library, with our home-made plugin
        add_library(pseh INTERFACE)
        if (CMAKE_HOST_WIN32)
            target_compile_options(pseh INTERFACE
                $<$<COMPILE_LANGUAGE:C>:-fplugin=$<TARGET_FILE:native-gcc_plugin_seh>>
                $<$<COMPILE_LANGUAGE:CXX>:-fplugin=$<TARGET_FILE:native-g++_plugin_seh>>)
        else()
            target_compile_options(pseh INTERFACE $<$<COMPILE_LANGUAGE:C,CXX>:-fplugin=$<TARGET_FILE:native-gcc_plugin_seh>>)
        endif()
    endif()
else()

    if(USE_PSEH3)
        include_directories(${LIBERNT_SOURCE_DIR}/sdk/include/libernt/libs/pseh)
        list(APPEND SOURCE
            i386/pseh3.c
            i386/pseh3_i386.S)
    elseif(USE_DUMMY_PSEH)
        list(APPEND SOURCE dummy.c)
    elseif(ARCH STREQUAL "i386")
        list(APPEND SOURCE
            i386/framebased.S
            i386/framebased-gcchack.c
            i386/framebased-gcchack-asm.S)
    endif()

    add_library(pseh ${SOURCE} ${ASM_SOURCE})
    target_link_libraries(pseh chkstk)
    add_dependencies(pseh psdk)

    target_include_directories(pseh PRIVATE include/pseh)
endif()

target_include_directories(pseh INTERFACE include)

add_library(pseh_kernel INTERFACE)
if(ARCH STREQUAL "alpha")
    target_include_directories(pseh_kernel INTERFACE include)
    option(ALPHA_KERNEL_NATIVE_PSEH "Build kernel targets with experimental native Alpha exceptions" OFF)
    if(ALPHA_KERNEL_NATIVE_PSEH)
        target_compile_definitions(pseh_kernel INTERFACE
            $<$<COMPILE_LANGUAGE:C>:ALPHA_NATIVE_PSEH_EXPERIMENT=1>)
    endif()
else()
    target_link_libraries(pseh_kernel INTERFACE pseh)
endif()

# Make it clear that we are using PSEH2
if ((CMAKE_C_COMPILER_ID STREQUAL "GNU") OR
    ((CMAKE_C_COMPILER_ID STREQUAL "Clang") AND (NOT (ARCH STREQUAL "amd64"))))
endif()
