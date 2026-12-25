# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     JPEG XR decoding of images with inconsistent headers, under ASan
# COPYRIGHT:   Copyright 2026 LiberNT

set(JXR_DIR ${REACTOS_HOST_SOURCE_ROOT}/sdk/lib/3rdparty/jxr)
file(GLOB_RECURSE JXR_SOURCES CONFIGURE_DEPENDS ${JXR_DIR}/*.c)
add_executable(jxr_decode test.c ${JXR_SOURCES})
target_include_directories(jxr_decode PRIVATE shim ${JXR_DIR}/image/sys ${JXR_DIR}/jxrgluelib)
target_compile_definitions(jxr_decode PRIVATE __ANSI__ DISABLE_PERF_MEASUREMENT)
target_compile_features(jxr_decode PRIVATE c_std_99)
target_compile_options(jxr_decode PRIVATE -g -O1 -fsanitize=address -fno-omit-frame-pointer)
target_link_options(jxr_decode PRIVATE -fsanitize=address)
set_source_files_properties(${JXR_SOURCES} PROPERTIES COMPILE_OPTIONS -w)
find_library(MATH_LIBRARY m)
if(MATH_LIBRARY)
    target_link_libraries(jxr_decode PRIVATE ${MATH_LIBRARY})
endif()
foreach(Test metadata types quantizer container layouts sizes alpha)
    add_test(NAME jxr.${Test} COMMAND jxr_decode ${Test})
    set_tests_properties(jxr.${Test} PROPERTIES TIMEOUT 300 ENVIRONMENT ASAN_OPTIONS=detect_leaks=0)
endforeach()
