# PROJECT:     LiberNT Boot Configuration Data Device Library
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Encoding and decoding of BCD device elements
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

add_library(bcddev bcddev.c)
add_dependencies(bcddev psdk xdk)
