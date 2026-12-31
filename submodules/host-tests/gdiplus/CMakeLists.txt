# PROJECT:     LiberNT host tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check HBITMAP header queries, pixel copies and cleanup in GDI+
# COPYRIGHT:   Copyright 2026 LiberNT
host_extract(${CMAKE_CURRENT_BINARY_DIR}/bitmap_read.h
    SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/gdiplus/image.c
    BLOCKS "            hdc = CreateCompatibleDC(NULL)" "            GdipBitmapUnlockBits(*bitmap, &lockeddata)")
add_executable(gdiplus_bitmap_read t_bitmap_read.c ${CMAKE_CURRENT_BINARY_DIR}/bitmap_read.h)
target_include_directories(gdiplus_bitmap_read PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME gdiplus.bitmap_read COMMAND gdiplus_bitmap_read)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/bitmap_round.h
    SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/gdiplus/gdiplus_private.h
    FUNCTIONS "gdip_floor?" gdip_round)
host_extract(${CMAKE_CURRENT_BINARY_DIR}/bitmap_sample.h
    SOURCE ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/gdiplus/graphics.c
    FUNCTIONS blend_colors "wrap_coordinate?" "premultiply_color?" "unpremultiply_color?" "blend_channel_pair?"
        "blend_bitmap_pixels?" sample_bitmap_pixel resample_bitmap_pixel)
add_executable(gdiplus_bitmap_sample t_bitmap_sample.c ${CMAKE_CURRENT_BINARY_DIR}/bitmap_round.h
    ${CMAKE_CURRENT_BINARY_DIR}/bitmap_sample.h)
target_include_directories(gdiplus_bitmap_sample PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
if(NOT WIN32)
    target_link_libraries(gdiplus_bitmap_sample PRIVATE m)
endif()
add_test(NAME gdiplus.bitmap_sample COMMAND gdiplus_bitmap_sample)
