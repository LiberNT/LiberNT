# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Ahmed ARIF <arif193@gmail.com>
setenv bootfs_devname ${devtype}
setenv boot_devnum ${devnum}
setenv bootfs_part ${distro_bootpart}
load ${devtype} ${devnum}:${distro_bootpart} 0x10000000 env_k1-x.txt
env import -t 0x10000000 ${filesize}
setenv k1_model
fdt addr ${fdtcontroladdr} && fdt get value k1_model / model
if test "${k1_model}" = "ky x1 orangepi-rv2 board"; then setenv product_name x1_orangepi-rv2; fi
setenv k1_board ${product_name}
setexpr k1_board sub "^k1-?x?_" "k1-x_" "${product_name}"
run k1_stop_watchdogs
setenv k1_boot_fdt
if load ${devtype} ${devnum}:${distro_bootpart} ${k1_fdt} dtb/${k1_board}.dtb && fdt addr ${k1_fdt} && fdt resize 0x10000 && run k1_fixup_fdt; then setenv k1_boot_fdt ${k1_fdt}; elif test "${k1_board}" = "x1_orangepi-rv2"; then echo "LiberNT: cannot prepare dtb/x1_orangepi-rv2.dtb; refusing to boot with the firmware device tree"; setenv scan_dev_for_efi; else setenv k1_boot_fdt ${fdtcontroladdr}; fi
if test -n "${k1_boot_fdt}"; then load ${devtype} ${devnum}:${distro_bootpart} 0x10000000 EFI/BOOT/BOOTRISCV64.EFI && bootefi 0x10000000 ${k1_boot_fdt}; fi
