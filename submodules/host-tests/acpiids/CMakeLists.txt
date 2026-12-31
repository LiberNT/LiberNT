# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     ACPI compatible identifier host regression test
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME acpi.compatible_ids SOURCE test.c COMPONENT acpi DEFINES ACPI_USE_SYSTEM_INTTYPES)
