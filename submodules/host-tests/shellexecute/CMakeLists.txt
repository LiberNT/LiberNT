#[=[
PROJECT:     LiberNT host tests
LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
PURPOSE:     Build the tests of the start of programs, documents, folders and items
COPYRIGHT:   Copyright 2026 LiberNT
]=]

enable_language(CXX)

set(SHELL_DIR ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/shell32)

# The socket headers collide with those of the host, and nothing here needs them
foreach(Case classes commands files items links exports template)
    host_c_test(NAME shellexecute.${Case} SOURCE t_${Case}.cpp
        SOURCES ../shelllink/guids.c ../windows.storage/class_library.c ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/shlwapi/clist.c
                ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/uuid/undoc.c
        INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/submodules/host-tests/explorer/include ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/atl
                 ${SHELL_DIR} ${SHELL_DIR}/wine ${SHELL_DIR}/evalcmd
        DEFINES _ATL_NO_EXCEPTIONS UNICODE _UNICODE _WINSOCKAPI_ _WINSOCK2API_ __u_char_defined
        OPTIONS -fsanitize=address -fno-omit-frame-pointer -fexceptions LIBS -fsanitize=address)
endforeach()
