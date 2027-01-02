# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Firmware table validation host regression test
# COPYRIGHT:   Copyright 2026 LiberNT contributors

host_c_test(NAME acpival.table SOURCE test.c COMPONENT lib_hal_acpi)
