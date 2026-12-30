# PROJECT:     LiberNT API tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Historical bluetoothapis import surface for the BluetoothAuthenticateDeviceEx old-binding caller
# COPYRIGHT:   Copyright 2026 LiberNT

# Binaries built against pre-change LiberNT import libraries import
# BluetoothAuthenticateDeviceEx from bluetoothapis.dll by name. The symbol is no
# longer part of the bluetoothapis import library, so this single-export spec
# regenerates the historical import surface for the old-binding fixture only.
@ stdcall BluetoothAuthenticateDeviceEx(ptr ptr ptr ptr long)
