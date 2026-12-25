if(ARCH STREQUAL "loongarch64")
    add_compile_options(-Wno-shorten-64-to-32)
endif()

if(REACTOS_BOOTSTRAP_KERNEL)
    # Kernel-only bring-up: the boot chain links fatfs and freetype only.
    add_subdirectory(fatfs)
    add_subdirectory(freetype)
    return()
endif()

add_subdirectory(adns)
add_subdirectory(fatfs)
add_subdirectory(faudio)
if(NOT MSVC)
    # TODO: build FluidSynth with MSVC; its GLib shim uses GCC attributes and variadic macros
    add_subdirectory(fluidsynth)
endif()
add_subdirectory(freetype)
add_subdirectory(jxr)
add_subdirectory(libgsm)
add_subdirectory(lcms2)
if(NOT MSVC)
    add_subdirectory(lunasvg)
    add_subdirectory(plutovg)
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        target_compile_options(lunasvg PRIVATE "SHELL:-include ${CMAKE_CURRENT_SOURCE_DIR}/libstdcxx_libernt.h")
    endif()
endif()
if(ENABLE_LNTWEB AND NOT MSVC)
    add_subdirectory(brotli)
    add_subdirectory(litehtml)
    add_subdirectory(quickjs)
    add_subdirectory(woff2)
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        foreach(_target litehtml woff2dec)
            target_compile_options(${_target} PRIVATE "SHELL:-include ${CMAKE_CURRENT_SOURCE_DIR}/libstdcxx_libernt.h")
        endforeach()
        target_compile_options(litehtml PRIVATE -fno-trapping-math)
    endif()
endif()
add_subdirectory(ldap)
add_subdirectory(libmpg123)
add_subdirectory(libsamplerate)
add_subdirectory(libwine)
add_subdirectory(libwin-iconv)
add_subdirectory(libxml2)
add_subdirectory(lwext4)
if(ENABLE_RDPSERVER AND RDPSERVER_FROM_SOURCE)
    add_subdirectory(bzip2)
    add_subdirectory(openssl)
    add_subdirectory(freerdp)
    set(_rdpserver_payload "${CMAKE_BINARY_DIR}/libernt-rdpserver-${ARCH}-${CMAKE_C_COMPILER_ID}.zip")
    set(_rdpserver_payload_libraries)
    foreach(_library libcrypto libssl winpr freerdp freerdp-server bzip2)
        list(APPEND _rdpserver_payload_libraries "${_library}=$<TARGET_FILE:${_library}>")
    endforeach()
    string(JOIN "|" _rdpserver_payload_libraries ${_rdpserver_payload_libraries})
    add_custom_command(
        OUTPUT "${_rdpserver_payload}"
        COMMAND "${CMAKE_COMMAND}"
            "-DOUTPUT=${_rdpserver_payload}"
            "-DARCH=${ARCH}"
            "-DCOMPILER=${CMAKE_C_COMPILER_ID}"
            "-DAR=${CMAKE_AR}"
            "-DLIBRARIES=${_rdpserver_payload_libraries}"
            "-DINCLUDES=$<JOIN:$<TARGET_PROPERTY:libcrypto,INTERFACE_INCLUDE_DIRECTORIES>,|>|$<JOIN:$<TARGET_PROPERTY:winpr,INTERFACE_INCLUDE_DIRECTORIES>,|>|$<JOIN:$<TARGET_PROPERTY:bzip2,INTERFACE_INCLUDE_DIRECTORIES>,|>"
            "-DLICENSES=FreeRDP-LICENSE=${REACTOS_SOURCE_DIR}/submodules/freerdp/LICENSE|OpenSSL-LICENSE=${REACTOS_SOURCE_DIR}/submodules/openssl/LICENSE.txt|bzip2-LICENSE=${REACTOS_SOURCE_DIR}/submodules/bzip2/LICENSE"
            -P "${REACTOS_SOURCE_DIR}/submodules/rdpserver-payload-pack.cmake"
        DEPENDS libcrypto libssl winpr freerdp freerdp-server bzip2 "${REACTOS_SOURCE_DIR}/submodules/rdpserver-payload-pack.cmake"
        VERBATIM)
    add_custom_target(rdpserver_payload DEPENDS "${_rdpserver_payload}")
endif()
if(MSVC)
    add_subdirectory(stlport)
endif()
add_subdirectory(strmbase)
add_subdirectory(symcrypt)
add_subdirectory(vkd3d)
add_subdirectory(wimlib)
add_subdirectory(zlib)
add_subdirectory(zstd)
