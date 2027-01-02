#[=[
PROJECT:     LiberNT host tests
LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
PURPOSE:     Build the tests of the explorer frame
COPYRIGHT:   Copyright 2026 LiberNT
]=]

enable_language(CXX)

# The socket headers collide with those of the host, and no toolbar needs them
foreach(Case sizing site bands commands menus state favorites)
    host_c_test(NAME explorerframe.toolbar_${Case} SOURCE t_${Case}.cpp
        SOURCES guids.c ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/uuid/undoc.c
        INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/submodules/host-tests/explorer/include ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/atl
                 ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/explorerframe
        DEFINES _ATL_NO_EXCEPTIONS UNICODE _UNICODE _WINSOCKAPI_ _WINSOCK2API_
        OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)
endforeach()
