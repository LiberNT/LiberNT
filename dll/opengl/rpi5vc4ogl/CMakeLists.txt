# The Raspberry Pi 5 VC4 OpenGL ICD. It talks to the rpi5vc4 kernel driver
# through the RPI5VC4_ESCAPE_* DC escapes.

set(RPI5VC4_MESA_V3D_ICD "$ENV{REACTOS_MESA_V3D_ICD}" CACHE FILEPATH
    "Optional modern Mesa V3D WGL ICD to deploy for the Raspberry Pi 5")

include_directories(BEFORE
    ${REACTOS_SOURCE_DIR}/dll/opengl/mesa
    ${REACTOS_SOURCE_DIR}/dll/opengl/opengl32)

spec2def(rpi5vc4ogl.dll rpi5vc4ogl.spec)
add_library(rpi5vc4ogl MODULE
    rpi5vc4ogl.c
    rpi5vc4ogl_buffer.c
    rpi5vc4ogl_buffer.h
    rpi5vc4ogl_fbo.c
    rpi5vc4ogl_fbo.h
    rpi5vc4ogl_gl2.c
    rpi5vc4ogl_gl2.h
    ${CMAKE_CURRENT_BINARY_DIR}/rpi5vc4ogl.def)
target_compile_definitions(rpi5vc4ogl PRIVATE
    _GDI32_
    _GLAPI_NO_EXPORTS)
target_link_libraries(rpi5vc4ogl
    wine
    ${PSEH_LIB}
    mesa)
set_module_type(rpi5vc4ogl win32dll ENTRYPOINT DllMain 12)
add_importlibs(rpi5vc4ogl opengl32 gdi32 user32 msvcrt kernel32 ntdll)
add_dependencies(rpi5vc4ogl psdk)

if(RPI5VC4_MESA_V3D_ICD)
    if(NOT EXISTS "${RPI5VC4_MESA_V3D_ICD}")
        message(FATAL_ERROR
            "RPI5VC4_MESA_V3D_ICD does not exist: ${RPI5VC4_MESA_V3D_ICD}")
    endif()

    message(STATUS
        "RPi5 V3D OpenGL ICD: ${RPI5VC4_MESA_V3D_ICD} (override)")

    # reactos.cab records the basename of FILE entries and ignores
    # NAME_ON_CD.  Stage both ICDs under their installed basenames so CAB
    # and non-CAB media select the same implementation.
    set(RPI5VC4_MESA_ICD_STAGE_DIR
        "${CMAKE_CURRENT_BINARY_DIR}/mesa-icd")
    set(RPI5VC4_MESA_ICD_STAGE
        "${RPI5VC4_MESA_ICD_STAGE_DIR}/rpi5vc4ogl.dll")
    add_custom_command(
        OUTPUT "${RPI5VC4_MESA_ICD_STAGE}"
        COMMAND ${CMAKE_COMMAND} -E make_directory
                "${RPI5VC4_MESA_ICD_STAGE_DIR}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${RPI5VC4_MESA_V3D_ICD}"
                "${RPI5VC4_MESA_ICD_STAGE}"
        DEPENDS "${RPI5VC4_MESA_V3D_ICD}"
        VERBATIM)
    add_custom_target(rpi5vc4_mesa_icd_stage
        DEPENDS "${RPI5VC4_MESA_ICD_STAGE}")
    add_cd_file(
        FILE "${RPI5VC4_MESA_ICD_STAGE}"
        TARGET rpi5vc4_mesa_icd_stage
        DESTINATION reactos/system32
        FOR all)
endif()

if(RPI5VC4_MESA_V3D_ICD OR TARGET mesa_gallium)
    set(RPI5VC4_LEGACY_ICD_STAGE_DIR
        "${CMAKE_CURRENT_BINARY_DIR}/legacy-icd")
    set(RPI5VC4_LEGACY_ICD_STAGE
        "${RPI5VC4_LEGACY_ICD_STAGE_DIR}/rpi5vc4ogl_legacy.dll")
    add_custom_command(
        OUTPUT "${RPI5VC4_LEGACY_ICD_STAGE}"
        COMMAND ${CMAKE_COMMAND} -E make_directory
                "${RPI5VC4_LEGACY_ICD_STAGE_DIR}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "$<TARGET_FILE:rpi5vc4ogl>"
                "${RPI5VC4_LEGACY_ICD_STAGE}"
        DEPENDS rpi5vc4ogl
        VERBATIM)
    add_custom_target(rpi5vc4_legacy_icd_stage
        DEPENDS "${RPI5VC4_LEGACY_ICD_STAGE}")

    add_cd_file(
        FILE "${RPI5VC4_LEGACY_ICD_STAGE}"
        TARGET rpi5vc4_legacy_icd_stage
        DESTINATION reactos/system32
        FOR all)
else()
    add_cd_file(TARGET rpi5vc4ogl DESTINATION reactos/system32 FOR all)
endif()
