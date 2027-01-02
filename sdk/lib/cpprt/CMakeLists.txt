

include_directories(
    ${LIBERNT_SOURCE_DIR}/sdk/lib/crt/include
    ${LIBERNT_SOURCE_DIR}/sdk/include/c++)

# We need different things, depending on the compiler
if(MSVC)
    list(APPEND SOURCE
        ehvec.cpp
        new_nothrow.cpp
        terminate.cpp
        typeinfo.cpp)
    if(ARCH STREQUAL "i386")
        add_asm_files(cpprt_asm i386/cpprt.s)
    elseif(ARCH STREQUAL "amd64")
        add_asm_files(cpprt_asm amd64/cpprt.s)
    elseif(ARCH STREQUAL "arm64")
        add_asm_files(cpprt_asm arm64/cpprt.s)
    endif()
else()
    list(APPEND SOURCE
        __cxa_pure_virtual.cpp)
endif()

add_library(cpprt ${SOURCE} ${cpprt_asm})
set_target_cpp_properties(cpprt WITH_EXCEPTIONS)
add_dependencies(cpprt xdk)

# On GCC builds, we need to link against libsupc++
if(NOT MSVC)
    if(ARCH STREQUAL "alpha")
        add_library(alpha_supcxx STATIC
            alpha_supcxx.cpp
            alpha_supcxx_new.cpp
            alpha_supcxx_new_arr.cpp
            alpha_supcxx_nothrow.cpp
            alpha_supcxx_stlport.cpp)
        set_target_cpp_properties(alpha_supcxx WITH_EXCEPTIONS)
    endif()
    target_link_libraries(cpprt libsupc++)
endif()
