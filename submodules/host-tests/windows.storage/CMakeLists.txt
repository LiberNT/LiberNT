#[=[
PROJECT:     LiberNT host tests
LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
PURPOSE:     Build the file system folder's host tests
COPYRIGHT:   Copyright 2026 LiberNT
]=]

enable_language(CXX)

set(SHELL_DIR ${LIBERNT_HOST_SOURCE_ROOT}/dll/win32/shell32)

function(shell_host_test NAME)
    host_c_test(NAME windows.storage.${NAME} SOURCE t_${NAME}.cpp SOURCES pidl_library.c shellord_library.c guids.c
                ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/uuid/undoc.c ${ARGN}
        INCLUDES ${LIBERNT_HOST_SOURCE_ROOT}/submodules/host-tests/explorer/include ${LIBERNT_HOST_SOURCE_ROOT}/sdk/lib/atl
                 ${SHELL_DIR} ${SHELL_DIR}/wine ${SHELL_DIR}/folders
        DEFINES _ATL_NO_EXCEPTIONS DLL_EXPORT_VERSION=0xA00 UNICODE _UNICODE _SHELL32_ _WINE CONST_VTABLE
        OPTIONS -fno-access-control -fsanitize=address -fno-omit-frame-pointer
        LIBS -fsanitize=address)
endfunction()

foreach(NAME file_type item_name folder_items columns folder_object storage child_folder folder_helpers)
    shell_host_test(${NAME})
endforeach()
shell_host_test(class_lookup class_library.c)
