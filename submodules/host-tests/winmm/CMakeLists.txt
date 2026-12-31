# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     winmm's wave device map on a default device change (dll/win32/winmm/devmap.h, the code winmm.dll compiles), under ASan and UBSan
# COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>

host_c_test(NAME winmm.devmap SOURCE t_devmap.c OPTIONS -O1 -fsanitize=address,undefined -fno-omit-frame-pointer
    LIBS -fsanitize=address,undefined TIMEOUT 20)
