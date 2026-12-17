
add_subdirectory(d3d8thk)
if(REACTOS_USE_WDDM)
    add_subdirectory(d3dumdrt)
    if((ARCH STREQUAL "arm64" OR ARCH STREQUAL "arm") AND RPI3_SUPPORT)
        add_subdirectory(rpi3vc4um)
    endif()
    if((REACTOS_WDDM_TARGET_LEVEL GREATER_EQUAL 2000) AND
       (ARCH STREQUAL "arm64") AND (RPI4_SUPPORT OR RPI5_SUPPORT))
        add_subdirectory(rpi5vc4um)  # D3D9 slot of the Pi 4 and Pi 5 V3D packages
    endif()
endif()
add_subdirectory(ksuser)
if((ARCH STREQUAL "arm64" OR ARCH STREQUAL "arm") AND RPI3_SUPPORT)
    add_subdirectory(rpi3mmal)
    add_subdirectory(rpi3h264enc)
endif()
add_subdirectory(d2d1)
add_subdirectory(wine)
