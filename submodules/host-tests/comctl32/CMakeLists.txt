# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     List view label geometry when the text metrics are unavailable
# COPYRIGHT:   Copyright 2026 Erkin Alp Güney <erkinalp9035@gmail.com>

host_c_test(NAME comctl32.listview_label SOURCE t_listview_label.c COMPONENT comctl32 TIMEOUT 20
    OPTIONS -fsanitize=integer-divide-by-zero -fno-sanitize-recover=integer-divide-by-zero)
host_c_test(NAME comctl32.static_images SOURCE t_static_images.c COMPONENT comctl32_v6 TIMEOUT 20
    OPTIONS -fsanitize=address LIBS -fsanitize=address)

host_c_test(NAME comctl32.tab_item_extra SOURCE t_tab_item_extra.c
            DEFINES __WINESRC__ WINE_NO_TRACE_MSGS WINE_NO_DEBUG_MSGS _WINSOCK2API_ _WINSOCKAPI_
            INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/comctl32 ${LIBERNT_HOST_SOURCE_ROOT}/sdk/include/wine
            OPTIONS -fsanitize=address -fsanitize-recover=address -ffunction-sections -fdata-sections
            LIBS -fsanitize=address -Wl,--gc-sections)