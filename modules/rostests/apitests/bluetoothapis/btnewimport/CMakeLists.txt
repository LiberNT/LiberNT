# PROJECT:     LiberNT API tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the BluetoothAuthenticateDeviceEx rebuilt-client caller
# COPYRIGHT:   Copyright 2026 LiberNT

spec2def(bluetoothapis_btnewimport.dll bluetoothapis_btnewimport.spec)

add_library(bluetoothapis_btnewimport MODULE
    btnewimport.c
    ${CMAKE_CURRENT_BINARY_DIR}/bluetoothapis_btnewimport.def)
set_module_type(bluetoothapis_btnewimport win32dll ENTRYPOINT 0)

# bluetoothapis ahead of bthprops is the link order fresh bluetooth clients such as
# SystemSettings use; the fixture proves that order now binds bthprops.cpl.
add_importlibs(bluetoothapis_btnewimport bluetoothapis bthprops)
add_dependencies(bluetoothapis_btnewimport psdk)
add_rostests_file(TARGET bluetoothapis_btnewimport)
