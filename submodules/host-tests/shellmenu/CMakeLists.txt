#[=[
PROJECT:     LiberNT host tests
LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
PURPOSE:     Build the tests of the shell menus
COPYRIGHT:   Copyright 2026 LiberNT
]=]

enable_language(CXX)

# The socket headers collide with those of the host, and no menu needs them
foreach(Case key items tracking tracker drawing merged)
    host_c_test(NAME shellmenu.${Case} SOURCE t_${Case}.cpp
        SOURCES guids.c ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/uuid/undoc.c
        INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/submodules/host-tests/explorer/include ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/atl
                 ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/shell32/shellmenu
        DEFINES _ATL_NO_EXCEPTIONS UNICODE _UNICODE _WINSOCKAPI_ _WINSOCK2API_
        OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)
endforeach()
