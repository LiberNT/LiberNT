# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Targets of the main build whose include directories and definitions host_c_test(COMPONENT) can take
# COPYRIGHT:   Copyright 2026 LiberNT

set(HOSTWDK_COMPONENTS
    serenum appxsvc mswsock nsi tdilib wshtcpip
    ntoskrnl lib_hal_smp dxgkrnl cdd acpi afd atapi audioses autochk basicnic bdasup beep bootlib bootmgfw bootntfs bthmini bthusb cmbatt
    cmipci combase condrv d3d11 d3d12 d3dwine dnsapi dwmapi dwmcore dxgi dxgmms2 explorer fdtnode fltmgr framebuf ftfd
    hdaudbus hidusb ip iphlpapi lib_hal_acpi lib_hal_generic lntuas mmdevapi disk monitor mountmgr msado15 msafd msv1_0 mup ndis netadaptercx
    nfs41_driver netapi32 npfs ntdll ntfs ntfslib ntfslib_new_km oobe partmgr pci ramdisk rtl rxce sdbus sdport sercx2 setupapi softgpu
    softgpu_engine storport tcpip tpadhid usbasix usbaudio usbccgp usbhub usbohci usbport usbstor usbxhci user32
    uxtheme vc4kmt vhdmp wddm_bridge wdf01000 win32k win32kbase win32kfull winsrv fontdrvhost gdi32full winload wlansvc wevtsvc bcmgenet btrfs basesrv d3d12_apitest dc21x4 e1000e exfat ext4
    kdnet kd_usbnet lsasrv samsrv secur32 scsiport stornvme usbrndis usbuhci videoprt vmbus rpcrt4 pcmcia fastfat wdfldr syssetup
    winlogon netio sffdisk sffp_sd classpnp pciidex btha2dp vbthhci ufx01000 rdbsslib services setuplib_static mscoree ks userenv hdaudio
    dbghelp opengl32 rdpserver umpnpmgr csrsrv portcls wificx kernel32 liberpy hdgfx cdrom parport qmgr
    cdfs udfs mrvlwifi cyw43455 mstsc msi shell32 comctl32 gdiplus dmusic msctf bluetoothapis conhost cmd ftp nwifi ksecdd msgina
    spbcx msgpioclx rtkbtfw ifmon netsh taskmgr applaunch systemsettings lxcore hidi2c smss libernt lntupdate jscript oleaut32 xinput1_4 hal setuplib wow64win dhcpcsvc
    nslookup itss ntfslib_new comctl32_v6 blrtl ws2_32 cryptnet basesrv csprng virtrng)

# Drivers and HAL parts of x86 machines, which other target builds leave out: hostwdk_x86_component(<name> <target> <dirs>)
# gives their tests the definitions of <target>, a component of the same kind, with the include directories <dirs> and the
# amd64 processor; an argument -D<name> is a definition of its own
macro(hostwdk_x86_component Name Like)
    set(HOSTWDK_${Name}_LIKE ${Like})
    set(HOSTWDK_${Name}_DIRS ${ARGN})
    set(HOSTWDK_${Name}_OWN_DEFINES ${ARGN})
    list(FILTER HOSTWDK_${Name}_DIRS EXCLUDE REGEX "^-D")
    list(FILTER HOSTWDK_${Name}_OWN_DEFINES INCLUDE REGEX "^-D")
endmacro()
set(HalDirs -D_NTHAL_ -D_NTHALDLL_ hal/halx86/include hal/arch/common/include ntos/include drivers/bus/acpi/acpica/include
    sdk/include/libernt/libs/fast486)
hostwdk_x86_component(lib_hal_smp hal ${HalDirs})
hostwdk_x86_component(lib_hal_acpi hal ${HalDirs})
hostwdk_x86_component(lib_hal_generic hal ${HalDirs})
hostwdk_x86_component(atapi disk drivers/storage/ide/atapi sdk/lib/drivers/sptilib)
hostwdk_x86_component(hdgfx beep drivers/directx/hdgfx sdk/lib/drivers/softgpu)
hostwdk_x86_component(parport beep drivers/parallel/parport)
hostwdk_x86_component(usbuhci usbohci drivers/usb/usbuhci)
