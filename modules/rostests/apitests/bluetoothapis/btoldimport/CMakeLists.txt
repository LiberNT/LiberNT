# PROJECT:     LiberNT API tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the BluetoothAuthenticateDeviceEx old-binding caller
# COPYRIGHT:   Copyright 2026 LiberNT

spec2def(bluetoothapis_btoldimport.dll bluetoothapis_btoldimport.spec)

# The fixture imports BluetoothAuthenticateDeviceEx from bluetoothapis.dll by name
# the way binaries built against pre-change LiberNT import libraries did. The
# implementation is private to the bluetoothapis binary now, so the import library
# no longer carries it and the fixture generates the historical import surface it
# links against.
generate_import_lib(libbtoldcompat bluetoothapis.dll bluetoothapis_btoldcompat.spec "" "")

add_library(bluetoothapis_btoldimport MODULE
    btoldimport.c
    ${CMAKE_CURRENT_BINARY_DIR}/bluetoothapis_btoldimport.def)
set_module_type(bluetoothapis_btoldimport win32dll ENTRYPOINT 0)
target_link_libraries(bluetoothapis_btoldimport libbtoldcompat)
add_dependencies(bluetoothapis_btoldimport psdk)
add_rostests_file(TARGET bluetoothapis_btoldimport)
