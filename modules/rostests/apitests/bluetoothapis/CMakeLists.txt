# PROJECT:     LiberNT API tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the Bluetooth authentication wizard API tests
# COPYRIGHT:   Copyright 2026 LiberNT

add_subdirectory(btoldimport)
add_subdirectory(btnewimport)

add_executable(bluetoothapis_apitest BluetoothAuthenticateDeviceEx.c RadioCycle.c testlist.c)
target_link_libraries(bluetoothapis_apitest ${PSEH_LIB})
set_module_type(bluetoothapis_apitest win32cui)
add_importlibs(bluetoothapis_apitest setupapi cfgmgr32 msvcrt kernel32 ntdll)
add_dependencies(bluetoothapis_apitest bluetoothapis_btoldimport bluetoothapis_btnewimport)
add_rostests_file(TARGET bluetoothapis_apitest)
