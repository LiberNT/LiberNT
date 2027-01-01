# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Socket provider host-test build configuration
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME msafd.async_select SOURCE async-select.c COMPONENT msafd)
host_c_test(NAME msafd.connect_error SOURCE connect-error.c COMPONENT msafd)
host_c_test(NAME msafd.select SOURCE select.c COMPONENT msafd
            OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)
host_c_test(NAME msafd.socket SOURCE socket.c COMPONENT msafd)
host_c_test(NAME msafd.name SOURCE name.c COMPONENT msafd)
host_c_test(NAME msafd.accept SOURCE accept.c COMPONENT msafd)
host_c_test(NAME msafd.connect SOURCE connect.c COMPONENT msafd)
host_c_test(NAME msafd.notify SOURCE notify.c COMPONENT msafd)
host_c_test(NAME msafd.option SOURCE option.c COMPONENT msafd)
host_c_test(NAME msafd.ioctl SOURCE ioctl.c COMPONENT msafd)
host_c_test(NAME msafd.address SOURCE address.c COMPONENT msafd)
host_c_test(NAME msafd.transfer SOURCE transfer.c COMPONENT msafd)
host_c_test(NAME msafd.event SOURCE event.c COMPONENT msafd)
host_c_test(NAME msafd.extension SOURCE extension.c COMPONENT msafd)
host_c_test(NAME afd.packet_disconnect_status SOURCE packets-shutdown.c COMPONENT msafd)
