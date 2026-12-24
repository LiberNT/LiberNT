#[=[
PROJECT:     LiberNT host-native tests
LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
PURPOSE:     Direct3D 12 runtime host regression tests
COPYRIGHT:   Copyright 2026 LiberNT
]=]

host_c_test(NAME d3d12.format_snapshot SOURCE t_format_snapshot.c COMPONENT d3d12
            DEFINES _WINSOCKAPI_ _WINSOCK2API_)
