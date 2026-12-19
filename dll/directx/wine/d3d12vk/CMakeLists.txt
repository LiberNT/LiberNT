# PROJECT:     LiberNT Direct3D 12 runtime
# LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
# PURPOSE:     Build the Direct3D 12 on Vulkan bridge for adapters without a native D3D12 driver
# COPYRIGHT:   Copyright 2026 Earzu Chan <contact@earzuchan.me>

spec2def(d3d12vk.dll d3d12vk.spec ADD_IMPORTLIB)

add_library(d3d12vk MODULE
    d3d12vk_main.c
    ${CMAKE_CURRENT_BINARY_DIR}/d3d12vk.def
    ${CMAKE_CURRENT_BINARY_DIR}/d3d12vk_stubs.c)

set_module_type(d3d12vk win32dll ENTRYPOINT 0)
target_link_libraries(d3d12vk vkd3d dx10guid uuid wine)
add_importlibs(d3d12vk dxgi user32 msvcrt kernel32 ntdll)
add_dependencies(d3d12vk d3d_idl_headers wineheaders)
add_cd_file(TARGET d3d12vk DESTINATION reactos/system32 FOR all)
