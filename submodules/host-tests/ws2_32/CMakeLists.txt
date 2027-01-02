# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Windows Sockets library host-test build configuration
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME ws2_32.calls SOURCE calls.c COMPONENT ws2_32)
host_c_test(NAME ws2_32.socket SOURCE socket.c COMPONENT ws2_32)
host_c_test(NAME ws2_32.qos SOURCE qos.c COMPONENT ws2_32)
host_c_test(NAME ws2_32.select SOURCE select.c COMPONENT ws2_32)
host_c_test(NAME ws2_32.transfer SOURCE transfer.c COMPONENT ws2_32)
host_c_test(NAME ws2_32.handle_table SOURCE handle_table.c COMPONENT ws2_32
    DEFINES _POSIX_C_SOURCE=200809L
    OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address pthread)
host_c_test(NAME ws2_32.handle_table_threads SOURCE handle_table.c COMPONENT ws2_32
    DEFINES _POSIX_C_SOURCE=200809L
    OPTIONS -fsanitize=thread -fno-omit-frame-pointer LIBS -fsanitize=thread pthread)
host_c_test(NAME ws2_32.unload SOURCE unload.c COMPONENT ws2_32
    DEFINES _POSIX_C_SOURCE=200809L
    OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)
host_c_test(NAME ws2_32.async SOURCE async.c COMPONENT ws2_32
    DEFINES _POSIX_C_SOURCE=200809L
    OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address pthread)
host_c_test(NAME ws2_32.async_threads SOURCE async.c COMPONENT ws2_32
    DEFINES _POSIX_C_SOURCE=200809L
    OPTIONS -fsanitize=thread -fno-omit-frame-pointer LIBS -fsanitize=thread pthread)
host_c_test(NAME ws2_32.lookups SOURCE lookups.c COMPONENT ws2_32
    DEFINES _POSIX_C_SOURCE=200809L
    OPTIONS -fsanitize=address -fno-omit-frame-pointer -ftrivial-auto-var-init=pattern LIBS -fsanitize=address)
