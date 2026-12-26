# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Exercise icon and bitmap caches with the Windows GDI and OLE stream APIs
# COPYRIGHT:   Copyright 2026 LiberNT

set(cache_source "${CMAKE_CURRENT_BINARY_DIR}/icon-cache.h")
host_extract("${cache_source}" SOURCE "${REACTOS_HOST_SOURCE_ROOT}/dll/win32/oleaut32/olepicture.c"
    BLOCKS "#define BITMAP_FORMAT_BMP" "#pragma pack(pop)" "typedef struct OLEPictureImpl {" "} OLEPictureImpl"
    FUNCTIONS impl_from_IPicture get_dib_stride serializeBMP serializeIcon serializeEMF OLEPictureImpl_SaveAsFile)
add_executable(oleaut32_icon_cache test.c "${cache_source}")
target_include_directories(oleaut32_icon_cache PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(oleaut32_icon_cache PRIVATE ole32 gdi32 user32)
add_test(NAME oleaut32.icon_cache COMMAND oleaut32_icon_cache)
