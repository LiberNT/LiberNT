# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     JPEG XR decoding of images with inconsistent headers, under ASan
# COPYRIGHT:   Copyright 2026 LiberNT

set(JXR_DIR ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/3rdparty/jxr)
file(GLOB_RECURSE JXR_SOURCES CONFIGURE_DEPENDS ${JXR_DIR}/*.c)
list(REMOVE_ITEM JXR_SOURCES ${JXR_DIR}/image/sys/strcodec.c)
set(Cases metadata types quantizer container layouts sizes alpha)
host_c_test(NAME jxr SOURCE test.c SOURCES ${JXR_SOURCES} INCLUDES ${JXR_DIR}/image/sys ${JXR_DIR}/jxrgluelib
    DEFINES __ANSI__ DISABLE_PERF_MEASUREMENT OPTIONS -include sal.h -O1 -fsanitize=address -fno-omit-frame-pointer
    LIBS -fsanitize=address m TIMEOUT 300 CASES ${Cases})
set_source_files_properties(${JXR_SOURCES} PROPERTIES COMPILE_OPTIONS -w)
foreach(Case IN LISTS Cases)
    if(TEST jxr.${Case})
        set_tests_properties(jxr.${Case} PROPERTIES ENVIRONMENT ASAN_OPTIONS=detect_leaks=0)
    endif()
endforeach()
