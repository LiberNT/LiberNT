# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Visual style host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME uxtheme.light_content_widgets SOURCE t_light_content_widgets.c COMPONENT uxtheme)
host_c_test(NAME uxtheme.light_caption_buttons SOURCE t_light_caption_buttons.c COMPONENT uxtheme)
host_c_test(NAME uxtheme.enum_themes SOURCE t_enum_themes.c COMPONENT uxtheme)
host_c_test(NAME uxtheme.classic_caption SOURCE t_classic_caption.c COMPONENT uxtheme)
