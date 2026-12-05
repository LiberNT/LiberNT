# PROJECT:     LiberNT boot media
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     Start FreeLoader on the Orange Pi RV2 from its SPI NOR U-Boot
# COPYRIGHT:   Copyright 2026 Matt Coburn <matt@coburntechsolutions.com.au>
setenv bootfs_devname ${devtype}
setenv boot_devnum ${devnum}
setenv bootfs_part ${distro_bootpart}
load ${devtype} ${devnum}:${distro_bootpart} 0x10000000 env_k1-x.txt
env import -t 0x10000000 ${filesize}
setenv product_name x1_orangepi-rv2
run k1_stop_watchdogs
if load ${devtype} ${devnum}:${distro_bootpart} ${k1_fdt} dtb/x1_orangepi-rv2.dtb && fdt addr ${k1_fdt} && fdt resize 0x10000 && run k1_fixup_fdt; then load ${devtype} ${devnum}:${distro_bootpart} 0x10000000 EFI/BOOT/BOOTRISCV64.EFI && bootefi 0x10000000 ${k1_fdt}; else echo "LiberNT: cannot prepare dtb/x1_orangepi-rv2.dtb; refusing to boot with the firmware device tree"; fi
