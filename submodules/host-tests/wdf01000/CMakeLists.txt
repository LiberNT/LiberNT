# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     KMDF framework host regression tests
# COPYRIGHT:   Copyright 2026 LiberNT

enable_language(CXX)
host_c_test(NAME wdf01000.interrupt_synchronize SOURCE t_interrupt_synchronize.cpp COMPONENT wdf01000)
