# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Drive optimization engine host-test build configuration
# COPYRIGHT:   Copyright 2026 LiberNT

enable_language(CXX)

set(Library ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/fslib/ntfslib_new)
file(GLOB_RECURSE Sources ${Library}/src/*.cpp)
list(REMOVE_ITEM Sources ${Library}/src/btree/directory/dbg.cpp)
host_c_test(NAME defrag.engine SOURCE defrag-test.c COMPONENT ntfslib_new SOURCES volume.cpp ${Sources}
    ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl/compression.c ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl/xpress.c
    INCLUDES ${Library}/env/um ${Library}/include/public ${Library}/include/internal ${Library}/src/format ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/rtl
    OPTIONS -O1 -fsanitize=address LIBS -fsanitize=address TIMEOUT 600)
