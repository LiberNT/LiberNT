# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Debug help library tests
# COPYRIGHT:   Copyright 2026 LiberNT

host_c_test(NAME dbghelp.minidump_module_growth SOURCE t_minidump_module_growth.c COMPONENT dbghelp DEFINES _WINSOCK2API_ _WINSOCKAPI_)
