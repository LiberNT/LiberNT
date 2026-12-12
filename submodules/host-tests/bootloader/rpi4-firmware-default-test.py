# PROJECT:     LiberNT host-native tests
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     Verify the settings preseeded in the shipped Pi 4 UEFI variable store
# COPYRIGHT:   Copyright 2026 LiberNT contributors

import argparse
import pathlib
import struct
import uuid

parser = argparse.ArgumentParser()
parser.add_argument("--root", required=True)
args = parser.parse_args()
directory = pathlib.Path(args.root) / "media/boot/rpi"
config = (directory / "config.txt").read_text()
pi4 = config.split("[pi4]", 1)[1].split("[", 1)[0]
assert "armstub=RPI4_EFI.fd" in pi4.splitlines()
assert "dtoverlay=vc4-fkms-v3d-pi4" in pi4.splitlines(), "Pi 4 must enable the device tree's V3D node"
assert (directory / "overlays/vc4-fkms-v3d-pi4.dtbo").is_file()
firmware = (directory / "RPI4_EFI.fd").read_bytes()

nv_guid = uuid.UUID("fff12b8d-7696-4c8b-a985-2747075b4f50").bytes_le
auth_guid = uuid.UUID("aaf32c78-947b-439a-a180-2e144ec37792").bytes_le
config_guid = uuid.UUID("cd7cc258-31db-22e6-9f22-63b0b8eed6b5").bytes_le
volume = firmware.find(nv_guid)
while volume != -1 and firmware[volume + 24:volume + 28] != b"_FVH":
    volume = firmware.find(nv_guid, volume + 1)
assert volume != -1, "Pi 4 firmware has no NV-data firmware volume"
volume -= 16
volume_size = struct.unpack_from("<Q", firmware, volume + 32)[0]
header_size = struct.unpack_from("<H", firmware, volume + 48)[0]
store = volume + header_size
assert firmware[store:store + 16] == auth_guid
size, form, state = struct.unpack_from("<IBB", firmware, store + 16)
end = store + size
assert store + 28 <= end <= volume + volume_size <= len(firmware)
assert (form, state) == (0x5A, 0xFE), "Invalid UEFI variable store"
header = struct.Struct("<HBBIQ16sIII16s")
position = store + 28
values = {}
while position + header.size <= end and firmware[position:position + 2] != b"\xff\xff":
    magic, state, _, attributes, _, _, _, name_size, data_size, guid = header.unpack_from(firmware, position)
    assert magic == 0x55AA, "Invalid UEFI variable header"
    name = position + header.size
    data = name + name_size
    assert name_size >= 2 and name_size % 2 == 0 and data + data_size <= end
    if state == 0x3F and guid == config_guid:
        key = firmware[name:data].decode("utf-16-le").rstrip("\0")
        assert key not in values, "Duplicate live UEFI variable " + key
        values[key] = (attributes, firmware[data:data + data_size])
    position = (data + data_size + 3) & ~3
expected = {
    "XhciPci": (7, b"\x01\x00\x00\x00"),
    "SystemTableMode": (7, b"\x01\x00\x00\x00"),
    "RamLimitTo3GB": (7, b"\x00\x00\x00\x00"),
    "MmcEnableDma": (7, b"\x01\x00\x00\x00"),
}
assert values == expected, "Pi 4 firmware must preselect PCIe, ACPI + Devicetree, no 3 GB limit and eMMC DMA: " + repr(values)
print("Pi 4 firmware: XhciPci=1, SystemTableMode=1, RamLimitTo3GB=0, MmcEnableDma=1 (UINT32, NV|BS|RT)")
