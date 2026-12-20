list(APPEND SOURCE
    adapter.cpp
    guids.cpp
    topology.cpp
    wavert.cpp)

add_library(hdaudio MODULE
    ${SOURCE}
    hdacodec.c
    hdaudio.rc)

set_module_type(hdaudio kernelmodedriver)
target_include_directories(hdaudio PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/freebsd)
set_source_files_properties(hdacodec.c PROPERTIES
    INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/compat;${CMAKE_CURRENT_SOURCE_DIR}/freebsd/dev/sound/pci/hda")
if(CMAKE_C_COMPILER_ID STREQUAL "GNU" OR CMAKE_C_COMPILER_ID STREQUAL "Clang")
    set_source_files_properties(hdacodec.c PROPERTIES
        COMPILE_OPTIONS "-Wno-unused-function;-Wno-unused-variable;-Wno-unused-but-set-variable;-Wno-sign-compare;-Wno-format")
endif()
if(CMAKE_C_COMPILER_ID STREQUAL "Clang")
    target_compile_options(hdaudio PRIVATE -Wno-missing-braces)
endif()
target_link_libraries(hdaudio libcntpr ${PSEH_LIB})
add_importlibs(hdaudio ntoskrnl hal portcls)
add_cd_file(TARGET hdaudio DESTINATION reactos/system32/drivers FOR all)
add_driver_inf(hdaudio hdaudio.inf acxhdaudiop.inf)
