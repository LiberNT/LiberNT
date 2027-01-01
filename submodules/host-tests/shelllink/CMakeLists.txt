#[=[
PROJECT:     LiberNT host tests
LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
PURPOSE:     Build the tests of the shell link
COPYRIGHT:   Copyright 2026 LiberNT
]=]

enable_language(CXX)

# The socket headers collide with those of the host, and no link needs them
foreach(Case long_strings format target resolve commands properties save property_page)
    host_c_test(NAME shelllink.${Case} SOURCE t_${Case}.cpp
        SOURCES guids.c ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/shlwapi/clist.c
                ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/uuid/undoc.c
        INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/submodules/host-tests/explorer/include ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/atl
                 ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/shell32
        DEFINES _ATL_NO_EXCEPTIONS UNICODE _UNICODE _WINSOCKAPI_ _WINSOCK2API_
        OPTIONS -fsanitize=address -fno-omit-frame-pointer LIBS -fsanitize=address)
endforeach()
