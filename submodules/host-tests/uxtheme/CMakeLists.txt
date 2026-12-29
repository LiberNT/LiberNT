# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Visual style host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME uxtheme.light_content_widgets SOURCE t_light_content_widgets.c COMPONENT uxtheme)
host_c_test(NAME uxtheme.light_caption_buttons SOURCE t_light_caption_buttons.c COMPONENT uxtheme)

set(enum_themes "${CMAKE_CURRENT_BINARY_DIR}/enum_themes.h")
host_extract("${enum_themes}" SOURCE "${REACTOS_HOST_SOURCE_ROOT}/dll/win32/uxtheme/system.c"
    FUNCTIONS EnumThemes)
add_executable(uxtheme_enum_themes t_enum_themes.c "${enum_themes}")
target_include_directories(uxtheme_enum_themes PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME uxtheme.enum_themes COMMAND uxtheme_enum_themes)

host_extract(${CMAKE_CURRENT_BINARY_DIR}/classic_caption.h
    SOURCE ${REACTOS_HOST_SOURCE_ROOT}/dll/win32/uxtheme/nonclient.c
    FUNCTIONS ThemeWindowPoint ThemeClassicCaptionButtonsPos? ThemeHitTestCaptionButtons ThemeDwmHasCaptionButtons)
add_executable(uxtheme_classic_caption t_classic_caption.c ${CMAKE_CURRENT_BINARY_DIR}/classic_caption.h)
target_include_directories(uxtheme_classic_caption PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_test(NAME uxtheme.classic_caption COMMAND uxtheme_classic_caption)
