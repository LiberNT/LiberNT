# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Tables and transforms of installer databases
# COPYRIGHT:   Copyright 2026 LiberNT

set(sanitizer -fsanitize=address -fno-omit-frame-pointer)
host_c_test(NAME msi.string_growth SOURCE string_growth.c COMPONENT msi OPTIONS ${sanitizer} LIBS -fsanitize=address)
host_c_test(NAME msi.table_growth SOURCE table_growth.c COMPONENT msi OPTIONS ${sanitizer} LIBS -fsanitize=address)
host_c_test(NAME msi.transform SOURCE transform_query.c COMPONENT msi OPTIONS ${sanitizer} LIBS -fsanitize=address
            CASES add_column delete_row)
