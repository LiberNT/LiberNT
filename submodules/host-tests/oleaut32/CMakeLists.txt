# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     OLE picture host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME oleaut32.picture_save SOURCE t_picture_save.c COMPONENT oleaut32
    OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address CASES cache rows)
