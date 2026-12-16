# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Lazy flusher regression tests build configuration
# COPYRIGHT:   Copyright 2026 LiberNT contributors

set(flusher "${REACTOS_HOST_SOURCE_ROOT}/ntos/config/cmflusher.c")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${flusher}")
file(READ "${flusher}" source)
string(FIND "${source}" "LONG CmpLazyFlushPending" start)
string(SUBSTRING "${source}" ${start} -1 implementation)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/cmflusher.inc" "${implementation}")

add_executable(cmflusher_lazy_flush t_lazy_flush.c)
target_compile_features(cmflusher_lazy_flush PRIVATE c_std_11)
target_include_directories(cmflusher_lazy_flush PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME cmflusher.lazy_flush COMMAND cmflusher_lazy_flush)
