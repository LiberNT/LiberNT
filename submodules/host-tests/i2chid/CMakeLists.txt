# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Serial IO I2C to Resource Hub to I2C-HID chain host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

# t_connection_id: the id ACPI derives is the file name the hub parses back, as HID over I2C builds it
host_c_test(NAME i2chid.connection_id SOURCE t_connection_id.c COMPONENT acpi DEFINES ACPI_USE_SYSTEM_INTTYPES)

# t_register_connection: the AML property blob, from the ACPI driver through the hub to the GSB region handler
host_c_test(NAME i2chid.register_connection SOURCE t_register_connection.c COMPONENT acpi
    DEFINES ACPI_USE_SYSTEM_INTTYPES LIBS acpica_hostosl)

# t_spb_bridge: the connection properties the hub holds turned into an inteli2c transfer request.
# reshub.c is compiled whole; the controller end is a device that records the IOCTL_INTELI2C_* requests, because the
# two modules meet only at those ioctls in inteli2c.h, and what inteli2c does with them is not pinned by any test.
host_c_test(NAME i2chid.spb_bridge SOURCE t_spb_bridge.c)
